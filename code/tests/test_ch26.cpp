#include "fieldbus/ch26_bacnet_mstp.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::Expected;
using embedded::proto::fieldbus::ApduTag;
using embedded::proto::fieldbus::ApduTagClass;
using embedded::proto::fieldbus::ApduTagType;
using embedded::proto::fieldbus::BacnetFrame;
using embedded::proto::fieldbus::BacnetFrameType;
using embedded::proto::fieldbus::BacnetMasterPhase;
using embedded::proto::fieldbus::BacnetMstp;
using embedded::proto::fieldbus::BacnetTokenBudget;
using embedded::proto::fieldbus::BacnetTokenState;
using embedded::proto::fieldbus::FieldbusError;
using embedded::proto::fieldbus::LonTalkCsma;
using embedded::proto::fieldbus::mstp_baud_supported;
using embedded::proto::fieldbus::mstp_data_crc;
using embedded::proto::fieldbus::mstp_frame_abort_ms;
using embedded::proto::fieldbus::mstp_header_crc;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

// Known-good vectors from the MS/TP encoding tutorial. The Poll-For-Master
// header is five octets; the Who-Is data field is the NPDU and APDU only.
constexpr std::array<u8, 5> kPollHeader{0x01U, 0x02U, 0x01U, 0x00U, 0x00U};
constexpr std::array<u8, 5> kWhoIsHeader{0x06U, 0xFFU, 0x01U, 0x00U, 0x08U};
constexpr std::array<u8, 8> kWhoIsData{0x01U, 0x20U, 0xFFU, 0xFFU,
                                       0x00U, 0xFFU, 0x10U, 0x08U};
constexpr std::array<u8, 21> kIAmData{
    0x01U, 0x20U, 0xFFU, 0xFFU, 0x00U, 0xFFU, 0x10U, 0x00U, 0xC4U, 0x02U, 0x00U,
    0x00U, 0x01U, 0x22U, 0x01U, 0xE0U, 0x91U, 0x03U, 0x22U, 0x02U, 0x2BU};

constexpr std::array<u8, 18> kWhoIsFrame{
    0x55U, 0xFFU, 0x06U, 0xFFU, 0x01U, 0x00U, 0x08U, 0x85U, 0x01U,
    0x20U, 0xFFU, 0xFFU, 0x00U, 0xFFU, 0x10U, 0x08U, 0x15U, 0xB6U};

static_assert(mstp_header_crc(std::span<const u8>(kPollHeader.data(),
                                                  kPollHeader.size())) == 0xF5U,
              "Poll-For-Master header CRC");
static_assert(mstp_header_crc(std::span<const u8>(kWhoIsHeader.data(),
                                                  kWhoIsHeader.size())) == 0x85U,
              "Who-Is header CRC");
static_assert(mstp_data_crc(std::span<const u8>(kWhoIsData.data(),
                                                 kWhoIsData.size())) == 0xB615U,
              "Who-Is data CRC");
static_assert(mstp_data_crc(std::span<const u8>(kIAmData.data(),
                                                 kIAmData.size())) == 0xA802U,
              "I-Am data CRC");

[[nodiscard]] BacnetFrame make_who_is() noexcept {
  BacnetFrame frame{};
  frame.type = BacnetFrameType::data_not_expecting_reply;
  frame.destination = 0xFFU;
  frame.source = 0x01U;
  frame.data_length = static_cast<u16>(kWhoIsData.size());
  for (usize index = 0U; index < kWhoIsData.size(); ++index) {
    frame.data[index] = kWhoIsData[index];
  }
  return frame;
}

void test_known_crc_vectors() {
  CHECK(mstp_header_crc(std::span<const u8>(kPollHeader.data(),
                                            kPollHeader.size())) == 0xF5U);
  CHECK(mstp_header_crc(std::span<const u8>(kWhoIsHeader.data(),
                                            kWhoIsHeader.size())) == 0x85U);
  CHECK(mstp_data_crc(std::span<const u8>(kWhoIsData.data(),
                                          kWhoIsData.size())) == 0xB615U);
  CHECK(mstp_data_crc(std::span<const u8>(kIAmData.data(),
                                          kIAmData.size())) == 0xA802U);
}

