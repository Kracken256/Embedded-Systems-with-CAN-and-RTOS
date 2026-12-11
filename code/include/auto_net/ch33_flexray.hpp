#pragma once
// ---------------------------------------------------------------------------
//  FlexRay: dual-channel TDMA framing, the POC state machine, and the
//  fault-tolerant midpoint clock-synchronization loop.
//
//  The header models four mechanisms that together decide whether a FlexRay
//  cluster keeps its slot schedule:
//
//    * the microtick/macrotick hierarchy and the +/-1500 ppm oscillator window;
//    * the cycle arithmetic of static slots, minislots, symbol window, NIT;
//    * the frame codec (40-bit header, 0..254-byte payload, 24-bit trailer);
//    * the POC state machine and the FTM correction with a fixed sync table.
//
//  Every time value is an integer: picoseconds for the bit and microtick
//  arithmetic, nanoseconds for the macrotick and the cycle. There is no
//  floating point, no heap, no exception, no RTTI, and no global mutable state.
//  All fallible operations return embedded::Expected<T, AutoNetError>.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing at every
//  boundary, no C++ bit-fields, no pointer arithmetic outside spans, and a
//  named constant for every semantic number.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "auto_net/auto_net_types.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::proto::auto_net {

// ---------------------------------------------------------------------------
//  Wire and timing constants
// ---------------------------------------------------------------------------

// The FlexRay line rate is 10 Mbit/s on each of the two channels, so one bit
// is 100 ns. The bit rate is a constant of the physical layer, not a
// configurable baud rate: the cluster timing is expressed in macroticks.
inline constexpr u32 kFrBitRateHz = 10'000'000u;
inline constexpr u32 kFrBitTimePs = 100'000u;

// Frame coding elements from the FlexRay specification. The TSS is
// configurable from 3 to 15 bits; eight is the value used by this model and
// must match gdTSSTransmitter on every node. FSS and FES are fixed.
inline constexpr u8 kFrTssBits = 8u;
inline constexpr u8 kFrFssBits = 1u;
inline constexpr u8 kFrFesBits = 2u;
inline constexpr u8 kFrBssBits = 2u;

// A frame is a 5-byte header, 0..254 bytes of payload (an integer number of
// 16-bit words), and a 3-byte trailer. The channel idle delimiter follows the
// last frame in a static slot and is 11 bit times.
inline constexpr usize kFrHeaderBytes = 5u;
inline constexpr usize kFrTrailerBytes = 3u;
inline constexpr usize kFrMaxPayloadBytes = 254u;
inline constexpr u16 kFrChannelIdleBits = 11u;

// The protocol-wide oscillator window: each node's clock may deviate by at
// most 1500 ppm from the nominal cluster frequency. Two nodes at opposite
// ends of the window therefore differ by 3000 ppm.
inline constexpr u32 kFrClockDeviationPpm = 1500u;

// The frame CRC is a 24-bit CRC with polynomial 0x5D6DCB and a channel-
// dependent initialization vector. The different seeds make a frame from
// channel A fail the CRC check on channel B instead of being silently
// accepted with the wrong schedule.
inline constexpr u32 kFrCrcPolynomial = 0x5D6DCBu;
inline constexpr u32 kFrCrcInitA = 0xFEDCBAu;
inline constexpr u32 kFrCrcInitB = 0xABCDEFu;
inline constexpr u32 kFrCrcMask = 0xFFFFFFu;

// The header CRC is an 11-bit CRC over the 20 protected header bits
// (sync indicator, startup indicator, frame ID, payload length). The
// polynomial and seed are those of CRC-11/FLEXRAY.
inline constexpr u32 kFrHeaderCrcPolynomial = 0x385u;
inline constexpr u32 kFrHeaderCrcInit = 0x01Au;
inline constexpr u32 kFrHeaderCrcMask = 0x7FFu;
inline constexpr u8 kFrHeaderCrcBits = 20u;

// Protocol limits on the slot schedule and the cycle counter. The static
// slot and minislot bounds are gdStaticSlot (4..661 MT) and gdMinislot
// (2..63 MT); the symbol window is 0..142 MT and a cycle is 10..16,000 MT.
inline constexpr u16 kFrMinStaticSlots = 2u;
inline constexpr u16 kFrMaxStaticSlots = 1023u;
inline constexpr u16 kFrMaxDynamicSlots = 1023u;
inline constexpr u16 kFrMaxFrameId = 2047u;
inline constexpr u16 kFrMinStaticSlotMt = 4u;
inline constexpr u16 kFrMaxStaticSlotMt = 661u;
inline constexpr u8 kFrMinMinislotMt = 2u;
inline constexpr u8 kFrMaxMinislotMt = 63u;
inline constexpr u8 kFrMaxSymbolWindowMt = 142u;
inline constexpr u32 kFrMinCycleMacroticks = 10u;
inline constexpr u32 kFrMaxCycleMacroticks = 16'000u;
inline constexpr u8 kFrMaxCycleCount = 63u;
inline constexpr u8 kFrMaxPayloadWords = 127u;

