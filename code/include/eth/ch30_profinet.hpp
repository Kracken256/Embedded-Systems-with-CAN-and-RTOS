#pragma once
// ---------------------------------------------------------------------------
//  PROFINET IO: RT frame layout, dynamic frame packing, IRT phase budget,
//  DCP records, and MRP ring supervision.
//
//  The chapter invariant has three independent gates:
//
//    1. a cyclic frame carries a frame ID from an RT/IRT range and a layout
//       that the Application Relation (AR) agrees on;
//    2. the packed frame schedule fits the green phase of the cycle;
//    3. the redundancy mechanism recovers inside the watchdog the application
//       actually uses (MRP cannot recover inside an IRT cycle).
//
//  All types are fixed-capacity, allocation-free, and constexpr-friendly.
//  Multi-byte fields on the wire are big-endian; the host is little-endian, so
//  every accessor shifts explicitly.
//
//  MISRA C++:2023 intent: explicit-width scalars, explicit narrowing, no
//  pointer arithmetic outside a span, no dynamic storage, no exception, no
//  RTTI, no virtual dispatch.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::proto::profinet {

// ---------------------------------------------------------------------------
//  Wire constants
// ---------------------------------------------------------------------------

// PROFINET IO rides EtherType 0x8892. The value is locked in eth_types.hpp;
// this alias keeps the chapter header self-contained without redefining it.
inline constexpr u16 kProfinetEtherType = hal::eth::kEtherTypeProfinet;

// Cyclic RT/IRT frames carry an 802.1Q tag with priority 6 and a zero VID
// (priority tagging). The tag adds four bytes to the L2 frame.
inline constexpr u16 kProfinetVlanTpid = 0x8100u;
inline constexpr u8 kProfinetVlanPriority = 6u;
inline constexpr u16 kProfinetVlanId = 0u;

// Frame ID ranges from IEC 61158-6-10. A cyclic frame is demultiplexed by the
// Frame ID alone; the frame has no slot, port, or length field.
inline constexpr u16 kProfinetRtClass1First = 0x8000u;
inline constexpr u16 kProfinetRtClass1Last = 0xBFFFu;
inline constexpr u16 kProfinetRtClass2First = 0xC000u;
inline constexpr u16 kProfinetRtClass2Last = 0xFBFFu;
inline constexpr u16 kProfinetRtClass3First = 0x0100u;
inline constexpr u16 kProfinetRtClass3Last = 0x0FFFu;
inline constexpr u16 kProfinetDcpFrameId = 0xFEFEu;
inline constexpr u16 kProfinetAlarmHighFrameId = 0xFC01u;
inline constexpr u16 kProfinetAlarmLowFrameId = 0xFE01u;
inline constexpr u16 kProfinetPtcpFirstFrameId = 0xFF00u;
inline constexpr u16 kProfinetPtcpLastFrameId = 0xFF03u;

// L2 accounting. `kProfinetPduFixedBytes` is EtherType (2), Frame ID (2), cycle
// counter (2), data status (1), and transfer status (1). The L2 overhead is
// destination MAC (6), source MAC (6), VLAN tag (4), and FCS (4). Preamble and
// SFD are eight bytes; the inter-frame gap is twelve. An Ethernet frame shorter
// than 64 bytes from destination MAC through FCS is padded by the MAC, so the
// minimum is a hard floor on the wire time.
inline constexpr usize kProfinetPduFixedBytes = 8u;
inline constexpr u32 kProfinetL2OverheadBytes = 20u;
inline constexpr u32 kProfinetPreambleBytes = 8u;
inline constexpr u32 kProfinetInterFrameGapBytes = 12u;
inline constexpr u32 kProfinetMinFrameBytes = 64u;

// A frame is deliberately capped so that the complete L2 frame stays inside a
// 1500-byte Ethernet payload budget and a single receive buffer. Real devices
// are smaller; the packing example uses 32-byte devices.
inline constexpr usize kProfinetMaxIoBytes = 256u;
inline constexpr usize kProfinetMaxSubmodules = 32u;

// A DCP block is option (1), suboption (1), block length (2), then data. The
// largest station name is 240 octets, so the block payload capacity matches it.
inline constexpr usize kDcpMaxBlockBytes = 240u;
inline constexpr usize kDcpMaxNameBytes = 240u;
// The block area is capped at 256 bytes. A frame adds the ten-byte DCP header
// and the four-byte End block, so its maximum is 270 bytes.
inline constexpr usize kDcpMaxBlocksBytes = 256u;
inline constexpr usize kDcpMaxFrameBytes =
    10u + kDcpMaxBlocksBytes + 4u;
inline constexpr usize kDcpLabelBytes = 63u;

// DCP option and suboption values used by this chapter.
inline constexpr u8 kDcpOptionDeviceProperties = 0x02u;
inline constexpr u8 kDcpSuboptionNameOfStation = 0x02u;
inline constexpr u8 kDcpOptionAll = 0xFFu;
inline constexpr u8 kDcpSuboptionAll = 0xFFu;
inline constexpr u8 kDcpOptionEnd = 0x00u;

// MRP timing. The failover budget is the IEC 62439-2 figure for a single ring
// fault; the test interval is a configuration value, not a protocol constant.
inline constexpr u32 kMrpFailoverBudgetUs = 200'000u;
inline constexpr u32 kMrpMinTestIntervalUs = 10'000u;
inline constexpr u32 kMrpMaxTestIntervalUs = 500'000u;
inline constexpr u16 kMrpMaxRingNodes = 50u;

// ---------------------------------------------------------------------------
//  Errors
// ---------------------------------------------------------------------------

// Ordered by the stage that rejected the request, not by severity. `none` is
// the only healthy value, so an error is never encoded as a sentinel value.
enum class ProfinetError : u8 {
  none = 0,
  bad_ethertype = 1,
  bad_frame_id = 2,
  bad_length = 3,
  bad_cycle = 4,
  packing_overflow = 5,
  dcp_block = 6,
  dcp_name = 7,
  mrp_timeout = 8,
  mrp_not_closed = 9,
  bandwidth_exceeded = 10,
};

