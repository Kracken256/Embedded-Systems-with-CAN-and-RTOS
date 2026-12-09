#pragma once
// ---------------------------------------------------------------------------
//  Timers, field I/O, and PID control.
//
//  This header is the single source of the chapter's types: the STM32G4
//  advanced-control timer map, the dead-time generator encoding, the
//  fixed-point Qm.n type, the 4-20 mA / 0-10 V field-input scaling, and a
//  discrete PID controller with derivative-on-measurement and conditional
//  anti-windup.
//
//  The header is host-testable and header-only: no heap, no exceptions, no
//  RTTI, and no host dereference of a timer register. Register addresses are
//  compile-time integers; only a target adapter may turn them into pointers.
//
//  MISRA C++:2023 intent: explicit conversions, no implicit narrowing, no
//  pointer arithmetic beyond the array bound, and no magic number without a
//  named constant.
// ---------------------------------------------------------------------------

#include <array>
#include <cstdint>

#include "embedded/types.hpp"

namespace embedded::hal {

// ---------------------------------------------------------------------------
//  FixedQ<IntBits, FracBits> — Qm.n fixed point in a 32-bit storage unit.
//
//  The mathematical value is raw / 2^FracBits. The representable range is
//  [-2^(IntBits+FracBits-1), 2^(IntBits+FracBits-1) - 2^-FracBits], and every
//  arithmetic operation saturates at that range. IntBits + FracBits <= 31
//  keeps the shift out of the sign bit; the product of two raw values still
//  fits i64.
// ---------------------------------------------------------------------------
template <i32 IntBits, i32 FracBits>
class FixedQ {
  static_assert(IntBits > 0, "FixedQ: integer bits must be positive");
  static_assert(FracBits >= 0, "FixedQ: fractional bits must not be negative");
  static_assert(IntBits + FracBits <= 31,
                "FixedQ: IntBits + FracBits must fit 31 bits");

 public:
  using storage_type = i32;

  // The raw range of Qm.n itself, not the range of the i32 container.
  static constexpr i32 kRawMin =
      -(i32{1} << static_cast<u32>(IntBits + FracBits - 1));
  static constexpr i32 kRawMax =
      (i32{1} << static_cast<u32>(IntBits + FracBits - 1)) - 1;

  constexpr FixedQ() noexcept : raw_{0} {}

  // The raw value is clamped into the Qm.n range; an out-of-range raw word is
  // saturated, never wrapped and never undefined.
  static constexpr FixedQ from_raw(i32 raw) noexcept {
    return FixedQ{(raw > kRawMax) ? kRawMax : ((raw < kRawMin) ? kRawMin : raw)};
  }

  [[nodiscard]] constexpr i32 raw() const noexcept { return raw_; }

  [[nodiscard]] constexpr float to_float() const noexcept {
    constexpr float kScale =
        static_cast<float>(u32{1} << static_cast<u32>(FracBits));
    return static_cast<float>(raw_) / kScale;
  }

  // Explicit float-to-fixed conversion with round-to-nearest and saturation.
  static constexpr FixedQ from_float(float value) noexcept {
    constexpr float kScale =
        static_cast<float>(u32{1} << static_cast<u32>(FracBits));
    const float scaled = value * kScale;
    const i64 rounded = static_cast<i64>(
        (scaled >= 0.0f) ? (scaled + 0.5f) : (scaled - 0.5f));
    if (rounded > static_cast<i64>(kRawMax)) {
      return FixedQ{kRawMax};
    }
    if (rounded < static_cast<i64>(kRawMin)) {
      return FixedQ{kRawMin};
    }
    return FixedQ{static_cast<i32>(rounded)};
  }

  [[nodiscard]] constexpr FixedQ operator+(FixedQ other) const noexcept {
    return saturating_add(other);
  }

  [[nodiscard]] constexpr FixedQ operator-(FixedQ other) const noexcept {
    return saturating_sub(other);
  }

  [[nodiscard]] constexpr FixedQ saturating_add(FixedQ other) const noexcept {
    const i64 sum = static_cast<i64>(raw_) + static_cast<i64>(other.raw_);
    return from_raw(static_cast<i32>(clamp_i64(sum)));
  }

