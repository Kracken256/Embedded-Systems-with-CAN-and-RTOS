#pragma once
// ---------------------------------------------------------------------------
//  Industrial wireless: BLE connection scheduling and LoRaWAN airtime.
//
//  Two radios, one engineering question: does the worst case fit the
//  application deadline? The header answers it with integer arithmetic only.
//
//    BleLinkScheduler  connection interval in 1.25 ms units, slave latency,
//                      supervision timeout, worst-case latency, ATT payload
//                      throughput, LL packet time, and 1M/2M PHY selection.
//
//    LoRaWanMac        spreading factor, bandwidth, coding rate, preamble,
//                      symbol time, Semtech time-on-air, low-data-rate
//                      optimization, and the 1 percent EU868 duty cycle.
//
//    LinkBudget        transmit power, antenna gains, cable loss, receiver
//                      sensitivity, fade margin, and log-distance path loss.
//                      Maximum range is an integer number of metres, found by
//                      a bounded binary search over a fixed-point log10.
//
//  The invariants are the tests:
//
//      worst-case BLE latency = (slave_latency + 1) * connection_interval
//      LoRa symbol time       = 2^SF / BW
//      duty-cycle interval    = time_on_air * 1000 / duty_cycle_permille
//      link closes            = P_tx + G_tx + G_rx - L(d) - M >= S
//
//  Every fallible operation returns Expected<T, WirelessError>. There is no
//  heap, no exception, no RTTI, no virtual dispatch, and no global mutable
//  state. All members are constexpr and noexcept.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing at every
//  conversion, no pointer arithmetic, no reinterpret_cast, no magic number
//  without a named constant, and one error type ordered by the stage that
//  rejected the request.
// ---------------------------------------------------------------------------

#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::proto::wireless {

// The error enum is ordered by the stage that rejected the request, not by
// severity. `none` is the healthy value. A caller that ignores a result gets
// a [[nodiscard]] warning because every producing function carries it.
enum class WirelessError : u8 {
  none = 0,
  bad_interval = 1,
  latency_range = 2,
  timeout_range = 3,
  deadline_missed = 4,
  bad_sf = 5,
  bad_bw = 6,
  bad_cr = 7,
  duty_cycle = 8,
  link_budget = 9,
  payload_too_large = 10,
};

// ---------------------------------------------------------------------------
//  BLE constants. The connection interval grid is 1.25 ms, the supervision
//  timeout grid is 10 ms, and the slave latency is a 16-bit field whose
//  normative ceiling is 499 skipped connection events.
// ---------------------------------------------------------------------------

inline constexpr u16 kBleMinConnectionIntervalUnits = 6u;      // 7.5 ms
inline constexpr u16 kBleMaxConnectionIntervalUnits = 3200u;   // 4 s
inline constexpr u16 kBleMinSlaveLatency = 0u;
inline constexpr u16 kBleMaxSlaveLatency = 499u;
inline constexpr u16 kBleMinSupervisionTimeoutUnits = 10u;     // 100 ms
inline constexpr u16 kBleMaxSupervisionTimeoutUnits = 3200u;   // 32 s
inline constexpr u32 kBleConnectionIntervalUnitUs = 1250u;
inline constexpr u32 kBleSupervisionTimeoutUnitUs = 10000u;

// ATT MTU: 23 bytes is the unchanged default, 247 bytes is the largest ATT
// PDU that fits a 251-byte LL payload after the four-byte L2CAP header.
inline constexpr u16 kBleMinAttMtu = 23u;
inline constexpr u16 kBleMaxAttMtu = 247u;
inline constexpr u16 kBleAttNotificationHeaderBytes = 3u;  // opcode + handle
inline constexpr u16 kBleL2capHeaderBytes = 4u;

