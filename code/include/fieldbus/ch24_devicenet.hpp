#pragma once
// ---------------------------------------------------------------------------
//  DeviceNet on CAN 2.0A, and the CIP object model carried over it.
//
//  Three mechanisms are modelled here, because they are the three ways a
//  DeviceNet segment fails silently:
//
//    1. The 11-bit CAN identifier allocation (Groups 1, 2, 3 and 4). The
//       group field, the message ID and the MAC ID are encoded and decoded
//       with the exact field widths of the DeviceNet specification, so a
//       connection ID can be checked before it is put on the wire.
//
//    2. The duplicate MAC ID claim. A claim is a stored state machine
//       (idle -> checking -> claimed, with a duplicate terminal state), not a
//       boolean. A fixed-capacity station table records the MAC IDs that have
//       completed the check.
//
//    3. The CIP explicit message and its fragmentation. The request is a
//       service code, a path size, an EPATH built from class/instance/
//       attribute segments, and a bounded payload. A fragmented explicit
//       message carries a two-byte fragment header, so each CAN frame carries
//       six bytes of the CIP message.
//
//  The connection table keeps the expected packet rate (EPR) in microseconds
//  and performs all watchdog arithmetic in the same unit. The watchdog limit
//  is four EPRs; the limit is inclusive, so a frame exactly at the limit is
//  still alive and one microsecond later is not.
//
//  All operations are constexpr, allocation-free, and exception-free. No
//  global state exists. Footprint and complexity are stated in Chapter 24.
//
//  MISRA C++:2023 intent: explicit conversions at every narrowing, no pointer
//  arithmetic, no dynamic storage, no implicit fall-through, one return path
//  per error stage. The identifier masks are named constants rather than
//  magic numbers.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "fieldbus/fieldbus_types.hpp"

namespace embedded::proto::fieldbus {

// DeviceNet addressing: 6-bit MAC IDs, 64 nodes, 11-bit standard CAN IDs.
inline constexpr u8 kDeviceNetMaxMacId = 63u;
inline constexpr usize kDeviceNetNodeCount = 64u;
inline constexpr u16 kDeviceNetIdentifierMask = 0x07FFu;

// Message-group bases and field masks. The four groups do not share a field
// layout; these constants make the asymmetry explicit.
inline constexpr u16 kDeviceNetGroup1Base = 0x0000u;
inline constexpr u16 kDeviceNetGroup1Limit = 0x03FFu;
inline constexpr u16 kDeviceNetGroup2Base = 0x0400u;
inline constexpr u16 kDeviceNetGroup2Limit = 0x05FFu;
inline constexpr u16 kDeviceNetGroup3Base = 0x0600u;
inline constexpr u16 kDeviceNetGroup3Limit = 0x07BFu;
inline constexpr u16 kDeviceNetGroup4Base = 0x07C0u;
inline constexpr u16 kDeviceNetGroup4Limit = 0x07EFu;
inline constexpr u16 kDeviceNetInvalidBase = 0x07F0u;

inline constexpr u8 kDeviceNetGroup1MessageIdCount = 16u;
inline constexpr u8 kDeviceNetGroup2MessageIdCount = 8u;
inline constexpr u8 kDeviceNetGroup3MessageIdCount = 7u;
inline constexpr u8 kDeviceNetGroup4MessageIdCount = 48u;

// Group 1 message IDs used by the predefined master/slave connection set.
inline constexpr u8 kDeviceNetGroup1MulticastPollResponse = 12u;
inline constexpr u8 kDeviceNetGroup1CosOrCyclic = 13u;
inline constexpr u8 kDeviceNetGroup1BitStrobeResponse = 14u;
inline constexpr u8 kDeviceNetGroup1PollResponse = 15u;

// Group 2 message IDs of the predefined connection set.
inline constexpr u8 kDeviceNetGroup2BitStrobeCommand = 0u;
inline constexpr u8 kDeviceNetGroup2MulticastPoll = 1u;
inline constexpr u8 kDeviceNetGroup2CosCyclicAck = 2u;
inline constexpr u8 kDeviceNetGroup2ExplicitResponse = 3u;
inline constexpr u8 kDeviceNetGroup2ExplicitRequest = 4u;
inline constexpr u8 kDeviceNetGroup2PollCommand = 5u;
inline constexpr u8 kDeviceNetGroup2OnlyUnconnected = 6u;
inline constexpr u8 kDeviceNetGroup2DuplicateMacCheck = 7u;

// Group 3 message IDs. Values 0..4 are connected explicit instances, 5 is the
// unconnected response, 6 is the unconnected request, and 7 is invalid because
// the identifier range ends at 0x7BF.
inline constexpr u8 kDeviceNetGroup3UnconnectedResponse = 5u;
inline constexpr u8 kDeviceNetGroup3UnconnectedRequest = 6u;

// Group 4 offline message IDs used by the communication-fault and offline
// ownership protocols.
inline constexpr u8 kDeviceNetGroup4CommFaultResponse = 0x2Cu;
inline constexpr u8 kDeviceNetGroup4CommFaultRequest = 0x2Du;
inline constexpr u8 kDeviceNetGroup4OfflineOwnerResponse = 0x2Eu;
inline constexpr u8 kDeviceNetGroup4OfflineOwnerRequest = 0x2Fu;

enum class DeviceNetMessageGroup : u8 {
  group1 = 1,
  group2 = 2,
  group3 = 3,
  group4 = 4,
};

// An 11-bit DeviceNet identifier in its decoded form. Encoding is fallible
// because a message ID outside the group's field or a MAC ID above 63 would
// silently alias another connection.
struct DeviceNetCanId {
  DeviceNetMessageGroup group{DeviceNetMessageGroup::group1};
  u8 message_id{0};
  u8 mac_id{0};

