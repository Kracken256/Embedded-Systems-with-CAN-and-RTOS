#include "fieldbus/ch27_isobus.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::proto::fieldbus::EtpSession;
using embedded::proto::fieldbus::EtpState;
using embedded::proto::fieldbus::FieldbusError;
using embedded::proto::fieldbus::IsobusIdentifier;
using embedded::proto::fieldbus::IsobusVtClient;
using embedded::proto::fieldbus::TaskController;
using embedded::proto::fieldbus::TcElement;
using embedded::proto::fieldbus::TcQuantity;
using embedded::proto::fieldbus::VtObject;
using embedded::proto::fieldbus::VtObjectType;
using embedded::proto::fieldbus::VtRequest;
using embedded::proto::fieldbus::VtRequestKind;
using embedded::proto::fieldbus::VtResponseKind;
using embedded::proto::fieldbus::VtUploadState;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

static_assert(EtpSession::kMaxPayload == 117'440'505U,
              "ETP maximum is (2^24 - 1) packets of seven bytes");

// Two pool images with the same objects in different orders. A VT upload is
// required to produce the same object order, and therefore the same
// fingerprint, from either image.
constexpr std::array<VtObject, 2> kPoolA{{
    {0x0002U, VtObjectType::data_mask, 34U},
    {0x0001U, VtObjectType::working_set, 12U},
}};
constexpr std::array<VtObject, 2> kPoolAReversed{{
    {0x0001U, VtObjectType::working_set, 12U},
    {0x0002U, VtObjectType::data_mask, 34U},
}};
constexpr std::array<VtObject, 3> kPoolB{{
    {0x0010U, VtObjectType::container, 5U},
    {0x0011U, VtObjectType::container, 6U},
    {0x0012U, VtObjectType::container, 7U},
}};

constexpr std::array<TcElement, 2> kElements{{
    {1U, 0x0001U, 10, -100, 0, 0, 0, 1},
    {2U, 0x0002U, 100, 0, 0, 0, 0, 5},
}};

[[nodiscard]] VtRequest request(
    VtRequestKind kind, u32 value = 0U, u32 size = 0U, u16 object_id = 0U,
    u8 version = IsobusVtClient::kClientVersion) noexcept {
  VtRequest out{};
  out.kind = kind;
  out.value = value;
  out.size = size;
  out.object_id = object_id;
  out.version = version;
  return out;
}

// Fill one ETP.DT payload from the absolute byte offset, so the reassembled
// buffer has a checkable pattern at both ends.
[[nodiscard]] std::array<u8, 7> etp_payload(u32 offset, usize count) noexcept {
  std::array<u8, 7> out{};
  for (usize index = 0U; index < count; ++index) {
    const usize absolute = static_cast<usize>(offset) + index;
    out[index] = static_cast<u8>(absolute & 0xFFU);
  }
  return out;
}

