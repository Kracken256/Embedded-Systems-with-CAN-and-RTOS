#pragma once
// ---------------------------------------------------------------------------
//  EtherCAT slave engine: datagrams, FMMU, sync managers, CoE, and DC.
//
//  The header models the part of an EtherCAT slave that the cyclic frame
//  touches: the 10-byte datagram header plus its 2-byte working counter, the
//  FMMU that maps a 32-bit logical address to a 16-bit DPRAM address, the four
//  sync managers, and the object dictionary behind the mailbox.
//
//  The frame is processed on the fly. A slave never stores the frame; it
//  inspects the command, intersects the datagram window with its FMMU entries,
//  copies the intersecting bytes, and adds its working-counter contribution.
//  That contribution is a function of the command direction, not of the data:
//  a read-only slave that only echoed its inputs still increments the counter.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic storage, no
//  exception, no RTTI, no virtual dispatch, explicit narrowing at every wire
//  boundary, and one error enum ordered by the stage that rejects the request.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::proto::ethercat {

// ---------------------------------------------------------------------------
//  Wire constants
// ---------------------------------------------------------------------------

inline constexpr u16 kEcatEtherType = 0x88A4u;
inline constexpr usize kEcatEthernetHeaderBytes = 14u;
inline constexpr usize kEcatFrameHeaderBytes = 2u;
inline constexpr usize kEcatMinFrameBytes =
    kEcatEthernetHeaderBytes + kEcatFrameHeaderBytes;
inline constexpr usize kEcatDatagramHeaderBytes = 10u;
inline constexpr usize kEcatWorkingCounterBytes = 2u;
inline constexpr usize kEcatDatagramOverheadBytes =
    kEcatDatagramHeaderBytes + kEcatWorkingCounterBytes;

// The EtherCAT frame header carries an 11-bit length. The Ethernet MTU caps
// the datagram area at 1498 bytes, three bytes below the 11-bit maximum.
inline constexpr usize kEcatMaxFrameDataBytes = 1498u;
inline constexpr usize kEcatMaxDatagramPayload =
    kEcatMaxFrameDataBytes - kEcatDatagramOverheadBytes;
inline constexpr u16 kEcatLengthMask = 0x07FFu;
inline constexpr u16 kEcatFrameTypeMask = 0xF000u;
inline constexpr u16 kEcatFrameTypeEthercat = 0x1000u;
inline constexpr u16 kEcatFlagCirculating = 0x4000u;
inline constexpr u16 kEcatFlagMore = 0x8000u;
inline constexpr u8 kEcatMaxDatagrams = 16u;

// A slave's process RAM is the 4 KiB window the FMMU and the sync managers
// address. The mailbox and the process-data areas are carved out of it.
inline constexpr usize kEcatDpramBytes = 4096u;
inline constexpr usize kEcatFmmuCount = 8u;
inline constexpr usize kEcatSyncManagerCount = 4u;

// Sync-manager control and status bits.
inline constexpr u8 kSyncControlDirection = 0x01u;
inline constexpr u8 kSyncControlInterruptIn = 0x02u;
inline constexpr u8 kSyncControlInterruptOut = 0x04u;
inline constexpr u8 kSyncStatusOperational = 0x01u;
inline constexpr u8 kSyncStatusMailboxFull = 0x02u;

// CoE object dictionary limits.
inline constexpr usize kCoeMaxObjects = 16u;
inline constexpr usize kCoeObjectBytes = 32u;
inline constexpr usize kCoeExpeditedBytes = 4u;

// ---------------------------------------------------------------------------
//  Error vocabulary
//
//  Ordered by the layer that rejects the request: framing, command, mapping,
//  synchronization, working counter, mailbox, clock. `none` is the only
//  healthy value.
// ---------------------------------------------------------------------------

enum class EthercatError : u8 {
  none = 0,
  bad_ethertype = 1,
  bad_length = 2,
  bad_command = 3,
  fmmu_overlap = 4,
  fmmu_mismatch = 5,
  sm_inactive = 6,
  wc_mismatch = 7,
  coe_index = 8,
  coe_access = 9,
  dc_drift = 10,
  mailbox_full = 11,
};

// ---------------------------------------------------------------------------
//  Commands and addressing
// ---------------------------------------------------------------------------

enum class EcatCommand : u8 {
  none = 0x00,
  aprd = 0x01,
  apwr = 0x02,
  aprw = 0x03,
  fprd = 0x04,
  fpwr = 0x05,
  fprw = 0x06,
  brd = 0x07,
  bwr = 0x08,
  brw = 0x09,
  lrd = 0x0A,
  lwr = 0x0B,
  lrw = 0x0C,
  armw = 0x0D,
  frmw = 0x0E,
};

enum class EcatDirection : u8 {
  read = 0,
  write = 1,
  read_write = 2,
};

enum class EcatAddressMode : u8 {
  auto_increment = 0,
  configured = 1,
  broadcast = 2,
  logical = 3,
};

[[nodiscard]] constexpr bool ecat_known_command(EcatCommand command) noexcept {
  return (command >= EcatCommand::aprd) && (command <= EcatCommand::frmw);
}

