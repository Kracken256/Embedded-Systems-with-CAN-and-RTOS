// test_ch24.cpp — the executable form of the Chapter 24 invariant.
//
// Four mechanisms fail quietly on a real DeviceNet segment, so each is pinned
// here at its boundary:
//   1. the four identifier groups and their field widths;
//   2. the duplicate MAC ID claim, including MAC 63 and 64;
//   3. the CIP explicit path and six-byte fragmentation;
//   4. the four-EPR watchdog, exactly at the limit and one microsecond past.

#include "fieldbus/ch24_devicenet.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::proto::fieldbus::CipClassId;
using embedded::proto::fieldbus::CipFragment;
using embedded::proto::fieldbus::CipFragmentFrame;
using embedded::proto::fieldbus::CipMessage;
using embedded::proto::fieldbus::DeviceNetBusBudget;
using embedded::proto::fieldbus::DeviceNetCanId;
using embedded::proto::fieldbus::DeviceNetCip;
using embedded::proto::fieldbus::DeviceNetConnectionType;
using embedded::proto::fieldbus::DeviceNetMessageGroup;
using embedded::proto::fieldbus::FieldbusError;
using embedded::proto::fieldbus::MacIdClaim;
using embedded::proto::fieldbus::MacIdState;
using embedded::proto::fieldbus::kCipPathAttribute8;
using embedded::proto::fieldbus::kCipPathClass16;
using embedded::proto::fieldbus::kCipPathInstance16;
using embedded::proto::fieldbus::kCipServiceSetAttributeSingle;
using embedded::proto::fieldbus::kCipServiceGetAttributesAll;
using embedded::proto::fieldbus::kDeviceNetGroup1PollResponse;
using embedded::proto::fieldbus::kDeviceNetGroup2DuplicateMacCheck;
using embedded::proto::fieldbus::kDeviceNetGroup3UnconnectedRequest;
using embedded::proto::fieldbus::kDeviceNetMaxMacId;
using embedded::proto::fieldbus::kMaxCipEncodedSize;
using embedded::proto::fieldbus::kMaxCipFragments;
using embedded::u8;

constexpr u8 kAdapterMac = 37u;

constexpr CipMessage parameter_write_request() {
  CipMessage request{};
  request.service = kCipServiceSetAttributeSingle;
  request.class_id = CipClassId::parameter;
  request.instance = 1u;
  request.attribute = 1u;
  return request;
}

}  // namespace

