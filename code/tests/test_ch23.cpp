#include "fieldbus/ch23_profibus.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::Expected;
using embedded::proto::fieldbus::FieldbusError;
using embedded::proto::fieldbus::MbpGasGroup;
using embedded::proto::fieldbus::MbpSafety;
using embedded::proto::fieldbus::MbpSegment;
using embedded::proto::fieldbus::ProfibusFdl;
using embedded::proto::fieldbus::ProfibusFrame;
using embedded::proto::fieldbus::ProfibusFrameKind;
using embedded::proto::fieldbus::ProfibusMasterState;
using embedded::proto::fieldbus::ProfibusTokenRing;
using embedded::proto::fieldbus::ProfibusWire;
using embedded::u32;
using embedded::u8;
using embedded::usize;

constexpr std::array<u8, 6> kFcsInput{0x03U, 0x02U, 0x5DU, 0x01U, 0x02U,
                                       0x03U};
constexpr std::array<u8, 12> kExpectedSd2{0x68U, 0x06U, 0xF9U, 0x68U,
                                          0x03U, 0x02U, 0x5DU, 0x01U,
                                          0x02U, 0x03U, 0x68U, 0x16U};
constexpr std::array<u8, 6> kExpectedSd1{0x10U, 0x03U, 0x02U, 0x49U, 0x4EU,
                                          0x16U};
constexpr std::array<u8, 3> kExpectedToken{0xDCU, 0x03U, 0x02U};

static_assert(ProfibusFdl::fcs(
                  std::span<const u8>(kFcsInput.data(), kFcsInput.size())) ==
                  0x68U,
              "FCS of the worked SD2 frame");
static_assert(ProfibusFdl::length_code(3U) == 6U,
              "LE counts DA, SA, FC, and the PDU");

[[nodiscard]] ProfibusFrame make_sd2_frame() noexcept {
  ProfibusFrame frame{};
  frame.kind = ProfibusFrameKind::sd2;
  frame.da = 0x03U;
  frame.sa = 0x02U;
  frame.fc = 0x5DU;  // SRD high, FCB=0, FCV=1
  frame.length = 3U;
  frame.data[0] = 0x01U;
  frame.data[1] = 0x02U;
  frame.data[2] = 0x03U;
  return frame;
}

void test_fdl_round_trip() {
  const ProfibusFrame frame = make_sd2_frame();
  const Expected<ProfibusWire, FieldbusError> encoded =
      ProfibusFdl::encode(frame);
  CHECK(encoded.has_value());
  CHECK(encoded.value().length == 12U);
  for (usize index = 0U; index < kExpectedSd2.size(); ++index) {
    CHECK(encoded.value().bytes[index] == kExpectedSd2[index]);
  }

  const Expected<ProfibusFrame, FieldbusError> decoded =
      ProfibusFdl::decode(encoded.value().view());
  CHECK(decoded.has_value());
  CHECK(decoded.value().kind == ProfibusFrameKind::sd2);
  CHECK(decoded.value().da == 0x03U);
  CHECK(decoded.value().sa == 0x02U);
  CHECK(decoded.value().fc == 0x5DU);
  CHECK(decoded.value().length == 3U);
  CHECK(decoded.value().data[0] == 0x01U);
  CHECK(decoded.value().data[1] == 0x02U);
  CHECK(decoded.value().data[2] == 0x03U);

  ProfibusFrame sd1{};
  sd1.kind = ProfibusFrameKind::sd1;
  sd1.da = 0x03U;
  sd1.sa = 0x02U;
  sd1.fc = 0x49U;
  const Expected<ProfibusWire, FieldbusError> encoded_sd1 =
      ProfibusFdl::encode(sd1);
  CHECK(encoded_sd1.has_value());
  CHECK(encoded_sd1.value().length == 6U);
  for (usize index = 0U; index < kExpectedSd1.size(); ++index) {
    CHECK(encoded_sd1.value().bytes[index] == kExpectedSd1[index]);
  }
  const Expected<ProfibusFrame, FieldbusError> decoded_sd1 =
      ProfibusFdl::decode(encoded_sd1.value().view());
  CHECK(decoded_sd1.has_value());
  CHECK(decoded_sd1.value().kind == ProfibusFrameKind::sd1);

  ProfibusFrame token{};
  token.kind = ProfibusFrameKind::token;
  token.da = 0x03U;
  token.sa = 0x02U;
  const Expected<ProfibusWire, FieldbusError> encoded_token =
      ProfibusFdl::encode(token);
  CHECK(encoded_token.has_value());
  CHECK(encoded_token.value().length == 3U);
  for (usize index = 0U; index < kExpectedToken.size(); ++index) {
    CHECK(encoded_token.value().bytes[index] == kExpectedToken[index]);
  }
  const Expected<ProfibusFrame, FieldbusError> decoded_token =
      ProfibusFdl::decode(encoded_token.value().view());
  CHECK(decoded_token.has_value());
  CHECK(decoded_token.value().kind == ProfibusFrameKind::token);
}