  [[nodiscard]] constexpr Expected<u16, FieldbusError> encode() const noexcept {
    if (group != DeviceNetMessageGroup::group4 && mac_id > kDeviceNetMaxMacId) {
      return unexpected(FieldbusError::invalid_mac);
    }
    switch (group) {
      case DeviceNetMessageGroup::group1:
        if (message_id >= kDeviceNetGroup1MessageIdCount) {
          return unexpected(FieldbusError::unsupported);
        }
        return static_cast<u16>(kDeviceNetGroup1Base |
                                (static_cast<u16>(message_id) << 6u) |
                                static_cast<u16>(mac_id));
      case DeviceNetMessageGroup::group2:
        if (message_id >= kDeviceNetGroup2MessageIdCount) {
          return unexpected(FieldbusError::unsupported);
        }
        return static_cast<u16>(kDeviceNetGroup2Base |
                                (static_cast<u16>(mac_id) << 3u) |
                                static_cast<u16>(message_id));
      case DeviceNetMessageGroup::group3:
        if (message_id >= kDeviceNetGroup3MessageIdCount) {
          return unexpected(FieldbusError::unsupported);
        }
        return static_cast<u16>(kDeviceNetGroup3Base |
                                (static_cast<u16>(message_id) << 6u) |
                                static_cast<u16>(mac_id));
      case DeviceNetMessageGroup::group4:
        if (message_id >= kDeviceNetGroup4MessageIdCount) {
          return unexpected(FieldbusError::unsupported);
        }
        return static_cast<u16>(kDeviceNetGroup4Base |
                                static_cast<u16>(message_id));
      default:
        return unexpected(FieldbusError::unsupported);
    }
  }