// ---------------------------------------------------------------------------
//  Frame classification and the 802.1Q tag
// ---------------------------------------------------------------------------

enum class ProfinetFrameClass : u8 {
  rt_class_1 = 0,
  rt_class_2 = 1,
  rt_class_3 = 2,
  dcp = 3,
  ptcp = 4,
  alarm = 5,
  unknown = 6,
};

[[nodiscard]] constexpr bool is_cyclic_frame_id(u16 frame_id) noexcept {
  return (frame_id >= kProfinetRtClass1First &&
          frame_id <= kProfinetRtClass1Last) ||
         (frame_id >= kProfinetRtClass2First &&
          frame_id <= kProfinetRtClass2Last) ||
         (frame_id >= kProfinetRtClass3First &&
          frame_id <= kProfinetRtClass3Last);
}

[[nodiscard]] constexpr ProfinetFrameClass classify_frame_id(
    u16 frame_id) noexcept {
  if (frame_id >= kProfinetRtClass3First && frame_id <= kProfinetRtClass3Last) {
    return ProfinetFrameClass::rt_class_3;
  }
  if (frame_id >= kProfinetRtClass1First && frame_id <= kProfinetRtClass1Last) {
    return ProfinetFrameClass::rt_class_1;
  }
  if (frame_id >= kProfinetRtClass2First && frame_id <= kProfinetRtClass2Last) {
    return ProfinetFrameClass::rt_class_2;
  }
  if (frame_id == kProfinetDcpFrameId) {
    return ProfinetFrameClass::dcp;
  }
  if (frame_id >= kProfinetPtcpFirstFrameId &&
      frame_id <= kProfinetPtcpLastFrameId) {
    return ProfinetFrameClass::ptcp;
  }
  if (frame_id == kProfinetAlarmHighFrameId ||
      frame_id == kProfinetAlarmLowFrameId) {
    return ProfinetFrameClass::alarm;
  }
  return ProfinetFrameClass::unknown;
}

[[nodiscard]] constexpr hal::eth::VlanTag profinet_vlan_tag() noexcept {
  return hal::eth::VlanTag{kProfinetVlanTpid, kProfinetVlanPriority,
                           kProfinetVlanId};
}

// ---------------------------------------------------------------------------
//  Link arithmetic
// ---------------------------------------------------------------------------

// Nanoseconds per octet at the given link rate. Industrial PROFINET uses
// 100 Mbit/s (80 ns/octet); 10 Mbit/s and 1 Gbit/s are the other rates whose
// octet time is an integer number of nanoseconds. A faster rate is rejected
// rather than truncated, so the caller sees 0 and must not build a schedule.
[[nodiscard]] constexpr bool profinet_link_supported(u32 link_mbit) noexcept {
  return link_mbit == 10u || link_mbit == 100u || link_mbit == 1000u;
}

[[nodiscard]] constexpr u32 profinet_octet_time_ns(u32 link_mbit) noexcept {
  if (!profinet_link_supported(link_mbit)) {
    return 0u;
  }
  return 8000u / link_mbit;
}

// PDU bytes for one frame: the fixed part, the IO bytes, and one IOPS plus one
// IOCS for every submodule.
[[nodiscard]] constexpr u32 profinet_pdu_size(u32 io_bytes,
                                              u32 submodules) noexcept {
  return static_cast<u32>(kProfinetPduFixedBytes) + io_bytes + 2u * submodules;
}

// L2 bytes from destination MAC through FCS, including the 802.1Q tag and the
// Ethernet minimum-frame padding.
[[nodiscard]] constexpr u32 profinet_l2_size(u32 pdu_bytes) noexcept {
  const u32 raw = kProfinetL2OverheadBytes + pdu_bytes;
  return raw < kProfinetMinFrameBytes ? kProfinetMinFrameBytes : raw;
}

// Octets a frame occupies on the wire, from the first preamble bit through the
// end of the inter-frame gap. This is the number a cyclic schedule budgets.
[[nodiscard]] constexpr u32 profinet_slot_octets(u32 io_bytes,
                                                 u32 submodules) noexcept {
  return kProfinetPreambleBytes +
         profinet_l2_size(profinet_pdu_size(io_bytes, submodules)) +
         kProfinetInterFrameGapBytes;
}

// ---------------------------------------------------------------------------
//  RT frame
// ---------------------------------------------------------------------------

// The layout is not carried on the wire. The controller and the device agree
// on it when the Application Relation is established, so decode() takes it as
// an explicit argument. A mismatch is a bad_length, never a guess.
struct ProfinetRtLayout {
  u16 io_length{0};
  u8 submodule_count{0};

  [[nodiscard]] constexpr usize pdu_size() const noexcept {
    return kProfinetPduFixedBytes + static_cast<usize>(io_length) +
           2u * static_cast<usize>(submodule_count);
  }
};

struct ProfinetRtFrame {
  // DataStatus bits. IOPS is the provider status of this frame's IO data;
  // IOCS is the consumer status of the opposite direction. They are
  // independent, so the frame can carry "provider bad" and "consumer good" at
  // the same time. The application gates each submodule with iops_good().
  static constexpr u8 kDataStatusValid = 0x80u;
  static constexpr u8 kDataStatusProviderRun = 0x40u;
  static constexpr u8 kDataStatusStationProblem = 0x20u;
  static constexpr u8 kDataStatusPrimary = 0x01u;

  static constexpr u8 kIopsGood = 0x80u;
  static constexpr u8 kIocGood = 0x80u;

  u16 frame_id{0};
  u16 cycle_counter{0};
  u8 data_status{0};
  u8 transfer_status{0};
  u8 submodule_count{0};
  u16 io_length{0};
  std::array<u8, kProfinetMaxIoBytes> io_data{};
  std::array<u8, kProfinetMaxSubmodules> iops{};
  std::array<u8, kProfinetMaxSubmodules> iocs{};

