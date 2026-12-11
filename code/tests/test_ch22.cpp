#include "serial/ch22_onewire_lin_sent.hpp"

#include "test_support.hpp"

namespace {

using embedded::hal::serial::kLinMaxData;
using embedded::hal::serial::kLinMaxSlots;
using embedded::hal::serial::LinSchedule;
using embedded::hal::serial::OneWireError;
using embedded::hal::serial::OneWirePower;
using embedded::hal::serial::OneWireSearch;
using embedded::hal::serial::OneWireRomCode;
using embedded::hal::serial::SentDecoder;
using embedded::hal::serial::SerialError;
using embedded::u8;

// The classic 1-Wire ROM: family 0x02, serial 0x1C B8 01 00 00 00, CRC 0xA2.
constexpr OneWireRomCode rom_0{{0x02u, 0x1Cu, 0xB8u, 0x01u, 0x00u, 0x00u, 0x00u, 0xA2u}};
constexpr OneWireRomCode rom_1{{0x28u, 0xFFu, 0x64u, 0x1Eu, 0x4Bu, 0x46u, 0x00u, 0xAAu}};

// A ROM whose CRC byte does not match the first seven bytes: the search must
// refuse it with `rom_crc` instead of returning a corrupt code.
constexpr OneWireRomCode rom_bad{{0x02u, 0x1Cu, 0xB8u, 0x01u, 0x00u, 0x00u, 0x00u, 0xA1u}};

constexpr std::array<OneWireRomCode, OneWireSearch::kMaxDevices> devices{{
    rom_0,
    rom_1,
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
}};

constexpr std::array<OneWireRomCode, OneWireSearch::kMaxDevices> faulty_devices{{
    rom_bad,
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
    OneWireRomCode{},
}};

}  // namespace

