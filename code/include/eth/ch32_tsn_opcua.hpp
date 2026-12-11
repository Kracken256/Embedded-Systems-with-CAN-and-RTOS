#pragma once
// ---------------------------------------------------------------------------
//  TSN time synchronization, the time-aware shaper, frame preemption, and
//  OPC UA PubSub over UADP.
//
//  Three mechanisms make a scheduled Ethernet stream deterministic:
//
//    gPTP (802.1AS)          : one time base, with rate-ratio correction
//    TAS  (802.1Qbv)         : a gate control list that opens class windows
//    preemption (802.3br/Qbu): a maximum frame cannot overrun a window
//
//  OPC UA PubSub carries the process data. This header models the UADP
//  network-message subset the book uses: UADP version 1, a UInt32 publisher
//  ID, a writer-group header, a timestamp, and one data set writer.
//
//  The header does not touch a MAC, a PHY, or a gate driver. It is the
//  arithmetic and the wire contract: a GCL that must sum to its cycle, a
//  guard band derived from frame bytes and link rate, a clock that refuses to
//  report corrected time after sync loss, and a decoder that rejects a
//  version, a length, or a sequence that does not belong to the stream.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no heap,
//  no exception, no RTTI, no virtual dispatch, no global mutable state. Every
//  fallible operation returns `Expected<T, TsError>`.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::proto::tsn {

// An Ethernet frame in this chapter is a MAC frame including its four-byte
// FCS. The preamble and start-of-frame delimiter are eight bytes and the
// inter-frame gap is twelve, so the wire cost of a frame is twenty bytes more
// than the frame itself. A VLAN-tagged maximum frame is 1522 bytes.
inline constexpr usize kTsMinFrameBytes = 64u;
inline constexpr usize kTsMaxFrameBytes = 1522u;
inline constexpr usize kTsPreambleBytes = 8u;
inline constexpr usize kTsInterFrameGapBytes = 12u;
inline constexpr usize kTsWireOverheadBytes =
    kTsPreambleBytes + kTsInterFrameGapBytes;

// The gate control list is fixed-capacity. Eight traffic classes fit in one
// gate mask byte, and sixteen entries cover the cycles the book builds.
inline constexpr usize kTsTrafficClasses = 8u;
inline constexpr usize kTsMaxGclEntries = 16u;

// UADP network-message limits for the subset in this chapter. The header is
// 23 bytes and the payload is bounded so a message fits one Ethernet frame.
inline constexpr usize kUadpHeaderBytes = 23u;
inline constexpr usize kUadpMaxPayloadBytes = 256u;
inline constexpr u8 kUadpVersion = 0x01u;
inline constexpr u8 kUadpPublisherIdUint32 = 0x02u;

// gPTP rate ratio is Q16.16: 1.0 is 65,536. The accepted range is 0.5 to 2.0,
// which is far wider than a real oscillator and narrow enough to reject a
// corrupted servo output.
inline constexpr u32 kGptpRateRatioOne = 65'536u;
inline constexpr u32 kGptpRateRatioMin = kGptpRateRatioOne / 2u;
inline constexpr u32 kGptpRateRatioMax = kGptpRateRatioOne * 2u;
inline constexpr u64 kGptpMaxCorrectionSpanNs = 3'600'000'000'000ull;

// The errors are ordered by the layer that raises them: gate list, guard
// band, time base, rate servo, UADP framing, stream sequence, preemption.
enum class TsError : u8 {
  none = 0,
  bad_gcl = 1,
  window_too_small = 2,
  guard_violation = 3,
  sync_lost = 4,
  bad_rate_ratio = 5,
  uadp_length = 6,
  uadp_version = 7,
  sequence_gap = 8,
  preemption_fragment = 9,
};

// One row of an 802.1Qbv gate control list. The entry is open for
// `duration_ns`; bit `i` of `gate_mask` is the gate for traffic class `i`.
// A zero mask is a guard entry: every gate is closed.
struct TsGateEntry {
  u64 duration_ns{0};
  u8 gate_mask{0};

  [[nodiscard]] constexpr bool opens(u8 traffic_class) const noexcept {
    if (traffic_class >= kTsTrafficClasses) {
      return false;
    }
    return (gate_mask & static_cast<u8>(1u << traffic_class)) != 0u;
  }
};

// A fixed-capacity gate control list plus its cycle and base time. The cycle
// is the period of the list; the base time is the instant at which entry zero
// starts. `open_window` returns the shortest window in which the requested
// class is open, because the shortest window is the one that constrains the
// frame. A list whose entry durations do not sum to the cycle is `bad_gcl`.
class TimeAwareShaper {
 public:
  constexpr TimeAwareShaper() noexcept = default;