void test_fdl_rejections() {
  const ProfibusFrame frame = make_sd2_frame();
  const Expected<ProfibusWire, FieldbusError> encoded =
      ProfibusFdl::encode(frame);
  CHECK(encoded.has_value());

  std::array<u8, 255> damaged = encoded.value().bytes;
  damaged[7] = 0x04U;  // change a PDU byte without recomputing FCS
  const Expected<ProfibusFrame, FieldbusError> bad_fcs = ProfibusFdl::decode(
      std::span<const u8>(damaged.data(), static_cast<usize>(encoded.value().length)));
  CHECK(!bad_fcs.has_value());
  CHECK(bad_fcs.error() == FieldbusError::fcs_mismatch);

  damaged = encoded.value().bytes;
  damaged[0] = 0x11U;  // not one of SD1, SD2, SD3, SD4
  const Expected<ProfibusFrame, FieldbusError> bad_delimiter =
      ProfibusFdl::decode(std::span<const u8>(
          damaged.data(), static_cast<usize>(encoded.value().length)));
  CHECK(!bad_delimiter.has_value());
  CHECK(bad_delimiter.error() == FieldbusError::bad_delimiter);

  damaged = encoded.value().bytes;
  damaged[2] = 0xF8U;  // LEr is no longer the complement of LE
  const Expected<ProfibusFrame, FieldbusError> bad_length = ProfibusFdl::decode(
      std::span<const u8>(damaged.data(), static_cast<usize>(encoded.value().length)));
  CHECK(!bad_length.has_value());
  CHECK(bad_length.error() == FieldbusError::bad_length);

  const Expected<ProfibusFrame, FieldbusError> short_frame = ProfibusFdl::decode(
      std::span<const u8>(encoded.value().bytes.data(), 8U));
  CHECK(!short_frame.has_value());
  CHECK(short_frame.error() == FieldbusError::truncated);

  ProfibusFrame zero_length{};
  zero_length.kind = ProfibusFrameKind::sd2;
  zero_length.length = 0U;
  const Expected<ProfibusWire, FieldbusError> rejected =
      ProfibusFdl::encode(zero_length);
  CHECK(!rejected.has_value());
  CHECK(rejected.error() == FieldbusError::bad_length);
}

