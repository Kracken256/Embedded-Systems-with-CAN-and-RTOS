#include "auto_net/ch34_someip_doip.hpp"

#include <array>
#include <span>

#include "test_support.hpp"

namespace {

using embedded::i32;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;
using embedded::proto::auto_net::AutoNetError;
using embedded::proto::auto_net::DoIpActivationCode;
using embedded::proto::auto_net::DoIpActivationRequest;
using embedded::proto::auto_net::DoIpEngine;
using embedded::proto::auto_net::DoIpHeader;
using embedded::proto::auto_net::DoIpLatencyBudget;
using embedded::proto::auto_net::DoIpPayloadType;
using embedded::proto::auto_net::DoIpState;
using embedded::proto::auto_net::Pam3Channel;
using embedded::proto::auto_net::Pam3Echo;
using embedded::proto::auto_net::SomeIpHeader;
using embedded::proto::auto_net::SomeIpMessageType;
using embedded::proto::auto_net::SomeIpSdEntry;
using embedded::proto::auto_net::SomeIpSdEntryType;
using embedded::proto::auto_net::SomeIpSdTable;
using embedded::proto::auto_net::SomeIpSdTiming;
using embedded::proto::auto_net::SomeIpWriter;

constexpr usize kRpcPayload = 30u;

[[nodiscard]] SomeIpHeader make_header(const u16 service_id,
                                       const u16 method_id,
                                       const u32 payload_bytes) noexcept {
  SomeIpHeader header{};
  header.service_id = service_id;
  header.method_id = method_id;
  header.length = static_cast<u32>(embedded::proto::auto_net::kSomeIpMinLength) +
                  payload_bytes;
  header.client_id = 0x0100u;
  header.session_id = 0x0001u;
  header.protocol_version = 1u;
  header.interface_version = 1u;
  header.message_type = SomeIpMessageType::request;
  header.return_code = 0u;
  return header;
}

}  // namespace

