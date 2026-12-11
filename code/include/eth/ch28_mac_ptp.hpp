#pragma once
// ---------------------------------------------------------------------------
//  Ethernet MAC/DMA ring, MII/RMII/RGMII clock derivation, and IEEE 1588 PTP.
//
//  The header models the parts of a deterministic Ethernet port that decide
//  whether a frame meets its cycle:
//
//    * the parallel bus clock implied by the bit rate and the bus width;
//    * a fixed-capacity descriptor ring with an explicit ownership bit;
//    * a MAC/DMA front end whose state machine is stored, not inferred;
//    * the four PTP timestamps and their path-delay/offset arithmetic;
//    * a fixed-point PI servo with a bounded frequency correction.
//
//  The frame pools use synthetic SRAM addresses so the host test exercises the
//  descriptor path without a pointer cast. A target driver programs the same
//  descriptors with the real buffer addresses; the ring arithmetic does not
//  change.
//
//  The error type is the shared `EthError` from eth_types.hpp; the chapter
//  alias keeps the descriptor-ring and PHY helpers readable at the call site.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no
//  bit-fields, no dynamic storage, no exception, no RTTI, no global mutable
//  state. Every fallible operation returns Expected.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::hal::eth {

// ---------------------------------------------------------------------------
//  Wire constants
// ---------------------------------------------------------------------------

// A frame on the wire is the payload (including the four-byte FCS) framed by a
// seven-byte preamble, a one-byte start frame delimiter, and a twelve-byte
// inter-frame gap. The minimum payload is 64 bytes, so the minimum occupancy
// of the medium is 84 byte times.
inline constexpr u16 kEthMinFrameBytes = 64u;
inline constexpr u16 kEthMaxFrameBytes = 1518u;
inline constexpr u16 kEthPreambleBytes = 7u;
inline constexpr u16 kEthSfdBytes = 1u;
inline constexpr u16 kEthIfgBytes = 12u;
inline constexpr u16 kEthFcsBytes = 4u;

inline constexpr u32 kEthNsPerSecond = 1'000'000'000u;
inline constexpr u64 kEthPsPerSecond = 1'000'000'000'000u;

// The reason a request was refused. Enumerators are ordered by the stage that
// rejected the request, not by severity; none is the healthy value. The shared
// `EthError` owns the values; this alias is the chapter-local spelling.
using EthMacError = EthError;

// ---------------------------------------------------------------------------
//  PHY parallel bus
// ---------------------------------------------------------------------------

// The bus clock is derived, not configured: a mode carries a data width and a
// clock-edge count, and the bit rate fixes the frequency. MII moves four bits
// per 25 MHz clock at 100 Mbit/s; RMII moves two bits per 50 MHz clock; RGMII
// moves four bits on both edges of a 125 MHz clock at 1 Gbit/s.
struct PhyModeTiming {
  PhyMode mode{PhyMode::mii};
  u32 bit_rate_hz{0};
  u8 data_bits{0};
  u8 edges_per_clock{0};
  u32 clock_hz{0};

  [[nodiscard]] constexpr u32 bits_per_clock() const noexcept {
    return static_cast<u32>(data_bits) * static_cast<u32>(edges_per_clock);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    return clock_hz != 0u && bits_per_clock() != 0u &&
           static_cast<u64>(clock_hz) * static_cast<u64>(bits_per_clock()) ==
               static_cast<u64>(bit_rate_hz);
  }
};