  [[nodiscard]] static constexpr bool status_good(u8 status) noexcept {
    return (status & 0x80u) != 0u;
  }

  [[nodiscard]] constexpr usize encoded_size() const noexcept {
    return kProfinetPduFixedBytes + static_cast<usize>(io_length) +
           2u * static_cast<usize>(submodule_count);
  }

  // The IO data of one submodule is usable only while its provider status is
  // good. An index outside the declared submodule count is never usable.
  [[nodiscard]] constexpr bool iops_good(usize index) const noexcept {
    return index < static_cast<usize>(submodule_count) &&
           status_good(iops[index]);
  }

  [[nodiscard]] constexpr bool iocs_good(usize index) const noexcept {
    return index < static_cast<usize>(submodule_count) &&
           status_good(iocs[index]);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    return is_cyclic_frame_id(frame_id) &&
           io_length <= kProfinetMaxIoBytes &&
           submodule_count <= kProfinetMaxSubmodules;
  }

  // Encode the PDU that follows the source MAC: EtherType, Frame ID, IO data,
  // IOPS, IOCS, cycle counter, data status, transfer status. The destination
  // MAC, VLAN tag, and FCS belong to the L2 driver.
  [[nodiscard]] constexpr Expected<usize, ProfinetError> encode(
      std::span<u8> out) const noexcept {
    if (!is_cyclic_frame_id(frame_id)) {
      return unexpected(ProfinetError::bad_frame_id);
    }
    if (io_length > kProfinetMaxIoBytes ||
        submodule_count > kProfinetMaxSubmodules) {
      return unexpected(ProfinetError::bad_length);
    }
    const usize needed = encoded_size();
    if (out.size() < needed) {
      return unexpected(ProfinetError::bad_length);
    }

    out[0] = static_cast<u8>(kProfinetEtherType >> 8);
    out[1] = static_cast<u8>(kProfinetEtherType & 0xFFu);
    out[2] = static_cast<u8>(frame_id >> 8);
    out[3] = static_cast<u8>(frame_id & 0xFFu);

    usize offset = 4u;
    for (usize index = 0; index < static_cast<usize>(io_length); ++index) {
      out[offset] = io_data[index];
      ++offset;
    }
    for (usize index = 0; index < static_cast<usize>(submodule_count);
         ++index) {
      out[offset] = iops[index];
      ++offset;
    }
    for (usize index = 0; index < static_cast<usize>(submodule_count);
         ++index) {
      out[offset] = iocs[index];
      ++offset;
    }
    out[offset] = static_cast<u8>(cycle_counter >> 8);
    out[offset + 1u] = static_cast<u8>(cycle_counter & 0xFFu);
    out[offset + 2u] = data_status;
    out[offset + 3u] = transfer_status;
    return needed;
  }

  [[nodiscard]] static constexpr Expected<ProfinetRtFrame, ProfinetError>
  decode(std::span<const u8> in, const ProfinetRtLayout& layout) noexcept {
    if (in.size() < kProfinetPduFixedBytes) {
      return unexpected(ProfinetError::bad_length);
    }
    const u16 ether_type = static_cast<u16>(
        (static_cast<u16>(in[0]) << 8) | static_cast<u16>(in[1]));
    if (ether_type != kProfinetEtherType) {
      return unexpected(ProfinetError::bad_ethertype);
    }
    const u16 frame_id = static_cast<u16>(
        (static_cast<u16>(in[2]) << 8) | static_cast<u16>(in[3]));
    if (!is_cyclic_frame_id(frame_id)) {
      return unexpected(ProfinetError::bad_frame_id);
    }
    if (layout.io_length > kProfinetMaxIoBytes ||
        layout.submodule_count > kProfinetMaxSubmodules) {
      return unexpected(ProfinetError::bad_length);
    }
    if (in.size() != layout.pdu_size()) {
      return unexpected(ProfinetError::bad_length);
    }

    ProfinetRtFrame frame{};
    frame.frame_id = frame_id;
    frame.io_length = layout.io_length;
    frame.submodule_count = layout.submodule_count;

    usize offset = 4u;
    for (usize index = 0; index < static_cast<usize>(frame.io_length);
         ++index) {
      frame.io_data[index] = in[offset];
      ++offset;
    }
    for (usize index = 0; index < static_cast<usize>(frame.submodule_count);
         ++index) {
      frame.iops[index] = in[offset];
      ++offset;
    }
    for (usize index = 0; index < static_cast<usize>(frame.submodule_count);
         ++index) {
      frame.iocs[index] = in[offset];
      ++offset;
    }
    frame.cycle_counter = static_cast<u16>(
        (static_cast<u16>(in[offset]) << 8) | static_cast<u16>(in[offset + 1u]));
    frame.data_status = in[offset + 2u];
    frame.transfer_status = in[offset + 3u];
    return frame;
  }

  // L2 bytes from destination MAC through FCS, after the minimum-frame pad.
  [[nodiscard]] constexpr u32 l2_size() const noexcept {
    return profinet_l2_size(static_cast<u32>(encoded_size()));
  }

  // Time occupied by the PDU and its L2 envelope. `wire_time_ns` includes the
  // preamble and SFD but not the inter-frame gap; `slot_time_ns` includes the
  // gap and is the value a schedule must reserve.
  [[nodiscard]] constexpr u32 wire_time_ns(u32 link_mbit) const noexcept {
    const u32 octet_ns = profinet_octet_time_ns(link_mbit);
    return octet_ns * (kProfinetPreambleBytes + l2_size());
  }

  [[nodiscard]] constexpr u32 slot_time_ns(u32 link_mbit) const noexcept {
    const u32 octet_ns = profinet_octet_time_ns(link_mbit);
    return octet_ns *
           (kProfinetPreambleBytes + l2_size() + kProfinetInterFrameGapBytes);
  }
};

// ---------------------------------------------------------------------------
//  Dynamic frame packing
// ---------------------------------------------------------------------------

struct ProfinetDeviceLoad {
  u16 io_length{0};
  u8 submodule_count{0};
};

