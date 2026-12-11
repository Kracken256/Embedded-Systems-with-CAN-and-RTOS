#include "wireless/ch36_ble_lora.hpp"

#include "test_support.hpp"

namespace {

using embedded::Expected;
using embedded::proto::wireless::BleLinkScheduler;
using embedded::proto::wireless::BlePhy;
using embedded::proto::wireless::kLoRaBandwidth125kHz;
using embedded::proto::wireless::kLoRaBandwidth250kHz;
using embedded::proto::wireless::kLoRaBandwidth500kHz;
using embedded::proto::wireless::LinkBudget;
using embedded::proto::wireless::LoRaRegion;
using embedded::proto::wireless::LoRaWanMac;
using embedded::proto::wireless::WirelessError;
using embedded::u16;
using embedded::u32;
using embedded::u64;
using embedded::u8;

constexpr BleLinkScheduler kLine4{36u, 0u, 300u, 247u,
                                  static_cast<u8>(1u), BlePhy::le_1m};

constexpr BleLinkScheduler kLine4Latency3{36u, 3u, 300u, 247u,
                                           static_cast<u8>(1u), BlePhy::le_1m};

constexpr BleLinkScheduler kFast{6u, 0u, 300u, 247u,
                                 static_cast<u8>(1u), BlePhy::le_1m};

constexpr BleLinkScheduler kFast2M{6u, 0u, 300u, 247u,
                                   static_cast<u8>(1u), BlePhy::le_2m};

constexpr LoRaWanMac kSf7{7u, kLoRaBandwidth125kHz, 1u, 8u, 10u,
                          LoRaRegion::eu868};
constexpr LoRaWanMac kSf9{9u, kLoRaBandwidth125kHz, 1u, 8u, 10u,
                          LoRaRegion::eu868};
constexpr LoRaWanMac kSf12{12u, kLoRaBandwidth125kHz, 1u, 8u, 10u,
                           LoRaRegion::eu868};
constexpr LoRaWanMac kSf9Bw250{9u, kLoRaBandwidth250kHz, 1u, 8u, 10u,
                               LoRaRegion::eu868};
constexpr LoRaWanMac kSf9Bw500{9u, kLoRaBandwidth500kHz, 1u, 8u, 10u,
                               LoRaRegion::us915};

constexpr LinkBudget kLoRaLink{};
constexpr LinkBudget kOneKilometre{14, 2, 2, 1, -129, 10u, 31, 3500u};
constexpr LinkBudget kBelowOneKilometre{14, 2, 2, 1, -129, 11u, 31, 3500u};
constexpr LinkBudget kNoLink{14, 2, 2, 1, -129, 200u, 31, 2750u};
constexpr LinkBudget kBleLink{0, 0, 0, 0, -95, 10u, 40, 2500u};

}  // namespace