// Clock synchronization: the cluster may declare 2..15 sync nodes, and the
// FTM discards at most two extremes per side. The measurement window below
// is the worst relative drift of two nodes at opposite +/-1500 ppm ends over
// one double cycle at a 5 ms cycle: 2 * 0.0015 * 10 ms = 30 us = 2400
// microticks of 12.5 ns. A larger deviation is outside the measurable range.
inline constexpr u8 kFrMaxSyncNodes = 15u;
inline constexpr i32 kFrMaxSyncDeviationUt = 2400;
inline constexpr u32 kFrMaxSyncSpreadUt = 4u;

// The POC starts one coldstart attempt after the CAS. The leading node
// transmits alone for cycles 0..3 (coldstart collision resolution); cycles 4
// and 5 carry the startup-frame pair used for the consistency check. The
// attempt therefore spans six cycles. A node may repeat the attempt until
// gColdStartAttempts is exhausted; 31 is the protocol maximum.
inline constexpr u8 kFrColdstartCollisionCycles = 4u;
inline constexpr u8 kFrColdstartConsistencyCycles = 2u;
inline constexpr u8 kFrStartupRounds =
    static_cast<u8>(kFrColdstartCollisionCycles +
                    kFrColdstartConsistencyCycles);
inline constexpr u8 kFrMinColdstartNodes = 2u;
inline constexpr u8 kFrMinStartupAttempts = 2u;
inline constexpr u8 kFrMaxStartupAttempts = 31u;

// Picoseconds and nanoseconds per second, used by the integer conversions.
inline constexpr u64 kFrPsPerSecond = 1'000'000'000'000ull;
inline constexpr u64 kFrNsPerSecond = 1'000'000'000ull;

// ---------------------------------------------------------------------------
//  Timing hierarchy
// ---------------------------------------------------------------------------

// The microtick is derived from the node's oscillator; the macrotick is the
// cluster-wide unit built from an integer number of microticks. `nominal_hz`
// is the design frequency of the cluster (80 MHz in the reference examples),
// `cluster_hz` is the actual oscillator frequency, and the deviation between
// the two must stay inside the protocol window.
struct MacroTick {
  u32 nominal_hz{80'000'000u};
  u32 cluster_hz{80'000'000u};
  u16 micro_per_macro{80u};

  // One microtick in picoseconds. A 12.5 ns microtick is exactly 12,500 ps.
  [[nodiscard]] constexpr u32 microtick_ps() const noexcept {
    if (cluster_hz == 0u) {
      return 0u;
    }
    return static_cast<u32>(kFrPsPerSecond /
                            static_cast<u64>(cluster_hz));
  }

  // One macrotick in nanoseconds, truncated to the integer grid. At the
  // nominal 80 MHz / 80 microtick configuration this is exactly 1000 ns.
  [[nodiscard]] constexpr u32 macrotick_ns() const noexcept {
    if (cluster_hz == 0u) {
      return 0u;
    }
    const u64 numerator = static_cast<u64>(micro_per_macro) *
                          kFrNsPerSecond;
    return static_cast<u32>(numerator / static_cast<u64>(cluster_hz));
  }

  // The configured macrotick at the nominal frequency. Slot sizing uses this
  // value so a running trim does not silently resize the schedule.
  [[nodiscard]] constexpr u32 nominal_macrotick_ns() const noexcept {
    if (nominal_hz == 0u) {
      return 0u;
    }
    const u64 numerator = static_cast<u64>(micro_per_macro) *
                          kFrNsPerSecond;
    return static_cast<u32>(numerator / static_cast<u64>(nominal_hz));
  }

  // Signed deviation from the nominal cluster frequency in parts per million.
  // Integer division truncates toward zero, so the comparison with 1500 ppm
  // is exact for frequencies that land on an integer ppm boundary.
  [[nodiscard]] constexpr i32 deviation_ppm() const noexcept {
    if (nominal_hz == 0u) {
      return 0;
    }
    const i64 difference = static_cast<i64>(cluster_hz) -
                           static_cast<i64>(nominal_hz);
    return static_cast<i32>((difference * 1'000'000) /
                            static_cast<i64>(nominal_hz));
  }

  [[nodiscard]] constexpr i32 deviation_ppm_abs() const noexcept {
    const i32 value = deviation_ppm();
    return (value < 0) ? -value : value;
  }

  // The oscillator is admissible only when the derived macroticks are
  // non-zero and the frequency is inside the +/-1500 ppm protocol window.
  [[nodiscard]] constexpr Expected<void, AutoNetError>
  validate() const noexcept {
    if (nominal_hz == 0u || cluster_hz == 0u || micro_per_macro == 0u) {
      return unexpected(AutoNetError::oscillator_range);
    }
    if (microtick_ps() == 0u || macrotick_ns() == 0u) {
      return unexpected(AutoNetError::oscillator_range);
    }
    if (deviation_ppm_abs() > static_cast<i32>(kFrClockDeviationPpm)) {
      return unexpected(AutoNetError::oscillator_range);
    }
    return Expected<void, AutoNetError>{};
  }
};

// The FTM order k from the FlexRay specification: no outlier rejection with
// one or two sync nodes, one per side for three to seven, two per side above
// seven. The order is a protocol constant, not a function of the measured
// spread.
[[nodiscard]] constexpr u8 fr_ftm_order(u8 sync_nodes) noexcept {
  if (sync_nodes <= 2u) {
    return 0u;
  }
  if (sync_nodes <= 7u) {
    return 1u;
  }
  return 2u;
}