struct ProfinetPacking {
  u16 device_count{0};
  u16 frame_count{0};
  u16 packing_factor{0};
  u16 total_io_bytes{0};
  u32 required_time_ns{0};
  u32 saving_permille{0};

  [[nodiscard]] constexpr bool fits(u32 budget_ns) const noexcept {
    return required_time_ns <= budget_ns;
  }
};

// One packed frame's composition: the devices it holds, in configuration
// order, and their aggregate load. `FramePacking::unpack` recovers it from the
// same walk that `pack` uses, so no second layout table is needed.
struct ProfinetFrameSlice {
  u16 frame_index{0};
  u16 first_device{0};
  u16 device_count{0};
  u16 io_bytes{0};
  u16 submodule_count{0};
};

// A fixed-capacity table of devices. The packer is a sequential walk in
// configuration order: it keeps a device in the current frame while both the
// IO-byte capacity and the submodule capacity allow it, then closes the frame.
// The order is the configuration order from the GSDML, so the resulting frame
// schedule is reproducible.
template <usize Capacity>
class FramePacking {
  static_assert(Capacity > 0u, "FramePacking needs at least one slot");
  static_assert(Capacity <= 0xFFFFu,
                "FramePacking indices must fit ProfinetFrameSlice");

 public:
  [[nodiscard]] constexpr Expected<void, ProfinetError> add(
      u16 io_length, u8 submodule_count) noexcept {
    if (count_ >= Capacity) {
      return unexpected(ProfinetError::packing_overflow);
    }
    if (io_length > kProfinetMaxIoBytes ||
        submodule_count > kProfinetMaxSubmodules) {
      return unexpected(ProfinetError::packing_overflow);
    }
    devices_[count_] = ProfinetDeviceLoad{io_length, submodule_count};
    ++count_;
    return {};
  }

  [[nodiscard]] constexpr usize size() const noexcept { return count_; }

  [[nodiscard]] constexpr u16 device_io_bytes(usize index) const noexcept {
    return (index < count_) ? devices_[index].io_length : static_cast<u16>(0u);
  }

  // `budget_ns` is the window the schedule must fit, not necessarily the whole
  // cycle: pass the red phase for IRT or the green window for RT.
  [[nodiscard]] constexpr Expected<ProfinetPacking, ProfinetError> pack(
      u32 budget_ns, u32 link_mbit) const noexcept {
    if (count_ == 0u) {
      return unexpected(ProfinetError::bad_length);
    }
    if (budget_ns == 0u || !profinet_link_supported(link_mbit)) {
      return unexpected(ProfinetError::bad_cycle);
    }
    const u32 octet_ns = profinet_octet_time_ns(link_mbit);

    u32 frames = 0u;
    u32 max_devices = 0u;
    u32 current_io = 0u;
    u32 current_submodules = 0u;
    u32 current_devices = 0u;
    u32 total_io = 0u;
    u64 required_ns = 0u;
    u64 unpacked_ns = 0u;

    for (usize index = 0; index < count_; ++index) {
      const u32 io = static_cast<u32>(devices_[index].io_length);
      const u32 submodules =
          static_cast<u32>(devices_[index].submodule_count);
      const bool current_nonempty = current_devices > 0u;
      const bool io_full = current_io + io > kProfinetMaxIoBytes;
      const bool submodule_full =
          current_submodules + submodules > kProfinetMaxSubmodules;
      if (current_nonempty && (io_full || submodule_full)) {
        required_ns += static_cast<u64>(
            slot_time_ns(current_io, current_submodules, octet_ns));
        ++frames;
        if (current_devices > max_devices) {
          max_devices = current_devices;
        }
        current_io = 0u;
        current_submodules = 0u;
        current_devices = 0u;
      }
      current_io += io;
      current_submodules += submodules;
      ++current_devices;
      total_io += io;
      unpacked_ns += static_cast<u64>(slot_time_ns(io, submodules, octet_ns));
    }
    required_ns += static_cast<u64>(
        slot_time_ns(current_io, current_submodules, octet_ns));
    ++frames;
    if (current_devices > max_devices) {
      max_devices = current_devices;
    }

    if (required_ns > static_cast<u64>(budget_ns)) {
      return unexpected(ProfinetError::bandwidth_exceeded);
    }

    u32 saving = 0u;
    if (unpacked_ns != 0u && unpacked_ns > required_ns) {
      const u64 saved_ns = unpacked_ns - required_ns;
      saving = static_cast<u32>((saved_ns * 1000u) / unpacked_ns);
    }

    ProfinetPacking result{};
    result.device_count = static_cast<u16>(count_);
    result.frame_count = static_cast<u16>(frames);
    result.packing_factor = static_cast<u16>(max_devices);
    result.total_io_bytes = static_cast<u16>(total_io);
    result.required_time_ns = static_cast<u32>(required_ns);
    result.saving_permille = saving;
    return result;
  }

  // The bandwidth gate as a single number: the nanoseconds the packed schedule
  // needs, or bandwidth_exceeded when the cycle cannot hold it.
  [[nodiscard]] constexpr Expected<usize, ProfinetError> bandwidth_check(
      u32 budget_ns, u32 link_mbit) const noexcept {
    const auto result = pack(budget_ns, link_mbit);
    if (!result.has_value()) {
      return unexpected(result.error());
    }
    return static_cast<usize>(result.value().required_time_ns);
  }

  // The frame index a device lands in, recomputed from the same sequential
  // walk. No second table is stored, so the answer always matches pack().
  [[nodiscard]] constexpr Expected<u16, ProfinetError> frame_of(
      usize index) const noexcept {
    if (index >= count_) {
      return unexpected(ProfinetError::bad_length);
    }
    u32 frame = 0u;
    u32 io = 0u;
    u32 submodules = 0u;
    u32 devices_in_frame = 0u;
    for (usize i = 0u; i <= index; ++i) {
      const u32 next_io = io + static_cast<u32>(devices_[i].io_length);
      const u32 next_submodules =
          submodules + static_cast<u32>(devices_[i].submodule_count);
      if (devices_in_frame > 0u &&
          (next_io > kProfinetMaxIoBytes ||
           next_submodules > kProfinetMaxSubmodules)) {
        ++frame;
        io = static_cast<u32>(devices_[i].io_length);
        submodules = static_cast<u32>(devices_[i].submodule_count);
        devices_in_frame = 1u;
      } else {
        io = next_io;
        submodules = next_submodules;
        ++devices_in_frame;
      }
    }
    return static_cast<u16>(frame);
  }