  [[nodiscard]] static constexpr Expected<DeviceNetCanId, FieldbusError>
  decode(u16 identifier) noexcept {
    if (identifier > kDeviceNetIdentifierMask) {
      return unexpected(FieldbusError::bad_length);
    }
    DeviceNetCanId result{};
    if (identifier <= kDeviceNetGroup1Limit) {
      result.group = DeviceNetMessageGroup::group1;
      result.message_id = static_cast<u8>((identifier >> 6u) & 0x0Fu);
      result.mac_id = static_cast<u8>(identifier & 0x3Fu);
      return result;
    }
    if (identifier <= kDeviceNetGroup2Limit) {
      result.group = DeviceNetMessageGroup::group2;
      result.message_id = static_cast<u8>(identifier & 0x07u);
      result.mac_id = static_cast<u8>((identifier >> 3u) & 0x3Fu);
      return result;
    }
    if (identifier <= kDeviceNetGroup3Limit) {
      result.group = DeviceNetMessageGroup::group3;
      result.message_id = static_cast<u8>((identifier >> 6u) & 0x07u);
      result.mac_id = static_cast<u8>(identifier & 0x3Fu);
      return result;
    }
    if (identifier <= kDeviceNetGroup4Limit) {
      result.group = DeviceNetMessageGroup::group4;
      result.message_id = static_cast<u8>(identifier & 0x3Fu);
      result.mac_id = 0u;
      return result;
    }
    return unexpected(FieldbusError::unsupported);
  }
};

// DeviceNet bit timing and the propagation budget of the trunk. DeviceNet uses
// 16 time quanta per bit, a 13-quanta TSEG1 (87.5 percent sample point) and a
// two-quanta TSEG2 at all three supported rates. The timing model removes two
// stuff-bit quanta from the 13-bit arbitration field, so those two quanta are
// not part of the propagation window.
struct DeviceNetBusBudget {
  u32 bit_rate_hz{125'000u};
  u16 quanta_per_bit{16u};
  u16 tseg1_quanta{13u};
  u16 arbitration_bits{13u};
  u32 transceiver_loop_ns{200u};
  u32 cable_delay_ns_per_m{5u};

  [[nodiscard]] constexpr u32 bit_time_ns() const noexcept {
    if (bit_rate_hz == 0u) {
      return 0u;
    }
    return 1'000'000'000u / bit_rate_hz;
  }

  [[nodiscard]] constexpr u32 time_quantum_ns() const noexcept {
    if (bit_rate_hz == 0u || quanta_per_bit == 0u) {
      return 0u;
    }
    const auto denominator =
        bit_rate_hz * static_cast<u32>(quanta_per_bit);
    if (denominator == 0u) {
      return 0u;
    }
    return 1'000'000'000u / denominator;
  }

  [[nodiscard]] constexpr u16 stuffing_bits() const noexcept {
    return static_cast<u16>(arbitration_bits / 5u);
  }

  [[nodiscard]] constexpr u32 propagation_window_ns() const noexcept {
    const auto tq = time_quantum_ns();
    const auto stuff = stuffing_bits();
    if (tq == 0u || tseg1_quanta <= stuff) {
      return 0u;
    }
    return static_cast<u32>(tseg1_quanta - stuff) * tq;
  }

  // The round trip must fit before the sample point: out to the farthest
  // receiver, through its comparator, and back through the transceiver loop.
  [[nodiscard]] constexpr u32 max_trunk_length_m() const noexcept {
    const auto window = propagation_window_ns();
    if (window <= transceiver_loop_ns || cable_delay_ns_per_m == 0u) {
      return 0u;
    }
    return (window - transceiver_loop_ns) /
           (2u * cable_delay_ns_per_m);
  }
};

// The stored claim state machine. The station table is the set of MAC IDs that
// have completed the two-message duplicate check. `claim()` starts a check and
// refuses an ID that is already present; `confirm()` commits the candidate
// after the one-second silent interval; `reject()` is the terminal state when
// a response arrives.
enum class MacIdState : u8 {
  idle = 0,
  checking = 1,
  claimed = 2,
  duplicate = 3,
};

class MacIdClaim {
 public:
  static constexpr usize kMaxStations = kDeviceNetNodeCount;

