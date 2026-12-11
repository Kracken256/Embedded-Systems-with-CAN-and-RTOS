#include "eth/ch37_protocol_gateway.hpp"

#include <array>
#include <cstddef>

#include "test_support.hpp"

namespace {

using embedded::i32;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

using embedded::proto::gateway::GatewayDescriptor;
using embedded::proto::gateway::GatewayDirection;
using embedded::proto::gateway::GatewayError;
using embedded::proto::gateway::GatewayFilter;
using embedded::proto::gateway::GatewayMatrix;
using embedded::proto::gateway::GatewayProtocol;
using embedded::proto::gateway::GatewayState;
using embedded::proto::gateway::GwTwinFreshness;
using embedded::proto::gateway::LatencyBudget;
using embedded::proto::gateway::ProtocolGateway;
using embedded::proto::gateway::gw_md1_wait_us;
using embedded::proto::gateway::gw_mm1n_loss_ppb;
using embedded::proto::gateway::gw_wire_time_us;
using embedded::proto::gateway::kGwFrameBytes;

constexpr u8 kCanPort = 0u;
constexpr u8 kEcatPort = 1u;
constexpr u8 kOpcPort = 2u;
constexpr u8 kModbusPort = 3u;

// The descriptor layout is part of the chapter's contract: four 32-bit words,
// no padding, fields at the offsets the bit table prints.
static_assert(sizeof(GatewayDescriptor) == 16u);
static_assert(offsetof(GatewayDescriptor, timestamp_us) == 0u);
static_assert(offsetof(GatewayDescriptor, key) == 4u);
static_assert(offsetof(GatewayDescriptor, buffer_index) == 8u);
static_assert(offsetof(GatewayDescriptor, offset) == 10u);
static_assert(offsetof(GatewayDescriptor, length) == 12u);
static_assert(offsetof(GatewayDescriptor, source_port) == 14u);
static_assert(offsetof(GatewayDescriptor, protocol) == 15u);

constexpr GatewayFilter kCanToOpc{GatewayProtocol::can_fd, 0x123u, 0x7FFu,
                                  static_cast<u16>(0u),
                                  static_cast<u16>(64u)};
constexpr GatewayFilter kEcatToOpc{GatewayProtocol::ethercat, 0u, 0u,
                                   static_cast<u16>(8u),
                                   static_cast<u16>(1500u)};
constexpr GatewayFilter kCanToModbus{GatewayProtocol::can_fd, 0x200u, 0x7FFu,
                                     static_cast<u16>(0u),
                                     static_cast<u16>(64u)};

constexpr GatewayDescriptor kCanFrame{1'000u, 0x123u, static_cast<u16>(3u),
                                      static_cast<u16>(16u),
                                      static_cast<u16>(64u), kCanPort,
                                      GatewayProtocol::can_fd};

}  // namespace

