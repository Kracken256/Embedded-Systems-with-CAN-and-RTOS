#include "hal/ch05_pwm_pid.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;

// Exact comparisons for float and double values, with an explicit tolerance
// so a reordered floating-point expression does not fail the contract.
bool close(float actual, float expected, float tolerance) noexcept {
  const float difference = actual - expected;
  return (difference < tolerance) && (difference > -tolerance);
}

bool close(double actual, double expected, double tolerance) noexcept {
  const double difference = actual - expected;
  return (difference < tolerance) && (difference > -tolerance);
}

void test_fixed_q() noexcept {
  using Q = hal::FixedQ<10, 6>;

  // Resolution 2^-6 = 0.015625 and the representable range.
  CHECK(Q::kRawMin == -32768);
  CHECK(Q::kRawMax == 32767);
  CHECK(Q::from_float(1.5f).raw() == 96);
  CHECK(close(Q::from_float(1.5f).to_float(), 1.5f, 1e-4f));
  CHECK(close(Q::from_raw(32767).to_float(), 511.984375f, 1e-4f));
  CHECK(close(Q::from_raw(-32768).to_float(), -512.0f, 1e-4f));

  // Saturation at the Qm.n range, not at the i32 container range.
  CHECK(Q::from_float(1000.0f).raw() == Q::kRawMax);
  CHECK(Q::from_float(-1000.0f).raw() == Q::kRawMin);
  CHECK(Q::from_raw(32767).saturating_add(Q::from_raw(1)).raw() == Q::kRawMax);
  CHECK(Q::from_raw(-32768).saturating_sub(Q::from_raw(1)).raw() == Q::kRawMin);

  // Multiply: Q10.6 * Q10.6 -> Q20.12 -> Q10.6.
  CHECK(close(Q::saturating_mul(Q::from_float(2.5f), Q::from_float(3.0f))
                  .to_float(),
              7.5f, 1e-4f));
  CHECK(Q::saturating_mul(Q::from_float(0.1f), Q::from_float(0.1f)).raw() ==
        0);
  CHECK(Q::saturating_mul_rn(Q::from_float(0.1f), Q::from_float(0.1f)).raw() ==
        1);

  // Clamp to a pair of Qm.n values.
  CHECK(close(Q::from_float(10.0f)
                  .clamp(Q::from_float(-1.0f), Q::from_float(1.0f))
                  .to_float(),
              1.0f, 1e-4f));
  CHECK(close(Q::from_float(-10.0f)
                  .clamp(Q::from_float(-1.0f), Q::from_float(1.0f))
                  .to_float(),
              -1.0f, 1e-4f));

  // Round-to-nearest is signed: a negative product subtracts the half-count.
  CHECK(Q::saturating_mul(Q::from_float(-0.1f), Q::from_float(0.1f)).raw() ==
        0);
  CHECK(Q::saturating_mul_rn(Q::from_float(-0.1f), Q::from_float(0.1f)).raw() ==
        -1);

  // Q12.4 boundary and the exact exercise case.
  using Q12 = hal::FixedQ<12, 4>;
  CHECK(Q12::kRawMin == -32768);
  CHECK(Q12::kRawMax == 32767);
  CHECK(Q12::from_float(2000.0f)
            .saturating_add(Q12::from_float(500.0f))
            .raw() == Q12::kRawMax);
  CHECK(Q12::saturating_mul(Q12::from_float(-1.25f),
                            Q12::from_float(0.6875f))
            .raw() == -13);
  CHECK(Q12::saturating_mul_rn(Q12::from_float(-1.25f),
                               Q12::from_float(0.6875f))
            .raw() == -14);
}