void test_frame_round_trip() {
  const BacnetFrame who_is = make_who_is();
  std::array<u8, BacnetMstp::kMaxData + 16U> buffer{};
  const Expected<usize, FieldbusError> encoded =
      BacnetMstp::encode(who_is, std::span<u8>(buffer.data(), buffer.size()));
  CHECK(encoded.has_value());
  CHECK(encoded.value() == kWhoIsFrame.size());
  for (usize index = 0U; index < kWhoIsFrame.size(); ++index) {
    CHECK(buffer[index] == kWhoIsFrame[index]);
  }

  const Expected<BacnetFrame, FieldbusError> decoded = BacnetMstp::decode(
      std::span<const u8>(buffer.data(), encoded.value()));
  CHECK(decoded.has_value());
  CHECK(decoded.value().type == BacnetFrameType::data_not_expecting_reply);
  CHECK(decoded.value().destination == 0xFFU);
  CHECK(decoded.value().source == 0x01U);
  CHECK(decoded.value().data_length == kWhoIsData.size());
  for (usize index = 0U; index < kWhoIsData.size(); ++index) {
    CHECK(decoded.value().data[index] == kWhoIsData[index]);
  }

  // A token frame has no data field and therefore no data CRC. Its eight
  // octets are exercised at the second supported bit rate as well.
  BacnetFrame token{};
  token.type = BacnetFrameType::token;
  token.destination = 0x02U;
  token.source = 0x01U;
  const Expected<usize, FieldbusError> token_encoded =
      BacnetMstp::encode(token, std::span<u8>(buffer.data(), buffer.size()));
  CHECK(token_encoded.has_value());
  CHECK(token_encoded.value() == 8U);
  const Expected<BacnetFrame, FieldbusError> token_decoded = BacnetMstp::decode(
      std::span<const u8>(buffer.data(), token_encoded.value()));
  CHECK(token_decoded.has_value());
  CHECK(token_decoded.value().type == BacnetFrameType::token);
  CHECK(token_decoded.value().data_length == 0U);
}

void test_frame_rejections() {
  std::array<u8, 18> damaged = kWhoIsFrame;

  damaged[0] = 0x54U;
  const Expected<BacnetFrame, FieldbusError> preamble = BacnetMstp::decode(
      std::span<const u8>(damaged.data(), damaged.size()));
  CHECK(!preamble.has_value());
  CHECK(preamble.error() == FieldbusError::bad_preamble);

  damaged = kWhoIsFrame;
  damaged[2] = 0x07U;  // frame type changed, header CRC left stale
  const Expected<BacnetFrame, FieldbusError> header = BacnetMstp::decode(
      std::span<const u8>(damaged.data(), damaged.size()));
  CHECK(!header.has_value());
  CHECK(header.error() == FieldbusError::bad_header_crc);

  damaged = kWhoIsFrame;
  damaged[9] = 0x21U;  // NPDU byte changed, data CRC left stale
  const Expected<BacnetFrame, FieldbusError> data = BacnetMstp::decode(
      std::span<const u8>(damaged.data(), damaged.size()));
  CHECK(!data.has_value());
  CHECK(data.error() == FieldbusError::bad_data_crc);

  const Expected<BacnetFrame, FieldbusError> truncated = BacnetMstp::decode(
      std::span<const u8>(kWhoIsFrame.data(), kWhoIsFrame.size() - 1U));
  CHECK(!truncated.has_value());
  CHECK(truncated.error() == FieldbusError::bad_length);
}