// ---------------------------------------------------------------------------
//  Frame codec
// ---------------------------------------------------------------------------

enum class FrChannel : u8 { a = 0, b = 1, both = 2 };
enum class FrSegment : u8 { static_segment = 0, dynamic_segment = 1 };

// A decoded or to-be-encoded frame. The payload array is fixed at the
// protocol maximum; `payload_words` selects how much of it is live. A null
// frame carries a zero payload by definition.
struct FrFrame {
  u16 frame_id{0};
  u8 payload_words{0};
  u8 cycle_count{0};
  bool payload_preamble{false};
  bool null_frame{false};
  bool sync_frame{false};
  bool startup_frame{false};
  std::array<u8, kFrMaxPayloadBytes> payload{};

  [[nodiscard]] constexpr u16 payload_bytes() const noexcept {
    return static_cast<u16>(static_cast<u16>(payload_words) * 2u);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (frame_id == 0u || frame_id > kFrMaxFrameId) {
      return false;
    }
    if (payload_words > kFrMaxPayloadWords) {
      return false;
    }
    if (cycle_count > kFrMaxCycleCount) {
      return false;
    }
    if (null_frame && payload_words != 0u) {
      return false;
    }
    return true;
  }
};

// Number of coded bits on the wire for a frame with `payload_bytes` of
// payload: TSS + FSS + one 10-bit extended byte sequence per header, payload,
// and trailer byte + FES. The result is 91 + 10 * payload_bytes.
[[nodiscard]] constexpr u32 fr_frame_bits(u16 payload_bytes) noexcept {
  const u32 data_bytes = static_cast<u32>(kFrHeaderBytes) +
                         static_cast<u32>(payload_bytes) +
                         static_cast<u32>(kFrTrailerBytes);
  return static_cast<u32>(kFrTssBits) + static_cast<u32>(kFrFssBits) +
         static_cast<u32>(kFrFesBits) +
         (static_cast<u32>(kFrBssBits) + 8u) * data_bytes;
}

// Frame occupancy in picoseconds at the 10 Mbit/s line rate (or at a caller
// supplied rate for the arithmetic exercises).
[[nodiscard]] constexpr u64 fr_frame_time_ps(u16 payload_bytes,
                                             u32 bit_rate_hz) noexcept {
  if (bit_rate_hz == 0u) {
    return 0ull;
  }
  const u64 bits = static_cast<u64>(fr_frame_bits(payload_bytes));
  return (bits * kFrPsPerSecond) / static_cast<u64>(bit_rate_hz);
}

// Static slot capacity in macroticks: the coded frame plus the 11-bit channel
// idle delimiter, rounded up to the macrotick grid. The action point offset
// is a separate configuration value and is not folded into this check.
[[nodiscard]] constexpr u32 fr_required_slot_mt(u16 payload_bytes,
                                                u32 macrotick_ns) noexcept {
  if (macrotick_ns == 0u) {
    return 0u;
  }
  const u64 bits = static_cast<u64>(fr_frame_bits(payload_bytes)) +
                   static_cast<u64>(kFrChannelIdleBits);
  const u64 bit_time_ns = static_cast<u64>(kFrBitTimePs) / 1000u;
  const u64 time_ns = bits * bit_time_ns;
  return static_cast<u32>((time_ns + static_cast<u64>(macrotick_ns) - 1ull) /
                          static_cast<u64>(macrotick_ns));
}

// CRC-11/FLEXRAY over `bit_count` bits of `protected_bits`, MSB first.
[[nodiscard]] constexpr u32 fr_header_crc(u32 protected_bits,
                                          u8 bit_count) noexcept {
  u32 crc = kFrHeaderCrcInit;
  for (u8 i = bit_count; i > 0u; --i) {
    const u32 bit = (protected_bits >> static_cast<u32>(i - 1u)) & 1u;
    const u32 msb = (crc >> 10u) & 1u;
    crc = (crc << 1u) & kFrHeaderCrcMask;
    if ((bit ^ msb) != 0u) {
      crc ^= kFrHeaderCrcPolynomial;
    }
  }
  return crc & kFrHeaderCrcMask;
}

// The 20 protected header bits: sync, startup, frame ID, payload length.
[[nodiscard]] constexpr u32 fr_protected_header_bits(
    u16 frame_id, u8 payload_words, bool sync_frame,
    bool startup_frame) noexcept {
  const u32 sync = sync_frame ? 1u : 0u;
  const u32 startup = startup_frame ? 1u : 0u;
  return (sync << 19u) | (startup << 18u) |
         ((static_cast<u32>(frame_id) & 0x7FFu) << 7u) |
         (static_cast<u32>(payload_words) & 0x7Fu);
}

// CRC-24/FLEXRAY over a byte span, MSB first. The seed selects the channel.
[[nodiscard]] constexpr u32 fr_crc24(std::span<const u8> data,
                                     u32 init) noexcept {
  u32 crc = init & kFrCrcMask;
  for (usize i = 0u; i < data.size(); ++i) {
    crc ^= static_cast<u32>(data[i]) << 16u;
    for (u32 bit = 0u; bit < 8u; ++bit) {
      const u32 msb = (crc >> 23u) & 1u;
      crc = (crc << 1u) & kFrCrcMask;
      if (msb != 0u) {
        crc ^= kFrCrcPolynomial;
      }
    }
  }
  return crc & kFrCrcMask;
}