  // The inverse of pack() at frame granularity: recover which consecutive
  // devices a packed frame holds and what they add up to.
  [[nodiscard]] constexpr Expected<ProfinetFrameSlice, ProfinetError> unpack(
      u16 frame_index) const noexcept {
    if (count_ == 0u) {
      return unexpected(ProfinetError::bad_length);
    }
    u32 current_frame = 0u;
    u32 first_device = 0u;
    u32 io = 0u;
    u32 submodules = 0u;
    u32 devices = 0u;
    for (usize index = 0u; index < count_; ++index) {
      const u32 next_io = io + static_cast<u32>(devices_[index].io_length);
      const u32 next_submodules =
          submodules + static_cast<u32>(devices_[index].submodule_count);
      const bool full =
          devices > 0u && (next_io > kProfinetMaxIoBytes ||
                           next_submodules > kProfinetMaxSubmodules);
      if (full) {
        if (current_frame == static_cast<u32>(frame_index)) {
          return ProfinetFrameSlice{
              frame_index, static_cast<u16>(first_device),
              static_cast<u16>(devices), static_cast<u16>(io),
              static_cast<u16>(submodules)};
        }
        ++current_frame;
        first_device = static_cast<u32>(index);
        io = static_cast<u32>(devices_[index].io_length);
        submodules = static_cast<u32>(devices_[index].submodule_count);
        devices = 1u;
        continue;
      }
      if (devices == 0u) {
        first_device = static_cast<u32>(index);
      }
      io = next_io;
      submodules = next_submodules;
      ++devices;
    }
    if (current_frame == static_cast<u32>(frame_index)) {
      return ProfinetFrameSlice{
          frame_index, static_cast<u16>(first_device),
          static_cast<u16>(devices), static_cast<u16>(io),
          static_cast<u16>(submodules)};
    }
    return unexpected(ProfinetError::bad_length);
  }

 private:
  [[nodiscard]] static constexpr u32 slot_time_ns(u32 io_bytes,
                                                  u32 submodules,
                                                  u32 octet_ns) noexcept {
    return octet_ns * profinet_slot_octets(io_bytes, submodules);
  }

  std::array<ProfinetDeviceLoad, Capacity> devices_{};
  usize count_{0};
};

// ---------------------------------------------------------------------------
//  IRT cycle phases
// ---------------------------------------------------------------------------

// One isochronous cycle is divided into three windows:
//
//   red    reserved for the scheduled IRT frames (the IRT bandwidth);
//   green  available to RT and other non-IRT traffic (the standard splits
//          this into an orange RT phase and a green open phase; the schedule
//          arithmetic is identical, so the model keeps one window);
//   yellow guard band before the next sync edge, absorbing clock drift.
//
// The green duration is therefore cycle - red - yellow. It is derived, never
// configured independently, so a cycle cannot silently over-commit.
struct ProfinetCycle {
  u32 cycle_ns{0};
  u32 red_ns{0};
  u32 yellow_ns{0};

  [[nodiscard]] constexpr Expected<u32, ProfinetError> green_ns() const
      noexcept {
    if (cycle_ns == 0u || red_ns == 0u) {
      return unexpected(ProfinetError::bad_cycle);
    }
    if (red_ns >= cycle_ns || yellow_ns >= cycle_ns - red_ns) {
      return unexpected(ProfinetError::bandwidth_exceeded);
    }
    return cycle_ns - red_ns - yellow_ns;
  }

  [[nodiscard]] constexpr Expected<usize, ProfinetError> green_frames(
      u32 frame_ns) const noexcept {
    if (frame_ns == 0u) {
      return unexpected(ProfinetError::bad_length);
    }
    const auto green = green_ns();
    if (!green.has_value()) {
      return unexpected(green.error());
    }
    const u32 frames = green.value() / frame_ns;
    if (frames == 0u) {
      return unexpected(ProfinetError::bandwidth_exceeded);
    }
    return static_cast<usize>(frames);
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> admit(
      u32 frame_ns, u16 device_count) const noexcept {
    if (device_count == 0u) {
      return unexpected(ProfinetError::bad_length);
    }
    const auto frames = green_frames(frame_ns);
    if (!frames.has_value()) {
      return unexpected(frames.error());
    }
    if (frames.value() < static_cast<usize>(device_count)) {
      return unexpected(ProfinetError::bandwidth_exceeded);
    }
    return {};
  }
};

// ---------------------------------------------------------------------------
//  DCP — Discovery and Configuration Protocol
// ---------------------------------------------------------------------------

// Service codes are the on-the-wire values from IEC 61158-6-10.
enum class DcpService : u8 {
  get = 0x03u,
  set = 0x04u,
  identify = 0x05u,
  hello = 0x06u,
};

enum class DcpServiceType : u8 {
  request = 0x00u,
  response_success = 0x01u,
  response_unsupported = 0x02u,
};

// A station name is a sequence of labels separated by dots. Every label is
// 1..63 lowercase letters, digits, or hyphens; a label cannot start or end with
// a hyphen. The full name is at most 240 octets.
[[nodiscard]] constexpr bool valid_station_name(const u8* text,
                                                usize length) noexcept {
  if (text == nullptr || length == 0u || length > kDcpMaxNameBytes) {
    return false;
  }
  usize label_length = 0u;
  for (usize index = 0; index < length; ++index) {
    const u8 character = text[index];
    if (character == static_cast<u8>('.')) {
      if (label_length == 0u) {
        return false;
      }
      label_length = 0u;
      continue;
    }
    const bool lower = character >= static_cast<u8>('a') &&
                       character <= static_cast<u8>('z');
    const bool digit = character >= static_cast<u8>('0') &&
                       character <= static_cast<u8>('9');
    const bool hyphen = character == static_cast<u8>('-');
    if (!lower && !digit && !hyphen) {
      return false;
    }
    if (hyphen && label_length == 0u) {
      return false;
    }
    ++label_length;
    if (label_length > kDcpLabelBytes) {
      return false;
    }
  }
  if (label_length == 0u) {
    return false;
  }
  return text[length - 1u] != static_cast<u8>('-');
}

struct ProfinetName {
  std::array<u8, kDcpMaxNameBytes> text{};
  u16 length{0};