void test_identifier() {
  const auto pdu1 = IsobusIdentifier::make(3U, 0xEF00U, 0x26U, 0x80U);
  CHECK(pdu1.has_value());
  CHECK(pdu1.value().encode() == 0x0CEF'2680U);
  CHECK(pdu1.value().pgn() == 0xEF00U);
  CHECK(pdu1.value().destination() == 0x26U);
  CHECK(pdu1.value().pdu1());
  CHECK(pdu1.value().sa == 0x80U);

  const auto decoded = IsobusIdentifier::decode(0x0CEF'2680U);
  CHECK(decoded.has_value());
  CHECK(decoded.value().priority == 3U);
  CHECK(decoded.value().edp == 0U);
  CHECK(decoded.value().dp == 0U);
  CHECK(decoded.value().pf == 0xEFU);
  CHECK(decoded.value().ps == 0x26U);
  CHECK(decoded.value().sa == 0x80U);
  CHECK(decoded.value().pgn() == 0xEF00U);

  const auto pdu2 = IsobusIdentifier::make(6U, 0xFEF1U, 0xFFU, 0x41U);
  CHECK(pdu2.has_value());
  CHECK(pdu2.value().encode() == 0x18FE'F141U);
  CHECK(pdu2.value().pgn() == 0xFEF1U);
  CHECK(!pdu2.value().pdu1());
  CHECK(pdu2.value().destination() == 0xFFU);

  CHECK(!IsobusIdentifier::make(8U, 0xEF00U, 0x26U, 0x80U).has_value());
  CHECK(!IsobusIdentifier::make(6U, 0xEF01U, 0x26U, 0x80U).has_value());
  CHECK(!IsobusIdentifier::decode(0x2000'0000U).has_value());
}

void test_vt_upload() {
  IsobusVtClient client{};
  CHECK(client.load_pool(kPoolA).has_value());
  CHECK(client.object_count() == 2U);
  CHECK(client.required_bytes() == 46U);

  const auto first = client.object(0U);
  const auto second = client.object(1U);
  CHECK(first.has_value());
  CHECK(first.value().id == 0x0001U);
  CHECK(second.has_value());
  CHECK(second.value().id == 0x0002U);

  CHECK(!client.begin_upload().has_value());
  CHECK(client.begin_upload().error() == FieldbusError::address_claim);
  CHECK(client.claim_address(0xFEU).error() == FieldbusError::address_claim);
  CHECK(client.claim_address(0x80U).has_value());

  const auto status = client.begin_upload();
  CHECK(status.has_value());
  CHECK(status.value().kind == VtResponseKind::status);
  CHECK(client.negotiated_version() == 0U);
  CHECK(client.state() == VtUploadState::status_sent);
  CHECK(!client.begin_upload().has_value());

  // Version zero is the 2001 limited-feature set. It is refused before the
  // memory grant, so the client stays in status_sent and can retry.
  const auto no_version =
      client.step(request(VtRequestKind::get_memory, 100U, 0U, 0U, 0U));
  CHECK(!no_version.has_value());
  CHECK(no_version.error() == FieldbusError::bad_length);
  CHECK(client.state() == VtUploadState::status_sent);

  const auto memory =
      client.step(request(VtRequestKind::get_memory, 100U, 0U, 0U, 6U));
  CHECK(memory.has_value());
  CHECK(memory.value().value == 46U);
  CHECK(memory.value().version == 4U);
  CHECK(client.negotiated_version() == 4U);
  CHECK(client.state() == VtUploadState::memory_granted);

  CHECK(!client.step(request(VtRequestKind::get_memory, 100U)).has_value());

  const auto too_few =
      client.step(request(VtRequestKind::get_number_of_objects, 1U));
  CHECK(!too_few.has_value());
  CHECK(too_few.error() == FieldbusError::pool_overflow);
  CHECK(client.state() == VtUploadState::memory_granted);

  const auto objects =
      client.step(request(VtRequestKind::get_number_of_objects, 2U));
  CHECK(objects.has_value());
  CHECK(objects.value().value == 2U);

  const auto too_small = client.step(
      request(VtRequestKind::object_pool_address, 0x1000U, 45U));
  CHECK(!too_small.has_value());
  CHECK(too_small.error() == FieldbusError::pool_overflow);

  const auto address = client.step(
      request(VtRequestKind::object_pool_address, 0x1000U, 64U));
  CHECK(address.has_value());
  CHECK(address.value().size == 64U);

  const auto wrong_id = client.step(
      request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0002U));
  CHECK(!wrong_id.has_value());
  CHECK(wrong_id.error() == FieldbusError::object_id_collision);

  const auto transfer1 = client.step(
      request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0001U));
  CHECK(transfer1.has_value());
  CHECK(transfer1.value().object_id == 0x0001U);
  CHECK(transfer1.value().value == 12U);

  const auto transfer2 = client.step(
      request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0002U));
  CHECK(transfer2.has_value());
  CHECK(transfer2.value().value == 34U);

  const u32 fingerprint = client.checksum();
  const auto end = client.step(request(VtRequestKind::end_of_pool));
  CHECK(end.has_value());
  CHECK(end.value().kind == VtResponseKind::end_of_pool);
  CHECK(end.value().size == 46U);
  CHECK(end.value().value == fingerprint);
  CHECK(client.state() == VtUploadState::complete);
  CHECK(!client.step(request(VtRequestKind::end_of_pool)).has_value());

  // Reloading the same image resets the client to idle and preserves the
  // fingerprint, so a cached pool is never mistaken for a new one.
  CHECK(client.load_pool(kPoolA).has_value());
  CHECK(client.state() == VtUploadState::idle);
  CHECK(client.checksum() == fingerprint);

  IsobusVtClient reversed{};
  CHECK(reversed.load_pool(kPoolAReversed).has_value());
  CHECK(reversed.checksum() == fingerprint);
  CHECK(reversed.object(0U).value().id == 0x0001U);

  constexpr std::array<VtObject, 2> kCollision{{
      {0x0005U, VtObjectType::button, 4U},
      {0x0005U, VtObjectType::button, 6U},
  }};
  IsobusVtClient collision{};
  const auto rejected = collision.load_pool(kCollision);
  CHECK(!rejected.has_value());
  CHECK(rejected.error() == FieldbusError::object_id_collision);
  CHECK(collision.object_count() == 0U);

  constexpr std::array<VtObject, 1> kNullId{{
      {0xFFFFU, VtObjectType::button, 4U},
  }};
  CHECK(!collision.load_pool(kNullId).has_value());
}

void test_vt_second_pool() {
  IsobusVtClient client{};
  CHECK(client.load_pool(kPoolB).has_value());
  CHECK(client.required_bytes() == 18U);
  CHECK(client.claim_address(0x42U).has_value());
  CHECK(client.begin_upload().has_value());

  const auto short_memory =
      client.step(request(VtRequestKind::get_memory, 17U));
  CHECK(!short_memory.has_value());
  CHECK(short_memory.error() == FieldbusError::pool_overflow);

  CHECK(client.step(request(VtRequestKind::get_memory, 18U)).has_value());
  CHECK(client
            .step(request(VtRequestKind::get_number_of_objects, 3U))
            .has_value());
  CHECK(client.step(request(VtRequestKind::object_pool_address, 0U, 32U))
            .has_value());
  CHECK(client
            .step(request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0010U))
            .has_value());
  CHECK(client
            .step(request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0011U))
            .has_value());
  CHECK(client
            .step(request(VtRequestKind::object_pool_transfer, 0U, 0U, 0x0012U))
            .has_value());

  const auto end = client.step(request(VtRequestKind::end_of_pool));
  CHECK(end.has_value());
  CHECK(end.value().size == 18U);

  // The object table is fixed capacity. A third pool with one element too many
  // is rejected without touching the client.
  std::array<VtObject, 33> oversized{};
  for (usize index = 0U; index < oversized.size(); ++index) {
    oversized[index].id = static_cast<u16>(index + 1U);
    oversized[index].type = VtObjectType::container;
    oversized[index].size = 3U;
  }
  IsobusVtClient full{};
  const auto too_many = full.load_pool(oversized);
  CHECK(!too_many.has_value());
  CHECK(too_many.error() == FieldbusError::bad_length);
}