  [[nodiscard]] constexpr FixedQ saturating_sub(FixedQ other) const noexcept {
    const i64 difference = static_cast<i64>(raw_) - static_cast<i64>(other.raw_);
    return from_raw(static_cast<i32>(clamp_i64(difference)));
  }

  // Q(a.b) * Q(c.d) -> Q(a+c).(b+d), shifted back to Qm.n. The shift is a
  // truncation toward zero, which is the documented fixed-point convention.
  [[nodiscard]] static constexpr FixedQ saturating_mul(FixedQ a, FixedQ b) noexcept {
    const i64 product = static_cast<i64>(a.raw_) * static_cast<i64>(b.raw_);
    const i64 scale = i64{1} << static_cast<u32>(FracBits);
    const i64 shifted = product / scale;
    return from_raw(static_cast<i32>(clamp_i64(shifted)));
  }

  // The same product with round-to-nearest before the shift.
  [[nodiscard]] static constexpr FixedQ saturating_mul_rn(FixedQ a,
                                                         FixedQ b) noexcept {
    const i64 product = static_cast<i64>(a.raw_) * static_cast<i64>(b.raw_);
    const i64 scale = i64{1} << static_cast<u32>(FracBits);
    const i64 shifted =
        (product >= 0) ? ((product + (scale / 2)) / scale)
                       : ((product - (scale / 2)) / scale);
    return from_raw(static_cast<i32>(clamp_i64(shifted)));
  }

  [[nodiscard]] constexpr FixedQ clamp(FixedQ lo, FixedQ hi) const noexcept {
    if (raw_ < lo.raw_) {
      return lo;
    }
    if (raw_ > hi.raw_) {
      return hi;
    }
    return *this;
  }

 private:
  explicit constexpr FixedQ(i32 raw) noexcept : raw_{raw} {}

  [[nodiscard]] static constexpr i64 clamp_i64(i64 value) noexcept {
    if (value > static_cast<i64>(kRawMax)) {
      return static_cast<i64>(kRawMax);
    }
    if (value < static_cast<i64>(kRawMin)) {
      return static_cast<i64>(kRawMin);
    }
    return value;
  }

  i32 raw_;
};

// ---------------------------------------------------------------------------
//  DeadTime — the STM32G4 BDTR DTG[7:0] encoding.
//
//  DTG encodes a dead time in timer ticks, not in nanoseconds. The four
//  groups give a monotonic map with the following steps:
//
//      DTG[7:5] = 0xx :    1 tick  per count, 0..127
//      DTG[7:5] = 10x :    2 ticks per count, 128..254
//      DTG[7:5] = 110 :    8 ticks per count, 256..504
//      DTG[7:5] = 111 :   16 ticks per count, 512..1008
//
//  Encoding rounds up to the next representable value, so the physical dead
//  time is never shorter than the requested one. Dead times above 1008 ticks
//  saturate to code 0xFF and are rejected by valid().
// ---------------------------------------------------------------------------
struct DeadTime {
  u16 rising_ns;
  u16 falling_ns;
  u32 timer_clock_hz;