[[nodiscard]] constexpr EcatDirection ecat_command_direction(
    EcatCommand command) noexcept {
  switch (command) {
    case EcatCommand::aprd:
    case EcatCommand::fprd:
    case EcatCommand::brd:
    case EcatCommand::lrd:
    case EcatCommand::armw:
      return EcatDirection::read;
    case EcatCommand::apwr:
    case EcatCommand::fpwr:
    case EcatCommand::bwr:
    case EcatCommand::lwr:
      return EcatDirection::write;
    case EcatCommand::aprw:
    case EcatCommand::fprw:
    case EcatCommand::brw:
    case EcatCommand::lrw:
    case EcatCommand::frmw:
      return EcatDirection::read_write;
    case EcatCommand::none:
      break;
  }
  return EcatDirection::read;
}

[[nodiscard]] constexpr EcatAddressMode ecat_address_mode(
    EcatCommand command) noexcept {
  switch (command) {
    case EcatCommand::aprd:
    case EcatCommand::apwr:
    case EcatCommand::aprw:
    case EcatCommand::armw:
      return EcatAddressMode::auto_increment;
    case EcatCommand::fprd:
    case EcatCommand::fpwr:
    case EcatCommand::fprw:
    case EcatCommand::frmw:
      return EcatAddressMode::configured;
    case EcatCommand::brd:
    case EcatCommand::bwr:
    case EcatCommand::brw:
      return EcatAddressMode::broadcast;
    case EcatCommand::lrd:
    case EcatCommand::lwr:
    case EcatCommand::lrw:
      return EcatAddressMode::logical;
    case EcatCommand::none:
      break;
  }
  return EcatAddressMode::auto_increment;
}

// The working counter counts successful process attempts, weighted by the
// operation: a read is 1, a write is 2, and a read-write is 3. A slave that
// only supplies data still counts, because the frame was served.
[[nodiscard]] constexpr u16 ecat_wc_increment(EcatDirection direction) noexcept {
  switch (direction) {
    case EcatDirection::read:
      return 1u;
    case EcatDirection::write:
      return 2u;
    case EcatDirection::read_write:
      return 3u;
  }
  return 0u;
}

// ---------------------------------------------------------------------------
//  Little-endian wire helpers
// ---------------------------------------------------------------------------

[[nodiscard]] constexpr u16 ecat_load_u16(std::span<const u8> bytes,
                                          usize offset) noexcept {
  return static_cast<u16>(
      static_cast<u16>(bytes[offset]) |
      static_cast<u16>(static_cast<u16>(bytes[offset + 1u]) << 8u));
}

[[nodiscard]] constexpr u32 ecat_load_u32(std::span<const u8> bytes,
                                          usize offset) noexcept {
  return static_cast<u32>(ecat_load_u16(bytes, offset)) |
         static_cast<u32>(
             static_cast<u32>(ecat_load_u16(bytes, offset + 2u)) << 16u);
}

constexpr void ecat_store_u16(std::span<u8> bytes, usize offset,
                              u16 value) noexcept {
  bytes[offset] = static_cast<u8>(value & 0x00FFu);
  bytes[offset + 1u] = static_cast<u8>((value >> 8u) & 0x00FFu);
}

constexpr void ecat_store_u32(std::span<u8> bytes, usize offset,
                              u32 value) noexcept {
  ecat_store_u16(bytes, offset, static_cast<u16>(value & 0xFFFFu));
  ecat_store_u16(bytes, offset + 2u, static_cast<u16>(value >> 16u));
}

// ---------------------------------------------------------------------------
//  Datagram
// ---------------------------------------------------------------------------

struct EcatDatagram {
  EcatCommand command{EcatCommand::brd};
  u8 index{0};
  u32 address{0};
  u16 length{0};
  u16 interrupt{0};
  bool circulating{false};
  bool more{false};
  u16 working_counter{0};
  std::array<u8, kEcatMaxDatagramPayload> payload{};