void test_timing_admission() {
  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      timing32 = ProfibusTokenRing::derive_timings(1500000U, 32U, 400U);
  CHECK(timing32.has_value());
  CHECK(timing32.value().t_slot_bits == 300U);
  CHECK(timing32.value().t_sdr_bits == 150U);
  CHECK(timing32.value().t_bit_ns == 666U);
  CHECK(timing32.value().t_tr_bits == 19712U);
  CHECK(timing32.value().t_trr_bits == 20000U);

  ProfibusTokenRing ring{1U};
  CHECK(ring.state() == ProfibusMasterState::w_start);
  const Expected<void, FieldbusError> admitted = ring.admit(timing32.value());
  CHECK(admitted.has_value());
  CHECK(ring.state() == ProfibusMasterState::w_token);

  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      timing33 = ProfibusTokenRing::derive_timings(1500000U, 33U, 400U);
  CHECK(timing33.has_value());
  CHECK(timing33.value().t_tr_bits == 20328U);
  ProfibusTokenRing overflow_ring{1U};
  const Expected<void, FieldbusError> rejected =
      overflow_ring.admit(timing33.value());
  CHECK(!rejected.has_value());
  CHECK(rejected.error() == FieldbusError::ttr_exceeded);
  CHECK(overflow_ring.state() == ProfibusMasterState::w_start);

  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      timing500 = ProfibusTokenRing::derive_timings(500000U, 16U, 400U);
  CHECK(timing500.has_value());
  CHECK(timing500.value().t_slot_bits == 200U);
  CHECK(timing500.value().t_sdr_bits == 100U);
  CHECK(timing500.value().t_bit_ns == 2000U);
  CHECK(timing500.value().t_tr_bits == 9856U);

  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      bad_baud = ProfibusTokenRing::derive_timings(1234567U, 32U, 400U);
  CHECK(!bad_baud.has_value());
  CHECK(bad_baud.error() == FieldbusError::unsupported_baud);

  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      no_stations = ProfibusTokenRing::derive_timings(1500000U, 0U, 400U);
  CHECK(!no_stations.has_value());
  CHECK(no_stations.error() == FieldbusError::bad_length);
}

void test_token_ring() {
  ProfibusTokenRing ring{1U};
  CHECK(ring.add_station(1U, true).has_value());
  CHECK(ring.add_station(5U, true).has_value());
  CHECK(ring.add_station(9U, true).has_value());
  CHECK(ring.station_count() == 3U);
  CHECK(ring.active_count() == 3U);
  CHECK(ring.next_active(1U).value() == 5U);
  CHECK(ring.next_active(9U).value() == 1U);

  const Expected<embedded::proto::fieldbus::ProfibusTiming, FieldbusError>
      timing = ProfibusTokenRing::derive_timings(1500000U, 3U, 400U);
  CHECK(timing.has_value());
  CHECK(ring.admit(timing.value()).has_value());
  CHECK(ring.receive_token(19000U).has_value());
  CHECK(ring.state() == ProfibusMasterState::w_user);
  CHECK(ring.rotation_bits() == 19000U);
  CHECK(ring.use_token(500U).has_value());
  CHECK(ring.rotation_bits() == 19500U);
  const Expected<u8, FieldbusError> next = ring.pass_token();
  CHECK(next.has_value());
  CHECK(next.value() == 5U);
  CHECK(ring.state() == ProfibusMasterState::w_ctrl);
  CHECK(ring.token_target() == 5U);
  CHECK(ring.token_passed().has_value());
  CHECK(ring.state() == ProfibusMasterState::w_token);

  CHECK(ring.receive_token(19500U).has_value());
  const Expected<void, FieldbusError> over_budget = ring.use_token(1000U);
  CHECK(!over_budget.has_value());
  CHECK(over_budget.error() == FieldbusError::token_hold_exceeded);
  CHECK(ring.rotation_bits() == 19500U);

  CHECK(ring.pass_token().has_value());
  CHECK(ring.token_failed().has_value());
  CHECK(ring.token_failed().has_value());
  const Expected<void, FieldbusError> exhausted = ring.token_failed();
  CHECK(!exhausted.has_value());
  CHECK(exhausted.error() == FieldbusError::retry_exhausted);
  CHECK(ring.state() == ProfibusMasterState::w_start);

  CHECK(ring.add_station(5U, true).error() ==
        FieldbusError::duplicate_station);
  CHECK(ring.add_station(200U, true).error() == FieldbusError::bad_address);

  ProfibusTokenRing empty_ring{2U};
  CHECK(empty_ring.next_active(2U).error() ==
        FieldbusError::no_active_station);
}