void test_task_controller() {
  TaskController controller{};
  CHECK(controller.load_ddop(kElements).has_value());
  CHECK(controller.element_count() == 2U);

  CHECK(controller.set_value(1U, TcQuantity::setpoint, 50).has_value());
  const auto encoded = controller.encode(1U, TcQuantity::setpoint);
  CHECK(encoded.has_value());
  CHECK(encoded.value() == 400);

  const auto defaulted = controller.encode(1U, TcQuantity::actual);
  CHECK(defaulted.has_value());
  CHECK(defaulted.value() == -100);

  const auto decoded = controller.decode(2U, TcQuantity::actual, 2500);
  CHECK(decoded.has_value());
  CHECK(decoded.value() == 25);
  CHECK(controller.encode(2U, TcQuantity::actual).value() == 2500);

  CHECK(controller.decode(1U, TcQuantity::setpoint, 400).value() == 50);
  CHECK(controller.encode(1U, TcQuantity::setpoint).value() == 400);

  CHECK(!controller.set_value(99U, TcQuantity::setpoint, 1).has_value());
  CHECK(!controller.encode(99U, TcQuantity::setpoint).has_value());

  CHECK(controller.assign(1U, 0x80U).has_value());
  CHECK(controller.assign(1U, 0x80U).has_value());
  const auto conflict = controller.assign(1U, 0x81U);
  CHECK(!conflict.has_value());
  CHECK(conflict.error() == FieldbusError::ddop_conflict);
  CHECK(controller.assigned_source(1U).value() == 0x80U);
  CHECK(!controller.assigned_source(2U).has_value());
  CHECK(controller.assign(2U, static_cast<u8>(0xFEU)).error() ==
        FieldbusError::address_claim);

  constexpr std::array<TcElement, 2> kDuplicate{{
      {1U, 0x0001U, 10, 0, 0, 0, 0, 1},
      {1U, 0x0002U, 10, 0, 0, 0, 0, 1},
  }};
  constexpr std::array<TcElement, 1> kZeroScale{{
      {3U, 0x0003U, 0, 0, 0, 0, 0, 1},
  }};
  TaskController duplicate{};
  CHECK(!duplicate.load_ddop(kDuplicate).has_value());
  CHECK(duplicate.load_ddop(kDuplicate).error() ==
        FieldbusError::ddop_conflict);
  CHECK(!duplicate.load_ddop(kZeroScale).has_value());
}