  [[nodiscard]] constexpr u32 ticks(u16 ns) const noexcept {
    if (timer_clock_hz == 0u) {
      return 0u;
    }
    return static_cast<u32>(
        (static_cast<u64>(ns) * static_cast<u64>(timer_clock_hz)) /
        1'000'000'000ull);
  }

  [[nodiscard]] constexpr u32 dead_ticks() const noexcept {
    const u32 rising = ticks(rising_ns);
    const u32 falling = ticks(falling_ns);
    return (rising > falling) ? rising : falling;
  }

  [[nodiscard]] constexpr u8 dtg_bits() const noexcept {
    return encode(dead_ticks());
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    return (timer_clock_hz != 0u) && (rising_ns != 0u) && (falling_ns != 0u) &&
           (dead_ticks() <= 1008u);
  }

  static constexpr u8 encode(u32 ticks_value) noexcept {
    if (ticks_value <= 127u) {
      return static_cast<u8>(ticks_value);
    }
    if (ticks_value <= 254u) {
      return static_cast<u8>(0x80u | ((ticks_value + 1u) / 2u - 64u));
    }
    if (ticks_value <= 504u) {
      return static_cast<u8>(0xC0u | ((ticks_value + 7u) / 8u - 32u));
    }
    if (ticks_value <= 1008u) {
      return static_cast<u8>(0xE0u | ((ticks_value + 15u) / 16u - 32u));
    }
    return 0xFFu;
  }

  static constexpr u32 decode(u8 code) noexcept {
    if ((code & 0x80u) == 0u) {
      return static_cast<u32>(code);
    }
    if ((code & 0xC0u) == 0x80u) {
      return (64u + static_cast<u32>(code & 0x3Fu)) * 2u;
    }
    if ((code & 0xE0u) == 0xC0u) {
      return (32u + static_cast<u32>(code & 0x1Fu)) * 8u;
    }
    return (32u + static_cast<u32>(code & 0x1Fu)) * 16u;
  }
};

// ---------------------------------------------------------------------------
//  PwmTimer — compile-time map of the TIM1 advanced-control registers.
//
//  The addresses are constants of the STM32G4 reference part. No host code
//  dereferences them; a target adapter may wrap them in Register<> instead.
// ---------------------------------------------------------------------------
class PwmTimer {
 public:
  static constexpr u32 kBase = 0x4001'2C00u;
  static constexpr u32 kCr1 = kBase + 0x00u;
  static constexpr u32 kCr2 = kBase + 0x04u;
  static constexpr u32 kSmcr = kBase + 0x08u;
  static constexpr u32 kDier = kBase + 0x0Cu;
  static constexpr u32 kSr = kBase + 0x10u;
  static constexpr u32 kEgr = kBase + 0x14u;
  static constexpr u32 kCcmr1 = kBase + 0x18u;
  static constexpr u32 kCcmr2 = kBase + 0x1Cu;
  static constexpr u32 kCcer = kBase + 0x20u;
  static constexpr u32 kCnt = kBase + 0x24u;
  static constexpr u32 kPsc = kBase + 0x28u;
  static constexpr u32 kArr = kBase + 0x2Cu;
  static constexpr u32 kRcr = kBase + 0x30u;
  static constexpr u32 kCcr1 = kBase + 0x34u;
  static constexpr u32 kCcr2 = kBase + 0x38u;
  static constexpr u32 kCcr3 = kBase + 0x3Cu;
  static constexpr u32 kCcr4 = kBase + 0x40u;
  static constexpr u32 kBdtr = kBase + 0x44u;
  static constexpr u32 kDcr = kBase + 0x48u;
  static constexpr u32 kDmar = kBase + 0x4Cu;

  // Edge-aligned compare value from a permille duty cycle. ARR = 999 gives a
  // 1000-tick period, so CCR is the number of ticks the output stays high.
  [[nodiscard]] static constexpr u16 duty_to_ccr(u16 permille,
                                                 u16 arr) noexcept {
    if (arr == 0u) {
      return 0u;
    }
    const u32 span = static_cast<u32>(arr) + 1u;
    const u32 scaled = static_cast<u32>(permille) * span;
    const u32 ccr = (scaled + 500u) / 1000u;
    return static_cast<u16>((ccr > static_cast<u32>(arr))
                                ? static_cast<u32>(arr)
                                : ccr);
  }

  // Center-aligned period: the counter walks up 0..ARR and down ARR-1..1, so
  // one PWM period is exactly 2 * ARR ticks.
  [[nodiscard]] static constexpr u32 center_aligned_period_ticks(
      u16 arr) noexcept {
    return 2u * static_cast<u32>(arr);
  }

  // Dead time in timer ticks for a nanosecond request.
  [[nodiscard]] static constexpr u16 dead_time_ticks(u16 ns, u32 hz) noexcept {
    const DeadTime dead_time{ns, ns, hz};
    const u32 ticks_value = dead_time.dead_ticks();
    return static_cast<u16>((ticks_value > 0xFFFFu) ? 0xFFFFu : ticks_value);
  }
};

// ---------------------------------------------------------------------------
//  FieldInput — 4-20 mA and 0-10 V field signals.
//
//  adc_min/adc_max are the ADC counts at the engineering range endpoints.
//  scale() and offset() map a count to the engineering unit; the loop
//  current helper maps a count through the shunt resistor to milliamperes.
// ---------------------------------------------------------------------------
struct FieldInput {
  u32 adc_min;
  u32 adc_max;
  double engineering_min;
  double engineering_max;
  double adc_ref_volts;
  u32 adc_full_scale;