// Canonical mode/rate pairs only. A rate outside the pair is refused instead
// of silently returning a clock that the PHY cannot accept.
[[nodiscard]] constexpr Expected<PhyModeTiming, EthMacError> phy_mode_timing(
    PhyMode mode, u32 bit_rate_hz) noexcept {
  if (bit_rate_hz == 0u) {
    return unexpected(EthMacError::invalid_rate);
  }
  PhyModeTiming timing{};
  timing.mode = mode;
  timing.bit_rate_hz = bit_rate_hz;
  switch (mode) {
    case PhyMode::mii:
      if (bit_rate_hz != 10'000'000u && bit_rate_hz != 100'000'000u) {
        return unexpected(EthMacError::unsupported_rate);
      }
      timing.data_bits = 4u;
      timing.edges_per_clock = 1u;
      break;
    case PhyMode::rmii:
      if (bit_rate_hz != 10'000'000u && bit_rate_hz != 100'000'000u) {
        return unexpected(EthMacError::unsupported_rate);
      }
      timing.data_bits = 2u;
      timing.edges_per_clock = 1u;
      break;
    case PhyMode::rgmii:
      // 1 Gbit/s uses both edges of the 125 MHz clock. The 10/100 Mbit/s
      // modes use the same four data lines on the rising edge only, so the
      // clock falls to 2.5/25 MHz instead of staying at 125 MHz.
      if (bit_rate_hz != 10'000'000u && bit_rate_hz != 100'000'000u &&
          bit_rate_hz != 1'000'000'000u) {
        return unexpected(EthMacError::unsupported_rate);
      }
      timing.data_bits = 4u;
      timing.edges_per_clock = (bit_rate_hz == 1'000'000'000u) ? 2u : 1u;
      break;
    case PhyMode::pam3:
      // PAM3 signalling is a single-pair automotive case handled in Chapter 34.
      return unexpected(EthMacError::unsupported_mode);
  }
  const u32 bits = timing.bits_per_clock();
  if (bits == 0u || bit_rate_hz % bits != 0u) {
    return unexpected(EthMacError::inexact_clock);
  }
  timing.clock_hz = bit_rate_hz / bits;
  return timing;
}

// Time occupied on the medium by a frame, including preamble, SFD, and the
// following inter-frame gap. This is the term that sizes a descriptor ring:
// the medium cannot start the next frame until the gap has elapsed.
// Picoseconds keep 1 Gbit/s arithmetic exact; a nanosecond result would round
// 672 ns of minimum frame time correctly but 10 Mbit/s examples would not.
[[nodiscard]] constexpr u64 eth_frame_time_ps(u16 length_bytes,
                                              u32 bit_rate_hz) noexcept {
  if (bit_rate_hz == 0u) {
    return 0ull;
  }
  const u64 bits = 8ull * (static_cast<u64>(length_bytes) +
                           static_cast<u64>(kEthPreambleBytes) +
                           static_cast<u64>(kEthSfdBytes) +
                           static_cast<u64>(kEthIfgBytes));
  return (bits * kEthPsPerSecond) / static_cast<u64>(bit_rate_hz);
}

// Time to transfer a frame from the first preamble bit to the last FCS bit.
// The IFG is excluded because a store-and-forward port begins forwarding before
// the gap that follows the frame; only a wire-occupancy calculation includes it.
[[nodiscard]] constexpr u64 eth_frame_transfer_ps(u16 length_bytes,
                                                  u32 bit_rate_hz) noexcept {
  if (bit_rate_hz == 0u) {
    return 0ull;
  }
  const u64 bits = 8ull * (static_cast<u64>(length_bytes) +
                           static_cast<u64>(kEthPreambleBytes) +
                           static_cast<u64>(kEthSfdBytes));
  return (bits * kEthPsPerSecond) / static_cast<u64>(bit_rate_hz);
}

[[nodiscard]] constexpr u64 eth_min_frame_time_ps(u32 bit_rate_hz) noexcept {
  return eth_frame_time_ps(kEthMinFrameBytes, bit_rate_hz);
}

// Latency of one port. The PHY times are the datasheet transmit and receive
// delays; the MAC time is the store-and-forward decision plus the descriptor
// fetch. The wire term is the serialisation the frame needs at the rate.
struct EthLatencyBudget {
  u32 phy_tx_ns{0};
  u32 phy_rx_ns{0};
  u32 mac_ns{0};

  [[nodiscard]] constexpr u64 store_and_forward_ns(u16 length_bytes,
                                                   u32 bit_rate_hz) const noexcept {
    return static_cast<u64>(phy_tx_ns) + static_cast<u64>(mac_ns) +
           (eth_frame_transfer_ps(length_bytes, bit_rate_hz) / 1'000ull) +
           static_cast<u64>(phy_rx_ns);
  }

  // Cut-through forwards after the first lookahead bytes; the IFG is not part
  // of the forwarding latency because the frame has not ended yet.
  [[nodiscard]] constexpr u64 cut_through_ns(u16 lookahead_bytes,
                                             u32 bit_rate_hz) const noexcept {
    if (bit_rate_hz == 0u) {
      return 0ull;
    }
    const u64 bits = 8ull * (static_cast<u64>(lookahead_bytes) +
                             static_cast<u64>(kEthPreambleBytes) +
                             static_cast<u64>(kEthSfdBytes));
    const u64 ps = (bits * kEthPsPerSecond) / static_cast<u64>(bit_rate_hz);
    return static_cast<u64>(phy_tx_ns) + static_cast<u64>(mac_ns) +
           (ps / 1'000ull) + static_cast<u64>(phy_rx_ns);
  }
};

// ---------------------------------------------------------------------------
//  Frames and descriptors
// ---------------------------------------------------------------------------

// A frame including its FCS and excluding preamble, SFD, and IFG. The array is
// the frame buffer; the length is the valid prefix. The host model owns one
// array per descriptor slot, which is what a zero-copy driver does with SRAM.
struct EthFrame {
  std::array<u8, static_cast<usize>(kEthMaxFrameBytes)> data{};
  u16 length{0};

  [[nodiscard]] constexpr bool valid() const noexcept {
    return length >= kEthMinFrameBytes && length <= kEthMaxFrameBytes;
  }

  constexpr void fill_payload(u8 value) noexcept {
    for (usize i = 0; i < data.size(); ++i) {
      data[i] = value;
    }
  }
};

enum class EthDescriptorOwner : u8 { cpu = 0, dma = 1 };

// The normalized descriptor has two 32-bit words. Word 0 is the buffer
// address. Word 1 carries the ownership bit, a 15-bit status, and the length.
inline constexpr u32 kEthDescOwn = 0x8000'0000u;
inline constexpr u32 kEthDescLengthMask = 0x0000'FFFFu;
inline constexpr u16 kEthDescStatusFirst = 0x0001u;
inline constexpr u16 kEthDescStatusLast = 0x0002u;
inline constexpr u16 kEthDescStatusError = 0x0004u;
inline constexpr u16 kEthDescStatusMask = 0x7FFFu;

struct EthDmaDescriptor {
  u32 buffer_address{0};
  u16 length{0};
  u16 status{0};
  EthDescriptorOwner owner{EthDescriptorOwner::cpu};

  [[nodiscard]] constexpr u32 control_word() const noexcept {
    const u32 own = (owner == EthDescriptorOwner::dma) ? kEthDescOwn : 0u;
    return own | ((static_cast<u32>(status) & kEthDescStatusMask) << 16) |
           (static_cast<u32>(length) & kEthDescLengthMask);
  }

  [[nodiscard]] constexpr bool complete() const noexcept {
    return owner == EthDescriptorOwner::cpu;
  }
};

// A single-producer/single-consumer ring of descriptors. The CPU produces a
// descriptor and hands ownership to the DMA; the DMA completes the oldest
// descriptor in order; the CPU consumes it and reuses the slot. Capacity is
// the template parameter, and every operation is O(1).
template <usize N>
class DescriptorRing {
  static_assert(N >= 2u, "DescriptorRing needs at least two slots");

 public:
  [[nodiscard]] static constexpr usize capacity() noexcept { return N; }
  [[nodiscard]] constexpr bool empty() const noexcept { return count_ == 0u; }
  [[nodiscard]] constexpr bool full() const noexcept { return count_ == N; }
  [[nodiscard]] constexpr usize size() const noexcept { return count_; }

  [[nodiscard]] constexpr Expected<usize, EthMacError> produce(
      u32 buffer_address, u16 length) noexcept {
    if (buffer_address == 0u) {
      return unexpected(EthMacError::invalid_address);
    }
    if (length == 0u || length > kEthMaxFrameBytes) {
      return unexpected(EthMacError::invalid_length);
    }
    if (full()) {
      return unexpected(EthMacError::ring_full);
    }
    const usize index = head_;
    descriptors_[index].buffer_address = buffer_address;
    descriptors_[index].length = length;
    descriptors_[index].status = 0u;
    descriptors_[index].owner = EthDescriptorOwner::dma;
    head_ = next(head_);
    ++count_;
    return index;
  }

  // The DMA clears the ownership bit of the oldest in-flight descriptor.
  [[nodiscard]] constexpr Expected<usize, EthMacError> complete() noexcept {
    return complete_at(tail_);
  }

  // The same operation for an out-of-order completion path. `index` must name
  // a descriptor that is currently owned by the DMA.
  [[nodiscard]] constexpr Expected<usize, EthMacError> complete_at(
      usize index) noexcept {
    if (empty()) {
      return unexpected(EthMacError::ring_empty);
    }
    if (!in_ring(index) ||
        descriptors_[index].owner != EthDescriptorOwner::dma) {
      return unexpected(EthMacError::descriptor_not_pending);
    }
    descriptors_[index].owner = EthDescriptorOwner::cpu;
    return index;
  }

  // The CPU reclaims a completed descriptor. Reclaiming before completion is a
  // driver bug, not an empty-ring condition, so the two errors are distinct.
  [[nodiscard]] constexpr Expected<usize, EthMacError> consume() noexcept {
    if (empty()) {
      return unexpected(EthMacError::ring_empty);
    }
    if (descriptors_[tail_].owner != EthDescriptorOwner::cpu) {
      return unexpected(EthMacError::descriptor_not_complete);
    }
    const usize index = tail_;
    tail_ = next(tail_);
    --count_;
    return index;
  }

  [[nodiscard]] constexpr const EthDmaDescriptor& descriptor(
      usize index) const noexcept {
    return descriptors_[index];
  }

  [[nodiscard]] constexpr EthDmaDescriptor& descriptor(usize index) noexcept {
    return descriptors_[index];
  }

  constexpr void reset() noexcept {
    for (usize i = 0; i < N; ++i) {
      descriptors_[i] = EthDmaDescriptor{};
    }
    head_ = 0u;
    tail_ = 0u;
    count_ = 0u;
  }

 private:
  [[nodiscard]] static constexpr usize next(usize index) noexcept {
    return (index + 1u) % N;
  }

  [[nodiscard]] constexpr bool in_ring(usize index) const noexcept {
    const usize distance = (index + N - tail_) % N;
    return distance < count_;
  }

  std::array<EthDmaDescriptor, N> descriptors_{};
  usize head_{0};
  usize tail_{0};
  usize count_{0};
};

// ---------------------------------------------------------------------------
//  MAC/DMA front end
// ---------------------------------------------------------------------------

inline constexpr u32 kEthFramePoolBase = 0x2000'0000u;
inline constexpr u32 kEthRxPoolBase = 0x2004'0000u;
inline constexpr u32 kEthFramePoolStride = 0x600u;

// The driver state is stored so an overrun is observable after the interrupt
// that produced it has returned.
enum class EthMacState : u8 {
  reset = 0,
  ready = 1,
  tx_busy = 2,
  overrun = 3,
};

template <usize TxDepth, usize RxDepth>
class EthMacDma {
  static_assert(TxDepth >= 2u, "TX ring needs at least two slots");
  static_assert(RxDepth >= 2u, "RX ring needs at least two slots");

 public:
  constexpr EthMacDma() noexcept = default;

  [[nodiscard]] constexpr Expected<void, EthMacError> start() noexcept {
    if (state_ != EthMacState::reset) {
      return unexpected(EthMacError::already_started);
    }
    for (usize i = 0; i < RxDepth; ++i) {
      const auto armed = rx_.produce(rx_address(i), kEthMaxFrameBytes);
      if (!armed.has_value()) {
        return unexpected(armed.error());
      }
    }
    state_ = EthMacState::ready;
    return Expected<void, EthMacError>{};
  }

  // Queue one frame. The copy is the model's transfer into the slot the
  // descriptor already owns; the ring itself never copies a frame.
  [[nodiscard]] constexpr Expected<usize, EthMacError> transmit(
      const EthFrame& frame) noexcept {
    if (state_ == EthMacState::reset) {
      return unexpected(EthMacError::not_started);
    }
    if (!frame.valid()) {
      return unexpected(EthMacError::invalid_frame);
    }
    const usize slot = tx_produced_ % TxDepth;
    const auto produced = tx_.produce(tx_address(slot), frame.length);
    if (!produced.has_value()) {
      if (produced.error() == EthMacError::ring_full) {
        state_ = EthMacState::overrun;
        ++tx_overruns_;
      }
      return unexpected(produced.error());
    }
    const usize index = produced.value();
    for (usize i = 0; i < static_cast<usize>(frame.length); ++i) {
      tx_pool_[index].data[i] = frame.data[i];
    }
    tx_pool_[index].length = frame.length;
    ++tx_produced_;
    // A successful retry may proceed, but it does not erase the overrun
    // evidence; only clear_overrun() returns the state machine to normal.
    if (state_ != EthMacState::overrun) {
      state_ = EthMacState::tx_busy;
    }
    return index;
  }

  // The PHY writes a received frame into the next armed RX descriptor and the
  // DMA clears its ownership bit. The software receive path follows.
  [[nodiscard]] constexpr Expected<usize, EthMacError> deliver(
      const EthFrame& frame) noexcept {
    if (state_ == EthMacState::reset) {
      return unexpected(EthMacError::not_started);
    }
    if (!frame.valid()) {
      return unexpected(EthMacError::invalid_frame);
    }
    if (rx_pending_ == RxDepth) {
      ++rx_overruns_;
      return unexpected(EthMacError::ring_full);
    }
    const usize index = rx_fill_;
    const auto completed = rx_.complete_at(index);
    if (!completed.has_value()) {
      return unexpected(completed.error());
    }
    for (usize i = 0; i < static_cast<usize>(frame.length); ++i) {
      rx_pool_[index].data[i] = frame.data[i];
    }
    rx_pool_[index].length = frame.length;
    rx_fill_ = (rx_fill_ + 1u) % RxDepth;
    ++rx_pending_;
    return index;
  }

  [[nodiscard]] constexpr Expected<EthFrame, EthMacError> receive() noexcept {
    if (state_ == EthMacState::reset) {
      return unexpected(EthMacError::not_started);
    }
    if (rx_pending_ == 0u) {
      return unexpected(EthMacError::ring_empty);
    }
    const auto consumed = rx_.consume();
    if (!consumed.has_value()) {
      return unexpected(consumed.error());
    }
    const usize index = consumed.value();
    EthFrame frame{};
    const u16 length = rx_pool_[index].length;
    for (usize i = 0; i < static_cast<usize>(length); ++i) {
      frame.data[i] = rx_pool_[index].data[i];
    }
    frame.length = length;
    // Keep the ring full: the buffer is re-armed before the next frame can
    // arrive. A driver that forgets this line loses the descriptor forever.
    const auto rearmed = rx_.produce(rx_address(index), kEthMaxFrameBytes);
    if (!rearmed.has_value()) {
      return unexpected(rearmed.error());
    }
    --rx_pending_;
    ++rx_frames_;
    return frame;
  }

  // One DMA service pass: complete and reclaim every descriptor that the DMA
  // has finished. The overrun state is sticky until the driver clears it.
  constexpr void step() noexcept {
    if (state_ == EthMacState::reset) {
      return;
    }
    while (!tx_.empty()) {
      const auto completed = tx_.complete();
      if (!completed.has_value()) {
        break;
      }
      const auto consumed = tx_.consume();
      if (!consumed.has_value()) {
        break;
      }
      ++tx_frames_;
    }
    if (state_ != EthMacState::overrun) {
      state_ = tx_.empty() ? EthMacState::ready : EthMacState::tx_busy;
    }
  }

  constexpr void clear_overrun() noexcept {
    if (state_ == EthMacState::overrun) {
      state_ = tx_.empty() ? EthMacState::ready : EthMacState::tx_busy;
    }
  }

  [[nodiscard]] constexpr EthMacState state() const noexcept { return state_; }
  [[nodiscard]] constexpr u32 tx_frames() const noexcept { return tx_frames_; }
  [[nodiscard]] constexpr u32 rx_frames() const noexcept { return rx_frames_; }
  [[nodiscard]] constexpr u32 tx_overruns() const noexcept {
    return tx_overruns_;
  }
  [[nodiscard]] constexpr u32 rx_overruns() const noexcept {
    return rx_overruns_;
  }
  [[nodiscard]] constexpr const DescriptorRing<TxDepth>& tx_ring() const noexcept {
    return tx_;
  }
  [[nodiscard]] constexpr const DescriptorRing<RxDepth>& rx_ring() const noexcept {
    return rx_;
  }
  [[nodiscard]] constexpr const EthFrame& tx_frame(usize index) const noexcept {
    return tx_pool_[index];
  }

  [[nodiscard]] static constexpr u32 tx_address(usize index) noexcept {
    return kEthFramePoolBase +
           static_cast<u32>(index) * kEthFramePoolStride;
  }

  [[nodiscard]] static constexpr u32 rx_address(usize index) noexcept {
    return kEthRxPoolBase +
           static_cast<u32>(index) * kEthFramePoolStride;
  }

 private:
  DescriptorRing<TxDepth> tx_{};
  DescriptorRing<RxDepth> rx_{};
  std::array<EthFrame, TxDepth> tx_pool_{};
  std::array<EthFrame, RxDepth> rx_pool_{};
  EthMacState state_{EthMacState::reset};
  usize tx_produced_{0};
  usize rx_fill_{0};
  usize rx_pending_{0};
  u32 tx_frames_{0};
  u32 rx_frames_{0};
  u32 tx_overruns_{0};
  u32 rx_overruns_{0};
};

// ---------------------------------------------------------------------------
//  IEEE 1588 clock arithmetic
// ---------------------------------------------------------------------------

// The four timestamps of the two-step exchange. t1 is the master transmit
// instant, t2 the slave receive instant, t3 the slave transmit instant, and t4
// the master receive instant. t1 and t4 are in the master timescale; t2 and t3
// are in the slave timescale. asymmetry_ns is the forward path minus the
// reverse path, so the measured offset is biased by half of it.
struct PtpClock {
  u64 t1_ns{0};
  u64 t2_ns{0};
  u64 t3_ns{0};
  u64 t4_ns{0};
  i64 asymmetry_ns{0};

  // The slave can only receive after the master transmits and transmit after
  // it receives. There is no ordering constraint between t3 and t4 because the
  // two timestamps live in different timescales.
  [[nodiscard]] constexpr bool valid() const noexcept {
    return t2_ns >= t1_ns && t3_ns >= t2_ns;
  }

  [[nodiscard]] constexpr i64 forward_delay_ns() const noexcept {
    return static_cast<i64>(t2_ns) - static_cast<i64>(t1_ns);
  }

  [[nodiscard]] constexpr i64 reverse_delay_ns() const noexcept {
    return static_cast<i64>(t4_ns) - static_cast<i64>(t3_ns);
  }

  [[nodiscard]] constexpr i64 path_delay_ns() const noexcept {
    return half_floor(forward_delay_ns() + reverse_delay_ns());
  }

  [[nodiscard]] constexpr i64 offset_ns() const noexcept {
    return forward_delay_ns() - path_delay_ns() - half_floor(asymmetry_ns);
  }

  [[nodiscard]] constexpr i64 asymmetry_error_ns() const noexcept {
    return half_floor(asymmetry_ns);
  }

 private:
  // Floor division by two. The timestamp grid is one nanosecond, so an odd sum
  // is half a nanosecond and the floor keeps the result deterministic.
  [[nodiscard]] static constexpr i64 half_floor(i64 value) noexcept {
    return (value >= 0) ? (value / 2) : -(((-value) + 1) / 2);
  }
};

// ---------------------------------------------------------------------------
//  PTP PI clock servo
// ---------------------------------------------------------------------------

// Gains are Q16.16: 65,536 means 1.0. Kp has units of ppb per ns of phase
// error, Ki of ppb per (ns·s) of accumulated error. The output is a frequency
// correction in ppb, clamped to the pull-in range of the local oscillator.
inline constexpr i32 kPtpGainOne = 65'536;
inline constexpr i32 kPtpDefaultKpQ16 = 65'536;  // 1.00
inline constexpr i32 kPtpDefaultKiQ16 = 16'384;  // 0.25
inline constexpr i64 kPtpMaxCorrectionPpb = 200'000ll;
inline constexpr i64 kPtpIntegralLimitNsS = 4'000'000'000ll;
// A phase error beyond one second is a broken timestamp or a cold start, not a
// control input. Clamping it keeps the signed products below 2^63.
inline constexpr i64 kPtpMaxOffsetNs = 1'000'000'000ll;

class PtpPiServo {
 public:
  constexpr PtpPiServo() noexcept = default;

  constexpr PtpPiServo(i32 kp_q16, i32 ki_q16) noexcept
      : kp_q16_{kp_q16}, ki_q16_{ki_q16} {}

  // offset_ns is the phase error (slave minus master) and dt_ns the interval
  // since the previous update. The integral accumulates in ns·s, so a one
  // second interval with a one microsecond error adds 1000 ns·s.
  [[nodiscard]] constexpr i64 update(i64 offset_ns, u32 dt_ns) noexcept {
    if (dt_ns == 0u) {
      return last_output_ppb_;
    }
    i64 phase = offset_ns;
    if (phase > kPtpMaxOffsetNs) {
      phase = kPtpMaxOffsetNs;
    }
    if (phase < -kPtpMaxOffsetNs) {
      phase = -kPtpMaxOffsetNs;
    }
    const i64 dt = static_cast<i64>(dt_ns);
    const i64 delta = (phase * dt) / static_cast<i64>(kEthNsPerSecond);
    i64 candidate = integral_ns_s_ + delta;
    if (candidate > kPtpIntegralLimitNsS) {
      candidate = kPtpIntegralLimitNsS;
    }
    if (candidate < -kPtpIntegralLimitNsS) {
      candidate = -kPtpIntegralLimitNsS;
    }

    const i64 proportional =
        (static_cast<i64>(kp_q16_) * phase) / static_cast<i64>(kPtpGainOne);
    const i64 integral =
        (static_cast<i64>(ki_q16_) * candidate) / static_cast<i64>(kPtpGainOne);
    i64 output = proportional + integral;
    if (output > kPtpMaxCorrectionPpb) {
      output = kPtpMaxCorrectionPpb;
    }
    if (output < -kPtpMaxCorrectionPpb) {
      output = -kPtpMaxCorrectionPpb;
    }

    // Conditional integration: freeze the accumulator when the actuator is
    // already saturated in the direction the error is pushing it.
    const bool saturated_high = output == kPtpMaxCorrectionPpb;
    const bool saturated_low = output == -kPtpMaxCorrectionPpb;
    const bool windup = (saturated_high && delta > 0) ||
                        (saturated_low && delta < 0);
    if (!windup) {
      integral_ns_s_ = candidate;
    }
    last_output_ppb_ = output;
    return output;
  }

  constexpr void reset() noexcept {
    integral_ns_s_ = 0;
    last_output_ppb_ = 0;
  }

  [[nodiscard]] constexpr i32 kp_q16() const noexcept { return kp_q16_; }
  [[nodiscard]] constexpr i32 ki_q16() const noexcept { return ki_q16_; }
  [[nodiscard]] constexpr i64 integral_ns_s() const noexcept {
    return integral_ns_s_;
  }
  [[nodiscard]] constexpr i64 last_output_ppb() const noexcept {
    return last_output_ppb_;
  }

 private:
  i32 kp_q16_{kPtpDefaultKpQ16};
  i32 ki_q16_{kPtpDefaultKiQ16};
  i64 integral_ns_s_{0};
  i64 last_output_ppb_{0};
};

}  // namespace embedded::hal::eth