void test_read_property_apdu() {
  // ReadProperty present-value of Analog Input 1. The NPDU is 01 04; the
  // confirmed-request APDU is 02 03 00 0C; the two tags are context 0 length 4
  // and context 1 length 1. The data CRC over the thirteen octets is FE 87.
  std::array<u8, 13> request{0x01U, 0x04U, 0x02U, 0x03U, 0x00U, 0x0CU};
  ApduTag object_id{};
  object_id.number = 0U;
  object_id.tag_class = ApduTagClass::context;
  object_id.type = ApduTagType::primitive;
  object_id.length = 4U;
  object_id.value[0] = 0x00U;
  object_id.value[1] = 0x00U;
  object_id.value[2] = 0x00U;
  object_id.value[3] = 0x01U;

  ApduTag property{};
  property.number = 1U;
  property.tag_class = ApduTagClass::context;
  property.type = ApduTagType::primitive;
  property.length = 1U;
  property.value[0] = 0x55U;

  const Expected<usize, FieldbusError> first = object_id.encode(
      std::span<u8>(request.data() + 6U, request.size() - 6U));
  CHECK(first.has_value());
  CHECK(first.value() == 5U);
  const Expected<usize, FieldbusError> second = property.encode(
      std::span<u8>(request.data() + 11U, request.size() - 11U));
  CHECK(second.has_value());
  CHECK(second.value() == 2U);
  CHECK(request[6] == 0x0CU);
  CHECK(request[7] == 0x00U);
  CHECK(request[8] == 0x00U);
  CHECK(request[9] == 0x00U);
  CHECK(request[10] == 0x01U);
  CHECK(request[11] == 0x19U);
  CHECK(request[12] == 0x55U);

  ApduTag decoded{};
  const Expected<usize, FieldbusError> decoded_first = ApduTag::decode(
      std::span<const u8>(request.data() + 6U, request.size() - 6U), decoded);
  CHECK(decoded_first.has_value());
  CHECK(decoded_first.value() == 5U);
  CHECK(decoded.number == 0U);
  CHECK(decoded.tag_class == ApduTagClass::context);
  CHECK(decoded.length == 4U);
  CHECK(decoded.value[3] == 0x01U);

  ApduTag opening{};
  opening.number = 3U;
  opening.tag_class = ApduTagClass::context;
  opening.type = ApduTagType::opening;
  std::array<u8, 8> tag_buffer{};
  const Expected<usize, FieldbusError> opening_encoded = opening.encode(
      std::span<u8>(tag_buffer.data(), tag_buffer.size()));
  CHECK(opening_encoded.has_value());
  CHECK(opening_encoded.value() == 1U);
  CHECK(tag_buffer[0] == 0x3EU);

  ApduTag closing{};
  closing.number = 3U;
  closing.tag_class = ApduTagClass::context;
  closing.type = ApduTagType::closing;
  const Expected<usize, FieldbusError> closing_encoded = closing.encode(
      std::span<u8>(tag_buffer.data(), tag_buffer.size()));
  CHECK(closing_encoded.has_value());
  CHECK(tag_buffer[0] == 0x3FU);

  ApduTag decoded_closing{};
  const Expected<usize, FieldbusError> closing_decoded = ApduTag::decode(
      std::span<const u8>(tag_buffer.data(), 1U), decoded_closing);
  CHECK(closing_decoded.has_value());
  CHECK(decoded_closing.type == ApduTagType::closing);
  CHECK(decoded_closing.tag_class == ApduTagClass::context);
  CHECK(decoded_closing.number == 3U);

  CHECK(mstp_data_crc(
            std::span<const u8>(request.data(), request.size())) == 0x87FEU);

  // The matching data-expecting-reply header is 05 03 01 00 0D; its header
  // CRC is 0x98, so a receiver validates both scopes of the same frame.
  constexpr std::array<u8, 5> kReadPropertyHeader{0x05U, 0x03U, 0x01U, 0x00U,
                                                  0x0DU};
  CHECK(mstp_header_crc(std::span<const u8>(kReadPropertyHeader.data(),
                                            kReadPropertyHeader.size())) ==
        0x98U);
}

void test_apdu_malformed_tags() {
  constexpr std::array<u8, 3> kShortExtendedLength{0x25U, 0x05U, 0xAAU};
  ApduTag tag{};
  const Expected<usize, FieldbusError> too_short = ApduTag::decode(
      std::span<const u8>(kShortExtendedLength.data(),
                          kShortExtendedLength.size()),
      tag);
  CHECK(!too_short.has_value());
  CHECK(too_short.error() == FieldbusError::bad_length);

  constexpr std::array<u8, 2> kBadExtendedTag{0xF0U, 0xFFU};
  const Expected<usize, FieldbusError> bad_tag = ApduTag::decode(
      std::span<const u8>(kBadExtendedTag.data(), kBadExtendedTag.size()),
      tag);
  CHECK(!bad_tag.has_value());
  CHECK(bad_tag.error() == FieldbusError::bad_tag);

  constexpr std::array<u8, 3> kExtendedTagNumber{0xF9U, 0x14U, 0xAAU};
  const Expected<usize, FieldbusError> extended = ApduTag::decode(
      std::span<const u8>(kExtendedTagNumber.data(),
                          kExtendedTagNumber.size()),
      tag);
  CHECK(extended.has_value());
  CHECK(extended.value() == 3U);
  CHECK(tag.number == 20U);
  CHECK(tag.tag_class == ApduTagClass::context);
}