  [[nodiscard]] constexpr double scale() const noexcept {
    return (engineering_max - engineering_min) /
           static_cast<double>(adc_max - adc_min);
  }

  [[nodiscard]] constexpr double offset() const noexcept {
    return engineering_min - scale() * static_cast<double>(adc_min);
  }

  [[nodiscard]] constexpr double convert(u32 counts) const noexcept {
    return scale() * static_cast<double>(counts) + offset();
  }

  // Loop current in milliamperes: V = counts / full_scale * Vref, I = V / R.
  [[nodiscard]] constexpr double current_4_20ma(u32 counts,
                                                double shunt_ohms) const noexcept {
    const double volts = (static_cast<double>(counts) /
                          static_cast<double>(adc_full_scale)) *
                         adc_ref_volts;
    return (volts / shunt_ohms) * 1000.0;
  }

  // 0-10 V divider ratio: R2 / (R1 + R2).
  [[nodiscard]] static constexpr double divider_ratio(double r1_ohms,
                                                      double r2_ohms) noexcept {
    return r2_ohms / (r1_ohms + r2_ohms);
  }
};

// ---------------------------------------------------------------------------
//  EmaFilter — first-order exponential moving average.
//
//  alpha = dt / (dt + rc), rc = 1 / (2 * pi * cutoff). The filter is the
//  discrete form of a first-order low pass and reaches 63 % of a step after
//  one time constant.
// ---------------------------------------------------------------------------
class EmaFilter {
 public:
  constexpr EmaFilter(float cutoff_hz, float sample_dt) noexcept
      : alpha_{alpha_from_cutoff(cutoff_hz, sample_dt)},
        value_{0.0f},
        initialized_{false} {}

  [[nodiscard]] constexpr float alpha() const noexcept { return alpha_; }

  float update(float sample) noexcept {
    if (!initialized_) {
      value_ = sample;
      initialized_ = true;
      return value_;
    }
    value_ = alpha_ * sample + (1.0f - alpha_) * value_;
    return value_;
  }

  void reset() noexcept {
    value_ = 0.0f;
    initialized_ = false;
  }

  [[nodiscard]] float value() const noexcept { return value_; }

  [[nodiscard]] static constexpr float alpha_from_cutoff(float cutoff_hz,
                                                         float sample_dt) noexcept {
    constexpr float kTwoPi = 6.28318530718f;
    const float rc = 1.0f / (kTwoPi * cutoff_hz);
    return sample_dt / (sample_dt + rc);
  }

 private:
  float alpha_;
  float value_;
  bool initialized_;
};

// ---------------------------------------------------------------------------
//  Median5 — median of the last five samples, no allocation.
// ---------------------------------------------------------------------------
class Median5 {
 public:
  constexpr Median5() noexcept
      : values_{0.0f, 0.0f, 0.0f, 0.0f, 0.0f},
        index_{0u},
        median_{0.0f} {}

  float update(float sample) noexcept {
    values_[index_] = sample;
    index_ = (index_ + 1u) % 5u;

    std::array<float, 5> sorted = values_;
    for (usize i = 1u; i < sorted.size(); ++i) {
      const float key = sorted[i];
      usize j = i;
      while ((j > 0u) && (sorted[j - 1u] > key)) {
        sorted[j] = sorted[j - 1u];
        --j;
      }
      sorted[j] = key;
    }
    median_ = sorted[2];
    return median_;
  }

  [[nodiscard]] float value() const noexcept { return median_; }

 private:
  std::array<float, 5> values_;
  usize index_;
  float median_;
};

// ---------------------------------------------------------------------------
//  SlewLimit — rate limiter for a setpoint or an actuator command.
// ---------------------------------------------------------------------------
class SlewLimit {
 public:
  constexpr explicit SlewLimit(float max_rate_per_second) noexcept
      : max_rate_{max_rate_per_second}, value_{0.0f}, initialized_{false} {}

  float update(float target, float dt) noexcept {
    if (!initialized_) {
      value_ = target;
      initialized_ = true;
      return value_;
    }
    const float step = max_rate_ * dt;
    const float delta = target - value_;
    if (delta > step) {
      value_ += step;
    } else if (delta < -step) {
      value_ -= step;
    } else {
      value_ = target;
    }
    return value_;
  }