  constexpr TimeAwareShaper(u64 cycle_ns, u64 base_ns) noexcept
      : cycle_ns_(cycle_ns), base_ns_(base_ns) {}

  // Append or overwrite an entry. Entries must be installed in index order so
  // a hole cannot hide a missing interval. A zero duration is rejected.
  [[nodiscard]] constexpr Expected<void, TsError> set_entry(
      usize index, u64 duration_ns, u8 gate_mask) noexcept {
    if (index >= kTsMaxGclEntries || index > entry_count_ ||
        duration_ns == 0u) {
      return unexpected(TsError::bad_gcl);
    }
    entries_[index] = TsGateEntry{duration_ns, gate_mask};
    if (index == entry_count_) {
      ++entry_count_;
    }
    return {};
  }

  [[nodiscard]] constexpr usize entry_count() const noexcept {
    return entry_count_;
  }

  [[nodiscard]] constexpr u64 cycle_ns() const noexcept { return cycle_ns_; }

  [[nodiscard]] constexpr u64 base_ns() const noexcept { return base_ns_; }

  [[nodiscard]] constexpr const TsGateEntry* entry(usize index) const noexcept {
    if (index >= entry_count_) {
      return nullptr;
    }
    return &entries_[index];
  }

  // The shortest interval in one cycle during which `traffic_class` is open.
  // The list must be complete (the durations sum to the cycle) and must open
  // the class at least once. A class number above seven or a missing gate is
  // bad_gcl; a complete list with no open window for the class is bad_gcl as
  // well, because the stream cannot be scheduled on this port.
  [[nodiscard]] constexpr Expected<u64, TsError> open_window(
      u8 traffic_class) const noexcept {
    if (traffic_class >= kTsTrafficClasses || entry_count_ == 0u ||
        cycle_ns_ == 0u) {
      return unexpected(TsError::bad_gcl);
    }

    u64 total_ns = 0u;
    u64 shortest_ns = 0u;
    bool found = false;
    for (usize i = 0u; i < entry_count_; ++i) {
      total_ns += entries_[i].duration_ns;
      if (!entries_[i].opens(traffic_class)) {
        continue;
      }
      if (!found || entries_[i].duration_ns < shortest_ns) {
        shortest_ns = entries_[i].duration_ns;
        found = true;
      }
    }
    if (total_ns != cycle_ns_ || !found) {
      return unexpected(TsError::bad_gcl);
    }
    return shortest_ns;
  }

  // The time a frame of `frame_bytes` occupies the wire, including preamble,
  // start-of-frame delimiter, and inter-frame gap, in nanoseconds, rounded up.
  // Ethernet bounds and a nonzero link rate are enforced here; anything else
  // is guard_violation.
  [[nodiscard]] static constexpr Expected<u64, TsError> guard_band(
      usize frame_bytes, u32 link_mbps) noexcept {
    if (frame_bytes < kTsMinFrameBytes || frame_bytes > kTsMaxFrameBytes ||
        link_mbps == 0u) {
      return unexpected(TsError::guard_violation);
    }
    const u64 wire_bytes =
        static_cast<u64>(frame_bytes) + static_cast<u64>(kTsWireOverheadBytes);
    const u64 bits = wire_bytes * 8u;
    const u64 numerator = bits * 1'000u;
    const u64 divisor = static_cast<u64>(link_mbps);
    return (numerator + divisor - 1u) / divisor;
  }

  // Admit one frame into the shortest open window for its class. The window
  // must hold the frame itself plus a guard band sized for a maximum frame,
  // so a lower-priority frame that started just before the window cannot
  // overrun the protected interval. A window that is too small is refused;
  // the caller does not get to send a frame that would finish after the gate
  // closes.
  [[nodiscard]] constexpr Expected<void, TsError> admit_frame(
      u8 traffic_class, usize frame_bytes, u32 link_mbps) const noexcept {
    const auto window = open_window(traffic_class);
    if (!window.has_value()) {
      return unexpected(window.error());
    }
    const auto frame_time = guard_band(frame_bytes, link_mbps);
    if (!frame_time.has_value()) {
      return unexpected(frame_time.error());
    }
    const auto guard = guard_band(kTsMaxFrameBytes, link_mbps);
    if (!guard.has_value()) {
      return unexpected(guard.error());
    }
    if (window.value() < frame_time.value() + guard.value()) {
      return unexpected(TsError::window_too_small);
    }
    return {};
  }