[[nodiscard]] constexpr u32 fr_channel_crc_init(FrChannel channel) noexcept {
  return (channel == FrChannel::b) ? kFrCrcInitB : kFrCrcInitA;
}

// ---------------------------------------------------------------------------
//  Slot table and cycle configuration
// ---------------------------------------------------------------------------

// One entry of the static or dynamic slot table. `slot_id` is the frame ID
// that owns the slot: 1..static_slots for the static segment, then
// static_slots+1..static_slots+dynamic_slots for the dynamic segment.
struct FlexRaySlot {
  u16 slot_id{0};
  u16 payload_bytes{0};  // even, 0..254
  FrSegment segment{FrSegment::static_segment};
  FrChannel channel{FrChannel::both};
  bool sync{false};
  bool startup{false};

  [[nodiscard]] constexpr u8 payload_words() const noexcept {
    return static_cast<u8>(payload_bytes / 2u);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (slot_id == 0u || slot_id > kFrMaxFrameId) {
      return false;
    }
    if (payload_bytes > kFrMaxPayloadBytes ||
        (payload_bytes % 2u) != 0u) {
      return false;
    }
    if (startup && !sync) {
      return false;
    }
    return true;
  }
};

// The four cycle segments. The cycle length is the sum in macroticks:
// static_slots * static_slot_mt + dynamic_slots * minislot_mt
// + symbol_window_mt + nit_mt.
struct FrCycleConfig {
  u16 static_slots{0};
  u16 static_slot_mt{0};
  u16 dynamic_slots{0};
  u8 minislot_mt{0};
  u8 symbol_window_mt{0};
  u16 nit_mt{0};

  [[nodiscard]] constexpr u32 length_mt() const noexcept {
    const u32 statics = static_cast<u32>(static_slots) *
                        static_cast<u32>(static_slot_mt);
    const u32 dynamics = static_cast<u32>(dynamic_slots) *
                         static_cast<u32>(minislot_mt);
    return statics + dynamics + static_cast<u32>(symbol_window_mt) +
           static_cast<u32>(nit_mt);
  }

  [[nodiscard]] constexpr u32 length_ns(u32 macrotick_ns) const noexcept {
    return static_cast<u32>(static_cast<u64>(length_mt()) *
                            static_cast<u64>(macrotick_ns));
  }
};

// A sync-node measurement: the signed difference, in microticks, between the
// expected and the observed arrival of the node's sync frame.
struct FrSyncNode {
  u16 slot_id{0};
  i32 deviation_ut{0};
};

// The FTM result plus the interval it was derived from.
struct FrSyncStatus {
  i32 correction_ut{0};
  u32 spread_ut{0};
  u8 nodes{0};
  u8 order{0};
};

// ---------------------------------------------------------------------------
//  POC state machine
// ---------------------------------------------------------------------------

enum class PocState : u8 {
  default_config = 0,
  config = 1,
  ready = 2,
  wakeup = 3,
  startup = 4,
  normal_active = 5,
  normal_passive = 6,
  halt = 7,
};

enum class FrEvent : u8 {
  reset = 0,
  config_request = 1,
  config_complete = 2,
  wakeup_request = 3,
  wakeup_detected = 4,
  wakeup_timeout = 5,
  startup_request = 6,
  startup_round = 7,
  startup_complete = 8,
  startup_failed = 9,
  sync_lost = 10,
  sync_recovered = 11,
  halt_request = 12,
};

// ---------------------------------------------------------------------------
//  Controller
// ---------------------------------------------------------------------------

class FlexRayController {
 public:
  static constexpr usize kMaxSlots = 64u;
  static constexpr usize kMaxSyncNodes =
      static_cast<usize>(kFrMaxSyncNodes);

  constexpr FlexRayController() noexcept = default;

  constexpr FlexRayController(MacroTick tick, FrChannel channel,
                              FrCycleConfig cycle) noexcept
      : tick_{tick}, channel_{channel}, cycle_{cycle} {}

  [[nodiscard]] constexpr PocState state() const noexcept { return state_; }
  [[nodiscard]] constexpr const MacroTick& tick() const noexcept {
    return tick_;
  }
  [[nodiscard]] constexpr FrChannel channel() const noexcept {
    return channel_;
  }
  [[nodiscard]] constexpr u8 cycle_count() const noexcept {
    return cycle_count_;
  }
  [[nodiscard]] constexpr u8 startup_rounds() const noexcept {
    return startup_rounds_;
  }
  [[nodiscard]] constexpr u8 remaining_startup_attempts() const noexcept {
    return startup_attempts_;
  }
  [[nodiscard]] constexpr u16 slot_count() const noexcept {
    return slot_count_;
  }
  [[nodiscard]] constexpr u8 sync_node_count() const noexcept {
    return sync_count_;
  }

  [[nodiscard]] constexpr const FrCycleConfig& cycle_config() const noexcept {
    return cycle_;
  }