int main() {
  // -----------------------------------------------------------------------
  //  SOME/IP header round-trip over a complete datagram.
  // -----------------------------------------------------------------------
  const SomeIpHeader header = make_header(0x1234u, 0x0001u, kRpcPayload);
  CHECK(header.message_id() == 0x12340001u);
  CHECK(header.request_id() == 0x01000001u);
  CHECK(header.payload_length() == kRpcPayload);

  std::array<u8, 16u + kRpcPayload> datagram{};
  const auto encoded = header.encode();
  CHECK(encoded.has_value());
  if (encoded.has_value()) {
    for (usize i = 0u; i < encoded.value().size(); ++i) {
      datagram[i] = encoded.value()[i];
    }
  }
  for (usize i = 0u; i < kRpcPayload; ++i) {
    datagram[16u + i] = static_cast<u8>(i);
  }

  const auto decoded = SomeIpHeader::decode(datagram);
  CHECK(decoded.has_value());
  if (decoded.has_value()) {
    CHECK(decoded.value().service_id == 0x1234u);
    CHECK(decoded.value().method_id == 0x0001u);
    CHECK(decoded.value().length == 8u + kRpcPayload);
    CHECK(decoded.value().client_id == 0x0100u);
    CHECK(decoded.value().session_id == 0x0001u);
    CHECK(decoded.value().protocol_version == 1u);
    CHECK(decoded.value().interface_version == 1u);
    CHECK(decoded.value().message_type == SomeIpMessageType::request);
    CHECK(decoded.value().return_code == 0u);
    CHECK(decoded.value().payload_length() == kRpcPayload);
  }

  // The second service ID proves nothing is hard-coded to 0x1234.
  const SomeIpHeader second_header =
      make_header(0x5678u, 0x0042u, kRpcPayload);
  std::array<u8, 16u + kRpcPayload> second_datagram{};
  const auto second_encoded = second_header.encode();
  CHECK(second_encoded.has_value());
  if (second_encoded.has_value()) {
    for (usize i = 0u; i < second_encoded.value().size(); ++i) {
      second_datagram[i] = second_encoded.value()[i];
    }
  }
  for (usize i = 0u; i < kRpcPayload; ++i) {
    second_datagram[16u + i] = static_cast<u8>(0xA0u + i);
  }
  const auto second_decoded = SomeIpHeader::decode(second_datagram);
  CHECK(second_decoded.has_value());
  if (second_decoded.has_value()) {
    CHECK(second_decoded.value().message_id() == 0x56780042u);
  }

  // -----------------------------------------------------------------------
  //  Rejected SOME/IP headers: length, version, and message type.
  // -----------------------------------------------------------------------
  auto bad_length = datagram;
  bad_length[7] = static_cast<u8>(bad_length[7] + 1u);
  const auto length_result = SomeIpHeader::decode(bad_length);
  CHECK(!length_result.has_value());
  if (!length_result.has_value()) {
    CHECK(length_result.error() == AutoNetError::bad_length);
  }

  auto bad_version = datagram;
  bad_version[12] = 0x02u;
  const auto version_result = SomeIpHeader::decode(bad_version);
  CHECK(!version_result.has_value());
  if (!version_result.has_value()) {
    CHECK(version_result.error() == AutoNetError::bad_version);
  }

  auto bad_type = datagram;
  bad_type[14] = 0x03u;
  const auto type_result = SomeIpHeader::decode(bad_type);
  CHECK(!type_result.has_value());
  if (!type_result.has_value()) {
    CHECK(type_result.error() == AutoNetError::bad_message_type);
  }

  const auto short_result = SomeIpHeader::decode(
      std::span<const u8>(datagram).first(15u));
  CHECK(!short_result.has_value());
  if (!short_result.has_value()) {
    CHECK(short_result.error() == AutoNetError::bad_length);
  }

  SomeIpHeader zero_length{};
  zero_length.length = 4u;
  const auto zero_result = zero_length.encode();
  CHECK(!zero_result.has_value());
  if (!zero_result.has_value()) {
    CHECK(zero_result.error() == AutoNetError::bad_length);
  }

  // -----------------------------------------------------------------------
  //  SOME/IP payload serialization: u16, alignment, u32, string.
  //  speed = 250, pad 2, odometer = 0x00012345, VIN string.
  // -----------------------------------------------------------------------
  std::array<u8, 64> rpc{};
  SomeIpWriter writer{rpc};
  CHECK(writer.put_u16(250u).has_value());
  CHECK(writer.align(4u).has_value());
  CHECK(writer.put_u32(0x00012345u).has_value());
  constexpr char kVin[] = "1HGCM82633A004352";
  CHECK(writer.put_string(std::span<const char>(kVin, 17u)).has_value());
  CHECK(writer.size() == kRpcPayload);
  const auto payload = writer.bytes();
  CHECK(payload.size() == kRpcPayload);
  CHECK(payload[0] == 0x00u);
  CHECK(payload[1] == 0xFAu);
  CHECK(payload[2] == 0x00u);
  CHECK(payload[3] == 0x00u);
  CHECK(payload[4] == 0x00u);
  CHECK(payload[5] == 0x01u);
  CHECK(payload[6] == 0x23u);
  CHECK(payload[7] == 0x45u);
  CHECK(payload[8] == 0x00u);
  CHECK(payload[9] == 0x00u);
  CHECK(payload[10] == 0x00u);
  CHECK(payload[11] == 0x12u);
  CHECK(payload[12] == static_cast<u8>('1'));
  CHECK(payload[29] == 0x00u);

  // The header length must equal the serialized payload plus eight.
  SomeIpHeader rpc_header = make_header(0x1234u, 0x0001u, kRpcPayload);
  CHECK(rpc_header.length == writer.size() + 8u);

  std::array<u8, 2> tiny{};
  SomeIpWriter small{tiny};
  const auto overflow = small.put_u32(1u);
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == AutoNetError::bad_length);
  }
  const auto bad_alignment = writer.align(3u);
  CHECK(!bad_alignment.has_value());
  if (!bad_alignment.has_value()) {
    CHECK(bad_alignment.error() == AutoNetError::bad_length);
  }

  // -----------------------------------------------------------------------
  //  SOME/IP-SD entry round-trip and TTL boundary.
  // -----------------------------------------------------------------------
  SomeIpSdEntry offer{};
  offer.type = SomeIpSdEntryType::offer_service;
  offer.service_id = 0x1234u;
  offer.instance_id = 0x0001u;
  offer.major_version = 1u;
  offer.minor_version = 0u;
  offer.ttl = 3u;
  const auto entry_bytes = offer.encode();
  CHECK(entry_bytes.has_value());
  if (entry_bytes.has_value()) {
    CHECK(entry_bytes.value()[0] == 0x01u);
    CHECK(entry_bytes.value()[9] == 0x00u);
    CHECK(entry_bytes.value()[10] == 0x00u);
    CHECK(entry_bytes.value()[11] == 0x03u);
    const auto entry_decoded = SomeIpSdEntry::decode(entry_bytes.value());
    CHECK(entry_decoded.has_value());
    if (entry_decoded.has_value()) {
      CHECK(entry_decoded.value().service_id == 0x1234u);
      CHECK(entry_decoded.value().instance_id == 0x0001u);
      CHECK(entry_decoded.value().major_version == 1u);
      CHECK(entry_decoded.value().ttl == 3u);
    }
  }

  SomeIpSdEntry max_ttl = offer;
  max_ttl.ttl = embedded::proto::auto_net::kSomeIpSdMaxTtl;
  CHECK(max_ttl.encode().has_value());
  SomeIpSdEntry over_ttl = offer;
  over_ttl.ttl = embedded::proto::auto_net::kSomeIpSdMaxTtl + 1u;
  const auto over_result = over_ttl.encode();
  CHECK(!over_result.has_value());
  if (!over_result.has_value()) {
    CHECK(over_result.error() == AutoNetError::sd_ttl);
  }

  SomeIpSdTable<4> table{};
  const auto first_offer = table.offer(offer);
  CHECK(first_offer.has_value());
  if (first_offer.has_value()) {
    CHECK(first_offer.value() == 0u);
  }
  SomeIpSdEntry second_offer{};
  second_offer.service_id = 0x5678u;
  second_offer.instance_id = 0x0001u;
  second_offer.major_version = 2u;
  second_offer.ttl = 5u;
  CHECK(table.offer(second_offer).has_value());
  CHECK(table.size() == 2u);
  CHECK(table.find(0x1234u, 0x0001u).has_value());
  const auto second_found = table.find(0x5678u, 0x0001u);
  CHECK(second_found.has_value());
  if (second_found.has_value()) {
    CHECK(second_found.value().major_version == 2u);
    CHECK(second_found.value().ttl == 5u);
  }
  const auto missing = table.find(0x9999u, 0x0001u);
  CHECK(!missing.has_value());
  if (!missing.has_value()) {
    CHECK(missing.error() == AutoNetError::sd_entry);
  }

  SomeIpSdEntry find_query{};
  find_query.type = SomeIpSdEntryType::find_service;
  find_query.service_id = 0xFFFFu;
  find_query.instance_id = 0xFFFFu;
  const auto first_match = table.handle_find(find_query);
  CHECK(first_match.has_value());
  if (first_match.has_value()) {
    CHECK(first_match.value().service_id == 0x1234u);
  }
  find_query.service_id = 0x5678u;
  find_query.instance_id = 0x0001u;
  const auto second_match = table.handle_find(find_query);
  CHECK(second_match.has_value());
  if (second_match.has_value()) {
    CHECK(second_match.value().major_version == 2u);
  }
  SomeIpSdEntry bad_query = offer;
  const auto bad_find = table.handle_find(bad_query);
  CHECK(!bad_find.has_value());
  if (!bad_find.has_value()) {
    CHECK(bad_find.error() == AutoNetError::sd_entry);
  }

  offer.ttl = 10u;
  CHECK(table.offer(offer).has_value());
  CHECK(table.size() == 2u);
  SomeIpSdEntry stop_offer = offer;
  stop_offer.ttl = 0u;
  const auto stopped = table.offer(stop_offer);
  CHECK(!stopped.has_value());
  if (!stopped.has_value()) {
    CHECK(stopped.error() == AutoNetError::sd_ttl);
  }

  SomeIpSdTable<1> one_slot{};
  CHECK(one_slot.offer(offer).has_value());
  const auto full = one_slot.offer(second_offer);
  CHECK(!full.has_value());
  if (!full.has_value()) {
    CHECK(full.error() == AutoNetError::sd_entry);
  }

  // -----------------------------------------------------------------------
  //  SOME/IP-SD initial wait and repetition schedule.
  // -----------------------------------------------------------------------
  const SomeIpSdTiming timing{};
  CHECK(timing.repetition_delay_ms(0u) == 30u);
  CHECK(timing.repetition_delay_ms(1u) == 60u);
  CHECK(timing.repetition_delay_ms(2u) == 120u);
  CHECK(timing.repetition_phase_ms() == 210u);
  CHECK(timing.time_to_main_phase_ms() == 310u);
  CHECK(timing.repetition_delay_ms(10u) == 2400u);
  CHECK(timing.initial_delay_ms(0u) == 10u);
  CHECK(timing.initial_delay_ms(90u) == 100u);
  CHECK(timing.check() == AutoNetError::none);

  // -----------------------------------------------------------------------
  //  DoIP header round-trip and version complement.
  // -----------------------------------------------------------------------
  DoIpHeader doip{};
  doip.protocol_version = 0x03u;
  doip.inverse_version = 0xFCu;
  doip.payload_type =
      static_cast<u16>(DoIpPayloadType::diagnostic_message);
  doip.payload_length = 8u;

  std::array<u8, 16> doip_datagram{};
  const auto doip_encoded = doip.encode();
  CHECK(doip_encoded.has_value());
  if (doip_encoded.has_value()) {
    for (usize i = 0u; i < doip_encoded.value().size(); ++i) {
      doip_datagram[i] = doip_encoded.value()[i];
    }
  }
  doip_datagram[8] = 0x0Eu;
  doip_datagram[9] = 0x00u;
  doip_datagram[10] = 0x10u;
  doip_datagram[11] = 0x01u;
  doip_datagram[12] = 0x22u;
  doip_datagram[13] = 0xF1u;
  doip_datagram[14] = 0x90u;
  doip_datagram[15] = 0x00u;

  const auto doip_decoded = DoIpHeader::decode(doip_datagram);
  CHECK(doip_decoded.has_value());
  if (doip_decoded.has_value()) {
    CHECK(doip_decoded.value().protocol_version == 0x03u);
    CHECK(doip_decoded.value().inverse_version == 0xFCu);
    CHECK(doip_decoded.value().payload_length == 8u);
    CHECK(doip_decoded.value().payload_type == 0x8001u);
  }

  auto bad_complement = doip_datagram;
  bad_complement[1] = 0x00u;
  const auto complement_result = DoIpHeader::decode(bad_complement);
  CHECK(!complement_result.has_value());
  if (!complement_result.has_value()) {
    CHECK(complement_result.error() == AutoNetError::doip_version);
  }

  auto bad_doip_length = doip_datagram;
  bad_doip_length[7] = 0x09u;
  const auto doip_length_result = DoIpHeader::decode(bad_doip_length);
  CHECK(!doip_length_result.has_value());
  if (!doip_length_result.has_value()) {
    CHECK(doip_length_result.error() == AutoNetError::bad_length);
  }

  // -----------------------------------------------------------------------
  //  DoIP routing activation: happy path, denied tester, invalid address.
  // -----------------------------------------------------------------------
  DoIpEngine<4> engine{};
  CHECK(engine.state() == DoIpState::closed);
  CHECK(engine.add_route(0x0E00u, 0x1001u).has_value());
  CHECK(engine.route_count() == 1u);
  const auto invalid_route = engine.add_route(0x0E01u, 0x0E02u);
  CHECK(!invalid_route.has_value());
  if (!invalid_route.has_value()) {
    CHECK(invalid_route.error() == AutoNetError::doip_route);
  }

  DoIpActivationRequest request{};
  request.source_address = 0x0E00u;
  request.activation_type =
      embedded::proto::auto_net::kDoIpActivationDefault;
  const auto response = engine.activate(request);
  CHECK(response.has_value());
  if (response.has_value()) {
    CHECK(response.value().response_code == DoIpActivationCode::accepted);
    CHECK(response.value().tester_address == 0x0E00u);
    CHECK(response.value().entity_address == 0x1001u);
  }
  CHECK(engine.state() == DoIpState::activated);
  CHECK(engine.active_tester() == 0x0E00u);
  CHECK(engine.active_target() == 0x1001u);

  const auto duplicate = engine.activate(request);
  CHECK(!duplicate.has_value());
  if (!duplicate.has_value()) {
    CHECK(duplicate.error() == AutoNetError::doip_activation);
  }

  DoIpEngine<4> denied_engine{};
  CHECK(denied_engine.add_route(0x0E00u, 0x1001u).has_value());
  DoIpActivationRequest unknown_tester{};
  unknown_tester.source_address = 0x0E80u;
  const auto denied = denied_engine.activate(unknown_tester);
  CHECK(!denied.has_value());
  if (!denied.has_value()) {
    CHECK(denied.error() == AutoNetError::doip_activation);
  }
  CHECK(denied_engine.state() == DoIpState::closed);

  DoIpActivationRequest ecu_address{};
  ecu_address.source_address = 0x1001u;
  const auto wrong_range = denied_engine.activate(ecu_address);
  CHECK(!wrong_range.has_value());
  if (!wrong_range.has_value()) {
    CHECK(wrong_range.error() == AutoNetError::doip_route);
  }

  DoIpActivationRequest bad_activation_type{};
  bad_activation_type.source_address = 0x0E00u;
  bad_activation_type.activation_type = 0x55u;
  const auto bad_activation = denied_engine.activate(bad_activation_type);
  CHECK(!bad_activation.has_value());
  if (!bad_activation.has_value()) {
    CHECK(bad_activation.error() == AutoNetError::doip_activation);
  }
  CHECK(denied_engine.state() == DoIpState::fault);
  denied_engine.reset();
  CHECK(denied_engine.state() == DoIpState::closed);

  // -----------------------------------------------------------------------
  //  Diagnostic routing inside the activated socket.
  // -----------------------------------------------------------------------
  const std::array<u8, 8> diagnostic{0x0Eu, 0x00u, 0x10u, 0x01u,
                                     0x22u, 0xF1u, 0x90u, 0x00u};
  DoIpHeader diagnostic_header{};
  diagnostic_header.protocol_version = 0x03u;
  diagnostic_header.inverse_version = 0xFCu;
  diagnostic_header.payload_type =
      static_cast<u16>(DoIpPayloadType::diagnostic_message);
  diagnostic_header.payload_length = static_cast<u32>(diagnostic.size());

  const auto routed = engine.route(diagnostic_header, diagnostic);
  CHECK(routed.has_value());
  if (routed.has_value()) {
    CHECK(routed.value().source_address == 0x0E00u);
    CHECK(routed.value().target_address == 0x1001u);
    CHECK(routed.value().payload_length == 4u);
  }

  auto wrong_source = diagnostic;
  wrong_source[1] = 0x01u;
  const auto source_result = engine.route(diagnostic_header, wrong_source);
  CHECK(!source_result.has_value());
  if (!source_result.has_value()) {
    CHECK(source_result.error() == AutoNetError::doip_route);
  }

  auto wrong_target = diagnostic;
  wrong_target[3] = 0x02u;
  const auto target_result = engine.route(diagnostic_header, wrong_target);
  CHECK(!target_result.has_value());
  if (!target_result.has_value()) {
    CHECK(target_result.error() == AutoNetError::doip_route);
  }

  DoIpHeader wrong_type = diagnostic_header;
  wrong_type.payload_type =
      static_cast<u16>(DoIpPayloadType::alive_check_request);
  const auto type_route = engine.route(wrong_type, diagnostic);
  CHECK(!type_route.has_value());
  if (!type_route.has_value()) {
    CHECK(type_route.error() == AutoNetError::bad_message_type);
  }

  DoIpHeader wrong_length = diagnostic_header;
  wrong_length.payload_length = 7u;
  const auto length_route = engine.route(wrong_length, diagnostic);
  CHECK(!length_route.has_value());
  if (!length_route.has_value()) {
    CHECK(length_route.error() == AutoNetError::bad_length);
  }

  DoIpEngine<4> inactive{};
  CHECK(inactive.add_route(0x0E00u, 0x1001u).has_value());
  const auto inactive_route = inactive.route(diagnostic_header, diagnostic);
  CHECK(!inactive_route.has_value());
  if (!inactive_route.has_value()) {
    CHECK(inactive_route.error() == AutoNetError::doip_activation);
  }

  // -----------------------------------------------------------------------
  //  DoIP latency arithmetic at 100 Mbit/s.
  // -----------------------------------------------------------------------
  const DoIpLatencyBudget budget{};
  CHECK(budget.frame_time_us(64u) == 6u);
  CHECK(budget.frame_time_us(0u) == 1u);
  CHECK(budget.activation_round_trip_us(11u, 13u) == 1004u);
  CHECK(budget.diagnostic_round_trip_us(64u, 64u) == 50012u);
  CHECK(budget.fits_tester_present(64u, 64u));
  CHECK(budget.tester_present_period_us() == 2'000'000u);

  // -----------------------------------------------------------------------
  //  PAM3 symbol rate: 100 Mbit/s at 3B/2T, 1 Gbit/s at an effective
  //  4/3 payload ratio (80B/81B and RS FEC overhead, 3B/2T line code).
  // -----------------------------------------------------------------------
  constexpr auto rate_100 = embedded::proto::auto_net::pam3_rate(
      100'000'000u, 3u, 2u);
  CHECK(rate_100.has_value());
  if (rate_100.has_value()) {
    CHECK(rate_100.value().baud_rate == 66'666'667u);
    CHECK(rate_100.value().symbol_period_ps == 15'000u);
    CHECK(rate_100.value().nyquist_hz() == 33'333'333u);
    CHECK(rate_100.value().bits_per_symbol_milli() == 1500u);
  }

  constexpr auto rate_1000 = embedded::proto::auto_net::pam3_rate(
      1'000'000'000u, 4u, 3u);
  CHECK(rate_1000.has_value());
  if (rate_1000.has_value()) {
    CHECK(rate_1000.value().baud_rate == 750'000'000u);
    CHECK(rate_1000.value().symbol_period_ps == 1'333u);
    CHECK(rate_1000.value().nyquist_hz() == 375'000'000u);
    CHECK(rate_1000.value().bits_per_symbol_milli() == 1333u);
  }

  const auto unsupported =
      embedded::proto::auto_net::pam3_rate(100'000'000u, 5u, 4u);
  CHECK(!unsupported.has_value());
  if (!unsupported.has_value()) {
    CHECK(unsupported.error() == AutoNetError::symbol_rate);
  }
  const auto zero_rate =
      embedded::proto::auto_net::pam3_rate(0u, 3u, 2u);
  CHECK(!zero_rate.has_value());
  if (!zero_rate.has_value()) {
    CHECK(zero_rate.error() == AutoNetError::symbol_rate);
  }

  // A harness change moves the echo by a whole symbol period even though the
  // bit rate is unchanged: 5 m is 4 symbols, 11 m is 8 symbols at 15 ns.
  const Pam3Channel bench{5u, 200'000'000u};
  const Pam3Channel vehicle{11u, 200'000'000u};
  CHECK(bench.round_trip_ns() == 50u);
  CHECK(vehicle.round_trip_ns() == 110u);
  if (rate_100.has_value()) {
    CHECK(bench.echo_symbols(rate_100.value().symbol_period_ps) == 4u);
    CHECK(vehicle.echo_symbols(rate_100.value().symbol_period_ps) == 8u);
    CHECK(vehicle.echo_symbols(rate_100.value().symbol_period_ps) >
          bench.echo_symbols(rate_100.value().symbol_period_ps));
  }

  // -----------------------------------------------------------------------
  //  PAM3 echo canceller: convergence, harness change, retraining.
  // -----------------------------------------------------------------------
  const auto made = Pam3Echo::make(8u, 64u, 4);
  CHECK(made.has_value());
  if (made.has_value()) {
    Pam3Echo echo = made.value();
    CHECK(echo.taps() == 8u);
    CHECK(echo.step_q10() == 64u);
    CHECK(echo.samples() == 0u);
    CHECK(!echo.converged());
    const auto fresh = echo.validate();
    CHECK(!fresh.has_value());
    if (!fresh.has_value()) {
      CHECK(fresh.error() == AutoNetError::echo_unconverged);
    }

    u32 state = 1u;
    i32 previous1 = 0;
    i32 previous2 = 0;
    for (u32 n = 0u; n < 4096u; ++n) {
      state = state * 1'664'525u + 1'013'904'223u;
      const i32 symbol = static_cast<i32>(state % 3u) - 1;
      const i32 echo_sample = 3 * symbol + previous1 - 2 * previous2;
      static_cast<void>(echo.train(symbol, echo_sample));
      previous2 = previous1;
      previous1 = symbol;
    }
    CHECK(echo.converged());
    CHECK(echo.samples() == 4096u);
    CHECK(echo.residual() <= 4);
    CHECK(echo.validate().has_value());

    // The harness changes from 5 m to 11 m: its echo has more taps and a
    // different gain. With a constant +1 training symbol the old filter
    // predicts 2 while the new harness returns 10, so the residual jumps.
    for (u32 n = 0u; n < 8u; ++n) {
      static_cast<void>(echo.train(1, 2));
    }
    CHECK(echo.converged());
    const i32 jump = echo.train(1, 10);
    CHECK(jump > 4);
    CHECK(!echo.converged());
    const auto stale = echo.validate();
    CHECK(!stale.has_value());
    if (!stale.has_value()) {
      CHECK(stale.error() == AutoNetError::echo_unconverged);
    }

    // Retraining on the new channel restores the residual.
    u32 second_state = 7u;
    i32 q1 = 0;
    i32 q2 = 0;
    i32 q3 = 0;
    i32 q4 = 0;
    i32 q5 = 0;
    i32 q6 = 0;
    i32 q7 = 0;
    for (u32 n = 0u; n < 4096u; ++n) {
      second_state = second_state * 1'664'525u + 1'013'904'223u;
      const i32 symbol = static_cast<i32>(second_state % 3u) - 1;
      const i32 echo_sample =
          5 * symbol - q1 + 4 * q2 + 2 * q3 - 3 * q4 + q5 + 2 * q7;
      static_cast<void>(echo.train(symbol, echo_sample));
      q7 = q6;
      q6 = q5;
      q5 = q4;
      q4 = q3;
      q3 = q2;
      q2 = q1;
      q1 = symbol;
    }
    CHECK(echo.converged());
    CHECK(echo.validate().has_value());
  }

  const auto bad_taps = Pam3Echo::make(0u, 64u, 4);
  CHECK(!bad_taps.has_value());
  if (!bad_taps.has_value()) {
    CHECK(bad_taps.error() == AutoNetError::echo_unconverged);
  }

  // The training budget scales with taps and inversely with the step.
  CHECK(Pam3Echo::convergence_symbols(32u, 64u, 40u) == 2356u);
  CHECK(Pam3Echo::convergence_symbols(64u, 64u, 40u) == 4711u);
  CHECK(Pam3Echo::convergence_symbols(32u, 32u, 40u) == 4711u);

  return embedded::test::finish("test_ch34");
}