 private:
  std::array<TsGateEntry, kTsMaxGclEntries> entries_{};
  usize entry_count_{0};
  u64 cycle_ns_{0};
  u64 base_ns_{0};
};

// 802.3br frame preemption constants. A non-final fragment is at least 64
// bytes including the fragment's mCRC, and a frame shorter than 127 bytes is
// not preempted because it cannot yield two legal fragments. The six-byte
// preemption header (SMD and fragment count plus the trailing mCRC) is the
// overhead the preempting frame pays on the wire.
class ShaperPreemption {
 public:
  static constexpr usize kMinFragmentBytes = 64u;
  static constexpr usize kMinPreemptableFrameBytes = 127u;
  static constexpr usize kPreemptionHeaderBytes = 6u;

  [[nodiscard]] static constexpr bool is_preemptable(
      usize frame_bytes) noexcept {
    return frame_bytes >= kMinPreemptableFrameBytes &&
           frame_bytes <= kTsMaxFrameBytes;
  }

  [[nodiscard]] static constexpr Expected<usize, TsError> minimum_fragment(
      usize frame_bytes) noexcept {
    if (!is_preemptable(frame_bytes)) {
      return unexpected(TsError::preemption_fragment);
    }
    return kMinFragmentBytes;
  }
};

// The gPTP clock as a slave sees it: the sync origin timestamp (t1), the local
// receive timestamp (t2), the measured peer delay, and a Q16.16 rate ratio.
// Corrected time is the master's time at a local instant:
//
//   corrected = t1 + peer_delay + (local - t2) * rate_ratio
//
// A grandmaster is its own reference, so corrected time is local time. After
// sync loss the clock refuses to answer rather than returning a plausible but
// unanchored value.
class GptpClock {
 public:
  constexpr GptpClock() noexcept = default;

  [[nodiscard]] constexpr Expected<void, TsError> start_grandmaster() noexcept {
    grandmaster_ = true;
    synchronized_ = true;
    rate_ratio_q16_ = kGptpRateRatioOne;
    sync_origin_ns_ = 0u;
    sync_receive_ns_ = 0u;
    peer_delay_ns_ = 0u;
    return {};
  }

  // Accept one Sync/Follow_Up pair and the peer-delay measurement. The rate
  // ratio is the slave-to-master frequency correction. An out-of-range ratio
  // is refused before any timestamp is installed, so a bad servo update
  // cannot partially move the time base.
  [[nodiscard]] constexpr Expected<void, TsError> on_sync(
      u64 origin_ns, u64 receive_ns, u64 peer_delay_ns,
      u32 rate_ratio_q16) noexcept {
    if (rate_ratio_q16 < kGptpRateRatioMin ||
        rate_ratio_q16 > kGptpRateRatioMax) {
      return unexpected(TsError::bad_rate_ratio);
    }
    sync_origin_ns_ = origin_ns;
    sync_receive_ns_ = receive_ns;
    peer_delay_ns_ = peer_delay_ns;
    rate_ratio_q16_ = rate_ratio_q16;
    grandmaster_ = false;
    synchronized_ = true;
    return {};
  }

  // The servo lost the sync stream. The clock becomes unsynchronized and the
  // event is returned as an error, so a caller cannot ignore it by discarding
  // a success value.
  [[nodiscard]] constexpr Expected<void, TsError> on_sync_loss() noexcept {
    synchronized_ = false;
    return unexpected(TsError::sync_lost);
  }

  [[nodiscard]] constexpr Expected<u64, TsError> corrected_time(
      u64 local_ns) const noexcept {
    if (!synchronized_) {
      return unexpected(TsError::sync_lost);
    }
    if (grandmaster_) {
      return local_ns;
    }
    if (local_ns < sync_receive_ns_) {
      return unexpected(TsError::sync_lost);
    }
    const u64 elapsed_ns = local_ns - sync_receive_ns_;
    if (elapsed_ns > kGptpMaxCorrectionSpanNs) {
      return unexpected(TsError::sync_lost);
    }
    const u64 scaled = elapsed_ns * static_cast<u64>(rate_ratio_q16_);
    const u64 corrected_elapsed_ns = scaled >> 16u;
    if (sync_origin_ns_ > 0xFFFF'FFFF'FFFF'FFFFull - peer_delay_ns_) {
      return unexpected(TsError::sync_lost);
    }
    const u64 base_ns = sync_origin_ns_ + peer_delay_ns_;
    if (base_ns > 0xFFFF'FFFF'FFFF'FFFFull - corrected_elapsed_ns) {
      return unexpected(TsError::sync_lost);
    }
    return base_ns + corrected_elapsed_ns;
  }

