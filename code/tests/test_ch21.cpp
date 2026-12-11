#include "serial/ch21_i2c_i3c.hpp"

#include "test_support.hpp"

#include <array>

namespace {

using embedded::hal::serial::check_pullup;
using embedded::hal::serial::I2cController;
using embedded::hal::serial::I2cError;
using embedded::hal::serial::I2cPullupWindow;
using embedded::hal::serial::I2cState;
using embedded::hal::serial::I3cBus;
using embedded::hal::serial::I3cCcc;
using embedded::hal::serial::i3c_ccc_is_direct;
using embedded::hal::serial::kI2cFastModeRiseNs;
using embedded::hal::serial::kI2cStandardModeRiseNs;
using embedded::hal::serial::kSmbusTimeoutUs;
using embedded::hal::serial::pullup_window;
using embedded::hal::serial::rise_time_ns;
using embedded::hal::serial::SMBusTimeout;
using embedded::hal::serial::smbus_crc8;
using embedded::hal::serial::smbus_pec;
using embedded::u16;
using embedded::u32;
using embedded::u8;

// The failing configuration of the chapter: a 3.3 V fast-mode bus with a
// 3 mA / 0.4 V DC point and two 80 pF sensor assemblies on top of 240 pF of
// board and trace capacitance.
constexpr I2cPullupWindow kFast400 = pullup_window(400u, kI2cFastModeRiseNs,
                                                   3300u);
static_assert(!kFast400.valid());
static_assert(kFast400.reason == I2cError::rise_time);
constexpr I2cPullupWindow kFast200 = pullup_window(200u, kI2cFastModeRiseNs,
                                                   3300u);

// The same 400 pF at 100 kHz: the rise-time limit quadruples and a legal
// window reappears.
constexpr I2cPullupWindow kStandard400 =
    pullup_window(400u, kI2cStandardModeRiseNs, 3300u);

// A 5 V part uses the same 3 mA sink rating but a larger headroom above V_OL.
constexpr I2cPullupWindow kFast200At5V = pullup_window(200u, 300u, 5000u);

constexpr u8 kSensorA = 0x48u;
constexpr u8 kSensorB = 0x50u;
constexpr u8 kCommand = 0x01u;
constexpr u8 kPayload = 0x80u;

constexpr std::array<u8, 3> kPecFrame{0x90u, 0x01u, 0x80u};

constexpr std::array<u8, 9> kCheckVector{'1', '2', '3', '4', '5',
                                         '6', '7', '8', '9'};

}  // namespace