  // Coldstart integration: at least two coldstart nodes and at least two
  // coldstart attempts are required before the POC may leave ready for
  // startup.
  constexpr Expected<void, AutoNetError> configure_startup(
      u8 coldstart_nodes, u8 attempts) noexcept {
    if (coldstart_nodes < kFrMinColdstartNodes ||
        coldstart_nodes > kFrMaxSyncNodes ||
        attempts < kFrMinStartupAttempts ||
        attempts > kFrMaxStartupAttempts) {
      return unexpected(AutoNetError::startup_failed);
    }
    coldstart_nodes_ = coldstart_nodes;
    startup_attempts_config_ = attempts;
    startup_attempts_ = attempts;
    return Expected<void, AutoNetError>{};
  }

  // Add one slot. Duplicate IDs and a full table are refused, never
  // overwritten: a silently replaced slot is a schedule defect.
  constexpr Expected<void, AutoNetError> add_slot(
      const FlexRaySlot& slot) noexcept {
    if (!slot.valid()) {
      return unexpected(AutoNetError::bad_frame);
    }
    if (slot_count_ >= kMaxSlots) {
      return unexpected(AutoNetError::slot_overrun);
    }
    if (slot.segment == FrSegment::static_segment) {
      if (cycle_.static_slots != 0u &&
          slot.slot_id > cycle_.static_slots) {
        return unexpected(AutoNetError::bad_frame);
      }
    } else {
      const u32 first_dynamic =
          static_cast<u32>(cycle_.static_slots) + 1u;
      const u32 last_dynamic =
          static_cast<u32>(cycle_.static_slots) +
          static_cast<u32>(cycle_.dynamic_slots);
      if (static_cast<u32>(slot.slot_id) < first_dynamic ||
          static_cast<u32>(slot.slot_id) > last_dynamic) {
        return unexpected(AutoNetError::bad_frame);
      }
    }
    for (usize i = 0u; i < slot_count_; ++i) {
      if (slots_[i].slot_id == slot.slot_id) {
        return unexpected(AutoNetError::bad_frame);
      }
    }
    slots_[slot_count_] = slot;
    ++slot_count_;
    return Expected<void, AutoNetError>{};
  }

  [[nodiscard]] constexpr Expected<FlexRaySlot, AutoNetError> slot(
      u16 slot_id) const noexcept {
    for (usize i = 0u; i < slot_count_; ++i) {
      if (slots_[i].slot_id == slot_id) {
        return slots_[i];
      }
    }
    return unexpected(AutoNetError::bad_frame);
  }

  // Structural validation of the cycle plus the per-slot capacity check.
  // `bad_cycle` is a malformed schedule; `slot_overrun` is a well-formed
  // schedule whose slot is too short for the frame assigned to it.
  [[nodiscard]] constexpr Expected<void, AutoNetError>
  validate_cycle() const noexcept {
    const auto tick_check = tick_.validate();
    if (!tick_check.has_value()) {
      return unexpected(tick_check.error());
    }
    if (cycle_.static_slots < kFrMinStaticSlots ||
        cycle_.static_slots > kFrMaxStaticSlots ||
        cycle_.static_slot_mt < kFrMinStaticSlotMt ||
        cycle_.static_slot_mt > kFrMaxStaticSlotMt ||
        cycle_.minislot_mt < kFrMinMinislotMt ||
        cycle_.minislot_mt > kFrMaxMinislotMt ||
        cycle_.dynamic_slots > kFrMaxDynamicSlots ||
        cycle_.symbol_window_mt > kFrMaxSymbolWindowMt) {
      return unexpected(AutoNetError::bad_cycle);
    }
    const u32 length = cycle_.length_mt();
    if (length < kFrMinCycleMacroticks || length > kFrMaxCycleMacroticks) {
      return unexpected(AutoNetError::bad_cycle);
    }
    if (slot_count_ == 0u) {
      return unexpected(AutoNetError::bad_cycle);
    }
    const u32 nominal_mt = tick_.nominal_macrotick_ns();
    if (nominal_mt == 0u) {
      return unexpected(AutoNetError::oscillator_range);
    }
    for (usize i = 0u; i < slot_count_; ++i) {
      const FlexRaySlot& entry = slots_[i];
      if (entry.segment == FrSegment::static_segment) {
        if (fr_required_slot_mt(entry.payload_bytes, nominal_mt) >
            static_cast<u32>(cycle_.static_slot_mt)) {
          return unexpected(AutoNetError::slot_overrun);
        }
      } else {
        const u32 frame_mt =
            fr_required_slot_mt(entry.payload_bytes, nominal_mt);
        const u32 minislots_needed =
            (frame_mt + static_cast<u32>(cycle_.minislot_mt) - 1u) /
            static_cast<u32>(cycle_.minislot_mt);
        if (minislots_needed > static_cast<u32>(cycle_.dynamic_slots)) {
          return unexpected(AutoNetError::slot_overrun);
        }
      }
    }
    return Expected<void, AutoNetError>{};
  }

  [[nodiscard]] constexpr Expected<u32, AutoNetError>
  cycle_length_ns() const noexcept {
    const auto check = validate_cycle();
    if (!check.has_value()) {
      return unexpected(check.error());
    }
    return cycle_.length_ns(tick_.nominal_macrotick_ns());
  }