int main() {
  // ------------------------------------------------------------------
  // 1-Wire CRC-8. The CRC over all eight bytes of a valid ROM is zero,
  // so a device answer is self-checking.
  // ------------------------------------------------------------------
  CHECK(rom_0.crc8() == 0xA2u);
  CHECK(rom_0.crc_ok());
  CHECK(rom_1.crc8() == 0xAAu);
  CHECK(rom_1.crc_ok());
  CHECK(!rom_bad.crc_ok());

  // ------------------------------------------------------------------
  // 1-Wire binary-tree ROM search: two devices, then the tree exhausts.
  // ------------------------------------------------------------------
  OneWireSearch search{devices, static_cast<u8>(2u)};
  CHECK(search.present());

  const auto first = search.next();
  CHECK(first.has_value());
  if (first.has_value()) {
    // The search enumerates in ROM bit order, least significant bit first:
    // 0x28 and 0x02 first differ at bit 1, where 0x28 carries the zero.
    CHECK(first.value() == rom_1);
    CHECK(first.value().family() == 0x28u);
  }
  CHECK(search.found() == static_cast<u8>(1u));

  const auto second = search.next();
  CHECK(second.has_value());
  if (second.has_value()) {
    CHECK(second.value() == rom_0);
  }
  CHECK(search.found() == static_cast<u8>(2u));

  const auto third = search.next();
  CHECK(!third.has_value());
  if (!third.has_value()) {
    CHECK(third.error() == OneWireError::search_exhausted);
  }

  // A silent bus is a presence failure, not an empty ROM code.
  OneWireSearch empty{};
  CHECK(!empty.present());
  const auto nothing = empty.next();
  CHECK(!nothing.has_value());
  if (!nothing.has_value()) {
    CHECK(nothing.error() == OneWireError::no_presence);
  }

  // An over-capacity device count is rejected, not truncated to the array.
  OneWireSearch over{devices, static_cast<u8>(9u)};
  CHECK(!over.present());
  const auto overflow = over.next();
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == OneWireError::slot_violation);
  }

  // A device that answers with a corrupt CRC is rejected at the ROM stage.
  OneWireSearch faulty{faulty_devices, static_cast<u8>(1u)};
  const auto corrupt_rom = faulty.next();
  CHECK(!corrupt_rom.has_value());
  if (!corrupt_rom.has_value()) {
    CHECK(corrupt_rom.error() == OneWireError::rom_crc);
  }
  CHECK(faulty.found() == static_cast<u8>(0u));

  // ------------------------------------------------------------------
  // 1-Wire parasitic power: the charge in the network and the currents.
  // ------------------------------------------------------------------
  constexpr OneWirePower power{};
  CHECK(power.charge_nc() == 12u);
  CHECK(power.max_slave_current_ua() == 200u);
  CHECK(power.strong_pullup_current_ua() == 2'000u);

  // The weak pull-up alone cannot run a slave that draws 1.5 mA; the strong
  // pull-up can. This is the invariant behind the strong-pull-up switch.
  CHECK(power.max_slave_current_ua() < 1'500u);
  CHECK(power.strong_pullup_current_ua() > 1'500u);

  // A rail below the slave's minimum stores no usable charge, and the
  // subtraction must not wrap.
  OneWirePower dead{};
  dead.minimum_mv = 6'000u;
  CHECK(dead.charge_nc() == 0u);
  CHECK(dead.strong_pullup_current_ua() == 0u);

  // ------------------------------------------------------------------
  // LIN 2.2A nominal timing at 19.2 kbit/s.
  // ------------------------------------------------------------------
  LinSchedule schedule{};
  const auto baud_ok = schedule.set_baud(19'200u);
  CHECK(baud_ok.has_value());
  CHECK(schedule.bit_time_ns() == 52'083u);
  CHECK(schedule.frame_time_ns(static_cast<u8>(8u)) == 6'458'292u);
  CHECK(schedule.frame_time_ns(static_cast<u8>(4u)) == 4'374'972u);

  // Each response byte adds exactly ten bit times: the arithmetic identity
  // the schedule table is built on.
  CHECK(schedule.frame_time_ns(static_cast<u8>(8u)) -
            schedule.frame_time_ns(static_cast<u8>(7u)) ==
        10u * schedule.bit_time_ns());

  // A rate outside the LIN band is a configuration error, not a slower bus.
  const auto baud_high = schedule.set_baud(30'000u);
  CHECK(!baud_high.has_value());
  if (!baud_high.has_value()) {
    CHECK(baud_high.error() == SerialError::invalid_baud);
  }
  const auto baud_low = schedule.set_baud(500u);
  CHECK(!baud_low.has_value());
  if (!baud_low.has_value()) {
    CHECK(baud_low.error() == SerialError::invalid_baud);
  }
  CHECK(schedule.set_baud(19'200u).has_value());

  // ------------------------------------------------------------------
  // LIN protected identifier and its parity.
  // ------------------------------------------------------------------
  const auto pid_master = LinSchedule::protected_id(0x3Cu);
  CHECK(pid_master.has_value());
  if (pid_master.has_value()) {
    CHECK(pid_master.value() == 0x3Cu);
  }
  const auto pid_slave = LinSchedule::protected_id(0x3Du);
  CHECK(pid_slave.has_value());
  if (pid_slave.has_value()) {
    CHECK(pid_slave.value() == 0x7Du);
  }
  const auto pid_out_of_range = LinSchedule::protected_id(0x40u);
  CHECK(!pid_out_of_range.has_value());
  if (!pid_out_of_range.has_value()) {
    CHECK(pid_out_of_range.error() == OneWireError::slot_violation);
  }

  CHECK(LinSchedule::parity_ok(0x3Cu));
  CHECK(LinSchedule::parity_ok(0x7Du));
  CHECK(!LinSchedule::parity_ok(0x3Du));

  // ------------------------------------------------------------------
  // LIN enhanced checksum: CRC-8 over the protected identifier and data.
  // ------------------------------------------------------------------
  const std::array<u8, kLinMaxData> data4{{
      0x11u, 0x22u, 0x33u, 0x44u, 0x00u, 0x00u, 0x00u, 0x00u}};
  CHECK(LinSchedule::checksum8(0x3Cu, data4, static_cast<u8>(4u)) == 0x44u);

  // ------------------------------------------------------------------
  // LIN schedule table and the frame-versus-slot check.
  // ------------------------------------------------------------------
  const std::array<u8, kLinMaxData> data8{{
      0x01u, 0x02u, 0x03u, 0x04u, 0x05u, 0x06u, 0x07u, 0x08u}};
  const auto cfg = schedule.configure(0u, 0x3Cu, data8, static_cast<u8>(8u),
                                      10'000u);
  CHECK(cfg.has_value());
  const auto frame = schedule.frame_at(0u);
  CHECK(frame.has_value());
  if (frame.has_value()) {
    CHECK(frame.value().pid == 0x3Cu);
    CHECK(frame.value().id() == 0x3Cu);
    CHECK(frame.value().length == static_cast<u8>(8u));
    CHECK(frame.value().checksum == 0x86u);
    CHECK(frame.value().data[0] == 0x01u);
    CHECK(frame.value().data[7] == 0x08u);
  }
  CHECK(schedule.slot_time_us(0u) == 10'000u);

  // An unconfigured slot is a silent slot, not a zeroed frame.
  const auto missing = schedule.frame_at(static_cast<u8>(5u));
  CHECK(!missing.has_value());
  if (!missing.has_value()) {
    CHECK(missing.error() == OneWireError::slot_violation);
  }

  // An eight-byte frame is 6.458 ms and cannot fit a 5 ms slot; the check
  // lives in `frame_at` so a later slot-time change cannot hide it.
  const auto short_cfg = schedule.configure(1u, 0x3Du, data8,
                                            static_cast<u8>(8u), 5'000u);
  CHECK(short_cfg.has_value());
  const auto overrun = schedule.frame_at(1u);
  CHECK(!overrun.has_value());
  if (!overrun.has_value()) {
    CHECK(overrun.error() == OneWireError::slot_violation);
  }

  // The same frame fits a 7 ms slot: the boundary is the nominal frame time.
  const auto tight_cfg = schedule.configure(2u, 0x3Du, data8,
                                            static_cast<u8>(8u), 6'459u);
  CHECK(tight_cfg.has_value());
  CHECK(schedule.frame_at(2u).has_value());
  const auto exact_cfg = schedule.configure(3u, 0x3Du, data8,
                                            static_cast<u8>(8u), 6'458u);
  CHECK(exact_cfg.has_value());
  CHECK(!schedule.frame_at(3u).has_value());

  const auto slot_over = schedule.configure(
      static_cast<u8>(kLinMaxSlots), 0x3Cu, data8, static_cast<u8>(8u),
      10'000u);
  CHECK(!slot_over.has_value());
  if (!slot_over.has_value()) {
    CHECK(slot_over.error() == OneWireError::slot_violation);
  }

  // ------------------------------------------------------------------
  // LIN sync break: 13 bits at the wire, after the transceiver asymmetry.
  // ------------------------------------------------------------------
  CHECK(schedule.break_ok(677'079u, 0u, 0u));
  CHECK(!schedule.break_ok(677'078u, 0u, 0u));
  CHECK(!schedule.break_ok(677'079u, 6'000u, 3'000u));
  CHECK(schedule.break_ok(729'162u, 9'000u, 4'000u));

  // ------------------------------------------------------------------
  // A second LIN configuration: 9.6 kbit/s doubles every slot duration.
  // ------------------------------------------------------------------
  LinSchedule slow{};
  CHECK(slow.set_baud(9'600u).has_value());
  CHECK(slow.bit_time_ns() == 104'166u);
  CHECK(slow.frame_time_ns(static_cast<u8>(8u)) == 12'916'584u);
  CHECK(slow.break_ok(1'354'158u, 0u, 0u));
  CHECK(!slow.break_ok(1'354'158u, 6'000u, 3'000u));
  CHECK(!slow.break_ok(1'354'157u, 0u, 0u));

  // ------------------------------------------------------------------
  // SENT decode: sync 56 ticks, status 0x5, data 0x1..0x6, CRC 0x7.
  // ------------------------------------------------------------------
  const std::array<u8, 9> ticks{{
      56u, 17u, 13u, 14u, 15u, 16u, 17u, 18u, 19u}};
  const auto decoded = SentDecoder::decode(ticks);
  CHECK(decoded.has_value());
  if (decoded.has_value()) {
    CHECK(decoded.value().status == 0x5u);
    CHECK(decoded.value().data[0] == 0x1u);
    CHECK(decoded.value().data[5] == 0x6u);
    CHECK(decoded.value().crc == 0x7u);
    CHECK(decoded.value().checksum_ok);
  }

  // A corrupted CRC nibble is a checksum error, not a data byte.
  auto bad_crc = ticks;
  bad_crc[8] = 18u;
  const auto corrupt_frame = SentDecoder::decode(bad_crc);
  CHECK(!corrupt_frame.has_value());
  if (!corrupt_frame.has_value()) {
    CHECK(corrupt_frame.error() == OneWireError::checksum);
  }

  // Sync boundary: 56 minus 11 and 56 plus 11 are accepted; one tick
  // outside on either side is a sync break.
  auto sync_short = ticks;
  sync_short[0] = 44u;
  const auto rejected_sync = SentDecoder::decode(sync_short);
  CHECK(!rejected_sync.has_value());
  if (!rejected_sync.has_value()) {
    CHECK(rejected_sync.error() == OneWireError::sync_break);
  }
  auto sync_low = ticks;
  sync_low[0] = 45u;
  CHECK(SentDecoder::decode(sync_low).has_value());
  auto sync_high = ticks;
  sync_high[0] = 67u;
  CHECK(SentDecoder::decode(sync_high).has_value());
  auto sync_long = ticks;
  sync_long[0] = 68u;
  CHECK(!SentDecoder::decode(sync_long).has_value());

  // A nibble period outside 12 to 27 ticks violates its slot.
  auto bad_nibble = ticks;
  bad_nibble[2] = 28u;
  const auto violated = SentDecoder::decode(bad_nibble);
  CHECK(!violated.has_value());
  if (!violated.has_value()) {
    CHECK(violated.error() == OneWireError::slot_violation);
  }

  // ------------------------------------------------------------------
  // A second tick time: the same ticks at 6 us are exactly twice the frame.
  // ------------------------------------------------------------------
  CHECK(SentDecoder::frame_time_ns(ticks, 3'000u) == 555'000u);
  CHECK(SentDecoder::frame_time_ns(ticks, 6'000u) == 1'110'000u);
  CHECK(SentDecoder::frame_time_ns(ticks, 6'000u) ==
        2u * SentDecoder::frame_time_ns(ticks, 3'000u));

  return embedded::test::finish("test_ch22");
}