// LL packet overhead: preamble, access address, LL header, MIC is absent for
// an unencrypted link, and CRC. The 1M PHY uses a one-byte preamble and the
// 2M PHY uses a two-byte preamble.
inline constexpr u32 kBle1MPreambleBytes = 1u;
inline constexpr u32 kBle2MPreambleBytes = 2u;
inline constexpr u32 kBleAccessAddressBytes = 4u;
inline constexpr u32 kBleLlHeaderBytes = 2u;
inline constexpr u32 kBleCrcBytes = 3u;
inline constexpr u32 kBleIfsUs = 150u;
inline constexpr u32 kBle1MBitRateKbps = 1000u;
inline constexpr u32 kBle2MBitRateKbps = 2000u;

enum class BlePhy : u8 {
  le_1m = 0,
  le_2m = 1,
};

// ---------------------------------------------------------------------------
//  BLE link scheduler.
//
//  The connection event is the unit of opportunity. The master opens an event
//  at every anchor point, the slave answers one T_IFS (150 us) later, and the
//  event closes when neither side has another packet. Slave latency lets the
//  slave skip L consecutive events without being considered lost, so a
//  notification produced just after a skipped event waits (L + 1) intervals.
//
//  Throughput is payload-limited: N packets per event, each carrying an ATT
//  notification of (MTU - 3) application bytes. Inter-frame spacing is
//  included in the event duration but not in the throughput numerator, so the
//  result is the upper bound the application can plan against.
// ---------------------------------------------------------------------------

struct BleLinkScheduler {
  u16 connection_interval_units{24u};   // 30 ms
  u16 slave_latency{0u};
  u16 supervision_timeout_units{300u};  // 3 s
  u16 att_mtu{247u};
  u8 packets_per_event{1u};
  BlePhy phy{BlePhy::le_1m};

  [[nodiscard]] constexpr u32 connection_interval_us() const noexcept {
    return static_cast<u32>(connection_interval_units) *
           kBleConnectionIntervalUnitUs;
  }

  [[nodiscard]] constexpr u32 supervision_timeout_us() const noexcept {
    return static_cast<u32>(supervision_timeout_units) *
           kBleSupervisionTimeoutUnitUs;
  }

  // The invariant of the chapter. A slave may ignore `slave_latency` events,
  // so the next guaranteed transmit opportunity is (latency + 1) intervals
  // after the last one. It is never latency * interval.
  [[nodiscard]] constexpr u32 worst_case_latency_us() const noexcept {
    return (static_cast<u32>(slave_latency) + 1u) * connection_interval_us();
  }

  [[nodiscard]] constexpr u32 application_payload_bytes() const noexcept {
    if (att_mtu <= kBleAttNotificationHeaderBytes) {
      return 0u;
    }
    return static_cast<u32>(att_mtu - kBleAttNotificationHeaderBytes);
  }

  [[nodiscard]] constexpr u32 ll_payload_bytes() const noexcept {
    return static_cast<u32>(att_mtu) + static_cast<u32>(kBleL2capHeaderBytes);
  }

  [[nodiscard]] constexpr u32 preamble_bytes() const noexcept {
    return (phy == BlePhy::le_2m) ? kBle2MPreambleBytes : kBle1MPreambleBytes;
  }

  // Total octets on the air for one LL packet, excluding the inter-frame
  // spacing that follows it. The MIC is absent because the model is an
  // unencrypted notification link; encryption adds four bytes.
  [[nodiscard]] constexpr u32 packet_bytes() const noexcept {
    return preamble_bytes() + kBleAccessAddressBytes + kBleLlHeaderBytes +
           ll_payload_bytes() + kBleCrcBytes;
  }

  [[nodiscard]] constexpr u32 packet_time_us() const noexcept {
    const u32 rate_kbps =
        (phy == BlePhy::le_2m) ? kBle2MBitRateKbps : kBle1MBitRateKbps;
    const u64 bits = static_cast<u64>(packet_bytes()) * 8u;
    return static_cast<u32>((bits * 1000u) / static_cast<u64>(rate_kbps));
  }