  [[nodiscard]] constexpr const u8* data() const noexcept {
    return text.data();
  }
  [[nodiscard]] constexpr usize size() const noexcept {
    return static_cast<usize>(length);
  }
};

struct DcpRecord {
  u8 option{0};
  u8 suboption{0};
  u16 length{0};
  std::array<u8, kDcpMaxBlockBytes> data{};

  [[nodiscard]] constexpr bool is_end() const noexcept {
    return option == kDcpOptionEnd && suboption == kDcpOptionEnd;
  }

  [[nodiscard]] constexpr bool is_selector_all() const noexcept {
    return option == kDcpOptionAll && suboption == kDcpSuboptionAll;
  }

  [[nodiscard]] constexpr usize encoded_size() const noexcept {
    const usize payload = static_cast<usize>(length);
    return 4u + payload + (payload & 1u);
  }

  [[nodiscard]] constexpr Expected<usize, ProfinetError> encode(
      std::span<u8> out) const noexcept {
    if (length > kDcpMaxBlockBytes) {
      return unexpected(ProfinetError::dcp_block);
    }
    const bool end = is_end();
    if (end && length != 0u) {
      return unexpected(ProfinetError::dcp_block);
    }
    if (!end && (option == kDcpOptionEnd || suboption == kDcpOptionEnd)) {
      return unexpected(ProfinetError::dcp_block);
    }
    // The Identify-All selector carries no data, and its block length is zero.
    if (is_selector_all() && length != 0u) {
      return unexpected(ProfinetError::dcp_block);
    }
    const usize needed = encoded_size();
    if (out.size() < needed) {
      return unexpected(ProfinetError::bad_length);
    }
    out[0] = option;
    out[1] = suboption;
    const u16 block_length =
        (end || is_selector_all()) ? static_cast<u16>(0u)
                                   : static_cast<u16>(length + 2u);
    out[2] = static_cast<u8>(block_length >> 8);
    out[3] = static_cast<u8>(block_length & 0xFFu);
    for (usize index = 0; index < static_cast<usize>(length); ++index) {
      out[4u + index] = data[index];
    }
    if ((static_cast<usize>(length) & 1u) != 0u) {
      out[4u + static_cast<usize>(length)] = 0u;
    }
    return needed;
  }

  [[nodiscard]] static constexpr Expected<DcpRecord, ProfinetError> decode(
      std::span<const u8> in) noexcept {
    if (in.size() < 4u) {
      return unexpected(ProfinetError::dcp_block);
    }
    const u16 block_length = static_cast<u16>(
        (static_cast<u16>(in[2]) << 8) | static_cast<u16>(in[3]));
    DcpRecord record{};
    record.option = in[0];
    record.suboption = in[1];
    if (record.is_end()) {
      if (block_length != 0u) {
        return unexpected(ProfinetError::dcp_block);
      }
      return record;
    }
    if (record.is_selector_all()) {
      if (block_length != 0u) {
        return unexpected(ProfinetError::dcp_block);
      }
      return record;
    }
    if (block_length < 2u) {
      return unexpected(ProfinetError::dcp_block);
    }
    const u16 payload = static_cast<u16>(block_length - 2u);
    if (payload > kDcpMaxBlockBytes) {
      return unexpected(ProfinetError::dcp_block);
    }
    const usize needed =
        4u + static_cast<usize>(payload) +
        (static_cast<usize>(payload) & 1u);
    if (in.size() < needed) {
      return unexpected(ProfinetError::dcp_block);
    }
    record.length = payload;
    for (usize index = 0; index < static_cast<usize>(payload); ++index) {
      record.data[index] = in[4u + index];
    }
    return record;
  }

  // The selector used by Identify-All: option 0xFF, suboption 0xFF, no data.
  [[nodiscard]] static constexpr DcpRecord identify_all() noexcept {
    DcpRecord record{};
    record.option = kDcpOptionAll;
    record.suboption = kDcpSuboptionAll;
    return record;
  }

  [[nodiscard]] static constexpr Expected<DcpRecord, ProfinetError>
  name_record(const char* text, usize length) noexcept {
    if (text == nullptr || length > kDcpMaxNameBytes) {
      return unexpected(ProfinetError::dcp_name);
    }
    std::array<u8, kDcpMaxNameBytes> bytes{};
    for (usize index = 0; index < length; ++index) {
      bytes[index] = static_cast<u8>(text[index]);
    }
    if (!valid_station_name(bytes.data(), length)) {
      return unexpected(ProfinetError::dcp_name);
    }
    DcpRecord record{};
    record.option = kDcpOptionDeviceProperties;
    record.suboption = kDcpSuboptionNameOfStation;
    record.length = static_cast<u16>(length);
    for (usize index = 0; index < length; ++index) {
      record.data[index] = bytes[index];
    }
    return record;
  }