int main() {
  GatewayMatrix matrix{};

  // Four ports: two ingress and two egress. The port identifiers are small
  // integers because the matrix indexes a fixed array.
  CHECK(matrix.add_port(kCanPort, GatewayProtocol::can_fd,
                        GatewayDirection::ingress, 5'000'000u)
            .has_value());
  CHECK(matrix.add_port(kEcatPort, GatewayProtocol::ethercat,
                        GatewayDirection::ingress, 100'000'000u)
            .has_value());
  CHECK(matrix.add_port(kOpcPort, GatewayProtocol::opc_ua,
                        GatewayDirection::egress, 100'000'000u)
            .has_value());
  CHECK(matrix.add_port(kModbusPort, GatewayProtocol::modbus_tcp,
                        GatewayDirection::egress, 100'000'000u)
            .has_value());
  CHECK(matrix.port_count() == 4u);

  // An identifier outside the port array is rejected at the first gate, and a
  // wildcard is not a configurable protocol.
  const auto unknown_port = matrix.add_port(
      8u, GatewayProtocol::can_fd, GatewayDirection::ingress, 5'000'000u);
  CHECK(!unknown_port.has_value());
  if (!unknown_port.has_value()) {
    CHECK(unknown_port.error() == GatewayError::bad_port);
  }
  const auto any_port = matrix.add_port(
      4u, GatewayProtocol::any, GatewayDirection::ingress, 1'000'000u);
  CHECK(!any_port.has_value());
  if (!any_port.has_value()) {
    CHECK(any_port.error() == GatewayError::unsupported_protocol);
  }

  // The valid route, then three rejection paths: an exact duplicate, the same
  // selector on a different egress, and an unknown egress port.
  CHECK(matrix.add_route(kCanPort, kOpcPort, kCanToOpc).has_value());
  const auto duplicate = matrix.add_route(kCanPort, kOpcPort, kCanToOpc);
  CHECK(!duplicate.has_value());
  if (!duplicate.has_value()) {
    CHECK(duplicate.error() == GatewayError::duplicate_route);
  }
  const auto shadow = matrix.add_route(kCanPort, kModbusPort, kCanToOpc);
  CHECK(!shadow.has_value());
  if (!shadow.has_value()) {
    CHECK(shadow.error() == GatewayError::duplicate_route);
  }
  const auto unknown_egress =
      matrix.add_route(kCanPort, 7u, kCanToOpc);
  CHECK(!unknown_egress.has_value());
  if (!unknown_egress.has_value()) {
    CHECK(unknown_egress.error() == GatewayError::bad_port);
  }

  // An ingress-only port cannot be an egress, and a filter whose protocol does
  // not agree with the ingress port is a configuration error.
  const auto wrong_direction =
      matrix.add_route(kCanPort, kEcatPort, kCanToOpc);
  CHECK(!wrong_direction.has_value());
  if (!wrong_direction.has_value()) {
    CHECK(wrong_direction.error() == GatewayError::bad_port);
  }
  const auto wrong_protocol = matrix.add_route(
      kCanPort, kOpcPort,
      GatewayFilter{GatewayProtocol::ethercat, 0u, 0u,
                    static_cast<u16>(0u), static_cast<u16>(64u)});
  CHECK(!wrong_protocol.has_value());
  if (!wrong_protocol.has_value()) {
    CHECK(wrong_protocol.error() == GatewayError::bad_port);
  }
  const auto inverted_window = matrix.add_route(
      kCanPort, kOpcPort,
      GatewayFilter{GatewayProtocol::can_fd, 0x123u, 0x7FFu,
                    static_cast<u16>(64u), static_cast<u16>(8u)});
  CHECK(!inverted_window.has_value());
  if (!inverted_window.has_value()) {
    CHECK(inverted_window.error() == GatewayError::descriptor_invalid);
  }

  CHECK(matrix.add_route(kEcatPort, kOpcPort, kEcatToOpc).has_value());
  CHECK(matrix.add_route(kCanPort, kModbusPort, kCanToModbus).has_value());
  CHECK(matrix.route_count() == 3u);

  // The CAN FD frame matches the first route and pays 64 bytes at 5 Mbit/s
  // plus the CAN FD framing and arbitration constant: 153 us on the ingress
  // wire, but the egress route is OPC UA, so the forwarding wire time is 11 us.
  const auto can_route = matrix.route(kCanFrame);
  CHECK(can_route.has_value());
  if (can_route.has_value()) {
    CHECK(can_route.value().ingress_port == kCanPort);
    CHECK(can_route.value().egress_port == kOpcPort);
    CHECK(can_route.value().ingress_protocol == GatewayProtocol::can_fd);
    CHECK(can_route.value().egress_protocol == GatewayProtocol::opc_ua);
    CHECK(can_route.value().wire_time_us == 11u);
  }

  // The filter is part of the route. A key that differs outside the mask and a
  // length outside the EtherCAT window both fall through to route_not_found.
  GatewayDescriptor wrong_key = kCanFrame;
  wrong_key.key = 0x124u;
  const auto key_miss = matrix.route(wrong_key);
  CHECK(!key_miss.has_value());
  if (!key_miss.has_value()) {
    CHECK(key_miss.error() == GatewayError::route_not_found);
  }
  GatewayDescriptor short_ecat = kCanFrame;
  short_ecat.source_port = kEcatPort;
  short_ecat.protocol = GatewayProtocol::ethercat;
  short_ecat.key = 0u;
  short_ecat.length = static_cast<u16>(7u);
  const auto short_miss = matrix.route(short_ecat);
  CHECK(!short_miss.has_value());
  if (!short_miss.has_value()) {
    CHECK(short_miss.error() == GatewayError::route_not_found);
  }
  short_ecat.length = static_cast<u16>(8u);
  const auto short_hit = matrix.route(short_ecat);
  CHECK(short_hit.has_value());
  if (short_hit.has_value()) {
    // The wire term is priced on the egress protocol: 8 payload + 65 OPC UA
    // framing bytes is 584 bits, which is 6 us at 100 Mbit/s.
    CHECK(short_hit.value().wire_time_us == 6u);
  }

  // The egress protocol caps the payload. An EtherCAT frame of 1 400 bytes
  // still fits the OPC UA profile; 1 401 bytes matches the same route but
  // cannot be carried, so the matrix rejects it rather than truncating.
  GatewayDescriptor large_ecat = short_ecat;
  large_ecat.length = static_cast<u16>(1'400u);
  const auto large_fit = matrix.route(large_ecat);
  CHECK(large_fit.has_value());
  if (large_fit.has_value()) {
    // 1 400 payload + 65 framing bytes is 11 720 bits, 118 us at 100 Mbit/s.
    CHECK(large_fit.value().wire_time_us == 118u);
  }
  large_ecat.length = static_cast<u16>(1'401u);
  const auto large_over = matrix.route(large_ecat);
  CHECK(!large_over.has_value());
  if (!large_over.has_value()) {
    CHECK(large_over.error() == GatewayError::descriptor_invalid);
  }

  // Descriptor validation: empty length, a port that is not in the matrix, and
  // a protocol that disagrees with the port.
  GatewayDescriptor empty = kCanFrame;
  empty.length = 0u;
  const auto empty_route = matrix.route(empty);
  CHECK(!empty_route.has_value());
  if (!empty_route.has_value()) {
    CHECK(empty_route.error() == GatewayError::descriptor_invalid);
  }
  GatewayDescriptor bad_port = kCanFrame;
  bad_port.source_port = 7u;
  const auto bad_port_route = matrix.route(bad_port);
  CHECK(!bad_port_route.has_value());
  if (!bad_port_route.has_value()) {
    CHECK(bad_port_route.error() == GatewayError::bad_port);
  }
  GatewayDescriptor mixed_protocol = kCanFrame;
  mixed_protocol.protocol = GatewayProtocol::ethercat;
  const auto mixed_route = matrix.route(mixed_protocol);
  CHECK(!mixed_route.has_value());
  if (!mixed_route.has_value()) {
    CHECK(mixed_route.error() == GatewayError::descriptor_invalid);
  }

  // The zero-copy path: the pool byte and every descriptor field survive the
  // trip through the two rings unchanged. Only the timestamp-derived latency
  // and the egress wire term are added.
  std::array<u8, static_cast<usize>(kGwFrameBytes)> pool{};
  pool[static_cast<usize>(16u)] = 0xA5u;

  ProtocolGateway gateway(matrix);
  const auto before_start = gateway.ingress(kCanFrame);
  CHECK(!before_start.has_value());
  if (!before_start.has_value()) {
    CHECK(before_start.error() == GatewayError::not_started);
  }
  CHECK(gateway.start().has_value());
  CHECK(gateway.advance(1'000u).has_value());
  CHECK(gateway.ingress(kCanFrame).has_value());
  CHECK(gateway.ingress_size() == 1u);
  CHECK(gateway.service().has_value());
  CHECK(gateway.ingress_size() == 0u);
  CHECK(gateway.egress_size() == 1u);
  CHECK(gateway.routed() == 1u);
  CHECK(gateway.last_latency_us() == 11u);
  const GatewayDescriptor* head = gateway.peek_egress();
  CHECK(head != nullptr);
  if (head != nullptr) {
    CHECK(head->buffer_index == kCanFrame.buffer_index);
    CHECK(head->length == kCanFrame.length);
  }
  const auto egress_frame = gateway.egress();
  CHECK(egress_frame.has_value());
  if (egress_frame.has_value()) {
    CHECK(egress_frame.value().buffer_index == kCanFrame.buffer_index);
    CHECK(egress_frame.value().offset == kCanFrame.offset);
    CHECK(egress_frame.value().length == kCanFrame.length);
    CHECK(egress_frame.value().timestamp_us == kCanFrame.timestamp_us);
    CHECK(egress_frame.value().source_port == kCanFrame.source_port);
    CHECK(egress_frame.value().protocol == kCanFrame.protocol);
  }
  CHECK(pool[static_cast<usize>(16u)] == 0xA5u);
  CHECK(gateway.peek_egress() == nullptr);
  const auto empty_egress = gateway.egress();
  CHECK(!empty_egress.has_value());
  if (!empty_egress.has_value()) {
    CHECK(empty_egress.error() == GatewayError::ring_empty);
  }

  // Ingress ring full: the fifth descriptor is refused, the drop counter
  // advances, and the four already accepted descriptors are still routable.
  ProtocolGateway full_ingress(matrix);
  CHECK(full_ingress.start().has_value());
  CHECK(full_ingress.advance(2'000u).has_value());
  for (u32 index = 0u; index < 4u; ++index) {
    CHECK(full_ingress.ingress(kCanFrame).has_value());
  }
  const auto overflow = full_ingress.ingress(kCanFrame);
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == GatewayError::ring_full);
  }
  CHECK(full_ingress.ingress_size() == 4u);
  CHECK(full_ingress.ingress_drops() == 1u);
  CHECK(full_ingress.dropped() == 1u);

  // The egress ring is nine slots. Fill it, then show that the tenth
  // descriptor is dropped at the egress rather than blocking the ingress: the
  // ingress still accepts the next frame after the drop.
  ProtocolGateway backpressure(matrix);
  CHECK(backpressure.start().has_value());
  CHECK(backpressure.advance(3'000u).has_value());
  for (u32 batch = 0u; batch < 2u; ++batch) {
    for (u32 index = 0u; index < 4u; ++index) {
      CHECK(backpressure.ingress(kCanFrame).has_value());
    }
    for (u32 index = 0u; index < 4u; ++index) {
      CHECK(backpressure.service().has_value());
    }
  }
  CHECK(backpressure.ingress(kCanFrame).has_value());
  CHECK(backpressure.service().has_value());
  CHECK(backpressure.egress_size() == 9u);
  CHECK(backpressure.ingress(kCanFrame).has_value());
  const auto egress_overflow = backpressure.service();
  CHECK(!egress_overflow.has_value());
  if (!egress_overflow.has_value()) {
    CHECK(egress_overflow.error() == GatewayError::ring_full);
  }
  CHECK(backpressure.egress_drops() == 1u);
  CHECK(backpressure.ingress_drops() == 0u);
  CHECK(backpressure.ingress(kCanFrame).has_value());
  CHECK(backpressure.ingress_size() == 1u);

  // The state machine drains on stop and reaches idle only when the ingress
  // ring is empty.
  ProtocolGateway draining(matrix);
  CHECK(draining.start().has_value());
  CHECK(draining.advance(4'000u).has_value());
  CHECK(draining.ingress(kCanFrame).has_value());
  CHECK(draining.stop().has_value());
  CHECK(draining.state() == GatewayState::draining);
  // A draining gateway finishes what it holds and accepts nothing new.
  const auto during_drain = draining.ingress(kCanFrame);
  CHECK(!during_drain.has_value());
  if (!during_drain.has_value()) {
    CHECK(during_drain.error() == GatewayError::not_started);
  }
  CHECK(draining.service().has_value());
  CHECK(draining.state() == GatewayState::idle);
  const auto after_drain = draining.service();
  CHECK(!after_drain.has_value());
  if (!after_drain.has_value()) {
    CHECK(after_drain.error() == GatewayError::not_started);
  }

  // The latency budget at the exact deadline and one microsecond past it.
  constexpr LatencyBudget budget{384u, 2u, 88u, 11u};
  CHECK(budget.total_us() == 485u);
  CHECK(budget.fits(485u).has_value());
  const auto tight = budget.fits(484u);
  CHECK(!tight.has_value());
  if (!tight.has_value()) {
    CHECK(tight.error() == GatewayError::latency_exceeded);
  }

  // M/D/1 queueing: 21.1 percent utilisation and an 11 us service time gives
  // a 2 us mean wait. The finite ring worst case is eight descriptors ahead.
  CHECK(LatencyBudget::md1_queue_us(211u, 11u) == 2u);
  CHECK(gw_md1_wait_us(0u, 11u) == 0u);
  CHECK(gw_md1_wait_us(1'000u, 11u) == 0xFFFFFFFFu);
  CHECK(gw_md1_wait_us(500u, 11u) < gw_md1_wait_us(900u, 11u));
  CHECK(LatencyBudget::finite_ring_worst_us(9u, 11u) == 88u);

  // M/M/1/N loss for the 1 ms CAN FD burst at 0.211 erlang. Nine slots give
  // 654 ppb, below the 1 ppm target; fourteen slots push the loss below the
  // 1 ppb resolution and read zero. Eight slots are three times over target.
  CHECK(gw_mm1n_loss_ppb(8u, 211u) == 3'099u);
  CHECK(gw_mm1n_loss_ppb(9u, 211u) == 654u);
  CHECK(gw_mm1n_loss_ppb(9u, 211u) < 1'000u);
  CHECK(gw_mm1n_loss_ppb(9u, 132u) == 10u);
  CHECK(gw_mm1n_loss_ppb(12u, 211u) == 6u);
  CHECK(gw_mm1n_loss_ppb(14u, 211u) == 0u);
  CHECK(gw_mm1n_loss_ppb(0u, 211u) == 1'000'000'000u);
  CHECK(gw_mm1n_loss_ppb(1u, 211u) == 174'236'168u);
  CHECK(gw_mm1n_loss_ppb(1u, 211u) >
        gw_mm1n_loss_ppb(2u, 211u));
  CHECK(gw_mm1n_loss_ppb(9u, 0u) == 0u);
  CHECK(gw_mm1n_loss_ppb(9u, 1'000u) == 1'000'000'000u);

  // Twin freshness at the exact age boundary, the stale side, a time that runs
  // backwards, and the divergence boundary.
  constexpr GwTwinFreshness freshness{50'000u, 200u};
  CHECK(freshness.check_age(50'000u, 0u).has_value());
  const auto stale = freshness.check_age(50'001u, 0u);
  CHECK(!stale.has_value());
  if (!stale.has_value()) {
    CHECK(stale.error() == GatewayError::timestamp_stale);
  }
  const auto backwards = freshness.check_age(100u, 200u);
  CHECK(!backwards.has_value());
  if (!backwards.has_value()) {
    CHECK(backwards.error() == GatewayError::timestamp_stale);
  }
  CHECK(freshness.check_divergence(1'200, 1'000).has_value());
  const auto diverged = freshness.check_divergence(1'201, 1'000);
  CHECK(!diverged.has_value());
  if (!diverged.has_value()) {
    CHECK(diverged.error() == GatewayError::twin_diverged);
  }

  // A second configuration: EtherCAT at 100 Mbit/s and a 2 ms publish cycle.
  // The 128-byte EtherCAT frame is 14 us on the wire and is also the egress
  // service time, so the nine-slot bound is 8 x 14 = 112 us.
  constexpr LatencyBudget two_millisecond{384u, 2u, 112u, 14u};
  CHECK(two_millisecond.total_us() == 512u);
  CHECK(two_millisecond.fits(2'000u).has_value());
  CHECK(gw_md1_wait_us(134u, 14u) == 2u);
  CHECK(gw_wire_time_us(GatewayProtocol::ethercat, static_cast<u16>(128u)) ==
        14u);
  CHECK(gw_wire_time_us(GatewayProtocol::can_fd, static_cast<u16>(64u)) == 153u);
  CHECK(gw_wire_time_us(GatewayProtocol::opc_ua, static_cast<u16>(256u)) == 26u);
  CHECK(gw_wire_time_us(GatewayProtocol::can_fd, static_cast<u16>(16u)) == 77u);

  // A timestamp later than the stored clock is refused rather than producing a
  // negative latency.
  ProtocolGateway clock_guard(matrix);
  CHECK(clock_guard.start().has_value());
  CHECK(clock_guard.advance(10'000u).has_value());
  const auto backwards_clock = clock_guard.advance(9'999u);
  CHECK(!backwards_clock.has_value());
  if (!backwards_clock.has_value()) {
    CHECK(backwards_clock.error() == GatewayError::timestamp_stale);
  }

  return embedded::test::finish("test_ch37");
}