int main() {
  // --- Open-drain window: the 400 pF fast-mode bus has no legal resistor ---
  CHECK(kFast400.r_min_ohm == 967u);
  CHECK(kFast400.r_max_ohm == 885u);
  CHECK(!kFast400.valid());
  CHECK(kFast400.reason == I2cError::rise_time);
  CHECK(kFast400.e24_choice() == 0u);

  // The window at half the capacitance is legal and its E24 pick is 1.6 kOhm.
  CHECK(kFast200.r_min_ohm == 967u);
  CHECK(kFast200.r_max_ohm == 1770u);
  CHECK(kFast200.valid());
  CHECK(kFast200.contains(1600u));
  CHECK(kFast200.e24_choice() == 1600u);

  // Exactly on each bound is inside; one ohm beyond is the exact error.
  CHECK(check_pullup(kFast200, 967u) == I2cError::none);
  CHECK(check_pullup(kFast200, 966u) == I2cError::pullup_low);
  CHECK(check_pullup(kFast200, 1770u) == I2cError::none);
  CHECK(check_pullup(kFast200, 1771u) == I2cError::pullup_high);

  // A window that is already impossible reports its physical reason, not the
  // resistor that was offered.
  CHECK(check_pullup(kFast400, 1000u) == I2cError::rise_time);

  // Rise-time boundary: 885 Ohm at 400 pF is exactly 300 ns; 886 Ohm is 301.
  CHECK(rise_time_ns(885u, 400u) == 300u);
  CHECK(rise_time_ns(886u, 400u) == 301u);
  CHECK(rise_time_ns(1770u, 200u) == 300u);
  CHECK(rise_time_ns(1771u, 200u) == 301u);

  // Arithmetic identities: the RC product is symmetric and linear, so
  // doubling the resistance is the same as doubling the capacitance.
  CHECK(rise_time_ns(2000u, 75u) == rise_time_ns(1000u, 150u));
  CHECK(rise_time_ns(1000u, 200u) == 2u * rise_time_ns(1000u, 100u));

  // A second configuration: 400 pF at 100 kHz is legal, and the largest E24
  // part inside the window is 2.7 kOhm.
  CHECK(kStandard400.valid());
  CHECK(kStandard400.r_max_ohm == 2950u);
  CHECK(kStandard400.e24_choice() == 2700u);
  CHECK(rise_time_ns(2700u, 400u) <= kStandard400.t_r_limit_ns);

  // The DC bound moves with the supply: 5 V at 3 mA and 0.4 V is 1534 Ohm.
  CHECK(kFast200At5V.r_min_ohm == 1534u);
  CHECK(kFast200At5V.r_max_ohm == 1770u);
  CHECK(kFast200At5V.valid());

  // Degenerate inputs are rejected at the stage they belong to.
  CHECK(pullup_window(0u, 300u, 3300u).reason == I2cError::rise_time);
  CHECK(pullup_window(200u, 300u, 3300u, 0u, 400u).reason ==
        I2cError::pullup_low);

  // --- SMBus PEC ---
  CHECK(smbus_crc8(0x00u, 0x00u) == 0x00u);
  CHECK(smbus_pec(kCheckVector) == 0xF4u);
  CHECK(smbus_pec(kPecFrame) == 0x35u);

  // --- I2C controller: the state machine rejects an out-of-order step ---
  I2cController controller;
  CHECK(controller.state() == I2cState::idle);
  CHECK(!controller.busy());
  const auto before_start = controller.write(kCommand);
  CHECK(!before_start.has_value());
  if (!before_start.has_value()) {
    CHECK(before_start.error() == I2cError::nack);
  }
  const auto address_before_start = controller.address(kSensorA, false);
  CHECK(!address_before_start.has_value());
  if (!address_before_start.has_value()) {
    CHECK(address_before_start.error() == I2cError::nack);
  }

  CHECK(controller.start().has_value());
  CHECK(controller.state() == I2cState::address);
  CHECK(controller.busy());
  CHECK(controller.address(kSensorA, false).has_value());
  CHECK(controller.state() == I2cState::data);
  CHECK(controller.address7() == kSensorA);
  CHECK(!controller.read_requested());
  CHECK(controller.write(kCommand).has_value());
  CHECK(controller.write(kPayload).has_value());
  CHECK(controller.byte_count() == static_cast<u16>(3u));

  // A read step inside a write transfer is a NACK, not a silent byte.
  const auto wrong_direction = controller.read(0x00u);
  CHECK(!wrong_direction.has_value());
  if (!wrong_direction.has_value()) {
    CHECK(wrong_direction.error() == I2cError::nack);
  }

  // The address byte 0x90 followed by 0x01 and 0x80 gives PEC 0x35.
  CHECK(controller.pec() == 0x35u);
  CHECK(controller.pec() == smbus_pec(kPecFrame));

  // A repeated START keeps the accumulator and the byte count.
  CHECK(controller.start().has_value());
  CHECK(controller.state() == I2cState::address);
  CHECK(controller.pec() == 0x35u);
  CHECK(controller.byte_count() == static_cast<u16>(3u));
  CHECK(controller.address(kSensorB, true).has_value());
  CHECK(controller.read_requested());
  CHECK(controller.read(0x5Au).has_value());
  const auto write_during_read = controller.write(kPayload);
  CHECK(!write_during_read.has_value());
  if (!write_during_read.has_value()) {
    CHECK(write_during_read.error() == I2cError::nack);
  }
  CHECK(controller.stop().has_value());
  CHECK(controller.state() == I2cState::stop);
  CHECK(!controller.busy());

  // Reserved addresses are refused at the address stage.
  I2cController reserved;
  CHECK(reserved.start().has_value());
  CHECK(!reserved.address(0x78u, false).has_value());
  CHECK(!reserved.address(0x00u, false).has_value());
  CHECK(reserved.state() == I2cState::address);

  // --- Wired-AND arbitration ---
  I2cController master_a;
  CHECK(master_a.start().has_value());
  CHECK(master_a.address(kSensorA, false).has_value());
  const auto won_zero = master_a.arbitrate_bit(true, true);
  CHECK(won_zero.has_value());
  if (won_zero.has_value()) {
    CHECK(won_zero.value());
  }
  const auto idle_high = master_a.arbitrate_bit(false, false);
  CHECK(idle_high.has_value());
  if (idle_high.has_value()) {
    CHECK(!idle_high.value());
  }

  // A competing zero while this master released the line is a loss.
  const auto lost = master_a.arbitrate_bit(false, true);
  CHECK(!lost.has_value());
  if (!lost.has_value()) {
    CHECK(lost.error() == I2cError::arbitration_lost);
  }
  CHECK(master_a.state() == I2cState::lost);
  const auto after_loss = master_a.write(kPayload);
  CHECK(!after_loss.has_value());
  if (!after_loss.has_value()) {
    CHECK(after_loss.error() == I2cError::arbitration_lost);
  }
  const auto restart_after_loss = master_a.start();
  CHECK(!restart_after_loss.has_value());
  if (!restart_after_loss.has_value()) {
    CHECK(restart_after_loss.error() == I2cError::arbitration_lost);
  }
  // STOP is always allowed: the winner owns the bus and this master withdraws.
  CHECK(master_a.stop().has_value());
  CHECK(master_a.state() == I2cState::stop);

  // --- SMBus 35 ms transaction budget ---
  SMBusTimeout budget;
  CHECK(!budget.expired());
  CHECK(SMBusTimeout::kLimitUs == kSmbusTimeoutUs);
  CHECK(budget.remaining_us() == kSmbusTimeoutUs);
  budget.start();
  CHECK(budget.running());
  budget.advance_us(34'999u);
  CHECK(!budget.expired());
  CHECK(budget.remaining_us() == 1u);
  budget.advance_us(1u);
  CHECK(budget.expired());
  CHECK(budget.elapsed_us() == 35'000u);
  CHECK(budget.remaining_us() == 0u);

  SMBusTimeout overrun;
  overrun.start();
  overrun.advance_us(35'001u);
  CHECK(overrun.expired());

  // The same boundary through the controller: 34.999 ms of clock stretching is
  // inside the budget, the next microsecond is not.
  I2cController stretched;
  CHECK(stretched.start().has_value());
  CHECK(stretched.address(kSensorA, false).has_value());
  const auto still_stretched = stretched.sample_clock(34'999u, true);
  CHECK(still_stretched.has_value());
  if (still_stretched.has_value()) {
    CHECK(still_stretched.value());
  }
  const auto expired = stretched.sample_clock(1u, true);
  CHECK(!expired.has_value());
  if (!expired.has_value()) {
    CHECK(expired.error() == I2cError::timeout);
  }
  CHECK(stretched.state() == I2cState::timed_out);
  const auto after_timeout = stretched.write(kPayload);
  CHECK(!after_timeout.has_value());
  if (!after_timeout.has_value()) {
    CHECK(after_timeout.error() == I2cError::timeout);
  }
  CHECK(stretched.stop().has_value());

  I2cController late;
  CHECK(late.start().has_value());
  CHECK(late.address(kSensorA, false).has_value());
  const auto one_ms_late = late.sample_clock(35'001u, true);
  CHECK(!one_ms_late.has_value());
  if (!one_ms_late.has_value()) {
    CHECK(one_ms_late.error() == I2cError::timeout);
  }

  // A released clock samples high and costs no error.
  I2cController released;
  CHECK(released.start().has_value());
  CHECK(released.address(kSensorA, false).has_value());
  const auto released_sample = released.sample_clock(100u, false);
  CHECK(released_sample.has_value());
  if (released_sample.has_value()) {
    CHECK(!released_sample.value());
  }
  CHECK(!released.timeout().expired());

  // --- I3C dynamic addresses ---
  I3cBus bus;
  CHECK(bus.device_count() == 0u);
  CHECK(bus.assign_dynamic_address(0x30u, 0x0Au, 0x06u, 0x2Bu).has_value());
  CHECK(bus.assign_dynamic_address(0x31u, 0x0Bu, 0x06u, 0x2Bu).has_value());
  CHECK(bus.device_count() == 2u);
  const auto address_of_30 = bus.dynamic_address_of(0x30u);
  CHECK(address_of_30.has_value());
  if (address_of_30.has_value()) {
    CHECK(address_of_30.value() == 0x0Au);
  }

  // A duplicate dynamic address, a duplicate static address, and a reserved
  // address are all refused by the target's NACK.
  const auto duplicate_dynamic = bus.assign_dynamic_address(0x32u, 0x0Au,
                                                            0x06u, 0x2Bu);
  CHECK(!duplicate_dynamic.has_value());
  if (!duplicate_dynamic.has_value()) {
    CHECK(duplicate_dynamic.error() == I2cError::nack);
  }
  const auto duplicate_static = bus.assign_dynamic_address(0x30u, 0x0Cu,
                                                           0x06u, 0x2Bu);
  CHECK(!duplicate_static.has_value());
  if (!duplicate_static.has_value()) {
    CHECK(duplicate_static.error() == I2cError::nack);
  }
  const auto reserved_address = bus.assign_dynamic_address(0x33u, 0x7Eu,
                                                           0x06u, 0x2Bu);
  CHECK(!reserved_address.has_value());
  if (!reserved_address.has_value()) {
    CHECK(reserved_address.error() == I2cError::nack);
  }

  const auto device = bus.device_at(0x0Au);
  CHECK(device.has_value());
  if (device.has_value()) {
    CHECK(device.value().static_address == 0x30u);
    CHECK(device.value().bcr == 0x06u);
    CHECK(device.value().dcr == 0x2Bu);
  }

  // The table is fixed at eight entries; the ninth assignment is refused.
  I3cBus full;
  for (u8 index = 0u; index < 8u; ++index) {
    const u8 static_address = static_cast<u8>(0x20u + index);
    const u8 dynamic_address = static_cast<u8>(0x08u + index);
    CHECK(full.assign_dynamic_address(static_address, dynamic_address,
                                      0x06u, 0x2Bu)
              .has_value());
  }
  CHECK(full.device_count() == 8u);
  const auto ninth = full.assign_dynamic_address(0x40u, 0x10u, 0x06u, 0x2Bu);
  CHECK(!ninth.has_value());
  if (!ninth.has_value()) {
    CHECK(ninth.error() == I2cError::nack);
  }

  // --- I3C in-band interrupts ---
  const auto nothing_pending = bus.service_ibi();
  CHECK(!nothing_pending.has_value());
  if (!nothing_pending.has_value()) {
    CHECK(nothing_pending.error() == I2cError::timeout);
  }
  CHECK(bus.request_ibi(0x0Bu).has_value());
  CHECK(bus.ibi_pending());
  const auto second_ibi = bus.request_ibi(0x0Au);
  CHECK(!second_ibi.has_value());
  if (!second_ibi.has_value()) {
    CHECK(second_ibi.error() == I2cError::arbitration_lost);
  }
  const auto serviced = bus.service_ibi();
  CHECK(serviced.has_value());
  if (serviced.has_value()) {
    CHECK(serviced.value() == 0x0Bu);
  }
  CHECK(!bus.ibi_pending());
  const auto unknown_source = bus.request_ibi(0x7Du);
  CHECK(!unknown_source.has_value());
  if (!unknown_source.has_value()) {
    CHECK(unknown_source.error() == I2cError::nack);
  }

  // RSTDAA clears the table but leaves the bus instance usable.
  bus.reset_addresses();
  CHECK(bus.device_count() == 0u);
  CHECK(!bus.dynamic_address_of(0x30u).has_value());

  // --- Common command codes ---
  CHECK(static_cast<u8>(I3cCcc::entdaa) == 0x07u);
  CHECK(static_cast<u8>(I3cCcc::setdasa) == 0x29u);
  CHECK(i3c_ccc_is_direct(I3cCcc::getpid));
  CHECK(!i3c_ccc_is_direct(I3cCcc::entdaa));

  return embedded::test::finish("test_ch21");
}