  [[nodiscard]] constexpr Expected<ProfinetName, ProfinetError> station_name()
      const noexcept {
    if (option != kDcpOptionDeviceProperties ||
        suboption != kDcpSuboptionNameOfStation) {
      return unexpected(ProfinetError::dcp_name);
    }
    if (!valid_station_name(data.data(), static_cast<usize>(length))) {
      return unexpected(ProfinetError::dcp_name);
    }
    ProfinetName name{};
    name.length = length;
    for (usize index = 0; index < static_cast<usize>(length); ++index) {
      name.text[index] = data[index];
    }
    return name;
  }
};

// A DCP frame is EtherType 0x8892, Frame ID 0xFEFE, service, service type,
// transaction ID, the block sequence, and an End block. The block bytes are
// kept encoded so the frame can be forwarded without re-encoding.
struct DcpFrame {
  u8 service{0};
  u8 service_type{0};
  u32 transaction_id{0};
  std::array<u8, kDcpMaxBlocksBytes> blocks{};
  u16 blocks_length{0};

  [[nodiscard]] constexpr usize encoded_size() const noexcept {
    return 10u + static_cast<usize>(blocks_length) + 4u;
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> add(
      const DcpRecord& record) noexcept {
    std::array<u8, 4u + kDcpMaxBlockBytes + 1u> scratch{};
    const auto encoded = record.encode(std::span<u8>(scratch));
    if (!encoded.has_value()) {
      return unexpected(encoded.error());
    }
    const usize count = encoded.value();
    if (static_cast<usize>(blocks_length) + count > kDcpMaxBlocksBytes) {
      return unexpected(ProfinetError::dcp_block);
    }
    for (usize index = 0; index < count; ++index) {
      blocks[static_cast<usize>(blocks_length) + index] = scratch[index];
    }
    blocks_length =
        static_cast<u16>(static_cast<usize>(blocks_length) + count);
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, ProfinetError> encode(
      std::span<u8> out) const noexcept {
    if (service > static_cast<u8>(DcpService::hello) ||
        service_type > static_cast<u8>(DcpServiceType::response_unsupported)) {
      return unexpected(ProfinetError::dcp_block);
    }
    if (blocks_length > kDcpMaxBlocksBytes) {
      return unexpected(ProfinetError::dcp_block);
    }
    const usize needed = encoded_size();
    if (out.size() < needed) {
      return unexpected(ProfinetError::bad_length);
    }
    out[0] = static_cast<u8>(kProfinetEtherType >> 8);
    out[1] = static_cast<u8>(kProfinetEtherType & 0xFFu);
    out[2] = static_cast<u8>(kProfinetDcpFrameId >> 8);
    out[3] = static_cast<u8>(kProfinetDcpFrameId & 0xFFu);
    out[4] = service;
    out[5] = service_type;
    out[6] = static_cast<u8>(transaction_id >> 24);
    out[7] = static_cast<u8>((transaction_id >> 16) & 0xFFu);
    out[8] = static_cast<u8>((transaction_id >> 8) & 0xFFu);
    out[9] = static_cast<u8>(transaction_id & 0xFFu);
    for (usize index = 0; index < static_cast<usize>(blocks_length); ++index) {
      out[10u + index] = blocks[index];
    }
    usize offset = 10u + static_cast<usize>(blocks_length);
    out[offset] = kDcpOptionEnd;
    out[offset + 1u] = kDcpOptionEnd;
    out[offset + 2u] = 0u;
    out[offset + 3u] = 0u;
    return needed;
  }

  [[nodiscard]] static constexpr Expected<DcpFrame, ProfinetError> decode(
      std::span<const u8> in) noexcept {
    if (in.size() < 14u) {
      return unexpected(ProfinetError::bad_length);
    }
    const u16 ether_type = static_cast<u16>(
        (static_cast<u16>(in[0]) << 8) | static_cast<u16>(in[1]));
    if (ether_type != kProfinetEtherType) {
      return unexpected(ProfinetError::bad_ethertype);
    }
    const u16 frame_id = static_cast<u16>(
        (static_cast<u16>(in[2]) << 8) | static_cast<u16>(in[3]));
    if (frame_id != kProfinetDcpFrameId) {
      return unexpected(ProfinetError::bad_frame_id);
    }
    DcpFrame frame{};
    frame.service = in[4];
    frame.service_type = in[5];
    if (frame.service > static_cast<u8>(DcpService::hello) ||
        frame.service_type >
            static_cast<u8>(DcpServiceType::response_unsupported)) {
      return unexpected(ProfinetError::dcp_block);
    }
    frame.transaction_id =
        (static_cast<u32>(in[6]) << 24) |
        (static_cast<u32>(in[7]) << 16) |
        (static_cast<u32>(in[8]) << 8) |
        static_cast<u32>(in[9]);

    usize offset = 10u;
    bool ended = false;
    while (offset + 4u <= in.size()) {
      const auto record = DcpRecord::decode(in.subspan(offset));
      if (!record.has_value()) {
        return unexpected(record.error());
      }
      if (record.value().is_end()) {
        offset += 4u;
        ended = true;
        break;
      }
      const usize count = record.value().encoded_size();
      if (static_cast<usize>(frame.blocks_length) + count > kDcpMaxBlocksBytes) {
        return unexpected(ProfinetError::dcp_block);
      }
      for (usize index = 0; index < count; ++index) {
        frame.blocks[static_cast<usize>(frame.blocks_length) + index] =
            in[offset + index];
      }
      frame.blocks_length =
          static_cast<u16>(static_cast<usize>(frame.blocks_length) + count);
      offset += count;
    }
    if (!ended || offset != in.size()) {
      return unexpected(ProfinetError::dcp_block);
    }
    return frame;
  }

  [[nodiscard]] constexpr Expected<DcpRecord, ProfinetError> record_at(
      usize index) const noexcept {
    const std::span<const u8> view(blocks.data(),
                                   static_cast<usize>(blocks_length));
    usize offset = 0u;
    usize current = 0u;
    while (offset + 4u <= view.size()) {
      const auto record = DcpRecord::decode(view.subspan(offset));
      if (!record.has_value()) {
        return unexpected(record.error());
      }
      if (current == index) {
        return record.value();
      }
      const usize count = record.value().encoded_size();
      if (count == 0u) {
        return unexpected(ProfinetError::dcp_block);
      }
      offset += count;
      ++current;
    }
    return unexpected(ProfinetError::dcp_block);
  }

  [[nodiscard]] constexpr Expected<ProfinetName, ProfinetError> station_name()
      const noexcept {
    const std::span<const u8> view(blocks.data(),
                                   static_cast<usize>(blocks_length));
    usize offset = 0u;
    while (offset + 4u <= view.size()) {
      const auto record = DcpRecord::decode(view.subspan(offset));
      if (!record.has_value()) {
        return unexpected(record.error());
      }
      const auto& value = record.value();
      if (value.option == kDcpOptionDeviceProperties &&
          value.suboption == kDcpSuboptionNameOfStation) {
        return value.station_name();
      }
      const usize count = value.encoded_size();
      if (count == 0u) {
        return unexpected(ProfinetError::dcp_block);
      }
      offset += count;
    }
    return unexpected(ProfinetError::dcp_name);
  }
};

// ---------------------------------------------------------------------------
//  MRP — Media Redundancy Protocol
// ---------------------------------------------------------------------------

enum class MrpState : u8 {
  closed = 0,  // ring closed, blocked port does not forward
  open = 1,    // ring open, both ports forward, redundancy lost
  test = 2,    // ring re-closed, waiting for a test frame to prove it
  fault = 3,   // ring cannot recover inside the budget
};

struct MrpConfig {
  u32 test_interval_us{100'000u};
  u32 node_delay_us{5u};
  u32 reconfig_us{10'000u};
  u16 ring_nodes{0u};
};

// The manager/client state machine. The timer is not a hardware timer; the
// caller passes the current monotonic microsecond count, so the class stays
// constexpr and testable on the host.
class MrpClient {
 public:
  constexpr MrpClient() noexcept = default;
  explicit constexpr MrpClient(const MrpConfig& config) noexcept
      : config_{config} {}

  [[nodiscard]] constexpr MrpState state() const noexcept { return state_; }

  // T_failover = T_test + N_ring * t_node + T_reconfig. The test interval is
  // the dominant term: a 200 ms interval cannot meet a 200 ms budget once the
  // ring traversal and the reconfiguration are added.
  [[nodiscard]] constexpr u32 failover_us() const noexcept {
    const u64 total = static_cast<u64>(config_.test_interval_us) +
                      static_cast<u64>(config_.reconfig_us) +
                      static_cast<u64>(config_.ring_nodes) *
                          static_cast<u64>(config_.node_delay_us);
    if (total > 0xFFFFFFFFull) {
      return 0xFFFFFFFFu;
    }
    return static_cast<u32>(total);
  }

  [[nodiscard]] constexpr bool config_valid() const noexcept {
    return config_.test_interval_us >= kMrpMinTestIntervalUs &&
           config_.test_interval_us <= kMrpMaxTestIntervalUs &&
           config_.ring_nodes > 0u && config_.ring_nodes <= kMrpMaxRingNodes;
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> verify_ring() const
      noexcept {
    if (!config_valid()) {
      return unexpected(ProfinetError::bad_cycle);
    }
    if (state_ != MrpState::closed) {
      return unexpected(ProfinetError::mrp_not_closed);
    }
    if (failover_us() > kMrpFailoverBudgetUs) {
      return unexpected(ProfinetError::mrp_timeout);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> close_ring() noexcept {
    if (state_ != MrpState::open) {
      return unexpected(ProfinetError::mrp_not_closed);
    }
    state_ = MrpState::test;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> on_test_frame(
      u32 now_us) noexcept {
    if (state_ == MrpState::fault) {
      return unexpected(ProfinetError::mrp_timeout);
    }
    last_test_us_ = now_us;
    has_test_ = true;
    if (state_ == MrpState::test) {
      state_ = MrpState::closed;
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> on_test_timeout(
      u32 now_us) noexcept {
    if (state_ == MrpState::fault) {
      return unexpected(ProfinetError::mrp_timeout);
    }
    if (state_ == MrpState::open) {
      return unexpected(ProfinetError::mrp_not_closed);
    }
    if (!config_valid()) {
      return unexpected(ProfinetError::bad_cycle);
    }
    if (has_test_) {
      const u32 elapsed = now_us - last_test_us_;
      if (elapsed < config_.test_interval_us) {
        return {};
      }
    }
    if (state_ == MrpState::test) {
      state_ = MrpState::fault;
      return unexpected(ProfinetError::mrp_timeout);
    }
    if (failover_us() > kMrpFailoverBudgetUs) {
      state_ = MrpState::fault;
      return unexpected(ProfinetError::mrp_timeout);
    }
    state_ = MrpState::open;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, ProfinetError> on_link_loss() noexcept {
    if (!config_valid()) {
      return unexpected(ProfinetError::bad_cycle);
    }
    if (state_ != MrpState::closed) {
      return unexpected(ProfinetError::mrp_not_closed);
    }
    if (failover_us() > kMrpFailoverBudgetUs) {
      state_ = MrpState::fault;
      return unexpected(ProfinetError::mrp_timeout);
    }
    state_ = MrpState::open;
    return {};
  }

  constexpr void reset() noexcept {
    state_ = MrpState::closed;
    last_test_us_ = 0u;
    has_test_ = false;
  }

 private:
  MrpConfig config_{};
  MrpState state_{MrpState::closed};
  u32 last_test_us_{0u};
  bool has_test_{false};
};

// AR admission gate: compare the data-path recovery with the application
// cycle, not with the generic MRP budget. `planned_duplication` models MRPD,
// whose second copy is already in flight when a cable fails.
[[nodiscard]] constexpr Expected<void, ProfinetError> admit_redundancy(
    const MrpClient& ring, u32 cycle_us, bool planned_duplication) noexcept {
  if (cycle_us == 0u || !ring.config_valid()) {
    return unexpected(ProfinetError::bad_cycle);
  }
  const u32 recovery_us = planned_duplication ? 0u : ring.failover_us();
  if (recovery_us > cycle_us) {
    return unexpected(ProfinetError::mrp_timeout);
  }
  return {};
}

}  // namespace embedded::proto::profinet