void test_mbp_segment() {
  const MbpSegment accepted{10U, 15U, 800U, 20U, 40U, 44U, 2U,
                            MbpGasGroup::iic};
  CHECK(MbpSafety::segment_current_ma(accepted) == 150U);
  CHECK(MbpSafety::check(accepted).has_value());
  const Expected<u32, FieldbusError> voltage =
      MbpSafety::far_end_voltage_mv(accepted);
  CHECK(voltage.has_value());
  CHECK(voltage.value() == 11956U);

  const MbpSegment current_over{32U, 20U, 400U, 10U, 20U, 44U, 2U,
                                MbpGasGroup::iic};
  const Expected<void, FieldbusError> current_result =
      MbpSafety::check(current_over);
  CHECK(!current_result.has_value());
  CHECK(current_result.error() == FieldbusError::current_over_budget);

  const MbpSegment power_over{25U, 15U, 400U, 10U, 20U, 44U, 2U,
                              MbpGasGroup::iic};
  const Expected<void, FieldbusError> power_result =
      MbpSafety::check(power_over);
  CHECK(!power_result.has_value());
  CHECK(power_result.error() == FieldbusError::energy_over_limit);

  const MbpSegment iib_current{31U, 15U, 400U, 10U, 20U, 44U, 2U,
                               MbpGasGroup::iib};
  const Expected<void, FieldbusError> iib_result =
      MbpSafety::check(iib_current);
  CHECK(!iib_result.has_value());
  CHECK(iib_result.error() == FieldbusError::current_over_budget);

  const MbpSegment long_spur{10U, 15U, 800U, 45U, 40U, 44U, 2U,
                             MbpGasGroup::iic};
  CHECK(MbpSafety::check(long_spur).error() ==
        FieldbusError::spur_too_long);

  const MbpSegment long_trunk{10U, 15U, 1200U, 20U, 40U, 44U, 2U,
                              MbpGasGroup::iic};
  CHECK(MbpSafety::check(long_trunk).error() ==
        FieldbusError::cable_too_long);

  const MbpSegment no_terminator{10U, 15U, 800U, 20U, 40U, 44U, 0U,
                                 MbpGasGroup::iic};
  CHECK(MbpSafety::check(no_terminator).error() ==
        FieldbusError::bad_termination);

  const MbpSegment voltage_drop{10U, 15U, 1900U, 20U, 40U, 44U, 2U,
                                MbpGasGroup::iib};
  const Expected<void, FieldbusError> voltage_result =
      MbpSafety::check(voltage_drop);
  CHECK(!voltage_result.has_value());
  CHECK(voltage_result.error() == FieldbusError::voltage_out_of_range);

  CHECK(MbpSafety::max_current_ma(MbpGasGroup::iic) == 380U);
  CHECK(MbpSafety::max_current_ma(MbpGasGroup::iib) == 460U);
  CHECK(MbpSafety::kTerminationOhm == 100U);
  CHECK(MbpSafety::kCableInductanceUhPerKm == 1100U);
  CHECK(MbpSafety::kTerminationCapacitanceNf == 1000U);
  CHECK(MbpSafety::cable_energy_uj(150U, 1000U) == 12U);
  CHECK(MbpSafety::gas_energy_limit_uj(MbpGasGroup::iic) == 17U);
  CHECK(MbpSafety::gas_energy_limit_uj(MbpGasGroup::iib) == 70U);

  const MbpSegment group_energy{20U, 15U, 400U, 20U, 40U, 44U, 2U,
                                MbpGasGroup::iic};
  CHECK(MbpSafety::check(group_energy).error() ==
        FieldbusError::energy_over_limit);
  const MbpSegment group_energy_iib{20U, 15U, 400U, 20U, 40U, 44U, 2U,
                                    MbpGasGroup::iib};
  CHECK(MbpSafety::check(group_energy_iib).has_value());
}

}  // namespace

int main() {
  test_fdl_round_trip();
  test_fdl_rejections();
  test_timing_admission();
  test_token_ring();
  test_mbp_segment();
  return embedded::test::finish("test_ch23");
}