  [[nodiscard]] constexpr u32 event_duration_us() const noexcept {
    if (packets_per_event == 0u) {
      return 0u;
    }
    const u32 packets = static_cast<u32>(packets_per_event);
    const u32 last_packet = packets - 1u;
    return packets * packet_time_us() + last_packet * kBleIfsUs;
  }

  [[nodiscard]] constexpr bool event_fits_interval() const noexcept {
    return event_duration_us() < connection_interval_us();
  }

  // Payload-limited application throughput in bit/s. The denominator is the
  // connection interval, not the event duration: the event is the burst and
  // the interval is the period the application experiences.
  [[nodiscard]] constexpr u32 throughput_bps() const noexcept {
    const u32 interval_us = connection_interval_us();
    if (interval_us == 0u) {
      return 0u;
    }
    const u64 payload_bits =
        static_cast<u64>(packets_per_event) *
        static_cast<u64>(application_payload_bytes()) * 8u;
    return static_cast<u32>((payload_bits * 1'000'000u) /
                            static_cast<u64>(interval_us));
  }

  // Validation is ordered: interval, latency, timeout, payload, event fit.
  // The Bluetooth Core specification requires the supervision timeout to be
  // strictly larger than twice the worst-case latency; equality is a link
  // that supervises itself to death.
  [[nodiscard]] constexpr Expected<void, WirelessError>
  validate() const noexcept {
    if (connection_interval_units < kBleMinConnectionIntervalUnits ||
        connection_interval_units > kBleMaxConnectionIntervalUnits) {
      return unexpected(WirelessError::bad_interval);
    }
    if (slave_latency > kBleMaxSlaveLatency) {
      return unexpected(WirelessError::latency_range);
    }
    if (supervision_timeout_units < kBleMinSupervisionTimeoutUnits ||
        supervision_timeout_units > kBleMaxSupervisionTimeoutUnits) {
      return unexpected(WirelessError::timeout_range);
    }
    if (supervision_timeout_us() <= 2u * worst_case_latency_us()) {
      return unexpected(WirelessError::timeout_range);
    }
    if (att_mtu < kBleMinAttMtu || att_mtu > kBleMaxAttMtu) {
      return unexpected(WirelessError::payload_too_large);
    }
    if (!event_fits_interval()) {
      return unexpected(WirelessError::bad_interval);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, WirelessError>
  meets_deadline(const u32 deadline_us) const noexcept {
    const auto valid = validate();
    if (!valid.has_value()) {
      return unexpected(valid.error());
    }
    if (deadline_us == 0u || worst_case_latency_us() > deadline_us) {
      return unexpected(WirelessError::deadline_missed);
    }
    return {};
  }

  // The largest slave latency whose worst case still fits the deadline:
  //
  //     L_max = floor(deadline / interval) - 1
  //
  // capped at the protocol ceiling. A deadline shorter than one interval has
  // no answer and is reported as deadline_missed.
  [[nodiscard]] constexpr Expected<u16, WirelessError>
  max_slave_latency_for(const u32 deadline_us) const noexcept {
    const auto valid = validate();
    if (!valid.has_value()) {
      return unexpected(valid.error());
    }
    const u32 interval_us = connection_interval_us();
    if (interval_us == 0u) {
      return unexpected(WirelessError::bad_interval);
    }
    const u32 opportunities = deadline_us / interval_us;
    if (opportunities == 0u) {
      return unexpected(WirelessError::deadline_missed);
    }
    u32 latency = opportunities - 1u;
    if (latency > static_cast<u32>(kBleMaxSlaveLatency)) {
      latency = static_cast<u32>(kBleMaxSlaveLatency);
    }
    return static_cast<u16>(latency);
  }
};

// ---------------------------------------------------------------------------
//  LoRa PHY and LoRaWAN MAC constants.
//
//  The symbol time is 2^SF / BW. The Semtech time-on-air formula adds the
//  preamble, the explicit header (8 symbols), and the payload symbols:
//
//      n_payload = 8 + max(ceil((8 PL - 4 SF + 28 + 16 CRC - 20 IH)
//                               / (4 (SF - 2 DE))) * (CR + 4), 0)
//
//  DE is the low-data-rate optimization: one when the symbol time is at least
//  16 ms, which is SF11/SF12 at 125 kHz and SF12 at 250 kHz.
// ---------------------------------------------------------------------------

inline constexpr u8 kLoRaMinSpreadingFactor = 7u;
inline constexpr u8 kLoRaMaxSpreadingFactor = 12u;
inline constexpr u8 kLoRaMinCodingRate = 1u;   // 4/5
inline constexpr u8 kLoRaMaxCodingRate = 4u;   // 4/8
inline constexpr u32 kLoRaBandwidth125kHz = 125000u;
inline constexpr u32 kLoRaBandwidth250kHz = 250000u;
inline constexpr u32 kLoRaBandwidth500kHz = 500000u;
inline constexpr u32 kLoRaSymbolTimeThresholdUs = 16000u;  // DE above this
inline constexpr u16 kLoRaEu868DutyCyclePermille = 10u;    // 1 percent
inline constexpr u16 kLoRaUs915DutyCyclePermille = 1000u;  // no duty cycle
inline constexpr u32 kLoRaMaxPayloadBytes = 255u;
inline constexpr u16 kLoRaMinPreambleSymbols = 6u;

enum class LoRaRegion : u8 {
  eu868 = 0,
  us915 = 1,
};

enum class LoRaDeviceClass : u8 {
  a = 0,
  b = 1,
  c = 2,
};

enum class LoRaJoinMode : u8 {
  otaa = 0,
  abp = 1,
};

// ---------------------------------------------------------------------------
//  LoRaWAN MAC timing model.
//
//  The device class is stored because the receive-window policy differs:
//  class A opens two short windows after each uplink, class B adds scheduled
//  ping slots, and class C keeps the receiver open except while transmitting.
//  The join mode is stored because OTAA spends airtime on the join request
//  and accept, while ABP has no join exchange. Neither field changes the
//  time-on-air arithmetic; both change the budget the network server must
//  reserve.
// ---------------------------------------------------------------------------

struct LoRaWanMac {
  u8 spreading_factor{9u};
  u32 bandwidth_hz{kLoRaBandwidth125kHz};
  u8 coding_rate{1u};                  // 1..4 means 4/5..4/8
  u16 preamble_symbols{8u};
  u16 duty_cycle_permille{kLoRaEu868DutyCyclePermille};
  LoRaRegion region{LoRaRegion::eu868};
  LoRaDeviceClass device_class{LoRaDeviceClass::a};
  LoRaJoinMode join_mode{LoRaJoinMode::otaa};
  bool header_enabled{true};           // explicit header
  bool crc_enabled{true};              // uplink CRC

  [[nodiscard]] constexpr bool bandwidth_supported() const noexcept {
    return bandwidth_hz == kLoRaBandwidth125kHz ||
           bandwidth_hz == kLoRaBandwidth250kHz ||
           bandwidth_hz == kLoRaBandwidth500kHz;
  }

  // PHY validation only. The regional rules reject the combinations a
  // LoRaWAN regional parameter set does not define: EU868 has no 500 kHz
  // uplink, US915 has no 250 kHz uplink and no 125 kHz SF11/SF12 uplink.
  [[nodiscard]] constexpr Expected<void, WirelessError>
  validate_phy() const noexcept {
    if (spreading_factor < kLoRaMinSpreadingFactor ||
        spreading_factor > kLoRaMaxSpreadingFactor) {
      return unexpected(WirelessError::bad_sf);
    }
    if (!bandwidth_supported()) {
      return unexpected(WirelessError::bad_bw);
    }
    if (coding_rate < kLoRaMinCodingRate ||
        coding_rate > kLoRaMaxCodingRate) {
      return unexpected(WirelessError::bad_cr);
    }
    if (region == LoRaRegion::eu868 && bandwidth_hz == kLoRaBandwidth500kHz) {
      return unexpected(WirelessError::bad_bw);
    }
    if (region == LoRaRegion::us915 && bandwidth_hz == kLoRaBandwidth250kHz) {
      return unexpected(WirelessError::bad_bw);
    }
    if (region == LoRaRegion::us915 && bandwidth_hz == kLoRaBandwidth125kHz &&
        spreading_factor > 10u) {
      return unexpected(WirelessError::bad_sf);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, WirelessError>
  validate() const noexcept {
    const auto phy = validate_phy();
    if (!phy.has_value()) {
      return unexpected(phy.error());
    }
    if (duty_cycle_permille == 0u || duty_cycle_permille > 1000u) {
      return unexpected(WirelessError::duty_cycle);
    }
    if (preamble_symbols < kLoRaMinPreambleSymbols) {
      return unexpected(WirelessError::bad_cr);
    }
    return {};
  }

  [[nodiscard]] constexpr bool low_data_rate_optimize() const noexcept {
    if (!bandwidth_supported()) {
      return false;
    }
    const u64 symbol_us = (static_cast<u64>(1u) << spreading_factor) *
                          1'000'000u / static_cast<u64>(bandwidth_hz);
    return symbol_us >= static_cast<u64>(kLoRaSymbolTimeThresholdUs);
  }

  // T_sym = 2^SF / BW, in whole microseconds. Every supported combination
  // produces an integer because the bandwidth is a multiple of 125 kHz and
  // 2^SF * 1e6 / BW is 8, 4, or 2 times 2^SF.
  [[nodiscard]] constexpr Expected<u32, WirelessError>
  symbol_time_us() const noexcept {
    const auto phy = validate_phy();
    if (!phy.has_value()) {
      return unexpected(phy.error());
    }
    const u64 symbol_us = (static_cast<u64>(1u) << spreading_factor) *
                          1'000'000u / static_cast<u64>(bandwidth_hz);
    return static_cast<u32>(symbol_us);
  }

  [[nodiscard]] static constexpr i32 ceil_div(const i32 numerator,
                                               const i32 denominator) noexcept {
    // Denominator is positive for every legal SF. C++ truncates toward zero,
    // which is already the ceiling for a negative numerator; a positive
    // numerator needs the usual add-denominator-minus-one correction.
    if (numerator >= 0) {
      return (numerator + denominator - 1) / denominator;
    }
    return numerator / denominator;
  }

  // Number of PHY symbols occupied by the payload, including the eight
  // symbols of the explicit header and the optional CRC.
  [[nodiscard]] constexpr Expected<u32, WirelessError>
  payload_symbol_count(const u32 payload_bytes) const noexcept {
    const auto phy = validate_phy();
    if (!phy.has_value()) {
      return unexpected(phy.error());
    }
    if (payload_bytes > kLoRaMaxPayloadBytes) {
      return unexpected(WirelessError::payload_too_large);
    }
    const i32 sf = static_cast<i32>(spreading_factor);
    const i32 de = low_data_rate_optimize() ? 1 : 0;
    const i32 implicit_header = header_enabled ? 0 : 1;
    const i32 crc = crc_enabled ? 1 : 0;
    const i32 numerator = 8 * static_cast<i32>(payload_bytes) - 4 * sf + 28 +
                          16 * crc - 20 * implicit_header;
    const i32 denominator = 4 * (sf - 2 * de);
    i32 blocks = ceil_div(numerator, denominator);
    if (blocks < 0) {
      blocks = 0;
    }
    const i32 rate = static_cast<i32>(coding_rate) + 4;
    return static_cast<u32>(8 + blocks * rate);
  }

  // T_on = (N_pre + 4.25) T_sym + n_payload T_sym. The preamble term is
  // evaluated as (4 N_pre + 17) T_sym / 4 so no floating point is needed.
  [[nodiscard]] constexpr Expected<u32, WirelessError>
  time_on_air_us(const u32 payload_bytes) const noexcept {
    const auto symbol = symbol_time_us();
    if (!symbol.has_value()) {
      return unexpected(symbol.error());
    }
    const auto symbols = payload_symbol_count(payload_bytes);
    if (!symbols.has_value()) {
      return unexpected(symbols.error());
    }
    const u64 preamble_us =
        (static_cast<u64>(4u * preamble_symbols + 17u) *
         static_cast<u64>(symbol.value())) /
        4u;
    const u64 payload_us =
        static_cast<u64>(symbols.value()) * static_cast<u64>(symbol.value());
    return static_cast<u32>(preamble_us + payload_us);
  }

  // The shortest interval between two uplink starts that keeps the duty cycle
  // at or below the configured fraction:
  //
  //     T_interval >= T_on * 1000 / duty_cycle_permille
  //
  // At 1 percent the multiplier is 100; at 100 percent it is 1.
  [[nodiscard]] constexpr Expected<u64, WirelessError>
  next_uplink_us(const u32 payload_bytes) const noexcept {
    const auto valid = validate();
    if (!valid.has_value()) {
      return unexpected(valid.error());
    }
    const auto airtime = time_on_air_us(payload_bytes);
    if (!airtime.has_value()) {
      return unexpected(airtime.error());
    }
    const u64 numerator =
        static_cast<u64>(airtime.value()) * 1000u +
        static_cast<u64>(duty_cycle_permille) - 1u;
    return numerator / static_cast<u64>(duty_cycle_permille);
  }

  [[nodiscard]] constexpr Expected<void, WirelessError>
  check_duty_cycle(const u64 interval_us,
                   const u32 payload_bytes) const noexcept {
    const auto required = next_uplink_us(payload_bytes);
    if (!required.has_value()) {
      return unexpected(required.error());
    }
    if (interval_us < required.value()) {
      return unexpected(WirelessError::duty_cycle);
    }
    return {};
  }
};

// ---------------------------------------------------------------------------
//  Link budget and log-distance path loss.
//
//  The Friis equation in dB is
//
//      P_r = P_t + G_t + G_r - L(d)
//
//  and the log-distance model replaces free-space loss with
//
//      L(d) = L(d0) + 10 n log10(d / d0)
//
//  where L(d0) is the measured or calculated loss at the reference distance,
//  1 m in this header. The link closes with a fade margin M when
//
//      P_t + G_t + G_r - L(d) - M >= S
//
//  which solves for the maximum range
//
//      d_max = d0 10^((P_t + G_t + G_r - L0 - S - M) / (10 n)).
//
//  log10 is evaluated in Q16.16 by squaring a normalized mantissa; the binary
//  search then finds the largest integer metre that still closes the link.
// ---------------------------------------------------------------------------

inline constexpr i32 kLinkBudgetReferenceDistanceM = 1;
inline constexpr u32 kLinkBudgetMaxRangeM = 1'000'000u;  // 1000 km search box
inline constexpr u32 kLinkBudgetMinExponentMilli = 1000u;  // n = 1.0
inline constexpr u32 kLinkBudgetMaxExponentMilli = 6000u;  // n = 6.0
inline constexpr u32 kLinkBudgetLog2Q16Scale = 65536u;
inline constexpr i64 kLinkBudgetLog10Of2Q16 = 19728;  // 0.30103 * 65536

// Integer floor of log2(x) for x >= 1. The loop is bounded by the 20-bit
// distance domain and is never executed with a zero argument.
[[nodiscard]] constexpr u32 wireless_floor_log2(u64 value) noexcept {
  u32 result = 0u;
  while (value > 1u) {
    value >>= 1u;
    ++result;
  }
  return result;
}

// log2(x) in Q16.16. The mantissa is normalized to [1, 2) in Q31, then
// squared sixteen times; each squaring that reaches 2 contributes one
// fractional bit. The square of a 31-bit mantissa fits a u64.
[[nodiscard]] constexpr u32 wireless_log2_q16(const u64 value) noexcept {
  if (value == 0u) {
    return 0u;
  }
  const u32 integer_part = wireless_floor_log2(value);
  u64 mantissa = (value << 30u) >> integer_part;
  u32 fraction = 0u;
  for (u32 bit_index = 0u; bit_index < 16u; ++bit_index) {
    mantissa = (mantissa * mantissa) >> 30u;
    fraction <<= 1u;
    if (mantissa >= (1ull << 31u)) {
      fraction |= 1u;
      mantissa >>= 1u;
    }
  }
  return (integer_part << 16u) | fraction;
}

// log10(x) in Q16.16 from log2(x) times log10(2).
[[nodiscard]] constexpr u32 wireless_log10_q16(const u64 value) noexcept {
  const u64 product =
      static_cast<u64>(wireless_log2_q16(value)) * kLinkBudgetLog10Of2Q16;
  return static_cast<u32>(product >> 16u);
}

struct LinkBudget {
  i32 tx_power_dbm{14};
  i32 tx_gain_dbi{2};
  i32 rx_gain_dbi{2};
  i32 cable_loss_db{1};
  i32 sensitivity_dbm{-129};
  u32 fade_margin_db{10u};
  i32 reference_loss_db{31};          // free-space loss at 1 m, 868 MHz
  u32 path_loss_exponent_milli{2750u};  // n = 2.75

  [[nodiscard]] constexpr i32 budget_db() const noexcept {
    const i64 budget = static_cast<i64>(tx_power_dbm) + tx_gain_dbi +
                       rx_gain_dbi - cable_loss_db - sensitivity_dbm -
                       static_cast<i64>(fade_margin_db);
    return static_cast<i32>(budget);
  }

  // Path loss in milli-dB. `10 * n_milli * log10(d)` is already milli-dB
  // because n_milli carries the factor of 1000 that the dB conversion needs.
  [[nodiscard]] constexpr i32 loss_milli_db(const u32 distance_m) const noexcept {
    if (distance_m == 0u) {
      return 1'000'000;  // 1000 dB, larger than any legal budget here
    }
    const u32 log10_q16 = wireless_log10_q16(distance_m);
    const i64 loss = static_cast<i64>(reference_loss_db) * 1000 +
                     (10ll * static_cast<i64>(path_loss_exponent_milli) *
                      static_cast<i64>(log10_q16)) /
                         65536ll;
    return static_cast<i32>(loss);
  }

  // Largest integer metre whose path loss does not exceed the budget. Zero
  // means the link does not close even at the 1 m reference distance.
  [[nodiscard]] constexpr u32 max_range_m() const noexcept {
    if (path_loss_exponent_milli < kLinkBudgetMinExponentMilli ||
        path_loss_exponent_milli > kLinkBudgetMaxExponentMilli ||
        reference_loss_db < 0) {
      return 0u;
    }
    const i64 budget_mdb = static_cast<i64>(budget_db()) * 1000ll;
    const i64 reference_mdb = static_cast<i64>(reference_loss_db) * 1000ll;
    if (budget_mdb <= reference_mdb) {
      return 0u;
    }
    u32 low = 1u;
    u32 high = kLinkBudgetMaxRangeM;
    while (low < high) {
      const u32 middle = low + (high - low + 1u) / 2u;
      if (static_cast<i64>(loss_milli_db(middle)) <= budget_mdb) {
        low = middle;
      } else {
        high = middle - 1u;
      }
    }
    return low;
  }

  [[nodiscard]] constexpr Expected<void, WirelessError>
  validate() const noexcept {
    if (path_loss_exponent_milli < kLinkBudgetMinExponentMilli ||
        path_loss_exponent_milli > kLinkBudgetMaxExponentMilli) {
      return unexpected(WirelessError::link_budget);
    }
    if (reference_loss_db < 0) {
      return unexpected(WirelessError::link_budget);
    }
    if (max_range_m() == 0u) {
      return unexpected(WirelessError::link_budget);
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<u32, WirelessError>
  range_m() const noexcept {
    const auto valid = validate();
    if (!valid.has_value()) {
      return unexpected(valid.error());
    }
    return max_range_m();
  }
};

}  // namespace embedded::proto::wireless