int main() {
  // ---------------------------------------------------------------------
  //  BLE: 36 units is 45 ms. The worst case with zero slave latency is one
  //  interval; the exact deadline passes and one microsecond less fails.
  // ---------------------------------------------------------------------
  CHECK(kLine4.connection_interval_us() == 45'000u);
  CHECK(kLine4.worst_case_latency_us() == 45'000u);

  constexpr auto exact_deadline = kLine4.meets_deadline(45'000u);
  CHECK(exact_deadline.has_value());

  constexpr auto one_microsecond_short = kLine4.meets_deadline(44'999u);
  CHECK(!one_microsecond_short.has_value());
  if (!one_microsecond_short.has_value()) {
    CHECK(one_microsecond_short.error() == WirelessError::deadline_missed);
  }

  // Three skipped events multiply the interval by four, not by three:
  // (3 + 1) * 45 ms = 180 ms, which misses the 100 ms bearing deadline.
  CHECK(kLine4Latency3.worst_case_latency_us() == 180'000u);
  constexpr auto latency_miss = kLine4Latency3.meets_deadline(100'000u);
  CHECK(!latency_miss.has_value());
  if (!latency_miss.has_value()) {
    CHECK(latency_miss.error() == WirelessError::deadline_missed);
  }

  constexpr auto max_latency = kLine4Latency3.max_slave_latency_for(100'000u);
  CHECK(max_latency.has_value());
  if (max_latency.has_value()) {
    CHECK(max_latency.value() == static_cast<u16>(1u));
  }

  // The interval grid and the supervision timeout grid.
  CHECK(kFast.connection_interval_us() == 7'500u);
  CHECK(kFast.worst_case_latency_us() == 7'500u);

  // ---------------------------------------------------------------------
  //  BLE throughput: 244 application bytes per notification, one packet per
  //  event, divided by the connection interval. The 2M PHY halves the packet
  //  time but does not change the payload-limited throughput.
  // ---------------------------------------------------------------------
  CHECK(kFast.throughput_bps() == 260'266u);
  CHECK(kLine4.throughput_bps() == 43'377u);
  CHECK(kLine4.throughput_bps() < kFast.throughput_bps());

  CHECK(kFast.application_payload_bytes() == 244u);
  CHECK(kFast.packet_bytes() == 261u);
  CHECK(kFast.packet_time_us() == 2'088u);
  CHECK(kFast.event_duration_us() == 2'088u);
  CHECK(kFast.event_fits_interval());

  CHECK(kFast2M.packet_bytes() == 262u);
  CHECK(kFast2M.packet_time_us() == 1'048u);
  CHECK(kFast2M.throughput_bps() == kFast.throughput_bps());

  // Two packets per event include one inter-frame space.
  constexpr BleLinkScheduler kTwoPackets{24u, 0u, 300u, 247u,
                                          static_cast<u8>(2u), BlePhy::le_1m};
  CHECK(kTwoPackets.event_duration_us() == 4'326u);
  CHECK(kTwoPackets.throughput_bps() == 130'133u);

  // ---------------------------------------------------------------------
  //  BLE rejection paths, one per validation stage.
  // ---------------------------------------------------------------------
  constexpr BleLinkScheduler kShortInterval{5u, 0u, 300u, 247u,
                                             static_cast<u8>(1u),
                                             BlePhy::le_1m};
  constexpr auto short_interval = kShortInterval.validate();
  CHECK(!short_interval.has_value());
  if (!short_interval.has_value()) {
    CHECK(short_interval.error() == WirelessError::bad_interval);
  }

  constexpr BleLinkScheduler kLongInterval{3201u, 0u, 300u, 247u,
                                            static_cast<u8>(1u),
                                            BlePhy::le_1m};
  constexpr auto long_interval = kLongInterval.validate();
  CHECK(!long_interval.has_value());
  if (!long_interval.has_value()) {
    CHECK(long_interval.error() == WirelessError::bad_interval);
  }

  constexpr BleLinkScheduler kTooMuchLatency{24u, 500u, 300u, 247u,
                                              static_cast<u8>(1u),
                                              BlePhy::le_1m};
  constexpr auto too_much_latency = kTooMuchLatency.validate();
  CHECK(!too_much_latency.has_value());
  if (!too_much_latency.has_value()) {
    CHECK(too_much_latency.error() == WirelessError::latency_range);
  }

  // The Core specification requires the supervision timeout to exceed twice
  // the worst-case latency. 360 ms is exactly twice 180 ms and is refused;
  // 370 ms is the first legal value above it.
  constexpr BleLinkScheduler kTimeoutEqual{36u, 3u, 36u, 247u,
                                            static_cast<u8>(1u),
                                            BlePhy::le_1m};
  constexpr auto timeout_equal = kTimeoutEqual.validate();
  CHECK(!timeout_equal.has_value());
  if (!timeout_equal.has_value()) {
    CHECK(timeout_equal.error() == WirelessError::timeout_range);
  }

  constexpr BleLinkScheduler kTimeoutAbove{36u, 3u, 37u, 247u,
                                            static_cast<u8>(1u),
                                            BlePhy::le_1m};
  constexpr auto timeout_above = kTimeoutAbove.validate();
  CHECK(timeout_above.has_value());

  constexpr BleLinkScheduler kTimeoutBelowMinimum{24u, 0u, 9u, 247u,
                                                   static_cast<u8>(1u),
                                                   BlePhy::le_1m};
  constexpr auto timeout_below_minimum = kTimeoutBelowMinimum.validate();
  CHECK(!timeout_below_minimum.has_value());
  if (!timeout_below_minimum.has_value()) {
    CHECK(timeout_below_minimum.error() == WirelessError::timeout_range);
  }

  constexpr BleLinkScheduler kSmallMtu{24u, 0u, 300u, 22u,
                                       static_cast<u8>(1u), BlePhy::le_1m};
  constexpr auto small_mtu = kSmallMtu.validate();
  CHECK(!small_mtu.has_value());
  if (!small_mtu.has_value()) {
    CHECK(small_mtu.error() == WirelessError::payload_too_large);
  }

  // Four 2.088 ms packets plus three 150 us gaps exceed a 7.5 ms interval.
  constexpr BleLinkScheduler kEventTooLong{6u, 0u, 300u, 247u,
                                            static_cast<u8>(4u),
                                            BlePhy::le_1m};
  constexpr auto event_too_long = kEventTooLong.validate();
  CHECK(!event_too_long.has_value());
  if (!event_too_long.has_value()) {
    CHECK(event_too_long.error() == WirelessError::bad_interval);
  }

  // ---------------------------------------------------------------------
  //  LoRa symbol time: 2^SF / BW. SF9 at 125 kHz is exactly 4096 us.
  // ---------------------------------------------------------------------
  constexpr auto sf9_symbol = kSf9.symbol_time_us();
  CHECK(sf9_symbol.has_value());
  if (sf9_symbol.has_value()) {
    CHECK(sf9_symbol.value() == 4'096u);
  }
  CHECK(!kSf9.low_data_rate_optimize());

  constexpr auto sf7_symbol = kSf7.symbol_time_us();
  CHECK(sf7_symbol.has_value());
  if (sf7_symbol.has_value()) {
    CHECK(sf7_symbol.value() == 1'024u);
  }

  constexpr auto sf12_symbol = kSf12.symbol_time_us();
  CHECK(sf12_symbol.has_value());
  if (sf12_symbol.has_value()) {
    CHECK(sf12_symbol.value() == 32'768u);
  }
  CHECK(kSf12.low_data_rate_optimize());

  // A second bandwidth: SF9 at 250 kHz is half the symbol time.
  constexpr auto sf9_bw250_symbol = kSf9Bw250.symbol_time_us();
  CHECK(sf9_bw250_symbol.has_value());
  if (sf9_bw250_symbol.has_value()) {
    CHECK(sf9_bw250_symbol.value() == 2'048u);
  }

  constexpr auto sf9_bw500_symbol = kSf9Bw500.symbol_time_us();
  CHECK(sf9_bw500_symbol.has_value());
  if (sf9_bw500_symbol.has_value()) {
    CHECK(sf9_bw500_symbol.value() == 1'024u);
  }

  // ---------------------------------------------------------------------
  //  LoRa time-on-air: exact value for SF9/125 kHz, 20 bytes, CR 4/5,
  //  eight preamble symbols, explicit header, CRC on. SF7 < SF9 < SF12.
  // ---------------------------------------------------------------------
  constexpr auto sf9_air = kSf9.time_on_air_us(20u);
  CHECK(sf9_air.has_value());
  if (sf9_air.has_value()) {
    CHECK(sf9_air.value() == 185'344u);
  }

  constexpr auto sf7_air = kSf7.time_on_air_us(20u);
  constexpr auto sf12_air = kSf12.time_on_air_us(20u);
  CHECK(sf7_air.has_value());
  CHECK(sf12_air.has_value());
  if (sf7_air.has_value() && sf9_air.has_value() && sf12_air.has_value()) {
    CHECK(sf7_air.value() == 56'576u);
    CHECK(sf12_air.value() == 1'318'912u);
    CHECK(sf7_air.value() < sf9_air.value());
    CHECK(sf9_air.value() < sf12_air.value());
  }

  // The airtime is monotonic in payload length as well. Twenty and
  // twenty-one bytes still share one coding block, so the next step needs
  // enough bytes to cross a block boundary.
  constexpr auto sf9_air_25 = kSf9.time_on_air_us(25u);
  CHECK(sf9_air_25.has_value());
  if (sf9_air.has_value() && sf9_air_25.has_value()) {
    CHECK(sf9_air.value() < sf9_air_25.value());
  }

  // Second bandwidth: SF9/250 kHz is exactly half the SF9/125 kHz airtime.
  constexpr auto sf9_bw250_air = kSf9Bw250.time_on_air_us(20u);
  CHECK(sf9_bw250_air.has_value());
  if (sf9_bw250_air.has_value() && sf9_air.has_value()) {
    CHECK(sf9_bw250_air.value() == 92'672u);
    CHECK(sf9_bw250_air.value() * 2u == sf9_air.value());
  }

  // ---------------------------------------------------------------------
  //  Duty cycle: 1 percent means the next uplink waits 100 airtimes. The
  //  exact boundary passes; one microsecond earlier fails.
  // ---------------------------------------------------------------------
  constexpr auto sf9_required = kSf9.next_uplink_us(20u);
  CHECK(sf9_required.has_value());
  if (sf9_required.has_value()) {
    CHECK(sf9_required.value() == 18'534'400ull);
  }

  constexpr auto duty_exact = kSf9.check_duty_cycle(18'534'400ull, 20u);
  CHECK(duty_exact.has_value());

  constexpr auto duty_early = kSf9.check_duty_cycle(18'534'399ull, 20u);
  CHECK(!duty_early.has_value());
  if (!duty_early.has_value()) {
    CHECK(duty_early.error() == WirelessError::duty_cycle);
  }

  constexpr LoRaWanMac kNoDutyCycle{9u, kLoRaBandwidth125kHz, 1u, 8u, 1000u,
                                     LoRaRegion::eu868};
  constexpr auto no_duty_required = kNoDutyCycle.next_uplink_us(20u);
  CHECK(no_duty_required.has_value());
  if (no_duty_required.has_value() && sf9_air.has_value()) {
    CHECK(no_duty_required.value() == static_cast<u64>(sf9_air.value()));
  }

  constexpr LoRaWanMac kZeroDutyCycle{9u, kLoRaBandwidth125kHz, 1u, 8u, 0u,
                                      LoRaRegion::eu868};
  constexpr auto zero_duty = kZeroDutyCycle.validate();
  CHECK(!zero_duty.has_value());
  if (!zero_duty.has_value()) {
    CHECK(zero_duty.error() == WirelessError::duty_cycle);
  }

  // ---------------------------------------------------------------------
  //  LoRa PHY rejection paths.
  // ---------------------------------------------------------------------
  constexpr LoRaWanMac kBadSf{6u, kLoRaBandwidth125kHz, 1u, 8u, 10u,
                              LoRaRegion::eu868};
  constexpr auto bad_sf = kBadSf.symbol_time_us();
  CHECK(!bad_sf.has_value());
  if (!bad_sf.has_value()) {
    CHECK(bad_sf.error() == WirelessError::bad_sf);
  }

  constexpr LoRaWanMac kBadBandwidth{9u, 200'000u, 1u, 8u, 10u,
                                     LoRaRegion::eu868};
  constexpr auto bad_bandwidth = kBadBandwidth.symbol_time_us();
  CHECK(!bad_bandwidth.has_value());
  if (!bad_bandwidth.has_value()) {
    CHECK(bad_bandwidth.error() == WirelessError::bad_bw);
  }

  constexpr LoRaWanMac kBadCodingRate{9u, kLoRaBandwidth125kHz, 5u, 8u, 10u,
                                      LoRaRegion::eu868};
  constexpr auto bad_coding_rate = kBadCodingRate.symbol_time_us();
  CHECK(!bad_coding_rate.has_value());
  if (!bad_coding_rate.has_value()) {
    CHECK(bad_coding_rate.error() == WirelessError::bad_cr);
  }

  // EU868 has no 500 kHz uplink; US915 has no 250 kHz uplink.
  constexpr LoRaWanMac kEu500{9u, kLoRaBandwidth500kHz, 1u, 8u, 10u,
                              LoRaRegion::eu868};
  constexpr auto eu500 = kEu500.symbol_time_us();
  CHECK(!eu500.has_value());
  if (!eu500.has_value()) {
    CHECK(eu500.error() == WirelessError::bad_bw);
  }

  constexpr LoRaWanMac kUs250{9u, kLoRaBandwidth250kHz, 1u, 8u, 10u,
                              LoRaRegion::us915};
  constexpr auto us250 = kUs250.symbol_time_us();
  CHECK(!us250.has_value());
  if (!us250.has_value()) {
    CHECK(us250.error() == WirelessError::bad_bw);
  }

  constexpr LoRaWanMac kUsSf11{11u, kLoRaBandwidth125kHz, 1u, 8u, 10u,
                               LoRaRegion::us915};
  constexpr auto us_sf11 = kUsSf11.symbol_time_us();
  CHECK(!us_sf11.has_value());
  if (!us_sf11.has_value()) {
    CHECK(us_sf11.error() == WirelessError::bad_sf);
  }

  constexpr auto oversized = kSf9.time_on_air_us(256u);
  CHECK(!oversized.has_value());
  if (!oversized.has_value()) {
    CHECK(oversized.error() == WirelessError::payload_too_large);
  }

  // ---------------------------------------------------------------------
  //  Link budget: the default LoRa link closes at about 6.5 km. At a 3.5
  //  path-loss exponent the same budget closes at 1000 m, and one extra dB
  //  of fade margin drops the range below 1000 m.
  // ---------------------------------------------------------------------
  CHECK(kLoRaLink.budget_db() == 136);
  constexpr auto lora_range = kLoRaLink.range_m();
  CHECK(lora_range.has_value());
  if (lora_range.has_value()) {
    CHECK(lora_range.value() > 6'000u);
    CHECK(lora_range.value() < 7'000u);
  }

  constexpr auto one_km = kOneKilometre.range_m();
  CHECK(one_km.has_value());
  if (one_km.has_value()) {
    CHECK(one_km.value() == 1'000u);
  }

  constexpr auto below_one_km = kBelowOneKilometre.range_m();
  CHECK(below_one_km.has_value());
  if (below_one_km.has_value()) {
    CHECK(below_one_km.value() < 1'000u);
  }

  constexpr auto no_link = kNoLink.range_m();
  CHECK(!no_link.has_value());
  if (!no_link.has_value()) {
    CHECK(no_link.error() == WirelessError::link_budget);
  }
  CHECK(kNoLink.max_range_m() == 0u);

  constexpr auto ble_range = kBleLink.range_m();
  CHECK(ble_range.has_value());
  if (ble_range.has_value()) {
    CHECK(ble_range.value() == 63u);
  }

  // Path loss grows by exactly 10 n dB per decade of distance.
  constexpr auto loss_1m = kOneKilometre.loss_milli_db(1u);
  constexpr auto loss_10m = kOneKilometre.loss_milli_db(10u);
  constexpr auto loss_100m = kOneKilometre.loss_milli_db(100u);
  constexpr auto loss_1000m = kOneKilometre.loss_milli_db(1'000u);
  CHECK(loss_10m - loss_1m >= 34'900);
  CHECK(loss_10m - loss_1m <= 35'100);
  CHECK(loss_100m - loss_10m >= 34'900);
  CHECK(loss_1000m - loss_100m >= 34'900);

  constexpr LinkBudget kBadExponent{14, 2, 2, 1, -129, 10u, 31, 500u};
  constexpr auto bad_exponent = kBadExponent.validate();
  CHECK(!bad_exponent.has_value());
  if (!bad_exponent.has_value()) {
    CHECK(bad_exponent.error() == WirelessError::link_budget);
  }

  return embedded::test::finish("test_ch36");
}