  [[nodiscard]] constexpr bool synchronized() const noexcept {
    return synchronized_;
  }

  [[nodiscard]] constexpr bool grandmaster() const noexcept {
    return grandmaster_;
  }

  [[nodiscard]] constexpr u32 rate_ratio_q16() const noexcept {
    return rate_ratio_q16_;
  }

  [[nodiscard]] constexpr u64 peer_delay_ns() const noexcept {
    return peer_delay_ns_;
  }

  [[nodiscard]] constexpr u64 sync_origin_ns() const noexcept {
    return sync_origin_ns_;
  }

  [[nodiscard]] constexpr u64 sync_receive_ns() const noexcept {
    return sync_receive_ns_;
  }

 private:
  u64 sync_origin_ns_{0};
  u64 sync_receive_ns_{0};
  u64 peer_delay_ns_{0};
  u32 rate_ratio_q16_{kGptpRateRatioOne};
  bool grandmaster_{false};
  bool synchronized_{false};
};

// The decoded form of one UADP network message in the profile used here. The
// payload is a fixed array plus a length, so the value is trivially copyable
// and can live in an interrupt-owned buffer without a heap allocation.
struct UadpNetworkMessage {
  u32 publisher_id{0};
  u16 writer_group_id{0};
  u16 network_message_number{0};
  u16 sequence_number{0};
  u16 dataset_writer_id{0};
  u64 timestamp{0};
  std::array<u8, kUadpMaxPayloadBytes> payload{};
  u16 payload_size{0};

  [[nodiscard]] constexpr std::span<const u8> payload_view() const noexcept {
    return std::span<const u8>{payload.data(),
                               static_cast<usize>(payload_size)};
  }
};

// A UADP publisher: the identity of the writer group plus the next sequence
// number. `publish` builds the message and advances the sequence only after
// the encoder has accepted the buffer, so a short output span does not burn a
// sequence number. `decode` enforces the profile: version 1, a UInt32
// publisher ID, the timestamp, the group header, and the payload header.
class OpcUaUadpPublisher {
 public:
  constexpr OpcUaUadpPublisher() noexcept = default;

  constexpr OpcUaUadpPublisher(u32 publisher_id, u16 writer_group_id,
                               u16 dataset_writer_id) noexcept
      : publisher_id_(publisher_id),
        writer_group_id_(writer_group_id),
        dataset_writer_id_(dataset_writer_id) {}

  [[nodiscard]] constexpr Expected<usize, TsError> publish(
      std::span<const u8> payload, u64 timestamp,
      std::span<u8> out) noexcept {
    if (payload.size() > kUadpMaxPayloadBytes) {
      return unexpected(TsError::uadp_length);
    }

    UadpNetworkMessage message{};
    message.publisher_id = publisher_id_;
    message.writer_group_id = writer_group_id_;
    message.network_message_number = 0u;
    message.sequence_number = next_sequence_;
    message.dataset_writer_id = dataset_writer_id_;
    message.timestamp = timestamp;
    message.payload_size = static_cast<u16>(payload.size());
    for (usize i = 0u; i < payload.size(); ++i) {
      message.payload[i] = payload[i];
    }

    const auto written = encode(message, out);
    if (!written.has_value()) {
      return unexpected(written.error());
    }
    ++next_sequence_;
    return written.value();
  }

  [[nodiscard]] constexpr Expected<usize, TsError> encode(
      const UadpNetworkMessage& message, std::span<u8> out) const noexcept {
    if (message.payload_size > kUadpMaxPayloadBytes) {
      return unexpected(TsError::uadp_length);
    }
    const usize total =
        kUadpHeaderBytes + static_cast<usize>(message.payload_size);
    if (out.size() < total) {
      return unexpected(TsError::uadp_length);
    }

    // UADPVersion 1 in bits 3:0, then publisher ID, group header, payload
    // header, and ExtendedFlags1 enabled in bits 4:7.
    out[0] = static_cast<u8>(kUadpVersion | 0xF0u);
    // ExtendedFlags1: UInt32 publisher ID in bits 2:0 and the timestamp in
    // bit 5. No data-set class, security, picoseconds, or ExtendedFlags2.
    out[1] = static_cast<u8>(kUadpPublisherIdUint32 | 0x20u);
    write_u32(out, 2u, message.publisher_id);
    write_u64(out, 6u, message.timestamp);
    write_u16(out, 14u, message.writer_group_id);
    write_u16(out, 16u, message.network_message_number);
    write_u16(out, 18u, message.sequence_number);
    // DataSetFlags1: valid message, Variant field encoding, no data-set
    // sequence number, no status, configuration version 0, no Flags2.
    out[20] = 0x01u;
    write_u16(out, 21u, message.dataset_writer_id);
    for (usize i = 0u; i < static_cast<usize>(message.payload_size); ++i) {
      out[kUadpHeaderBytes + i] = message.payload[i];
    }
    return total;
  }