void test_dead_time() noexcept {
  using hal::DeadTime;

  const DeadTime sample{100u, 100u, 170'000'000u};
  CHECK(sample.dead_ticks() == 17u);
  CHECK(sample.dtg_bits() == 17u);
  CHECK(sample.valid());

  CHECK(DeadTime::encode(0u) == 0u);
  CHECK(DeadTime::encode(127u) == 127u);
  CHECK(DeadTime::encode(128u) == 0x80u);
  CHECK(DeadTime::encode(254u) == 0xBFu);
  CHECK(DeadTime::encode(255u) == 0xC0u);
  CHECK(DeadTime::encode(504u) == 0xDFu);
  CHECK(DeadTime::encode(505u) == 0xE0u);
  CHECK(DeadTime::encode(1008u) == 0xFFu);
  CHECK(DeadTime::encode(2000u) == 0xFFu);

  CHECK(DeadTime::decode(0x00u) == 0u);
  CHECK(DeadTime::decode(0x80u) == 128u);
  CHECK(DeadTime::decode(0xBFu) == 254u);
  CHECK(DeadTime::decode(0xC0u) == 256u);
  CHECK(DeadTime::decode(0xDFu) == 504u);
  CHECK(DeadTime::decode(0xE0u) == 512u);
  CHECK(DeadTime::decode(0xFFu) == 1008u);

  CHECK((DeadTime{0u, 100u, 170'000'000u}.valid() == false));
  CHECK((DeadTime{100u, 100u, 0u}.valid() == false));
  CHECK((DeadTime{65535u, 65535u, 170'000'000u}.valid() == false));
}