void test_etp_sequence_and_window() {
  constexpr u32 kTotal = 2000U;
  constexpr u32 kLastOffset = 1995U;

  EtpSession out_of_order{};
  CHECK(out_of_order.open(0xEF00U, kTotal).has_value());
  CHECK(out_of_order.total_packets() == 286U);
  CHECK(out_of_order.next_packet() == 1U);

  const std::array<u8, 7> frame = etp_payload(0U, 7U);
  CHECK(!out_of_order.accept_packet(1U, frame).has_value());
  CHECK(out_of_order.state() == EtpState::awaiting_window);
  CHECK(out_of_order.issue_cts(0U).error() == FieldbusError::etp_window);
  CHECK(out_of_order.issue_cts(10U).has_value());
  CHECK(out_of_order.state() == EtpState::receiving);
  CHECK(out_of_order.apply_dpo(10U, 1U).has_value());

  const auto gap = out_of_order.accept_packet(2U, frame);
  CHECK(!gap.has_value());
  CHECK(gap.error() == FieldbusError::etp_sequence);
  CHECK(out_of_order.state() == EtpState::fault);
  CHECK(!out_of_order.finish().has_value());

  EtpSession session{};
  CHECK(!session.open(0xFEF1U, kTotal).has_value());
  CHECK(!session.open(0xEF00U, 1785U).has_value());
  CHECK(!session.open(0xEF00U, 65537U).has_value());
  CHECK(session.open(0xEF00U, kTotal).has_value());
  CHECK(!session.open(0xEF00U, kTotal).has_value());

  const auto window = session.issue_cts(200U);
  CHECK(window.has_value());
  CHECK(window.value().packets == 200U);
  CHECK(window.value().next_packet == 1U);
  CHECK(!session.apply_dpo(201U, 1U).has_value());
  CHECK(!session.apply_dpo(200U, 2U).has_value());
  CHECK(session.apply_dpo(200U, 1U).has_value());

  for (u32 packet = 0U; packet < 200U; ++packet) {
    const std::array<u8, 7> payload = etp_payload(packet * 7U, 7U);
    const u8 sequence = static_cast<u8>(packet + 1U);
    CHECK(session.accept_packet(sequence, payload).has_value());
  }
  CHECK(session.state() == EtpState::awaiting_window);
  CHECK(session.received_bytes() == 1400U);
  CHECK(session.next_packet() == 201U);

  // A data frame outside a granted window is refused.
  const auto closed = session.accept_packet(201U, frame);
  CHECK(!closed.has_value());
  CHECK(closed.error() == FieldbusError::etp_window);

  const auto second = session.issue_cts(255U);
  CHECK(second.has_value());
  CHECK(second.value().packets == 86U);
  CHECK(second.value().next_packet == 201U);
  CHECK(session.apply_dpo(86U, 201U).has_value());

  for (u32 packet = 200U; packet < 286U; ++packet) {
    const u32 offset = packet * 7U;
    const usize count = (offset == kLastOffset)
                            ? 5U
                            : 7U;
    const std::array<u8, 7> payload = etp_payload(offset, count);
    const u8 sequence = static_cast<u8>(packet - 200U + 1U);
    CHECK(session
              .accept_packet(sequence,
                             std::span<const u8>(payload.data(), count))
              .has_value());
  }

  CHECK(session.state() == EtpState::complete);
  CHECK(session.finish().value() == static_cast<usize>(kTotal));
  CHECK(session.data().size() == static_cast<usize>(kTotal));
  CHECK(session.data()[0U] == 0U);
  CHECK(session.data()[1999U] == 0xCFU);
  CHECK(!session.accept_packet(1U, frame).has_value());
}