  [[nodiscard]] constexpr Expected<void, EthercatError> validate() const
      noexcept {
    if (!ecat_known_command(command)) {
      return unexpected(EthercatError::bad_command);
    }
    if (static_cast<usize>(length) > kEcatMaxDatagramPayload) {
      return unexpected(EthercatError::bad_length);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, EthercatError> encode(
      std::span<u8> out) const noexcept {
    const auto check = validate();
    if (!check.has_value()) {
      return unexpected(check.error());
    }
    const usize total = kEcatDatagramOverheadBytes +
                        static_cast<usize>(length);
    if (out.size() < total) {
      return unexpected(EthercatError::bad_length);
    }

    out[0] = static_cast<u8>(command);
    out[1] = index;
    ecat_store_u32(out, 2u, address);

    u16 length_field = static_cast<u16>(length & kEcatLengthMask);
    if (circulating) {
      length_field = static_cast<u16>(length_field | kEcatFlagCirculating);
    }
    if (more) {
      length_field = static_cast<u16>(length_field | kEcatFlagMore);
    }
    ecat_store_u16(out, 6u, length_field);

    ecat_store_u16(out, 8u, interrupt);
    for (usize i = 0u; i < static_cast<usize>(length); ++i) {
      out[kEcatDatagramHeaderBytes + i] = payload[i];
    }
    ecat_store_u16(out, kEcatDatagramHeaderBytes + static_cast<usize>(length),
                   working_counter);
    return total;
  }

  [[nodiscard]] static constexpr Expected<EcatDatagram, EthercatError> decode(
      std::span<const u8> in) noexcept {
    if (in.size() < kEcatDatagramOverheadBytes) {
      return unexpected(EthercatError::bad_length);
    }

    const auto raw_command = static_cast<EcatCommand>(in[0]);
    if (!ecat_known_command(raw_command)) {
      return unexpected(EthercatError::bad_command);
    }

    const u16 length_field = ecat_load_u16(in, 6u);
    if ((length_field & 0x3800u) != 0u) {
      return unexpected(EthercatError::bad_length);
    }
    const u16 data_length = static_cast<u16>(length_field & kEcatLengthMask);
    if (static_cast<usize>(data_length) > kEcatMaxDatagramPayload) {
      return unexpected(EthercatError::bad_length);
    }

    const usize total = kEcatDatagramOverheadBytes +
                        static_cast<usize>(data_length);
    if (in.size() < total) {
      return unexpected(EthercatError::bad_length);
    }

    EcatDatagram datagram{};
    datagram.command = raw_command;
    datagram.index = in[1];
    datagram.address = ecat_load_u32(in, 2u);
    datagram.length = data_length;
    datagram.circulating = (length_field & kEcatFlagCirculating) != 0u;
    datagram.more = (length_field & kEcatFlagMore) != 0u;
    datagram.interrupt = ecat_load_u16(in, 8u);
    datagram.working_counter =
        ecat_load_u16(in, kEcatDatagramHeaderBytes +
                              static_cast<usize>(data_length));
    for (usize i = 0u; i < static_cast<usize>(data_length); ++i) {
      datagram.payload[i] = in[kEcatDatagramHeaderBytes + i];
    }
    return datagram;
  }
};

// The Ethernet frame starts with 14 bytes of MAC header, two bytes of
// EtherType, and the 2-byte EtherCAT frame header. Only the length is needed
// before the datagrams are walked.
[[nodiscard]] constexpr Expected<u16, EthercatError> ecat_frame_length(
    std::span<const u8> frame) noexcept {
  if (frame.size() < kEcatMinFrameBytes) {
    return unexpected(EthercatError::bad_length);
  }
  const u16 ether_type = ecat_load_u16(frame, 12u);
  if (ether_type != kEcatEtherType) {
    return unexpected(EthercatError::bad_ethertype);
  }
  const u16 header = ecat_load_u16(frame, kEcatEthernetHeaderBytes);
  if ((header & kEcatFrameTypeMask) != kEcatFrameTypeEthercat) {
    return unexpected(EthercatError::bad_ethertype);
  }
  const u16 data_length = static_cast<u16>(header & kEcatLengthMask);
  if (data_length == 0u) {
    return unexpected(EthercatError::bad_length);
  }
  if (static_cast<usize>(data_length) > kEcatMaxFrameDataBytes) {
    return unexpected(EthercatError::bad_length);
  }
  if (kEcatMinFrameBytes + static_cast<usize>(data_length) > frame.size()) {
    return unexpected(EthercatError::bad_length);
  }
  return data_length;
}

// ---------------------------------------------------------------------------
//  FMMU
//
//  One fieldbus memory management unit maps a logical window to a physical
//  window. The two lengths must be equal: the FMMU is a translation, not a
//  compressor. The direction selects which commands the entry serves.
// ---------------------------------------------------------------------------

struct FmmuConfig {
  u32 logical_start{0};
  u16 logical_length{0};
  u32 physical_start{0};
  u16 physical_length{0};
  EcatDirection direction{EcatDirection::read};
  u8 sync_manager{0};
  bool enabled{false};

  [[nodiscard]] constexpr u64 logical_end() const noexcept {
    return static_cast<u64>(logical_start) +
           static_cast<u64>(logical_length);
  }

  [[nodiscard]] constexpr u64 physical_end() const noexcept {
    return static_cast<u64>(physical_start) +
           static_cast<u64>(physical_length);
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> validate() const
      noexcept {
    if (logical_length == 0u) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (logical_length != physical_length) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (logical_end() > 0xFFFF'FFFFull) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (physical_end() > static_cast<u64>(kEcatDpramBytes)) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (static_cast<usize>(sync_manager) >= kEcatSyncManagerCount) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (static_cast<u8>(direction) > 2u) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> map(
      u32 logical_begin, u16 logical_bytes, u32 physical_begin,
      u16 physical_bytes, EcatDirection dir,
      u8 sm_index = 0u) noexcept {
    FmmuConfig candidate{};
    candidate.logical_start = logical_begin;
    candidate.logical_length = logical_bytes;
    candidate.physical_start = physical_begin;
    candidate.physical_length = physical_bytes;
    candidate.direction = dir;
    candidate.sync_manager = sm_index;
    candidate.enabled = true;

    const auto check = candidate.validate();
    if (!check.has_value()) {
      return unexpected(check.error());
    }
    *this = candidate;
    return {};
  }

  [[nodiscard]] constexpr bool contains(u32 logical_address) const noexcept {
    if (!enabled) {
      return false;
    }
    return (logical_address >= logical_start) &&
           (static_cast<u64>(logical_address) < logical_end());
  }

  [[nodiscard]] constexpr bool contains_range(u32 logical_begin,
                                              u16 bytes) const noexcept {
    if (!enabled) {
      return false;
    }
    const u64 begin = static_cast<u64>(logical_begin);
    const u64 end = begin + static_cast<u64>(bytes);
    return (begin >= static_cast<u64>(logical_start)) &&
           (end <= logical_end());
  }

  [[nodiscard]] constexpr bool overlaps_range(u32 logical_begin,
                                              u16 bytes) const noexcept {
    if (!enabled || bytes == 0u) {
      return false;
    }
    const u64 begin = static_cast<u64>(logical_begin);
    const u64 end = begin + static_cast<u64>(bytes);
    return (begin < logical_end()) &&
           (end > static_cast<u64>(logical_start));
  }

  [[nodiscard]] constexpr bool overlaps(const FmmuConfig& other) const
      noexcept {
    if (!enabled || !other.enabled) {
      return false;
    }
    if (logical_length == 0u || other.logical_length == 0u) {
      return false;
    }
    return (static_cast<u64>(logical_start) < other.logical_end()) &&
           (static_cast<u64>(other.logical_start) < logical_end());
  }

  [[nodiscard]] constexpr Expected<u32, EthercatError> physical_of(
      u32 logical_address) const noexcept {
    if (!contains(logical_address)) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    const u32 delta = logical_address - logical_start;
    return static_cast<u32>(static_cast<u64>(physical_start) +
                            static_cast<u64>(delta));
  }
};

// ---------------------------------------------------------------------------
//  Sync manager
//
//  The control byte's direction bit must agree with the direction field: SM0
//  and SM2 are written by the master, SM1 and SM3 are read by the master.
//  Activation is a separate step so a configuration error is caught before the
//  state machine leaves PREOP.
// ---------------------------------------------------------------------------

enum class SyncDirection : u8 {
  master_read = 0,
  master_write = 1,
};

struct SyncManager {
  u16 start_address{0};
  u16 length{0};
  u8 control{0};
  u8 status{0};
  SyncDirection direction{SyncDirection::master_read};
  bool activated{false};

  [[nodiscard]] constexpr Expected<void, EthercatError> activate() noexcept {
    if (length == 0u) {
      return unexpected(EthercatError::sm_inactive);
    }
    if (static_cast<u64>(start_address) + static_cast<u64>(length) >
        static_cast<u64>(kEcatDpramBytes)) {
      return unexpected(EthercatError::sm_inactive);
    }
    if (static_cast<u8>(direction) > 1u) {
      return unexpected(EthercatError::sm_inactive);
    }
    if ((control & kSyncControlDirection) != static_cast<u8>(direction)) {
      return unexpected(EthercatError::sm_inactive);
    }
    activated = true;
    status = static_cast<u8>(status | kSyncStatusOperational);
    return {};
  }

  constexpr void deactivate() noexcept {
    activated = false;
    status = static_cast<u8>(status & static_cast<u8>(~kSyncStatusOperational));
  }

  [[nodiscard]] constexpr bool active() const noexcept { return activated; }

  [[nodiscard]] constexpr bool covers(u16 address, u16 bytes) const noexcept {
    const u32 begin = static_cast<u32>(address);
    const u32 end = begin + static_cast<u32>(bytes);
    const u32 sm_begin = static_cast<u32>(start_address);
    const u32 sm_end = sm_begin + static_cast<u32>(length);
    return (begin >= sm_begin) && (begin <= sm_end) && (end <= sm_end);
  }
};

// ---------------------------------------------------------------------------
//  Distributed clock
//
//  The local clock is compared with the reference clock at the SYNC0 event.
//  The measured difference, after subtracting the propagation delay, is the
//  accumulated drift over one cycle. Dividing by the cycle time gives the
//  fractional rate error that the drift-compensation register must remove.
// ---------------------------------------------------------------------------

inline constexpr i32 kEcatMaxDriftPpm = 1000;

struct EcatDistributedClock {
  u64 reference_ns{0};
  u64 local_ns{0};
  u32 propagation_ns{0};
  u32 cycle_time_ns{1'000'000u};

  [[nodiscard]] constexpr i64 difference_ns() const noexcept {
    const i64 reference = static_cast<i64>(reference_ns);
    const i64 local = static_cast<i64>(local_ns);
    const i64 propagation = static_cast<i64>(propagation_ns);
    return (local - reference) - propagation;
  }

  [[nodiscard]] constexpr Expected<i32, EthercatError> drift_ppm() const
      noexcept {
    if (cycle_time_ns == 0u) {
      return unexpected(EthercatError::dc_drift);
    }
    const i64 scaled = difference_ns() * 1'000'000;
    const i64 ppm = scaled / static_cast<i64>(cycle_time_ns);
    if (ppm > static_cast<i64>(kEcatMaxDriftPpm) ||
        ppm < -static_cast<i64>(kEcatMaxDriftPpm)) {
      return unexpected(EthercatError::dc_drift);
    }
    return static_cast<i32>(ppm);
  }

  [[nodiscard]] constexpr Expected<i32, EthercatError> correction_ppm() const
      noexcept {
    const auto drift = drift_ppm();
    if (!drift.has_value()) {
      return unexpected(drift.error());
    }
    return -drift.value();
  }
};

// ---------------------------------------------------------------------------
//  CoE object dictionary
//
//  Objects are kept sorted by index and sub-index so complete access is a
//  contiguous walk. Expedited access moves one object of at most four bytes;
//  complete access moves every sub-index from the requested one upward.
// ---------------------------------------------------------------------------

enum class CoeAccess : u8 {
  read_only = 0,
  write_only = 1,
  read_write = 2,
};

struct CoeObject {
  u16 index{0};
  u8 subindex{0};
  u16 size{0};
  CoeAccess access{CoeAccess::read_only};
  std::array<u8, kCoeObjectBytes> value{};
  bool present{false};
};

class CoeObjectDict {
 public:
  [[nodiscard]] constexpr Expected<void, EthercatError> add(
      u16 index, u8 subindex, u16 size, CoeAccess access) noexcept {
    if (size == 0u || static_cast<usize>(size) > kCoeObjectBytes) {
      return unexpected(EthercatError::bad_length);
    }
    if (count_ >= kCoeMaxObjects) {
      return unexpected(EthercatError::mailbox_full);
    }

    usize position = 0u;
    while (position < count_ &&
           comes_before(objects_[position], index, subindex)) {
      ++position;
    }
    if (position < count_ && objects_[position].index == index &&
        objects_[position].subindex == subindex) {
      return unexpected(EthercatError::coe_index);
    }
    for (usize i = count_; i > position; --i) {
      objects_[i] = objects_[i - 1u];
    }
    objects_[position] = CoeObject{index, subindex, size, access, {}, true};
    ++count_;
    return {};
  }

  // Firmware-side provisioning. It bypasses the master access check because
  // the local application owns the initial value, not the mailbox.
  [[nodiscard]] constexpr Expected<void, EthercatError> provision(
      u16 index, u8 subindex, std::span<const u8> value) noexcept {
    const usize position = find_position(index, subindex);
    if (position == kCoeMaxObjects) {
      return unexpected(EthercatError::coe_index);
    }
    CoeObject& object = objects_[position];
    if (value.size() != static_cast<usize>(object.size)) {
      return unexpected(EthercatError::bad_length);
    }
    for (usize i = 0u; i < value.size(); ++i) {
      object.value[i] = value[i];
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, EthercatError> read(
      u16 index, u8 subindex, std::span<u8> out,
      bool complete = false) const noexcept {
    const usize position = find_position(index, subindex);
    if (position == kCoeMaxObjects) {
      return unexpected(EthercatError::coe_index);
    }

    if (!complete) {
      const CoeObject& object = objects_[position];
      if (object.access == CoeAccess::write_only) {
        return unexpected(EthercatError::coe_access);
      }
      if (static_cast<usize>(object.size) > kCoeExpeditedBytes) {
        return unexpected(EthercatError::coe_access);
      }
      if (out.size() < static_cast<usize>(object.size)) {
        return unexpected(EthercatError::bad_length);
      }
      for (usize i = 0u; i < static_cast<usize>(object.size); ++i) {
        out[i] = object.value[i];
      }
      return static_cast<usize>(object.size);
    }

    usize total = 0u;
    for (usize i = position; i < count_ && objects_[i].index == index; ++i) {
      if (objects_[i].access == CoeAccess::write_only) {
        return unexpected(EthercatError::coe_access);
      }
      total += static_cast<usize>(objects_[i].size);
    }
    if (out.size() < total) {
      return unexpected(EthercatError::bad_length);
    }

    usize cursor = 0u;
    for (usize i = position; i < count_ && objects_[i].index == index; ++i) {
      for (usize j = 0u; j < static_cast<usize>(objects_[i].size); ++j) {
        out[cursor] = objects_[i].value[j];
        ++cursor;
      }
    }
    return total;
  }

  [[nodiscard]] constexpr Expected<usize, EthercatError> write(
      u16 index, u8 subindex, std::span<const u8> in,
      bool complete = false) noexcept {
    const usize position = find_position(index, subindex);
    if (position == kCoeMaxObjects) {
      return unexpected(EthercatError::coe_index);
    }

    if (!complete) {
      CoeObject& object = objects_[position];
      if (object.access == CoeAccess::read_only) {
        return unexpected(EthercatError::coe_access);
      }
      if (static_cast<usize>(object.size) > kCoeExpeditedBytes) {
        return unexpected(EthercatError::coe_access);
      }
      if (in.size() != static_cast<usize>(object.size)) {
        return unexpected(EthercatError::bad_length);
      }
      for (usize i = 0u; i < in.size(); ++i) {
        object.value[i] = in[i];
      }
      return static_cast<usize>(object.size);
    }

    usize total = 0u;
    for (usize i = position; i < count_ && objects_[i].index == index; ++i) {
      if (objects_[i].access == CoeAccess::read_only) {
        return unexpected(EthercatError::coe_access);
      }
      total += static_cast<usize>(objects_[i].size);
    }
    if (in.size() != total) {
      return unexpected(EthercatError::bad_length);
    }

    usize cursor = 0u;
    for (usize i = position; i < count_ && objects_[i].index == index; ++i) {
      for (usize j = 0u; j < static_cast<usize>(objects_[i].size); ++j) {
        objects_[i].value[j] = in[cursor];
        ++cursor;
      }
    }
    return total;
  }

 private:
  [[nodiscard]] static constexpr bool comes_before(const CoeObject& object,
                                                   u16 index,
                                                   u8 subindex) noexcept {
    if (object.index < index) {
      return true;
    }
    return object.index == index && object.subindex < subindex;
  }

  [[nodiscard]] constexpr usize find_position(u16 index,
                                              u8 subindex) const noexcept {
    for (usize i = 0u; i < count_; ++i) {
      if (objects_[i].index == index && objects_[i].subindex == subindex) {
        return i;
      }
    }
    return kCoeMaxObjects;
  }

  std::array<CoeObject, kCoeMaxObjects> objects_{};
  usize count_{0};
};

// ---------------------------------------------------------------------------
//  Slave state machine
// ---------------------------------------------------------------------------

enum class EcatSlaveState : u8 {
  init = 0,
  pre_operational = 1,
  safe_operational = 2,
  operational = 3,
  fault = 4,
};

enum class EcatSlaveEvent : u8 {
  configure = 0,
  start_inputs = 1,
  start_outputs = 2,
  stop = 3,
  fault = 4,
  reset = 5,
};

// ---------------------------------------------------------------------------
//  Slave controller
// ---------------------------------------------------------------------------

class EcatSlaveController {
 public:
  constexpr EcatSlaveController() noexcept = default;

  constexpr explicit EcatSlaveController(u16 station_address) noexcept
      : station_address_{station_address} {}

  [[nodiscard]] constexpr u16 station_address() const noexcept {
    return station_address_;
  }

  [[nodiscard]] constexpr EcatSlaveState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> advance(
      EcatSlaveEvent event) noexcept {
    switch (event) {
      case EcatSlaveEvent::configure:
        if (state_ != EcatSlaveState::init) {
          return unexpected(EthercatError::sm_inactive);
        }
        if (!sms_[0].active() || !sms_[1].active()) {
          return unexpected(EthercatError::sm_inactive);
        }
        state_ = EcatSlaveState::pre_operational;
        return {};
      case EcatSlaveEvent::start_inputs:
        if (state_ != EcatSlaveState::pre_operational) {
          return unexpected(EthercatError::sm_inactive);
        }
        if (!sms_[3].active()) {
          return unexpected(EthercatError::sm_inactive);
        }
        state_ = EcatSlaveState::safe_operational;
        return {};
      case EcatSlaveEvent::start_outputs:
        if (state_ != EcatSlaveState::safe_operational) {
          return unexpected(EthercatError::sm_inactive);
        }
        if (!sms_[2].active()) {
          return unexpected(EthercatError::sm_inactive);
        }
        state_ = EcatSlaveState::operational;
        return {};
      case EcatSlaveEvent::stop:
        if (state_ != EcatSlaveState::safe_operational &&
            state_ != EcatSlaveState::operational) {
          return unexpected(EthercatError::sm_inactive);
        }
        state_ = EcatSlaveState::pre_operational;
        return {};
      case EcatSlaveEvent::fault:
        state_ = EcatSlaveState::fault;
        return {};
      case EcatSlaveEvent::reset:
        if (state_ != EcatSlaveState::fault) {
          return unexpected(EthercatError::sm_inactive);
        }
        state_ = EcatSlaveState::init;
        return {};
    }
    return unexpected(EthercatError::sm_inactive);
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> configure_fmmu(
      u8 slot, const FmmuConfig& config) noexcept {
    if (static_cast<usize>(slot) >= kEcatFmmuCount) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    const auto check = config.validate();
    if (!check.has_value()) {
      return unexpected(check.error());
    }
    for (usize i = 0u; i < fmmus_.size(); ++i) {
      if (i == static_cast<usize>(slot)) {
        continue;
      }
      if (fmmus_[i].overlaps(config)) {
        return unexpected(EthercatError::fmmu_overlap);
      }
    }
    fmmus_[slot] = config;
    fmmus_[slot].enabled = true;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> configure_sm(
      u8 slot, const SyncManager& config) noexcept {
    if (static_cast<usize>(slot) >= kEcatSyncManagerCount) {
      return unexpected(EthercatError::sm_inactive);
    }
    if (static_cast<u64>(config.start_address) +
            static_cast<u64>(config.length) >
        static_cast<u64>(kEcatDpramBytes)) {
      return unexpected(EthercatError::sm_inactive);
    }
    sms_[slot] = config;
    sms_[slot].activated = false;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> activate_sm(
      u8 slot) noexcept {
    if (static_cast<usize>(slot) >= kEcatSyncManagerCount) {
      return unexpected(EthercatError::sm_inactive);
    }
    return sms_[slot].activate();
  }

  // The cyclic path. The return value is this slave's contribution, and the
  // datagram's counter is advanced by the same amount so a four-slave chain
  // can be simulated by calling process() four times on one frame.
  [[nodiscard]] constexpr Expected<u16, EthercatError> process(
      EcatDatagram& datagram) noexcept {
    const auto check = datagram.validate();
    if (!check.has_value()) {
      return unexpected(check.error());
    }

    switch (datagram.command) {
      case EcatCommand::brd:
      case EcatCommand::bwr:
      case EcatCommand::brw:
        return process_broadcast(datagram);
      case EcatCommand::fprd:
      case EcatCommand::fpwr:
      case EcatCommand::fprw:
        return process_configured(datagram);
      case EcatCommand::lrd:
      case EcatCommand::lwr:
      case EcatCommand::lrw:
        return process_logical(datagram);
      default:
        return unexpected(EthercatError::bad_command);
    }
  }

  // A master-side diagnostic, not part of the wire path. After a firmware
  // update the master reads the FMMU configuration back and compares it with
  // the engineering description. The working counter cannot perform this
  // check, because a wrong entry still serves and still increments.
  [[nodiscard]] constexpr Expected<void, EthercatError> verify_mapping(
      u8 slot, const FmmuConfig& expected) const noexcept {
    if (static_cast<usize>(slot) >= kEcatFmmuCount) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    const FmmuConfig& actual = fmmus_[slot];
    if (!actual.enabled || !expected.enabled) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    if (actual.logical_start != expected.logical_start ||
        actual.logical_length != expected.logical_length ||
        actual.physical_start != expected.physical_start ||
        actual.physical_length != expected.physical_length ||
        actual.direction != expected.direction ||
        actual.sync_manager != expected.sync_manager) {
      return unexpected(EthercatError::fmmu_mismatch);
    }
    return {};
  }

  [[nodiscard]] constexpr const FmmuConfig& fmmu(u8 slot) const noexcept {
    return fmmus_[slot];
  }

  [[nodiscard]] constexpr const SyncManager& sync_manager(
      u8 slot) const noexcept {
    return sms_[slot];
  }

  [[nodiscard]] constexpr CoeObjectDict& dictionary() noexcept {
    return dictionary_;
  }

  [[nodiscard]] constexpr const CoeObjectDict& dictionary() const noexcept {
    return dictionary_;
  }

  // Local application access to the process RAM. This is the side the
  // firmware writes (inputs) and reads (outputs); the master reaches the same
  // bytes through FMMU-mapped datagrams.
  [[nodiscard]] constexpr Expected<void, EthercatError> write_physical(
      u16 offset, std::span<const u8> data) noexcept {
    if (static_cast<u64>(offset) + static_cast<u64>(data.size()) >
        static_cast<u64>(kEcatDpramBytes)) {
      return unexpected(EthercatError::bad_length);
    }
    for (usize i = 0u; i < data.size(); ++i) {
      dpram_[static_cast<usize>(offset) + i] = data[i];
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, EthercatError> read_physical(
      u16 offset, std::span<u8> out) const noexcept {
    if (static_cast<u64>(offset) + static_cast<u64>(out.size()) >
        static_cast<u64>(kEcatDpramBytes)) {
      return unexpected(EthercatError::bad_length);
    }
    for (usize i = 0u; i < out.size(); ++i) {
      out[i] = dpram_[static_cast<usize>(offset) + i];
    }
    return out.size();
  }

 private:
  [[nodiscard]] constexpr Expected<u16, EthercatError> add_working_counter(
      EcatDatagram& datagram, u16 increment) noexcept {
    const u32 sum = static_cast<u32>(datagram.working_counter) +
                    static_cast<u32>(increment);
    if (sum > 0xFFFFu) {
      return unexpected(EthercatError::wc_mismatch);
    }
    datagram.working_counter = static_cast<u16>(sum);
    return increment;
  }

  [[nodiscard]] constexpr Expected<void, EthercatError> transfer_at(
      u16 offset, EcatDatagram& datagram, EcatDirection direction) noexcept {
    const usize bytes = static_cast<usize>(datagram.length);
    const usize base = static_cast<usize>(offset);
    if (base + bytes > kEcatDpramBytes) {
      return unexpected(EthercatError::bad_length);
    }
    // A read-write datagram writes first and reads back, so the frame sees the
    // value that was just committed to the process image.
    if (direction == EcatDirection::write ||
        direction == EcatDirection::read_write) {
      for (usize i = 0u; i < bytes; ++i) {
        dpram_[base + i] = datagram.payload[i];
      }
    }
    if (direction == EcatDirection::read ||
        direction == EcatDirection::read_write) {
      for (usize i = 0u; i < bytes; ++i) {
        datagram.payload[i] = dpram_[base + i];
      }
    }
    return {};
  }

  [[nodiscard]] constexpr const SyncManager* find_sync_manager(
      u16 offset, u16 bytes) const noexcept {
    for (usize i = 0u; i < sms_.size(); ++i) {
      if (sms_[i].active() && sms_[i].covers(offset, bytes)) {
        return &sms_[i];
      }
    }
    return nullptr;
  }

  [[nodiscard]] static constexpr bool sm_allows(
      SyncDirection sm_direction, EcatDirection command_direction) noexcept {
    switch (command_direction) {
      case EcatDirection::read:
        return sm_direction == SyncDirection::master_read;
      case EcatDirection::write:
        return sm_direction == SyncDirection::master_write;
      case EcatDirection::read_write:
        return true;
    }
    return false;
  }

  [[nodiscard]] static constexpr bool fmmu_allows(
      EcatDirection fmmu_direction, EcatDirection command_direction) noexcept {
    if (fmmu_direction == EcatDirection::read_write) {
      return true;
    }
    return fmmu_direction == command_direction;
  }

  [[nodiscard]] constexpr bool state_allows(
      EcatDirection direction) const noexcept {
    if (direction == EcatDirection::read) {
      return state_ == EcatSlaveState::safe_operational ||
             state_ == EcatSlaveState::operational;
    }
    return state_ == EcatSlaveState::operational;
  }

  [[nodiscard]] constexpr Expected<u16, EthercatError> process_broadcast(
      EcatDatagram& datagram) noexcept {
    const EcatDirection direction = ecat_command_direction(datagram.command);
    const auto copy = transfer_at(0u, datagram, direction);
    if (!copy.has_value()) {
      return unexpected(copy.error());
    }
    return add_working_counter(datagram, ecat_wc_increment(direction));
  }

  [[nodiscard]] constexpr Expected<u16, EthercatError> process_configured(
      EcatDatagram& datagram) noexcept {
    const u16 station =
        static_cast<u16>((datagram.address >> 16u) & 0xFFFFu);
    if (station != station_address_) {
      return 0u;
    }
    const u16 offset = static_cast<u16>(datagram.address & 0xFFFFu);
    const EcatDirection direction = ecat_command_direction(datagram.command);
    if (!state_allows(direction)) {
      return unexpected(EthercatError::sm_inactive);
    }
    const SyncManager* manager =
        find_sync_manager(offset, datagram.length);
    if (manager == nullptr || !sm_allows(manager->direction, direction)) {
      return unexpected(EthercatError::sm_inactive);
    }
    const auto copy = transfer_at(offset, datagram, direction);
    if (!copy.has_value()) {
      return unexpected(copy.error());
    }
    return add_working_counter(datagram, ecat_wc_increment(direction));
  }

  [[nodiscard]] constexpr Expected<u16, EthercatError> process_logical(
      EcatDatagram& datagram) noexcept {
    const EcatDirection direction = ecat_command_direction(datagram.command);
    const u64 frame_begin = static_cast<u64>(datagram.address);
    const u64 frame_end = frame_begin + static_cast<u64>(datagram.length);
    bool served = false;

    for (usize i = 0u; i < fmmus_.size(); ++i) {
      const FmmuConfig& entry = fmmus_[i];
      if (!entry.enabled) {
        continue;
      }
      const u64 entry_begin = static_cast<u64>(entry.logical_start);
      const u64 entry_end = entry.logical_end();
      const u64 begin = (frame_begin > entry_begin) ? frame_begin : entry_begin;
      const u64 end = (frame_end < entry_end) ? frame_end : entry_end;
      if (begin >= end) {
        continue;
      }
      if (!fmmu_allows(entry.direction, direction)) {
        continue;
      }
      if (!state_allows(direction)) {
        return unexpected(EthercatError::sm_inactive);
      }

      const u64 physical_begin = static_cast<u64>(entry.physical_start) +
                                 (begin - entry_begin);
      const u16 bytes = static_cast<u16>(end - begin);
      const SyncManager& manager = sms_[entry.sync_manager];
      if (!manager.active() ||
          !manager.covers(static_cast<u16>(physical_begin), bytes)) {
        return unexpected(EthercatError::sm_inactive);
      }
      if (!sm_allows(manager.direction, direction)) {
        return unexpected(EthercatError::sm_inactive);
      }

      const usize frame_offset = static_cast<usize>(begin - frame_begin);
      const usize base = static_cast<usize>(physical_begin);
      // A logical read-write commits the outputs first and then echoes the
      // process image, so the master observes what the slave now holds.
      if (direction == EcatDirection::write ||
          direction == EcatDirection::read_write) {
        for (usize byte = 0u; byte < static_cast<usize>(bytes); ++byte) {
          dpram_[base + byte] = datagram.payload[frame_offset + byte];
        }
      }
      if (direction == EcatDirection::read ||
          direction == EcatDirection::read_write) {
        for (usize byte = 0u; byte < static_cast<usize>(bytes); ++byte) {
          datagram.payload[frame_offset + byte] = dpram_[base + byte];
        }
      }
      served = true;
    }

    if (!served) {
      return 0u;
    }
    // The working counter counts slaves that served the datagram, not the
    // number of FMMU windows a single slave matched.
    return add_working_counter(datagram, ecat_wc_increment(direction));
  }

  u16 station_address_{0};
  EcatSlaveState state_{EcatSlaveState::init};
  std::array<FmmuConfig, kEcatFmmuCount> fmmus_{};
  std::array<SyncManager, kEcatSyncManagerCount> sms_{};
  CoeObjectDict dictionary_{};
  std::array<u8, kEcatDpramBytes> dpram_{};
};

// The master's only defence against a slave that processed the frame
// incorrectly is the expected counter, computed from the topology and the
// operation. A matching counter proves that every expected slave served the
// datagram; it does not prove that the bytes landed where the ESI says.
[[nodiscard]] constexpr Expected<void, EthercatError> ecat_check_working_counter(
    const EcatDatagram& datagram, u16 expected) noexcept {
  if (datagram.working_counter != expected) {
    return unexpected(EthercatError::wc_mismatch);
  }
  return {};
}

}  // namespace embedded::proto::ethercat