void test_pwm_timer() noexcept {
  using hal::PwmTimer;

  CHECK(PwmTimer::duty_to_ccr(0u, 999u) == 0u);
  CHECK(PwmTimer::duty_to_ccr(1000u, 999u) == 999u);
  CHECK(PwmTimer::duty_to_ccr(500u, 999u) == 500u);
  CHECK(PwmTimer::duty_to_ccr(250u, 1999u) == 500u);
  CHECK(PwmTimer::duty_to_ccr(500u, 0u) == 0u);

  CHECK(PwmTimer::center_aligned_period_ticks(999u) == 1998u);
  CHECK(PwmTimer::center_aligned_period_ticks(0u) == 0u);

  CHECK(PwmTimer::dead_time_ticks(1000u, 170'000'000u) == 170u);
  CHECK(PwmTimer::dead_time_ticks(1000u, 0u) == 0u);

  CHECK(PwmTimer::kCr1 == 0x4001'2C00u);
  CHECK(PwmTimer::kArr == 0x4001'2C2Cu);
  CHECK(PwmTimer::kBdtr == 0x4001'2C44u);
  CHECK(PwmTimer::kCcer == 0x4001'2C20u);
}

void test_field_input() noexcept {
  const hal::FieldInput field{496u, 2482u, 0.0, 10.0, 3.3, 4095u};

  CHECK(close(field.scale(), 10.0 / 1986.0, 1e-12));
  CHECK(close(field.convert(496u), 0.0, 1e-9));
  CHECK(close(field.convert(1489u), 5.0, 1e-9));
  CHECK(close(field.convert(2482u), 10.0, 1e-9));

  CHECK(close(field.current_4_20ma(496u, 100.0), 3.997, 0.01));
  CHECK(close(field.current_4_20ma(2482u, 100.0), 20.001, 0.01));
  CHECK(close(hal::FieldInput::divider_ratio(30000.0, 10000.0), 0.25, 1e-12));
}

void test_pid() noexcept {
  using hal::PidController;

  {
    PidController pid{PidController::PidGains{2.0f, 0.0f, 0.0f},
                      PidController::PidLimits{-100.0f, 100.0f}};
    CHECK(close(pid.update(5.0f, 0.0f, 0.1f), 10.0f, 1e-4f));
  }

  {
    PidController pid{PidController::PidGains{0.0f, 1.0f, 0.0f},
                      PidController::PidLimits{-100.0f, 100.0f}};
    CHECK(close(pid.update(2.0f, 0.0f, 0.5f), 1.0f, 1e-4f));
    CHECK(close(pid.update(2.0f, 0.0f, 0.5f), 2.0f, 1e-4f));
  }

  {
    // Integral gain scales the integral term once; the state is the raw
    // integral of error, not a second Ki-scaled copy.
    PidController pid{PidController::PidGains{0.0f, 4.0f, 0.0f},
                      PidController::PidLimits{-100.0f, 100.0f}};
    CHECK(close(pid.update(10.0f, 0.0f, 0.01f), 0.4f, 1e-4f));
    CHECK(close(pid.integral(), 0.1f, 1e-4f));
  }

  {
    // Derivative acts on the measurement: a setpoint step produces no kick.
    PidController pid{PidController::PidGains{0.0f, 0.0f, 1.0f},
                      PidController::PidLimits{-100.0f, 100.0f}};
    CHECK(close(pid.update(0.0f, 0.0f, 0.1f), 0.0f, 1e-4f));
    CHECK(close(pid.update(10.0f, 0.0f, 0.1f), 0.0f, 1e-4f));
    CHECK(close(pid.update(0.0f, 1.0f, 0.1f), -10.0f, 1e-4f));
  }

  {
    // Conditional anti-windup: output clamps at 10 and the integrator stops.
    PidController pid{PidController::PidGains{2.0f, 1.0f, 0.0f},
                      PidController::PidLimits{-10.0f, 10.0f}};
    for (u32 i = 0u; i < 10u; ++i) {
      CHECK(close(pid.update(100.0f, 0.0f, 0.1f), 10.0f, 1e-4f));
    }
    CHECK(close(pid.integral(), 0.0f, 1e-4f));
    CHECK(close(pid.update(0.0f, 0.0f, 0.1f), 0.0f, 1e-4f));
  }

  {
    PidController pid{PidController::PidGains{2.0f, 1.0f, 0.0f},
                      PidController::PidLimits{-10.0f, 10.0f}};
    CHECK(close(pid.update(-100.0f, 0.0f, 0.1f), -10.0f, 1e-4f));
    CHECK(close(pid.integral(), 0.0f, 1e-4f));
  }

  {
    PidController pid{PidController::PidGains{100.0f, 0.0f, 0.0f},
                      PidController::PidLimits{-10.0f, 10.0f}};
    CHECK(close(pid.update(1.0f, 0.0f, 0.1f), 10.0f, 1e-4f));
  }
}

void test_filters() noexcept {
  using hal::EmaFilter;
  using hal::Median5;
  using hal::SlewLimit;

  EmaFilter ema{10.0f, 0.001f};
  CHECK(close(ema.alpha(), 0.0591f, 0.001f));
  CHECK(close(ema.update(0.0f), 0.0f, 1e-4f));
  CHECK(close(ema.update(1.0f), 0.0591f, 0.001f));
  for (u32 i = 0u; i < 15u; ++i) {
    ema.update(1.0f);
  }
  CHECK(close(ema.value(), 0.623f, 0.01f));

  Median5 median{};
  median.update(10.0f);
  median.update(1.0f);
  median.update(7.0f);
  median.update(3.0f);
  CHECK(close(median.update(5.0f), 5.0f, 1e-4f));
  CHECK(close(median.update(100.0f), 5.0f, 1e-4f));
  CHECK(close(median.update(0.0f), 5.0f, 1e-4f));
  CHECK(close(median.update(-10.0f), 3.0f, 1e-4f));

  SlewLimit slew{10.0f};
  CHECK(close(slew.update(5.0f, 0.1f), 5.0f, 1e-4f));
  CHECK(close(slew.update(10.0f, 0.1f), 6.0f, 1e-4f));
  CHECK(close(slew.update(10.0f, 0.1f), 7.0f, 1e-4f));
  CHECK(close(slew.update(0.0f, 0.1f), 6.0f, 1e-4f));
}

}  // namespace

int main() {
  test_fixed_q();
  test_dead_time();
  test_pwm_timer();
  test_field_input();
  test_pid();
  test_filters();
  return embedded::test::finish("test_ch05");
}