  [[nodiscard]] constexpr Expected<void, FieldbusError> claim(
      u8 mac_id) noexcept {
    if (mac_id > kDeviceNetMaxMacId) {
      return unexpected(FieldbusError::invalid_mac);
    }
    if (contains(mac_id) ||
        (state_ == MacIdState::checking && candidate_ == mac_id)) {
      candidate_ = mac_id;
      state_ = MacIdState::duplicate;
      return unexpected(FieldbusError::duplicate_mac);
    }
    candidate_ = mac_id;
    state_ = MacIdState::checking;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> confirm() noexcept {
    if (state_ != MacIdState::checking) {
      return unexpected(FieldbusError::unsupported);
    }
    if (station_count_ >= kMaxStations) {
      return unexpected(FieldbusError::unsupported);
    }
    if (contains(candidate_)) {
      state_ = MacIdState::duplicate;
      return unexpected(FieldbusError::duplicate_mac);
    }
    stations_[station_count_] = candidate_;
    ++station_count_;
    state_ = MacIdState::claimed;
    return {};
  }

  constexpr void reject() noexcept {
    if (state_ == MacIdState::checking) {
      state_ = MacIdState::duplicate;
    }
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> release(
      u8 mac_id) noexcept {
    if (mac_id > kDeviceNetMaxMacId) {
      return unexpected(FieldbusError::invalid_mac);
    }
    for (usize index = 0u; index < station_count_; ++index) {
      if (stations_[index] == mac_id) {
        for (usize next = index + 1u; next < station_count_; ++next) {
          stations_[next - 1u] = stations_[next];
        }
        --station_count_;
        if (candidate_ == mac_id) {
          state_ = MacIdState::idle;
        }
        return {};
      }
    }
    return unexpected(FieldbusError::unsupported);
  }

  [[nodiscard]] constexpr bool contains(u8 mac_id) const noexcept {
    if (mac_id > kDeviceNetMaxMacId) {
      return false;
    }
    for (usize index = 0u; index < station_count_; ++index) {
      if (stations_[index] == mac_id) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] constexpr MacIdState state() const noexcept { return state_; }
  [[nodiscard]] constexpr u8 candidate() const noexcept { return candidate_; }
  [[nodiscard]] constexpr usize station_count() const noexcept {
    return station_count_;
  }

 private:
  std::array<u8, kMaxStations> stations_{};
  usize station_count_{0u};
  MacIdState state_{MacIdState::idle};
  u8 candidate_{0u};
};

// CIP common-object class IDs used by this chapter. Classes above 0x63 are
// allocated by a device profile; the profile is selected by Identity attribute
// 2 (Device Type) and is not a fixed class number.
enum class CipClassId : u16 {
  identity = 0x01u,
  message_router = 0x02u,
  device_net = 0x03u,
  assembly = 0x04u,
  connection = 0x05u,
  connection_manager = 0x06u,
  parameter = 0x0Fu,
  parameter_group = 0x10u,
};

// CIP service codes used in the chapter. `0x80` on a response is the reply bit;
// it is not a request service code.
inline constexpr u8 kCipServiceGetAttributesAll = 0x01u;
inline constexpr u8 kCipServiceReset = 0x05u;
inline constexpr u8 kCipServiceGetAttributeSingle = 0x0Eu;
inline constexpr u8 kCipServiceSetAttributeSingle = 0x10u;
inline constexpr u8 kCipServiceForwardClose = 0x4Eu;
inline constexpr u8 kCipServiceUnconnectedSend = 0x52u;
inline constexpr u8 kCipServiceForwardOpen = 0x54u;
inline constexpr u8 kCipResponseBit = 0x80u;

// EPATH logical-segment prefixes: class (type 0), instance (type 1) and
// attribute (type 4), in the 16-bit/16-bit/8-bit form this chapter encodes.
inline constexpr u8 kCipPathClass16 = 0x21u;
inline constexpr u8 kCipPathInstance16 = 0x25u;
inline constexpr u8 kCipPathAttribute8 = 0x30u;

inline constexpr usize kMaxCipPayload = 64u;
inline constexpr usize kMaxCipPathBytes = 8u;
inline constexpr usize kCipMessageHeaderBytes = 2u;
inline constexpr usize kMaxCipEncodedSize =
    kCipMessageHeaderBytes + kMaxCipPathBytes + kMaxCipPayload;

// Explicit-message fragmentation. A fragmented Group 3 frame carries the
// destination MAC ID byte, one fragment descriptor byte and six bytes of the
// CIP message. The descriptor's top two bits are the fragment type; its low
// six bits are a modulo-64 rolling fragment counter. Sixty-four fragments of
// six bytes give the CIP explicit-message ceiling of 384 bytes.
inline constexpr u8 kCipFragmentCounterModulo = 64u;
inline constexpr u8 kCipMaxFragmentCounter = 63u;
inline constexpr u8 kCipFragmentPayload = 6u;
inline constexpr u8 kCipFragmentFrameSize = 7u;
inline constexpr u8 kMaxCipFragments = 64u;

enum class CipFragmentType : u8 {
  first = 0,
  middle = 1,
  last = 2,
  acknowledge = 3,
};

struct CipFragmentFrame {
  std::array<u8, kCipFragmentFrameSize> bytes{};
  u8 size{0};
};

// One explicit-message fragment. `counter` is the modulo-64 rolling counter
// that orders the fragments; `payload_size` is at most six bytes.
struct CipFragment {
  CipFragmentType type{CipFragmentType::first};
  u8 counter{0};
  std::array<u8, kCipFragmentPayload> payload{};
  u8 payload_size{0};

  [[nodiscard]] constexpr Expected<CipFragmentFrame, FieldbusError>
  encode() const noexcept {
    if (counter > kCipMaxFragmentCounter) {
      return unexpected(FieldbusError::fragment_error);
    }
    if (payload_size > kCipFragmentPayload) {
      return unexpected(FieldbusError::bad_length);
    }
    CipFragmentFrame frame{};
    frame.bytes[0] = static_cast<u8>(
        (static_cast<u8>(type) << 6u) | counter);
    for (usize index = 0u; index < payload_size; ++index) {
      frame.bytes[1u + index] = payload[index];
    }
    frame.size = static_cast<u8>(1u + payload_size);
    return frame;
  }

  [[nodiscard]] static constexpr Expected<CipFragment, FieldbusError>
  decode(std::span<const u8> frame) noexcept {
    if (frame.size() < 1u || frame.size() > kCipFragmentFrameSize) {
      return unexpected(FieldbusError::bad_length);
    }
    CipFragment fragment{};
    fragment.type = static_cast<CipFragmentType>((frame[0] >> 6u) & 0x03u);
    fragment.counter = static_cast<u8>(frame[0] & 0x3Fu);
    fragment.payload_size = static_cast<u8>(frame.size() - 1u);
    for (usize index = 0u; index < fragment.payload_size; ++index) {
      fragment.payload[index] = frame[1u + index];
    }
    return fragment;
  }
};

// A CIP explicit-message request. The path is class (16-bit), instance
// (16-bit) and, when `attribute` is non-zero, attribute (8-bit); this is the
// 16/16/8 form of the EPATH. The payload capacity is fixed at 64 bytes, which
// is the chapter's transport buffer, not the protocol's 384-byte ceiling.
struct CipMessage {
  u8 service{kCipServiceGetAttributeSingle};
  CipClassId class_id{CipClassId::identity};
  u16 instance{1u};
  u16 attribute{0u};
  std::array<u8, kMaxCipPayload> payload{};
  u8 payload_size{0u};

  [[nodiscard]] constexpr bool has_attribute() const noexcept {
    return attribute != 0u;
  }

  [[nodiscard]] constexpr usize path_bytes() const noexcept {
    return has_attribute() ? 8u : 6u;
  }

  [[nodiscard]] constexpr usize encoded_size() const noexcept {
    return kCipMessageHeaderBytes + path_bytes() +
           static_cast<usize>(payload_size);
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> set_payload(
      std::span<const u8> data) noexcept {
    if (data.size() > kMaxCipPayload) {
      return unexpected(FieldbusError::bad_length);
    }
    for (usize index = 0u; index < data.size(); ++index) {
      payload[index] = data[index];
    }
    payload_size = static_cast<u8>(data.size());
    return {};
  }

  [[nodiscard]] constexpr Expected<usize, FieldbusError> encode(
      std::span<u8> out) const noexcept {
    if (service == 0u || service >= kCipResponseBit) {
      return unexpected(FieldbusError::bad_service);
    }
    if (attribute > 0xFFu) {
      return unexpected(FieldbusError::unsupported);
    }
    if (payload_size > kMaxCipPayload) {
      return unexpected(FieldbusError::bad_length);
    }
    const auto size = encoded_size();
    if (out.size() < size) {
      return unexpected(FieldbusError::bad_length);
    }

    const auto class_value = static_cast<u16>(class_id);
    usize index = 0u;
    out[index] = service;
    ++index;
    out[index] = static_cast<u8>(path_bytes() / 2u);
    ++index;
    out[index] = kCipPathClass16;
    ++index;
    out[index] = static_cast<u8>(class_value & 0x00FFu);
    ++index;
    out[index] = static_cast<u8>((class_value >> 8u) & 0x00FFu);
    ++index;
    out[index] = kCipPathInstance16;
    ++index;
    out[index] = static_cast<u8>(instance & 0x00FFu);
    ++index;
    out[index] = static_cast<u8>((instance >> 8u) & 0x00FFu);
    ++index;
    if (has_attribute()) {
      out[index] = kCipPathAttribute8;
      ++index;
      out[index] = static_cast<u8>(attribute & 0x00FFu);
      ++index;
    }
    for (usize offset = 0u; offset < payload_size; ++offset) {
      out[index] = payload[offset];
      ++index;
    }
    return index;
  }

  [[nodiscard]] static constexpr Expected<CipMessage, FieldbusError>
  decode(std::span<const u8> in) noexcept {
    if (in.size() < kCipMessageHeaderBytes) {
      return unexpected(FieldbusError::bad_length);
    }
    if (in[0] == 0u || in[0] >= kCipResponseBit) {
      return unexpected(FieldbusError::bad_service);
    }
    const auto path_words = static_cast<usize>(in[1]);
    if (path_words == 0u || path_words > 4u) {
      return unexpected(FieldbusError::unsupported);
    }
    const auto path_size = path_words * 2u;
    if (in.size() < kCipMessageHeaderBytes + path_size) {
      return unexpected(FieldbusError::bad_length);
    }
    const auto path_end = kCipMessageHeaderBytes + path_size;
    usize index = kCipMessageHeaderBytes;

    if (in[index] != kCipPathClass16) {
      return unexpected(FieldbusError::unsupported);
    }
    if (index + 2u >= path_end) {
      return unexpected(FieldbusError::bad_length);
    }
    const auto class_value = static_cast<u16>(
        static_cast<u16>(in[index + 1u]) |
        (static_cast<u16>(in[index + 2u]) << 8u));
    index += 3u;

    if (index >= path_end || in[index] != kCipPathInstance16) {
      return unexpected(FieldbusError::unsupported);
    }
    if (index + 2u >= path_end) {
      return unexpected(FieldbusError::bad_length);
    }
    const auto instance_value = static_cast<u16>(
        static_cast<u16>(in[index + 1u]) |
        (static_cast<u16>(in[index + 2u]) << 8u));
    index += 3u;

    u16 attribute_value = 0u;
    if (index < path_end) {
      if (in[index] != kCipPathAttribute8) {
        return unexpected(FieldbusError::unsupported);
      }
      if (index + 1u >= path_end) {
        return unexpected(FieldbusError::bad_length);
      }
      attribute_value = static_cast<u16>(in[index + 1u]);
      index += 2u;
    }
    if (index != path_end) {
      return unexpected(FieldbusError::unsupported);
    }

    const auto payload_length = in.size() - path_end;
    if (payload_length > kMaxCipPayload) {
      return unexpected(FieldbusError::bad_length);
    }
    CipMessage message{};
    message.service = in[0];
    message.class_id = static_cast<CipClassId>(class_value);
    message.instance = instance_value;
    message.attribute = attribute_value;
    message.payload_size = static_cast<u8>(payload_length);
    for (usize offset = 0u; offset < payload_length; ++offset) {
      message.payload[offset] = in[path_end + offset];
    }
    return message;
  }

  [[nodiscard]] constexpr Expected<u8, FieldbusError> fragment(
      std::span<CipFragment> out) const noexcept {
    std::array<u8, kMaxCipEncodedSize> encoded{};
    const auto encoded_length = encode(encoded);
    if (!encoded_length.has_value()) {
      return unexpected(encoded_length.error());
    }
    const auto total_bytes = encoded_length.value();
    const auto fragment_count =
        (total_bytes + static_cast<usize>(kCipFragmentPayload) - 1u) /
        static_cast<usize>(kCipFragmentPayload);
    if (fragment_count > static_cast<usize>(kMaxCipFragments) ||
        out.size() < fragment_count) {
      return unexpected(FieldbusError::fragment_error);
    }
    for (usize number = 0u; number < fragment_count; ++number) {
      CipFragment fragment{};
      if (number == 0u) {
        fragment.type = CipFragmentType::first;
      } else if (number + 1u == fragment_count) {
        fragment.type = CipFragmentType::last;
      } else {
        fragment.type = CipFragmentType::middle;
      }
      fragment.counter = static_cast<u8>(number);
      const auto offset = number * static_cast<usize>(kCipFragmentPayload);
      auto take = total_bytes - offset;
      if (take > static_cast<usize>(kCipFragmentPayload)) {
        take = static_cast<usize>(kCipFragmentPayload);
      }
      fragment.payload_size = static_cast<u8>(take);
      for (usize index = 0u; index < take; ++index) {
        fragment.payload[index] = encoded[offset + index];
      }
      out[number] = fragment;
    }
    return static_cast<u8>(fragment_count);
  }

  [[nodiscard]] static constexpr Expected<CipMessage, FieldbusError>
  reassemble(std::span<const CipFragment> fragments) noexcept {
    if (fragments.empty() ||
        fragments.size() > static_cast<usize>(kMaxCipFragments)) {
      return unexpected(FieldbusError::fragment_error);
    }
    const auto total = fragments.size();
    if (fragments[0].type != CipFragmentType::first) {
      return unexpected(FieldbusError::fragment_error);
    }
    if (total > 1u && fragments[total - 1u].type != CipFragmentType::last) {
      return unexpected(FieldbusError::fragment_error);
    }

    std::array<u8, kMaxCipEncodedSize> buffer{};
    usize length = 0u;
    for (usize number = 0u; number < total; ++number) {
      const auto& fragment = fragments[number];
      if (fragment.counter != static_cast<u8>(number) ||
          fragment.payload_size > kCipFragmentPayload) {
        return unexpected(FieldbusError::fragment_error);
      }
      if (number > 0u && number + 1u < total &&
          fragment.type != CipFragmentType::middle) {
        return unexpected(FieldbusError::fragment_error);
      }
      if (length + static_cast<usize>(fragment.payload_size) >
          kMaxCipEncodedSize) {
        return unexpected(FieldbusError::fragment_error);
      }
      for (usize index = 0u; index < fragment.payload_size; ++index) {
        buffer[length + index] = fragment.payload[index];
      }
      length += static_cast<usize>(fragment.payload_size);
    }
    if (length < kCipMessageHeaderBytes) {
      return unexpected(FieldbusError::bad_length);
    }
    return decode(std::span<const u8>{buffer.data(), length});
  }
};

// The four connection flavours of the predefined master/slave connection set.
enum class DeviceNetConnectionType : u8 {
  explicit_message = 0,
  polled_io = 1,
  cyclic_io = 2,
  change_of_state_io = 3,
};

inline constexpr usize kDeviceNetMaxConnections = 8u;
inline constexpr u32 kDeviceNetWatchdogMultiplier = 4u;

// The two identifiers of a connection. The command identifier is produced by
// the scanner (Group 2); the response identifier is produced by the adapter
// (Group 1 for I/O, Group 2 for explicit messaging).
struct DeviceNetConnectionIds {
  u16 command_id{0};
  u16 response_id{0};
};

// One entry of the fixed-capacity connection table. `epr_us` is the expected
// packet rate; `last_rx_us` is the timestamp of the last accepted frame.
// `fragment_capacity` is the largest number of fragments the connection
// accepts: 64 when fragmentation is fully supported, zero when the peer
// declined it.
struct DeviceNetConnection {
  bool open{false};
  DeviceNetConnectionType type{DeviceNetConnectionType::explicit_message};
  u8 scanner_mac{0};
  u8 adapter_mac{0};
  u16 command_id{0};
  u16 response_id{0};
  u32 epr_us{0};
  u32 last_rx_us{0};
  u8 fragment_capacity{0};
  u8 last_fragment_count{0};
};

// A DeviceNet scanner: a bounded connection table, the predefined connection
// identifier map, and the four-EPR watchdog. Every fallible operation returns
// Expected; no method throws, allocates, or touches global state. Time is an
// explicit parameter so the class is deterministic on the host.
class DeviceNetCip {
 public:
  static constexpr usize kMaxConnections = kDeviceNetMaxConnections;

  // The predefined connection set maps a connection type and the two node
  // addresses to the scanner's command identifier and the adapter's response
  // identifier. The producer's MAC ID is the one carried in the CAN identifier:
  // the scanner for Group 2 commands, the adapter for Group 1/2 responses.
  [[nodiscard]] static constexpr Expected<DeviceNetConnectionIds, FieldbusError>
  connection_ids(DeviceNetConnectionType type, u8 scanner_mac,
                 u8 adapter_mac) noexcept {
    if (scanner_mac > kDeviceNetMaxMacId ||
        adapter_mac > kDeviceNetMaxMacId) {
      return unexpected(FieldbusError::invalid_mac);
    }
    DeviceNetCanId command{};
    command.mac_id = scanner_mac;
    DeviceNetCanId response{};
    response.mac_id = adapter_mac;
    switch (type) {
      case DeviceNetConnectionType::explicit_message:
        command.group = DeviceNetMessageGroup::group2;
        command.message_id = kDeviceNetGroup2ExplicitRequest;
        response.group = DeviceNetMessageGroup::group2;
        response.message_id = kDeviceNetGroup2ExplicitResponse;
        break;
      case DeviceNetConnectionType::polled_io:
        command.group = DeviceNetMessageGroup::group2;
        command.message_id = kDeviceNetGroup2PollCommand;
        response.group = DeviceNetMessageGroup::group1;
        response.message_id = kDeviceNetGroup1PollResponse;
        break;
      case DeviceNetConnectionType::cyclic_io:
        command.group = DeviceNetMessageGroup::group2;
        command.message_id = kDeviceNetGroup2PollCommand;
        response.group = DeviceNetMessageGroup::group1;
        response.message_id = kDeviceNetGroup1CosOrCyclic;
        break;
      case DeviceNetConnectionType::change_of_state_io:
        command.group = DeviceNetMessageGroup::group2;
        command.message_id = kDeviceNetGroup2PollCommand;
        response.group = DeviceNetMessageGroup::group1;
        response.message_id = kDeviceNetGroup1CosOrCyclic;
        break;
      default:
        return unexpected(FieldbusError::unsupported);
    }
    const auto command_id = command.encode();
    if (!command_id.has_value()) {
      return unexpected(command_id.error());
    }
    const auto response_id = response.encode();
    if (!response_id.has_value()) {
      return unexpected(response_id.error());
    }
    return DeviceNetConnectionIds{command_id.value(), response_id.value()};
  }

  // Open a connection at `now_us`. The watchdog starts at this instant, so the
  // first accepted frame must arrive within four EPRs. Returns the table index
  // used as a handle. A scanner may hold at most one connection of each type
  // to a given adapter.
  [[nodiscard]] constexpr Expected<usize, FieldbusError> open_connection(
      DeviceNetConnectionType type, u8 scanner_mac, u8 adapter_mac,
      u32 epr_us, u32 now_us,
      u8 fragment_capacity = kMaxCipFragments) noexcept {
    if (scanner_mac > kDeviceNetMaxMacId ||
        adapter_mac > kDeviceNetMaxMacId) {
      return unexpected(FieldbusError::invalid_mac);
    }
    if (epr_us == 0u) {
      return unexpected(FieldbusError::bad_length);
    }
    if (fragment_capacity > kMaxCipFragments) {
      return unexpected(FieldbusError::fragment_error);
    }
    const auto ids = connection_ids(type, scanner_mac, adapter_mac);
    if (!ids.has_value()) {
      return unexpected(ids.error());
    }
    for (usize index = 0u; index < kMaxConnections; ++index) {
      if (connections_[index].open &&
          connections_[index].adapter_mac == adapter_mac &&
          connections_[index].type == type) {
        return unexpected(FieldbusError::unsupported);
      }
    }
    for (usize index = 0u; index < kMaxConnections; ++index) {
      if (!connections_[index].open) {
        DeviceNetConnection opened{};
        opened.open = true;
        opened.type = type;
        opened.scanner_mac = scanner_mac;
        opened.adapter_mac = adapter_mac;
        opened.command_id = ids.value().command_id;
        opened.response_id = ids.value().response_id;
        opened.epr_us = epr_us;
        opened.last_rx_us = now_us;
        opened.fragment_capacity = fragment_capacity;
        connections_[index] = opened;
        return index;
      }
    }
    return unexpected(FieldbusError::unsupported);
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> close_connection(
      usize handle) noexcept {
    if (handle >= kMaxConnections || !connections_[handle].open) {
      return unexpected(FieldbusError::connection_closed);
    }
    connections_[handle] = DeviceNetConnection{};
    return {};
  }

  // A frame arrived on the connection. Refreshes the watchdog. Used by I/O
  // connections, which do not carry CIP service requests.
  [[nodiscard]] constexpr Expected<void, FieldbusError> receive(
      usize handle, u32 now_us) noexcept {
    const auto alive = check_watchdog(handle, now_us);
    if (!alive.has_value()) {
      return unexpected(alive.error());
    }
    connections_[handle].last_rx_us = now_us;
    return {};
  }

  // Admit one CIP explicit request. The watchdog is checked first: a request
  // exactly at four EPRs is alive, one microsecond later the connection is
  // expired and torn down. A request that does not fit in one frame requires
  // the negotiated fragment capacity; zero capacity means no fragmentation.
  [[nodiscard]] constexpr Expected<void, FieldbusError> service(
      usize handle, const CipMessage& request, u32 now_us) noexcept {
    const auto alive = check_watchdog(handle, now_us);
    if (!alive.has_value()) {
      return unexpected(alive.error());
    }
    auto& connection = connections_[handle];
    if (connection.type != DeviceNetConnectionType::explicit_message) {
      return unexpected(FieldbusError::unsupported);
    }
    if (request.service == 0u || request.service >= kCipResponseBit) {
      return unexpected(FieldbusError::bad_service);
    }
    std::array<u8, kMaxCipEncodedSize> encoded{};
    const auto length = request.encode(encoded);
    if (!length.has_value()) {
      return unexpected(length.error());
    }
    const auto fragments =
        (length.value() + static_cast<usize>(kCipFragmentPayload) - 1u) /
        static_cast<usize>(kCipFragmentPayload);
    if (fragments > static_cast<usize>(connection.fragment_capacity)) {
      return unexpected(FieldbusError::fragment_error);
    }
    connection.last_fragment_count = static_cast<u8>(fragments);
    connection.last_rx_us = now_us;
    return {};
  }

  [[nodiscard]] constexpr bool is_open(usize handle) const noexcept {
    return handle < kMaxConnections && connections_[handle].open;
  }

  [[nodiscard]] constexpr usize open_count() const noexcept {
    usize count = 0u;
    for (usize index = 0u; index < kMaxConnections; ++index) {
      if (connections_[index].open) {
        ++count;
      }
    }
    return count;
  }

  [[nodiscard]] constexpr const DeviceNetConnection* connection(
      usize handle) const noexcept {
    if (handle >= kMaxConnections || !connections_[handle].open) {
      return nullptr;
    }
    return &connections_[handle];
  }

 private:
  // Shared watchdog guard. The limit is four EPRs and is inclusive. Expiry
  // clears the slot, so a late frame finds a closed connection and cannot
  // revive it. `now_us` going backwards is rejected rather than wrapping.
  [[nodiscard]] constexpr Expected<void, FieldbusError> check_watchdog(
      usize handle, u32 now_us) noexcept {
    if (handle >= kMaxConnections || !connections_[handle].open) {
      return unexpected(FieldbusError::connection_closed);
    }
    if (now_us < connections_[handle].last_rx_us) {
      return unexpected(FieldbusError::unsupported);
    }
    const auto elapsed = static_cast<u64>(now_us) -
                         static_cast<u64>(connections_[handle].last_rx_us);
    const auto limit = static_cast<u64>(connections_[handle].epr_us) *
                       static_cast<u64>(kDeviceNetWatchdogMultiplier);
    if (elapsed > limit) {
      connections_[handle] = DeviceNetConnection{};
      return unexpected(FieldbusError::epr_timeout);
    }
    return {};
  }

  std::array<DeviceNetConnection, kMaxConnections> connections_{};
};

}  // namespace embedded::proto::fieldbus