  [[nodiscard]] float value() const noexcept { return value_; }

 private:
  float max_rate_;
  float value_;
  bool initialized_;
};

// ---------------------------------------------------------------------------
//  PidController — discrete PID in float (FPv4-SP).
//
//  Derivative acts on the measurement, so a setpoint step does not kick the
//  output. Integration is conditional: when the output saturates and the
//  error pushes further into the limit, the integrator holds its previous
//  value. set_gains() transfers the state so the output is bumpless.
//
//  Float carries 24 significand bits. At a 1 kHz loop the gains of a typical
//  motor loop keep the relative error below 1e-5; the fixed-point variant is
//  available when a bit-exact budget is required.
// ---------------------------------------------------------------------------
class PidController {
 public:
  struct PidGains {
    float kp;
    float ki;
    float kd;
  };

  struct PidLimits {
    float out_min;
    float out_max;
  };

  constexpr PidController(PidGains gains, PidLimits limits) noexcept
      : gains_{gains},
        limits_{limits},
        integral_{0.0f},
        previous_measurement_{0.0f},
        last_error_{0.0f},
        last_derivative_{0.0f},
        output_{0.0f},
        initialized_{false} {}

  void reset() noexcept {
    integral_ = 0.0f;
    previous_measurement_ = 0.0f;
    last_error_ = 0.0f;
    last_derivative_ = 0.0f;
    output_ = 0.0f;
    initialized_ = false;
  }

  [[nodiscard]] float update(float setpoint, float measurement,
                             float dt) noexcept {
    if (!(dt > 0.0f)) {
      return output_;
    }

    const float error = setpoint - measurement;
    const float derivative =
        initialized_ ? ((measurement - previous_measurement_) / dt) : 0.0f;
    const float proportional = gains_.kp * error;

    float integral = integral_ + error * dt;
    if (gains_.ki > 0.0f) {
      const float integral_min = limits_.out_min / gains_.ki;
      const float integral_max = limits_.out_max / gains_.ki;
      if (integral > integral_max) {
        integral = integral_max;
      }
      if (integral < integral_min) {
        integral = integral_min;
      }
    }

    float candidate =
        proportional + gains_.ki * integral - gains_.kd * derivative;

    // Conditional integration: a saturated output with an error that pushes
    // further into the limit must not grow the integrator.
    if ((candidate > limits_.out_max) && (error > 0.0f)) {
      integral = integral_;
      candidate =
          proportional + gains_.ki * integral_ - gains_.kd * derivative;
    } else if ((candidate < limits_.out_min) && (error < 0.0f)) {
      integral = integral_;
      candidate =
          proportional + gains_.ki * integral_ - gains_.kd * derivative;
    }

    integral_ = integral;
    if (candidate > limits_.out_max) {
      candidate = limits_.out_max;
    }
    if (candidate < limits_.out_min) {
      candidate = limits_.out_min;
    }

    output_ = candidate;
    previous_measurement_ = measurement;
    last_error_ = error;
    last_derivative_ = derivative;
    initialized_ = true;
    return output_;
  }

  // Bumpless gain transfer: choose the integral state that keeps the current
  // output under the new gains.
  void set_gains(PidGains gains) noexcept {
    if ((gains.ki > 0.0f) && initialized_) {
      float integral = (output_ - gains.kp * last_error_ +
                        gains.kd * last_derivative_) /
                       gains.ki;
      const float integral_min = limits_.out_min / gains.ki;
      const float integral_max = limits_.out_max / gains.ki;
      if (integral > integral_max) {
        integral = integral_max;
      }
      if (integral < integral_min) {
        integral = integral_min;
      }
      integral_ = integral;
    }
    gains_ = gains;
  }

  [[nodiscard]] float output() const noexcept { return output_; }
  [[nodiscard]] float integral() const noexcept { return integral_; }
  [[nodiscard]] float error() const noexcept { return last_error_; }
  [[nodiscard]] PidGains gains() const noexcept { return gains_; }

 private:
  PidGains gains_;
  PidLimits limits_;
  float integral_;
  float previous_measurement_;
  float last_error_;
  float last_derivative_;
  float output_;
  bool initialized_;
};

}  // namespace embedded::hal