  // One POC transition. The state is stored and changed only here; an event
  // that has no edge from the current state returns `poc_transition` and
  // leaves the state untouched.
  constexpr Expected<PocState, AutoNetError> step(FrEvent event) noexcept {
    if (event == FrEvent::reset) {
      state_ = PocState::default_config;
      cycle_count_ = 0u;
      startup_rounds_ = 0u;
      sync_count_ = 0u;
      startup_attempts_ = startup_attempts_config_;
      return state_;
    }
    if (event == FrEvent::halt_request && state_ != PocState::halt) {
      state_ = PocState::halt;
      return state_;
    }
    switch (state_) {
      case PocState::default_config:
        if (event == FrEvent::config_request) {
          state_ = PocState::config;
          return state_;
        }
        break;
      case PocState::config:
        if (event == FrEvent::config_complete) {
          const auto check = validate_cycle();
          if (!check.has_value()) {
            return unexpected(check.error());
          }
          state_ = PocState::ready;
          return state_;
        }
        break;
      case PocState::ready:
        if (event == FrEvent::wakeup_request) {
          state_ = PocState::wakeup;
          return state_;
        }
        if (event == FrEvent::startup_request) {
          const auto rounds = required_startup_rounds();
          if (!rounds.has_value()) {
            return unexpected(rounds.error());
          }
          startup_rounds_ = 0u;
          state_ = PocState::startup;
          return state_;
        }
        break;
      case PocState::wakeup:
        if (event == FrEvent::wakeup_detected ||
            event == FrEvent::wakeup_timeout) {
          state_ = PocState::ready;
          return state_;
        }
        break;
      case PocState::startup:
        if (event == FrEvent::startup_round) {
          if (startup_rounds_ < 255u) {
            ++startup_rounds_;
          }
          return state_;
        }
        if (event == FrEvent::startup_complete) {
          const auto rounds = required_startup_rounds();
          if (!rounds.has_value()) {
            return unexpected(rounds.error());
          }
          if (startup_rounds_ < rounds.value()) {
            return unexpected(AutoNetError::startup_failed);
          }
          state_ = PocState::normal_active;
          return state_;
        }
        if (event == FrEvent::startup_failed) {
          if (startup_attempts_ > 0u) {
            --startup_attempts_;
          }
          state_ = PocState::ready;
          return state_;
        }
        break;
      case PocState::normal_active:
        if (event == FrEvent::sync_lost) {
          state_ = PocState::normal_passive;
          return state_;
        }
        break;
      case PocState::normal_passive:
        if (event == FrEvent::sync_recovered) {
          state_ = PocState::normal_active;
          return state_;
        }
        if (event == FrEvent::sync_lost) {
          state_ = PocState::halt;
          return state_;
        }
        break;
      case PocState::halt:
        break;
    }
    return unexpected(AutoNetError::poc_transition);
  }

  [[nodiscard]] constexpr Expected<u8, AutoNetError>
  required_startup_rounds() const noexcept {
    if (coldstart_nodes_ < kFrMinColdstartNodes ||
        startup_attempts_ == 0u) {
      return unexpected(AutoNetError::startup_failed);
    }
    return kFrStartupRounds;
  }

  // Advance the 6-bit cycle counter. The counter is part of the frame header,
  // so it must wrap at 63 and not at 255; the host may only advance it while
  // a cycle is actually running.
  constexpr Expected<void, AutoNetError> advance_cycle() noexcept {
    if (state_ == PocState::default_config || state_ == PocState::config ||
        state_ == PocState::ready || state_ == PocState::wakeup ||
        state_ == PocState::halt) {
      return unexpected(AutoNetError::poc_transition);
    }
    cycle_count_ = static_cast<u8>((static_cast<u32>(cycle_count_) + 1u) %
                                   (static_cast<u32>(kFrMaxCycleCount) + 1u));
    return Expected<void, AutoNetError>{};
  }

  // Encode a frame into `out`. The return value is the number of bytes
  // written: 5 header bytes + 2 * payload_words + 3 trailer bytes.
  [[nodiscard]] constexpr Expected<usize, AutoNetError> encode_frame(
      const FrFrame& frame, std::span<u8> out) const noexcept {
    if (!frame.valid()) {
      if (frame.frame_id == 0u || frame.frame_id > kFrMaxFrameId) {
        return unexpected(AutoNetError::bad_frame);
      }
      if (frame.payload_words > kFrMaxPayloadWords) {
        return unexpected(AutoNetError::bad_length);
      }
      return unexpected(AutoNetError::bad_cycle);
    }
    const usize payload_bytes = static_cast<usize>(frame.payload_bytes());
    const usize total = kFrHeaderBytes + payload_bytes + kFrTrailerBytes;
    if (out.size() < total) {
      return unexpected(AutoNetError::bad_length);
    }

    const u32 header_crc =
        fr_header_crc(fr_protected_header_bits(frame.frame_id,
                                               frame.payload_words,
                                               frame.sync_frame,
                                               frame.startup_frame),
                      kFrHeaderCrcBits);
    out[0] = static_cast<u8>(
        (static_cast<u32>(frame.payload_preamble ? 1u : 0u) << 6u) |
        (static_cast<u32>(frame.null_frame ? 1u : 0u) << 5u) |
        (static_cast<u32>(frame.sync_frame ? 1u : 0u) << 4u) |
        (static_cast<u32>(frame.startup_frame ? 1u : 0u) << 3u) |
        ((static_cast<u32>(frame.frame_id) >> 8u) & 0x07u));
    out[1] = static_cast<u8>(static_cast<u32>(frame.frame_id) & 0xFFu);
    out[2] = static_cast<u8>(
        ((static_cast<u32>(frame.payload_words) & 0x7Fu) << 1u) |
        ((header_crc >> 10u) & 0x01u));
    out[3] = static_cast<u8>((header_crc >> 2u) & 0xFFu);
    out[4] = static_cast<u8>(
        ((header_crc & 0x03u) << 6u) |
        (static_cast<u32>(frame.cycle_count) & 0x3Fu));

    for (usize i = 0u; i < payload_bytes; ++i) {
      out[kFrHeaderBytes + i] =
          frame.null_frame ? 0u : frame.payload[i];
    }

    const u32 crc = fr_crc24(out.first(kFrHeaderBytes + payload_bytes),
                             fr_channel_crc_init(channel_));
    out[kFrHeaderBytes + payload_bytes] =
        static_cast<u8>((crc >> 16u) & 0xFFu);
    out[kFrHeaderBytes + payload_bytes + 1u] =
        static_cast<u8>((crc >> 8u) & 0xFFu);
    out[kFrHeaderBytes + payload_bytes + 2u] =
        static_cast<u8>(crc & 0xFFu);
    return total;
  }