  [[nodiscard]] static constexpr Expected<UadpNetworkMessage, TsError> decode(
      std::span<const u8> in) noexcept {
    if (in.size() < kUadpHeaderBytes) {
      return unexpected(TsError::uadp_length);
    }
    if ((in[0] & 0x0Fu) != kUadpVersion) {
      return unexpected(TsError::uadp_version);
    }
    if ((in[0] & 0xF0u) != 0xF0u) {
      return unexpected(TsError::uadp_version);
    }
    if ((in[1] & 0x07u) != kUadpPublisherIdUint32 ||
        (in[1] & 0x20u) == 0u) {
      return unexpected(TsError::uadp_version);
    }
    const usize payload_size = in.size() - kUadpHeaderBytes;
    if (payload_size > kUadpMaxPayloadBytes) {
      return unexpected(TsError::uadp_length);
    }

    UadpNetworkMessage message{};
    message.publisher_id = read_u32(in, 2u);
    message.timestamp = read_u64(in, 6u);
    message.writer_group_id = read_u16(in, 14u);
    message.network_message_number = read_u16(in, 16u);
    message.sequence_number = read_u16(in, 18u);
    message.dataset_writer_id = read_u16(in, 21u);
    message.payload_size = static_cast<u16>(payload_size);
    for (usize i = 0u; i < payload_size; ++i) {
      message.payload[i] = in[kUadpHeaderBytes + i];
    }
    return message;
  }

  // A UADP stream is consecutive modulo 2^16. A duplicate, a reordered
  // message, and a gap are all sequence_gap: the consumer cannot know that a
  // missing sample will never arrive.
  [[nodiscard]] static constexpr Expected<void, TsError> check_sequence(
      u16 previous, u16 received) noexcept {
    if (received == static_cast<u16>(previous + 1u)) {
      return {};
    }
    return unexpected(TsError::sequence_gap);
  }

  [[nodiscard]] constexpr u32 publisher_id() const noexcept {
    return publisher_id_;
  }

  [[nodiscard]] constexpr u16 writer_group_id() const noexcept {
    return writer_group_id_;
  }

  [[nodiscard]] constexpr u16 dataset_writer_id() const noexcept {
    return dataset_writer_id_;
  }

  [[nodiscard]] constexpr u16 next_sequence() const noexcept {
    return next_sequence_;
  }

 private:
  static constexpr void write_u16(std::span<u8> out, usize offset,
                                  u16 value) noexcept {
    out[offset] = static_cast<u8>(value & 0x00FFu);
    out[offset + 1u] = static_cast<u8>((value >> 8u) & 0x00FFu);
  }

  static constexpr void write_u32(std::span<u8> out, usize offset,
                                  u32 value) noexcept {
    for (usize i = 0u; i < 4u; ++i) {
      out[offset + i] =
          static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu);
    }
  }

  static constexpr void write_u64(std::span<u8> out, usize offset,
                                  u64 value) noexcept {
    for (usize i = 0u; i < 8u; ++i) {
      out[offset + i] =
          static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu);
    }
  }

  [[nodiscard]] static constexpr u16 read_u16(std::span<const u8> in,
                                               usize offset) noexcept {
    const u16 low = static_cast<u16>(in[offset]);
    const u16 high = static_cast<u16>(in[offset + 1u]);
    return static_cast<u16>(low | static_cast<u16>(high << 8u));
  }

  [[nodiscard]] static constexpr u32 read_u32(std::span<const u8> in,
                                               usize offset) noexcept {
    u32 value = 0u;
    for (usize i = 0u; i < 4u; ++i) {
      value |= static_cast<u32>(in[offset + i])
               << (8u * static_cast<u32>(i));
    }
    return value;
  }

  [[nodiscard]] static constexpr u64 read_u64(std::span<const u8> in,
                                               usize offset) noexcept {
    u64 value = 0u;
    for (usize i = 0u; i < 8u; ++i) {
      value |= static_cast<u64>(in[offset + i])
               << (8u * static_cast<u32>(i));
    }
    return value;
  }

  u32 publisher_id_{0};
  u16 writer_group_id_{0};
  u16 dataset_writer_id_{0};
  u16 next_sequence_{0};
};

}  // namespace embedded::proto::tsn