int main() {
  // --- DeviceNet identifier allocation -------------------------------------
  // Group 1: 4-bit message ID in bits 9..6, 6-bit MAC in bits 5..0. The poll
  // response is message ID 15, so MAC 5 becomes 0x3C5.
  constexpr DeviceNetCanId poll_response{
      DeviceNetMessageGroup::group1, kDeviceNetGroup1PollResponse, 5u};
  constexpr auto group1_id = poll_response.encode();
  CHECK(group1_id.has_value());
  if (group1_id.has_value()) {
    CHECK(group1_id.value() == 0x3C5u);
    const auto decoded = DeviceNetCanId::decode(group1_id.value());
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().group == DeviceNetMessageGroup::group1);
      CHECK(decoded.value().message_id == kDeviceNetGroup1PollResponse);
      CHECK(decoded.value().mac_id == 5u);
    }
  }

  // Group 2: 6-bit MAC in bits 8..3, 3-bit message ID in bits 2..0. The
  // duplicate MAC check is message ID 7, so MAC 37 becomes 0x52F.
  constexpr DeviceNetCanId duplicate_check{
      DeviceNetMessageGroup::group2, kDeviceNetGroup2DuplicateMacCheck,
      kAdapterMac};
  constexpr auto duplicate_id = duplicate_check.encode();
  CHECK(duplicate_id.has_value());
  if (duplicate_id.has_value()) {
    CHECK(duplicate_id.value() == 0x52Fu);
    const auto decoded = DeviceNetCanId::decode(0x52Fu);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().group == DeviceNetMessageGroup::group2);
      CHECK(decoded.value().message_id == kDeviceNetGroup2DuplicateMacCheck);
      CHECK(decoded.value().mac_id == kAdapterMac);
    }
  }

  // Group 3: 3-bit message ID in bits 8..6, MAC in bits 5..0. The unconnected
  // explicit request is message ID 6, so MAC 10 becomes 0x78A.
  constexpr DeviceNetCanId unconnected_request{
      DeviceNetMessageGroup::group3, kDeviceNetGroup3UnconnectedRequest, 10u};
  constexpr auto group3_id = unconnected_request.encode();
  CHECK(group3_id.has_value());
  if (group3_id.has_value()) {
    CHECK(group3_id.value() == 0x78Au);
  }

  // Group 4: 6-bit message ID in bits 5..0, no MAC field. 0x2D is the
  // communication-fault request, so the identifier is 0x7ED.
  constexpr DeviceNetCanId comm_fault{DeviceNetMessageGroup::group4, 0x2Du, 0u};
  constexpr auto group4_id = comm_fault.encode();
  CHECK(group4_id.has_value());
  if (group4_id.has_value()) {
    CHECK(group4_id.value() == 0x7EDu);
  }

  // The window 0x7F0..0x7FF is not a DeviceNet identifier at all.
  const auto invalid = DeviceNetCanId::decode(0x7F5u);
  CHECK(!invalid.has_value());
  CHECK(invalid.error() == FieldbusError::unsupported);

  // Group 2 only has eight message IDs; ID 8 would alias Group 3.
  constexpr DeviceNetCanId out_of_group{
      DeviceNetMessageGroup::group2, 8u, 1u};
  constexpr auto out_of_group_id = out_of_group.encode();
  CHECK(!out_of_group_id.has_value());
  CHECK(out_of_group_id.error() == FieldbusError::unsupported);

  // Six bits hold MAC 63; 64 is the first invalid MAC ID.
  constexpr DeviceNetCanId last_mac{
      DeviceNetMessageGroup::group1, kDeviceNetGroup1PollResponse,
      kDeviceNetMaxMacId};
  constexpr auto last_mac_id = last_mac.encode();
  CHECK(last_mac_id.has_value());
  if (last_mac_id.has_value()) {
    CHECK(last_mac_id.value() == 0x3FFu);
  }
  constexpr DeviceNetCanId too_high{
      DeviceNetMessageGroup::group1, kDeviceNetGroup1PollResponse, 64u};
  constexpr auto too_high_id = too_high.encode();
  CHECK(!too_high_id.has_value());
  CHECK(too_high_id.error() == FieldbusError::invalid_mac);

  // The first 13 bits lose at most two stuff bits from TSEG1. The derived
  // limits are 530 m, 255 m and 117 m; the standard rounds them down to
  // 500 m, 250 m and 100 m.
  constexpr DeviceNetBusBudget bus_125{};
  CHECK(bus_125.time_quantum_ns() == 500u);
  CHECK(bus_125.propagation_window_ns() == 5'500u);
  CHECK(bus_125.max_trunk_length_m() == 530u);
  constexpr DeviceNetBusBudget bus_250{250'000u};
  CHECK(bus_250.max_trunk_length_m() == 255u);
  constexpr DeviceNetBusBudget bus_500{500'000u};
  CHECK(bus_500.max_trunk_length_m() == 117u);

  // The four connection flavours share the scanner's Group 2 command IDs but
  // select different adapter responses.
  constexpr auto explicit_ids = DeviceNetCip::connection_ids(
      DeviceNetConnectionType::explicit_message, 0u, kAdapterMac);
  CHECK(explicit_ids.has_value());
  if (explicit_ids.has_value()) {
    CHECK(explicit_ids.value().command_id == 0x404u);
    CHECK(explicit_ids.value().response_id == 0x52Bu);
  }
  constexpr auto polled_ids = DeviceNetCip::connection_ids(
      DeviceNetConnectionType::polled_io, 0u, 5u);
  CHECK(polled_ids.has_value());
  if (polled_ids.has_value()) {
    CHECK(polled_ids.value().command_id == 0x405u);
    CHECK(polled_ids.value().response_id == 0x3C5u);
  }
  constexpr auto cyclic_ids = DeviceNetCip::connection_ids(
      DeviceNetConnectionType::cyclic_io, 0u, 5u);
  CHECK(cyclic_ids.has_value());
  if (cyclic_ids.has_value()) {
    CHECK(cyclic_ids.value().command_id == 0x405u);
    CHECK(cyclic_ids.value().response_id == 0x345u);
  }
  constexpr auto cos_ids = DeviceNetCip::connection_ids(
      DeviceNetConnectionType::change_of_state_io, 0u, 5u);
  CHECK(cos_ids.has_value());
  if (cos_ids.has_value()) {
    CHECK(cos_ids.value().command_id == 0x405u);
    CHECK(cos_ids.value().response_id == 0x345u);
  }

  // --- Duplicate MAC ID claim ----------------------------------------------
  MacIdClaim claim{};
  CHECK(claim.state() == MacIdState::idle);
  const auto first_claim = claim.claim(kAdapterMac);
  CHECK(first_claim.has_value());
  CHECK(claim.state() == MacIdState::checking);
  CHECK(claim.candidate() == kAdapterMac);
  const auto confirmed = claim.confirm();
  CHECK(confirmed.has_value());
  CHECK(claim.state() == MacIdState::claimed);
  CHECK(claim.contains(kAdapterMac));
  CHECK(claim.station_count() == 1u);

  // A second scanner that claims the same MAC ID is refused and recorded as
  // a duplicate; its I/O connection must never open.
  const auto collision = claim.claim(kAdapterMac);
  CHECK(!collision.has_value());
  CHECK(collision.error() == FieldbusError::duplicate_mac);
  CHECK(claim.state() == MacIdState::duplicate);

  // A duplicate that answers during the check window is caught too.
  MacIdClaim checking{};
  CHECK(checking.claim(10u).has_value());
  const auto same_window = checking.claim(10u);
  CHECK(!same_window.has_value());
  CHECK(same_window.error() == FieldbusError::duplicate_mac);
  CHECK(checking.state() == MacIdState::duplicate);

  const auto bad_mac = claim.claim(64u);
  CHECK(!bad_mac.has_value());
  CHECK(bad_mac.error() == FieldbusError::invalid_mac);

  // --- CIP explicit message ------------------------------------------------
  CipMessage request = parameter_write_request();
  const std::array<u8, 2> parameter_value{0x2Au, 0x00u};
  CHECK(request.set_payload(std::span<const u8>{parameter_value.data(), 2u})
            .has_value());
  CHECK(request.encoded_size() == 12u);

  std::array<u8, kMaxCipEncodedSize> wire{};
  const auto encoded = request.encode(wire);
  CHECK(encoded.has_value());
  if (encoded.has_value()) {
    CHECK(encoded.value() == 12u);
    CHECK(wire[0] == kCipServiceSetAttributeSingle);
    CHECK(wire[1] == 4u);  // eight path bytes = four 16-bit words
    CHECK(wire[2] == kCipPathClass16);
    CHECK(wire[3] == 0x0Fu);
    CHECK(wire[4] == 0x00u);
    CHECK(wire[5] == kCipPathInstance16);
    CHECK(wire[6] == 0x01u);
    CHECK(wire[7] == 0x00u);
    CHECK(wire[8] == kCipPathAttribute8);
    CHECK(wire[9] == 0x01u);
    CHECK(wire[10] == 0x2Au);
    CHECK(wire[11] == 0x00u);

    const auto decoded = CipMessage::decode(
        std::span<const u8>{wire.data(), encoded.value()});
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().service == kCipServiceSetAttributeSingle);
      CHECK(decoded.value().class_id == CipClassId::parameter);
      CHECK(decoded.value().instance == 1u);
      CHECK(decoded.value().attribute == 1u);
      CHECK(decoded.value().payload_size == 2u);
      CHECK(decoded.value().payload[0] == 0x2Au);
      CHECK(decoded.value().payload[1] == 0x00u);
    }
  }

  // A response bit is not a request, and a one-byte frame cannot be decoded.
  CipMessage response = parameter_write_request();
  response.service = static_cast<u8>(kCipServiceSetAttributeSingle | 0x80u);
  const auto response_encoded = response.encode(wire);
  CHECK(!response_encoded.has_value());
  CHECK(response_encoded.error() == FieldbusError::bad_service);
  const std::array<u8, 1> short_frame{0x0Eu};
  const auto short_decoded = CipMessage::decode(
      std::span<const u8>{short_frame.data(), short_frame.size()});
  CHECK(!short_decoded.has_value());
  CHECK(short_decoded.error() == FieldbusError::bad_length);

  // An attribute is eight bits; 0x100 cannot be represented in the path.
  CipMessage wide_attribute = parameter_write_request();
  wide_attribute.attribute = 0x100u;
  const auto wide_encoded = wide_attribute.encode(wire);
  CHECK(!wide_encoded.has_value());
  CHECK(wide_encoded.error() == FieldbusError::unsupported);

  // --- Fragmentation -------------------------------------------------------
  CipMessage large{};
  large.service = kCipServiceGetAttributesAll;
  large.class_id = CipClassId::assembly;
  large.instance = 99u;
  std::array<u8, 20> large_payload{};
  for (embedded::usize index = 0u; index < large_payload.size(); ++index) {
    large_payload[index] = static_cast<u8>(0x40u + index);
  }
  CHECK(large.set_payload(
                std::span<const u8>{large_payload.data(), large_payload.size()})
            .has_value());
  CHECK(large.encoded_size() == 28u);

  std::array<CipFragment, kMaxCipFragments> fragments{};
  const auto fragment_count = large.fragment(fragments);
  CHECK(fragment_count.has_value());
  if (fragment_count.has_value()) {
    CHECK(fragment_count.value() == 5u);  // ceil(28 / 6)

    std::array<CipFragmentFrame, kMaxCipFragments> frames{};
    for (embedded::usize index = 0u; index < fragment_count.value(); ++index) {
      const auto frame = fragments[index].encode();
      CHECK(frame.has_value());
      if (frame.has_value()) {
        frames[index] = frame.value();
      }
    }
    CHECK(frames[0].size == 7u);
    CHECK(frames[0].bytes[0] == 0x00u);  // first fragment, counter 0
    CHECK(frames[4].bytes[0] == 0x84u);  // last fragment, counter 4

    std::array<CipFragment, kMaxCipFragments> received{};
    for (embedded::usize index = 0u; index < fragment_count.value(); ++index) {
      const auto frame = CipFragment::decode(std::span<const u8>{
          frames[index].bytes.data(), frames[index].size});
      CHECK(frame.has_value());
      if (frame.has_value()) {
        received[index] = frame.value();
      }
    }
    const auto reassembled = CipMessage::reassemble(std::span<const CipFragment>{
        received.data(), fragment_count.value()});
    CHECK(reassembled.has_value());
    if (reassembled.has_value()) {
      CHECK(reassembled.value().service == kCipServiceGetAttributesAll);
      CHECK(reassembled.value().class_id == CipClassId::assembly);
      CHECK(reassembled.value().instance == 99u);
      CHECK(reassembled.value().payload_size == large_payload.size());
      bool payload_matches = true;
      for (embedded::usize index = 0u; index < large_payload.size(); ++index) {
        if (reassembled.value().payload[index] != large_payload[index]) {
          payload_matches = false;
        }
      }
      CHECK(payload_matches);
    }

    // A reordered or truncated fragment sequence is rejected, never silently
    // accepted with the wrong bytes.
    std::array<CipFragment, kMaxCipFragments> reordered = received;
    const CipFragment saved = reordered[1];
    reordered[1] = reordered[2];
    reordered[2] = saved;
    const auto out_of_order = CipMessage::reassemble(
        std::span<const CipFragment>{reordered.data(), fragment_count.value()});
    CHECK(!out_of_order.has_value());
    CHECK(out_of_order.error() == FieldbusError::fragment_error);

    const auto truncated = CipMessage::reassemble(
        std::span<const CipFragment>{received.data(),
                                     fragment_count.value() - 1u});
    CHECK(!truncated.has_value());
    CHECK(truncated.error() == FieldbusError::fragment_error);
  }

  // --- Connections and the four-EPR watchdog -------------------------------
  DeviceNetCip scanner{};
  CHECK(scanner.open_count() == 0u);
  const auto explicit_connection =
      scanner.open_connection(DeviceNetConnectionType::explicit_message,
                              0u, kAdapterMac, 1'000u, 0u);
  CHECK(explicit_connection.has_value());
  CHECK(scanner.open_count() == 1u);
  if (explicit_connection.has_value()) {
    const auto* connection = scanner.connection(explicit_connection.value());
    CHECK(connection != nullptr);
    if (connection != nullptr) {
      CHECK(connection->command_id == 0x404u);   // Group 2, msg 4, scanner 0
      CHECK(connection->response_id == 0x52Bu);  // Group 2, msg 3, adapter 37
    }

    // A 1000 us EPR expires four EPRs, 4000 us, after the last accepted
    // frame. Exactly at the limit the request is still admitted.
    const auto at_limit =
        scanner.service(explicit_connection.value(), request, 4'000u);
    CHECK(at_limit.has_value());
    CHECK(scanner.is_open(explicit_connection.value()));

    const auto closed =
        scanner.close_connection(explicit_connection.value());
    CHECK(closed.has_value());
    CHECK(!scanner.is_open(explicit_connection.value()));
    CHECK(scanner.open_count() == 0u);
    const auto double_close =
        scanner.close_connection(explicit_connection.value());
    CHECK(!double_close.has_value());
    CHECK(double_close.error() == FieldbusError::connection_closed);
  }

  // One microsecond past the limit the connection is torn down. A fresh
  // connection is used so the first service does not refresh the timer.
  DeviceNetCip late_scanner{};
  const auto late_connection =
      late_scanner.open_connection(DeviceNetConnectionType::explicit_message,
                                   0u, 36u, 1'000u, 0u);
  CHECK(late_connection.has_value());
  if (late_connection.has_value()) {
    const auto too_late =
        late_scanner.service(late_connection.value(), request, 4'001u);
    CHECK(!too_late.has_value());
    CHECK(too_late.error() == FieldbusError::epr_timeout);
    CHECK(!late_scanner.is_open(late_connection.value()));
    const auto after_timeout =
        late_scanner.service(late_connection.value(), request, 4'001u);
    CHECK(!after_timeout.has_value());
    CHECK(after_timeout.error() == FieldbusError::connection_closed);
  }

  // I/O connections carry no CIP service request; receive() is their
  // watchdog. A polled connection maps to Group 2 message ID 5 in the
  // scanner's direction and Group 1 message ID 15 in the adapter's.
  const auto polled =
      scanner.open_connection(DeviceNetConnectionType::polled_io, 0u, 5u,
                              2'000u, 0u, 0u);
  CHECK(polled.has_value());
  if (polled.has_value()) {
    const auto* connection = scanner.connection(polled.value());
    CHECK(connection != nullptr);
    if (connection != nullptr) {
      CHECK(connection->command_id == 0x405u);
      CHECK(connection->response_id == 0x3C5u);
    }
    const auto wrong_service = scanner.service(polled.value(), request, 0u);
    CHECK(!wrong_service.has_value());
    CHECK(wrong_service.error() == FieldbusError::unsupported);

    const auto receive = scanner.receive(polled.value(), 7'000u);
    CHECK(receive.has_value());
    const auto expired = scanner.receive(polled.value(), 15'001u);
    CHECK(!expired.has_value());
    CHECK(expired.error() == FieldbusError::epr_timeout);
  }

  // The negotiated fragment capacity is an admission limit: zero refuses a
  // message that spans two frames, two accepts it.
  DeviceNetCip fragment_scanner{};
  const auto no_fragments = fragment_scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 0u, 20u, 1'000u, 0u, 0u);
  CHECK(no_fragments.has_value());
  if (no_fragments.has_value()) {
    const auto rejected =
        fragment_scanner.service(no_fragments.value(), request, 0u);
    CHECK(!rejected.has_value());
    CHECK(rejected.error() == FieldbusError::fragment_error);
  }

  const auto two_fragments = fragment_scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 0u, 21u, 1'000u, 0u, 2u);
  CHECK(two_fragments.has_value());
  if (two_fragments.has_value()) {
    const auto admitted =
        fragment_scanner.service(two_fragments.value(), request, 0u);
    CHECK(admitted.has_value());
    const auto* connection =
        fragment_scanner.connection(two_fragments.value());
    CHECK(connection != nullptr);
    if (connection != nullptr) {
      CHECK(connection->last_fragment_count == 2u);
    }
  }

  // Invalid MAC, EPR and capacity values are refused before a slot is
  // consumed.
  const auto bad_connection_mac = scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 0u, 64u, 1'000u, 0u);
  CHECK(!bad_connection_mac.has_value());
  CHECK(bad_connection_mac.error() == FieldbusError::invalid_mac);
  const auto bad_scanner_mac = scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 64u, 22u, 1'000u, 0u);
  CHECK(!bad_scanner_mac.has_value());
  CHECK(bad_scanner_mac.error() == FieldbusError::invalid_mac);
  const auto bad_connection_epr = scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 0u, 22u, 0u, 0u);
  CHECK(!bad_connection_epr.has_value());
  CHECK(bad_connection_epr.error() == FieldbusError::bad_length);
  const auto bad_capacity = scanner.open_connection(
      DeviceNetConnectionType::explicit_message, 0u, 22u, 1'000u, 0u, 65u);
  CHECK(!bad_capacity.has_value());
  CHECK(bad_capacity.error() == FieldbusError::fragment_error);

  return embedded::test::finish("test_ch24");
}