void test_token_state_transitions() {
  BacnetTokenState token{1U};
  CHECK(token.phase() == BacnetMasterPhase::idle);
  CHECK(token.receive_token(0U, 1'000U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::use_token);
  CHECK(token.deadline_ms() == 1'020U);
  CHECK(token.tokens_since_poll() == 1U);

  CHECK(token.use_complete(true, 1'010U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::wait_for_reply);
  CHECK(token.deadline_ms() == 1'265U);

  CHECK(token.reply_timeout(1'100U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::done_with_token);
  CHECK(token.reply_timeouts() == 1U);

  CHECK(token.pass_token(2U, 1'200U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::pass_token);
  CHECK(token.next_mac() == 2U);
  CHECK(token.deadline_ms() == 1'700U);

  // The first silence retries the token; the second declares it lost and arms
  // the long Tpoll_for_master window.
  CHECK(token.on_silence(1'700U).has_value());
  CHECK(token.token_retries() == 1U);
  CHECK(token.deadline_ms() == 2'200U);
  const Expected<void, FieldbusError> lost = token.on_silence(2'200U);
  CHECK(!lost.has_value());
  CHECK(lost.error() == FieldbusError::token_lost);
  CHECK(token.phase() == BacnetMasterPhase::no_token);
  CHECK(token.deadline_ms() == 2'200U + 1'780U);

  CHECK(token.poll_for_master(3'980U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::poll_for_master);
  CHECK(token.poll_target() == 2U);
  CHECK(token.deadline_ms() == 3'990U);
  CHECK(token.poll_timeout(3'990U).has_value());
  CHECK(token.poll_target() == 3U);
  CHECK(token.poll_reply(3U, 4'000U).has_value());
  CHECK(token.phase() == BacnetMasterPhase::pass_token);
}

void test_duplicate_mac_rejection() {
  BacnetMstp node{3U};
  CHECK(node.master_count() == 1U);
  CHECK(node.has_master(3U));
  CHECK(node.add_master(5U).has_value());
  CHECK(node.master_count() == 2U);

  const Expected<void, FieldbusError> duplicate = node.add_master(5U);
  CHECK(!duplicate.has_value());
  CHECK(duplicate.error() == FieldbusError::duplicate_mac);

  const Expected<void, FieldbusError> own_duplicate = node.add_master(3U);
  CHECK(!own_duplicate.has_value());
  CHECK(own_duplicate.error() == FieldbusError::duplicate_mac);

  const Expected<void, FieldbusError> invalid = node.add_master(200U);
  CHECK(!invalid.has_value());
  CHECK(invalid.error() == FieldbusError::bad_length);

  CHECK(node.next_master() == 5U);
  CHECK(node.token().receive_token(0U, 1'900U).has_value());
  const Expected<u8, FieldbusError> next = node.pass_token(2'000U);
  CHECK(next.has_value());
  CHECK(next.value() == 5U);
  CHECK(node.token().phase() == BacnetMasterPhase::pass_token);
}

void test_lontalk_backoff() {
  LonTalkCsma quiet_a{0x12345678U, 2U};
  LonTalkCsma quiet_b{0x12345678U, 2U};
  CHECK(quiet_a.probability_256() == 256U);
  CHECK(quiet_a.next_slot() == 2U);
  CHECK(quiet_b.next_slot() == 2U);
  CHECK(quiet_a.last_slot() == quiet_b.last_slot());

  LonTalkCsma high{0x12345678U, 0U};
  LonTalkCsma low{0x12345678U, 3U};
  CHECK(high.next_slot() == 0U);
  CHECK(low.next_slot() == 3U);
  CHECK(high.slot_delay_us(high.last_slot()) <
        low.slot_delay_us(low.last_slot()));

  LonTalkCsma contended{0x12345678U, 2U};
  CHECK(contended.next_slot() == 2U);
  contended.on_collision();
  CHECK(contended.backlog() == 1U);
  CHECK(contended.collisions() == 1U);
  CHECK(contended.probability_256() == 128U);
  const u8 retry = contended.next_slot();
  CHECK(retry == 29U);
  CHECK(contended.attempts() == 2U);
  CHECK(retry < 16U + 64U);
  contended.on_success();
  CHECK(contended.backlog() == 0U);
  CHECK(contended.next_slot() == 2U);
}

void test_second_baud_rate() {
  CHECK(mstp_baud_supported(9'600U));
  CHECK(mstp_baud_supported(76'800U));
  CHECK(!mstp_baud_supported(115'200U));
  CHECK(mstp_frame_abort_ms(9'600U) == 7U);
  CHECK(mstp_frame_abort_ms(76'800U) == 1U);

  const BacnetTokenBudget slow{9'600U, 32U, 50U};
  const BacnetTokenBudget fast{76'800U, 32U, 50U};
  CHECK(slow.rotation_ms() > fast.rotation_ms());
  CHECK(slow.rotation_ms() == 10'266U);
  CHECK(fast.rotation_ms() == 8'283U);
}

}  // namespace

int main() {
  test_known_crc_vectors();
  test_frame_round_trip();
  test_frame_rejections();
  test_read_property_apdu();
  test_apdu_malformed_tags();
  test_token_state_transitions();
  test_duplicate_mac_rejection();
  test_lontalk_backoff();
  test_second_baud_rate();
  return embedded::test::finish("test_ch26");
}