void test_etp_data_offset() {
  EtpSession session{};
  CHECK(session.open(0xCB00U, 2000U).has_value());
  const auto window = session.issue_cts(32U);
  CHECK(window.has_value());
  CHECK(window.value().packets == 32U);

  // A DPO may not widen the grant, move the offset, or declare an empty
  // window. Each refusal leaves the granted window intact.
  CHECK(!session.apply_dpo(33U, 1U).has_value());
  CHECK(!session.apply_dpo(32U, 2U).has_value());
  CHECK(!session.apply_dpo(0U, 1U).has_value());
  CHECK(session.apply_dpo(16U, 1U).has_value());

  for (u32 packet = 0U; packet < 16U; ++packet) {
    const std::array<u8, 7> payload = etp_payload(packet * 7U, 7U);
    CHECK(session.accept_packet(static_cast<u8>(packet + 1U), payload)
              .has_value());
  }
  CHECK(session.state() == EtpState::awaiting_window);
  CHECK(session.received_bytes() == 112U);
  CHECK(session.next_packet() == 17U);
  CHECK(!session.apply_dpo(1U, 17U).has_value());
  CHECK(!session.accept_packet(17U, etp_payload(112U, 7U)).has_value());

  const auto second = session.issue_cts(32U);
  CHECK(second.has_value());
  CHECK(second.value().next_packet == 17U);
  CHECK(session.apply_dpo(32U, 17U).has_value());
  for (u32 packet = 16U; packet < 48U; ++packet) {
    const std::array<u8, 7> payload = etp_payload(packet * 7U, 7U);
    CHECK(session.accept_packet(static_cast<u8>(packet - 16U + 1U), payload)
              .has_value());
  }
  CHECK(session.state() == EtpState::awaiting_window);
  CHECK(session.received_bytes() == 336U);
  CHECK(session.next_packet() == 49U);
}

}  // namespace

int main() {
  test_identifier();
  test_vt_upload();
  test_vt_second_pool();
  test_task_controller();
  test_etp_sequence_and_window();
  test_etp_data_offset();
  return embedded::test::finish("test_ch27");
}