  // Decode and validate a frame. The CRC seed comes from the controller's
  // channel, so a channel-B frame presented to a channel-A controller fails
  // with `bad_crc`; `receive` turns that into `channel_mismatch` when the
  // slot table says the slot belongs to the other channel.
  [[nodiscard]] constexpr Expected<FrFrame, AutoNetError> decode_frame(
      std::span<const u8> in) const noexcept {
    if (in.size() < kFrHeaderBytes + kFrTrailerBytes) {
      return unexpected(AutoNetError::bad_length);
    }
    const u32 byte0 = static_cast<u32>(in[0]);
    const u32 byte2 = static_cast<u32>(in[2]);
    const u32 byte4 = static_cast<u32>(in[4]);
    FrFrame frame{};
    frame.payload_preamble = ((byte0 >> 6u) & 1u) != 0u;
    frame.null_frame = ((byte0 >> 5u) & 1u) != 0u;
    frame.sync_frame = ((byte0 >> 4u) & 1u) != 0u;
    frame.startup_frame = ((byte0 >> 3u) & 1u) != 0u;
    frame.frame_id = static_cast<u16>(
        ((byte0 & 0x07u) << 8u) | static_cast<u32>(in[1]));
    frame.payload_words = static_cast<u8>((byte2 >> 1u) & 0x7Fu);
    frame.cycle_count = static_cast<u8>(byte4 & 0x3Fu);

    const u32 received_header_crc =
        ((byte2 & 0x01u) << 10u) |
        (static_cast<u32>(in[3]) << 2u) |
        ((byte4 >> 6u) & 0x03u);
    const u32 expected_header_crc =
        fr_header_crc(fr_protected_header_bits(frame.frame_id,
                                               frame.payload_words,
                                               frame.sync_frame,
                                               frame.startup_frame),
                      kFrHeaderCrcBits);
    if (received_header_crc != expected_header_crc) {
      return unexpected(AutoNetError::bad_crc);
    }
    if (frame.frame_id == 0u) {
      return unexpected(AutoNetError::bad_frame);
    }

    const usize payload_bytes = static_cast<usize>(frame.payload_bytes());
    const usize total = kFrHeaderBytes + payload_bytes + kFrTrailerBytes;
    if (in.size() < total) {
      return unexpected(AutoNetError::bad_length);
    }
    const usize crc_offset = kFrHeaderBytes + payload_bytes;
    const u32 received_crc =
        (static_cast<u32>(in[crc_offset]) << 16u) |
        (static_cast<u32>(in[crc_offset + 1u]) << 8u) |
        static_cast<u32>(in[crc_offset + 2u]);
    const u32 expected_crc =
        fr_crc24(in.first(crc_offset), fr_channel_crc_init(channel_));
    if (received_crc != expected_crc) {
      return unexpected(AutoNetError::bad_crc);
    }
    for (usize i = 0u; i < payload_bytes; ++i) {
      frame.payload[i] = in[kFrHeaderBytes + i];
    }
    if (!frame.valid()) {
      return unexpected(AutoNetError::bad_frame);
    }
    return frame;
  }

  // Receive path: the slot must exist, the channel must match the slot
  // assignment, the frame ID must equal the slot ID, and the frame must carry
  // the cycle that is currently running.
  constexpr Expected<FrFrame, AutoNetError> receive(
      u16 slot_id, FrChannel rx_channel,
      std::span<const u8> in) noexcept {
    const auto entry = slot(slot_id);
    if (!entry.has_value()) {
      return unexpected(entry.error());
    }
    if (entry.value().channel != FrChannel::both &&
        entry.value().channel != rx_channel) {
      return unexpected(AutoNetError::channel_mismatch);
    }
    const auto decoded = decode_frame(in);
    if (!decoded.has_value()) {
      return unexpected(decoded.error());
    }
    if (decoded.value().frame_id != slot_id) {
      return unexpected(AutoNetError::bad_frame);
    }
    if (decoded.value().cycle_count != cycle_count_) {
      return unexpected(AutoNetError::bad_cycle);
    }
    return decoded;
  }

  // Store or update one sync measurement. Only a configured static sync slot
  // is a legal source; a measurement outside the 2400-microtick window is
  // treated as loss of synchronization, not as a very large correction.
  constexpr Expected<void, AutoNetError> update_sync(
      u16 slot_id, i32 deviation_ut) noexcept {
    if (state_ != PocState::startup && state_ != PocState::normal_active &&
        state_ != PocState::normal_passive) {
      return unexpected(AutoNetError::poc_transition);
    }
    const auto entry = slot(slot_id);
    if (!entry.has_value() || !entry.value().sync ||
        entry.value().segment != FrSegment::static_segment) {
      return unexpected(AutoNetError::bad_frame);
    }
    const i32 magnitude =
        (deviation_ut < 0) ? -deviation_ut : deviation_ut;
    if (magnitude > kFrMaxSyncDeviationUt) {
      return unexpected(AutoNetError::sync_lost);
    }
    for (usize i = 0u; i < sync_count_; ++i) {
      if (sync_[i].slot_id == slot_id) {
        sync_[i].deviation_ut = deviation_ut;
        return Expected<void, AutoNetError>{};
      }
    }
    if (sync_count_ >= kMaxSyncNodes) {
      return unexpected(AutoNetError::sync_lost);
    }
    sync_[sync_count_] = FrSyncNode{slot_id, deviation_ut};
    ++sync_count_;
    return Expected<void, AutoNetError>{};
  }

  // Sorted copy, discard k extremes on each side, and average the two
  // remaining extremes. The spread is checked against the precision limit
  // before the correction is published.
  [[nodiscard]] constexpr Expected<FrSyncStatus, AutoNetError>
  sync_status() const noexcept {
    if (sync_count_ < 2u) {
      return unexpected(AutoNetError::sync_lost);
    }
    std::array<FrSyncNode, kMaxSyncNodes> sorted{};
    for (usize i = 0u; i < sync_count_; ++i) {
      sorted[i] = sync_[i];
    }
    for (usize i = 1u; i < sync_count_; ++i) {
      const FrSyncNode key = sorted[i];
      usize j = i;
      while (j > 0u && sorted[j - 1u].deviation_ut > key.deviation_ut) {
        sorted[j] = sorted[j - 1u];
        --j;
      }
      sorted[j] = key;
    }
    const u8 order = fr_ftm_order(sync_count_);
    if (static_cast<u32>(sync_count_) <
        (2u * static_cast<u32>(order)) + 1u) {
      return unexpected(AutoNetError::sync_lost);
    }
    const usize low_index = static_cast<usize>(order);
    const usize high_index =
        static_cast<usize>(sync_count_) - 1u - static_cast<usize>(order);
    const i32 low = sorted[low_index].deviation_ut;
    const i32 high = sorted[high_index].deviation_ut;
    const u32 spread = static_cast<u32>(high - low);
    if (spread > kFrMaxSyncSpreadUt) {
      return unexpected(AutoNetError::sync_lost);
    }
    FrSyncStatus status{};
    status.correction_ut = static_cast<i32>((low + high) / 2);
    status.spread_ut = spread;
    status.nodes = sync_count_;
    status.order = order;
    return status;
  }

  [[nodiscard]] constexpr Expected<i32, AutoNetError>
  corrected_time() const noexcept {
    const auto status = sync_status();
    if (!status.has_value()) {
      return unexpected(status.error());
    }
    return status.value().correction_ut;
  }

  [[nodiscard]] constexpr Expected<u32, AutoNetError>
  sync_precision_ut() const noexcept {
    const auto status = sync_status();
    if (!status.has_value()) {
      return unexpected(status.error());
    }
    return status.value().spread_ut;
  }

 private:
  MacroTick tick_{};
  FrChannel channel_{FrChannel::a};
  FrCycleConfig cycle_{};
  PocState state_{PocState::default_config};
  u8 cycle_count_{0};
  u8 coldstart_nodes_{0};
  u8 startup_attempts_{0};
  u8 startup_attempts_config_{0};
  u8 startup_rounds_{0};
  u8 sync_count_{0};
  u16 slot_count_{0};
  std::array<FlexRaySlot, kMaxSlots> slots_{};
  std::array<FrSyncNode, kMaxSyncNodes> sync_{};
};

// Convert one FTM offset, measured in microticks over a double cycle, to a
// relative frequency correction in ppm. The result is what the rate
// correction loop distributes over the next two cycles.
[[nodiscard]] constexpr Expected<i32, AutoNetError> fr_rate_correction_ppm(
    i32 offset_ut, u32 double_cycle_ns, u32 microtick_ps) noexcept {
  if (double_cycle_ns == 0u || microtick_ps == 0u) {
    return unexpected(AutoNetError::bad_cycle);
  }
  const i64 numerator = static_cast<i64>(offset_ut) *
                        static_cast<i64>(microtick_ps) * 1'000'000ll;
  const i64 denominator = static_cast<i64>(double_cycle_ns) * 1000ll;
  return static_cast<i32>(numerator / denominator);
}

}  // namespace embedded::proto::auto_net