#pragma once
// ---------------------------------------------------------------------------
//  CAN bit-timing search and bus propagation budget.
//
//  The shared BitTiming type answers "is this register tuple arithmetically
//  consistent?" It does not answer "does this tuple survive the oscillators,
//  the cable, and the transceiver?" This header adds the second question.
//
//  The calculator searches a bounded integer space:
//
//      quanta = 8..25,  prescaler = f_ker / (f_CAN * quanta)
//
//  and keeps a split only when the sample point lies in the requested window
//  and the phase-2 segment can hold the jump width the oscillator tolerance
//  requires. The propagation check then compares the pre-sample portion of
//  the bit with the round-trip budget of the topology.
//
//  All operations are constexpr, allocation-free, and exception-free. The
//  search is O(1): 18 quantum counts and at most 23 splits each, independent
//  of the clock.
// ---------------------------------------------------------------------------

#include "can/bit_timing.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::can {

// The reason a requested timing could not be produced. The enumerators are
// ordered by the stage that rejected the request, not by severity.
enum class BitTimingError : u8 {
  invalid_constraints = 0,
  no_exact_timing = 1,
  sample_point_unreachable = 2,
  oscillator_tolerance_unreachable = 3,
  propagation_unreachable = 4,
  no_solution = 5,
};

// Inputs to the search. The sample-point window is inclusive and expressed in
// permille so the comparison stays integer. `oscillator_tolerance_ppm` is the
// maximum relative deviation of either node's clock from nominal; the SJW
// formula in the chapter already accounts for two nodes drifting in opposite
// directions. `min_sjw` is a floor, not the calculated requirement.
struct TimingConstraints {
  u32 clock_hz{0};
  u32 bit_rate_hz{0};
  u32 sample_point_min_permille{750};
  u32 sample_point_max_permille{800};
  u32 target_sample_point_permille{750};
  u32 oscillator_tolerance_ppm{0};
  u16 min_sjw{2};
  u16 max_quanta{25};
};

// A timing that passed every check. The fields are functional values: SYNC is
// implicit and one quantum long, tseg1 and tseg2 are the lengths of the two
// phase/propagation segments in quanta, and prescaler is the functional BRP
// (the register field stores prescaler - 1).
struct BitTimingSolution {
  u32 clock_hz{0};
  u32 bit_rate_hz{0};
  u16 prescaler{0};
  u16 tseg1{0};
  u16 tseg2{0};
  u16 sjw{0};

  [[nodiscard]] constexpr u32 time_quanta_per_bit() const noexcept {
    return 1u + static_cast<u32>(tseg1) + static_cast<u32>(tseg2);
  }

  [[nodiscard]] constexpr u32 sample_point_permille() const noexcept {
    const auto total = time_quanta_per_bit();
    if (total == 0u) {
      return 0u;
    }
    return (1000u * (1u + static_cast<u32>(tseg1))) / total;
  }

  // One time quantum in picoseconds. Used by the propagation comparison so
  // that a 160 MHz clock and a 31.25 ns data quantum stay exact in integers.
  [[nodiscard]] constexpr u64 time_quantum_ps() const noexcept {
    if (clock_hz == 0u) {
      return 0ull;
    }
    return (1'000'000'000'000ull * static_cast<u64>(prescaler)) /
           static_cast<u64>(clock_hz);
  }

  // The tolerance the chosen SJW actually provides, in parts per million.
  [[nodiscard]] constexpr u32 tolerance_ppm() const noexcept {
    return tolerance_ppm_of(as_bit_timing());
  }

  [[nodiscard]] constexpr BitTiming as_bit_timing() const noexcept {
    return BitTiming{clock_hz, bit_rate_hz, prescaler, tseg1, tseg2, sjw};
  }

  // Nominal bit-timing register (NBTP) encoding for the STM32 FDCAN map.
  // Precondition: valid() is true and the fields fit their register widths,
  // which they do for every solution the calculator returns.
  [[nodiscard]] constexpr u32 nbtp() const noexcept {
    return (static_cast<u32>(sjw - 1u) << 25) |
           (static_cast<u32>(prescaler - 1u) << 16) |
           (static_cast<u32>(tseg1 - 1u) << 8) |
           static_cast<u32>(tseg2 - 1u);
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (clock_hz == 0u || bit_rate_hz == 0u || prescaler == 0u ||
        tseg1 == 0u || tseg2 == 0u || sjw == 0u) {
      return false;
    }
    if (sjw > tseg2 || time_quanta_per_bit() > 25u) {
      return false;
    }
    const auto product = static_cast<u64>(prescaler) *
                         static_cast<u64>(time_quanta_per_bit()) *
                         static_cast<u64>(bit_rate_hz);
    return product == static_cast<u64>(clock_hz);
  }

  // The oscillator bound derived in the chapter:
  //
  //     d <= SJW / (20 * N_bit)
  //
  // The factor 20 is two nodes times the ten-bit worst-case interval between
  // resynchronisation edges. The result is the admissible relative deviation
  // in ppm, not the tolerance of a particular crystal.
  [[nodiscard]] static constexpr u32 tolerance_ppm_of(
      const BitTiming& timing) noexcept {
    const auto quanta = timing.time_quanta_per_bit();
    if (quanta == 0u || timing.sjw == 0u) {
      return 0u;
    }
    const auto numerator = static_cast<u64>(timing.sjw) * 1'000'000ull;
    const auto denominator = 20ull * static_cast<u64>(quanta);
    return static_cast<u32>(numerator / denominator);
  }
};

// Physical budget of the bus. The round-trip term is the one that matters for
// arbitration: a dominant bit must reach the farthest receiver and the
// resulting level must be read back before the sample point. `node_count`
// contributes a conservative one-nanosecond allowance per drop tap; a real
// harness replaces that allowance with a measurement.
struct BusTopology {
  u32 length_m{0};
  u16 node_count{0};
  u32 transceiver_loop_delay_ns{0};
  u32 cable_delay_ns_per_m{5};
  u32 tap_delay_ns{1};

  [[nodiscard]] constexpr u32 propagation_budget_ns() const noexcept {
    const auto cable = 2ull * static_cast<u64>(length_m) *
                       static_cast<u64>(cable_delay_ns_per_m);
    const auto taps = static_cast<u64>(node_count) *
                      static_cast<u64>(tap_delay_ns);
    return static_cast<u32>(cable + taps +
                            static_cast<u64>(transceiver_loop_delay_ns));
  }

  // Quanta of tseg1 needed to cover the budget. tseg1 contains both the
  // propagation segment and phase segment 1, so this is a conservative
  // allocation of the whole pre-sample window to propagation.
  [[nodiscard]] constexpr u32 required_tseg1_quanta(u64 tq_ps) const noexcept {
    if (tq_ps == 0ull) {
      return 0u;
    }
    const auto budget_ps =
        static_cast<u64>(propagation_budget_ns()) * 1000ull;
    return static_cast<u32>((budget_ps + tq_ps - 1ull) / tq_ps);
  }

  [[nodiscard]] constexpr bool fits(
      const BitTimingSolution& solution) const noexcept {
    if (solution.clock_hz == 0u || solution.prescaler == 0u ||
        solution.tseg1 == 0u) {
      return false;
    }
    return static_cast<u32>(solution.tseg1) >=
           required_tseg1_quanta(solution.time_quantum_ps());
  }
};

// Bounded integer search for a timing that satisfies the window, the
// oscillator bound, and the topology. The search order is deterministic:
// closest sample point to the target, then the largest SJW, then the largest
// number of quanta. The last criterion prefers the finest achievable quantum
// resolution when two candidates tie on the first two.
class BitTimingCalculator {
 public:
  [[nodiscard]] static constexpr Expected<BitTimingSolution, BitTimingError>
  solve(const TimingConstraints& constraints,
        const BusTopology& topology) noexcept {
    if (!constraints_valid(constraints)) {
      return unexpected(BitTimingError::invalid_constraints);
    }

    bool saw_exact = false;
    bool saw_sample = false;
    bool saw_tolerance = false;
    bool saw_propagation = false;
    bool have_best = false;
    u32 best_distance = 0u;
    BitTimingSolution best{};

    const auto max_quanta = static_cast<u32>(constraints.max_quanta);
    for (u32 quanta = 8u; quanta <= max_quanta; ++quanta) {
      const auto denominator = static_cast<u64>(constraints.bit_rate_hz) *
                               static_cast<u64>(quanta);
      if (static_cast<u64>(constraints.clock_hz) % denominator != 0ull) {
        continue;
      }
      const auto brp = static_cast<u64>(constraints.clock_hz) / denominator;
      if (brp == 0ull || brp > 1024ull) {
        continue;
      }
      saw_exact = true;

      for (u32 tseg1 = 1u; tseg1 + 1u < quanta; ++tseg1) {
        const u32 tseg2 = quanta - 1u - tseg1;
        const u32 sample = (1000u * (1u + tseg1)) / quanta;
        if (sample < constraints.sample_point_min_permille ||
            sample > constraints.sample_point_max_permille) {
          continue;
        }
        saw_sample = true;

        const auto required_numerator =
            static_cast<u64>(constraints.oscillator_tolerance_ppm) * 20ull *
            static_cast<u64>(quanta);
        const auto required_sjw = static_cast<u32>(
            (required_numerator + 999'999ull) / 1'000'000ull);
        u32 sjw = required_sjw;
        if (sjw < static_cast<u32>(constraints.min_sjw)) {
          sjw = static_cast<u32>(constraints.min_sjw);
        }
        if (sjw > tseg2) {
          continue;
        }
        saw_tolerance = true;

        BitTimingSolution candidate{};
        candidate.clock_hz = constraints.clock_hz;
        candidate.bit_rate_hz = constraints.bit_rate_hz;
        candidate.prescaler = static_cast<u16>(brp);
        candidate.tseg1 = static_cast<u16>(tseg1);
        candidate.tseg2 = static_cast<u16>(tseg2);
        candidate.sjw = static_cast<u16>(sjw);

        if (!topology.fits(candidate)) {
          continue;
        }
        saw_propagation = true;

        const u32 distance =
            (sample > constraints.target_sample_point_permille)
                ? sample - constraints.target_sample_point_permille
                : constraints.target_sample_point_permille - sample;
        const bool better =
            !have_best || distance < best_distance ||
            (distance == best_distance && sjw > static_cast<u32>(best.sjw)) ||
            (distance == best_distance && sjw == static_cast<u32>(best.sjw) &&
             quanta > best.time_quanta_per_bit());
        if (better) {
          best = candidate;
          best_distance = distance;
          have_best = true;
        }
      }
    }

    if (have_best) {
      return best;
    }
    if (!saw_exact) {
      return unexpected(BitTimingError::no_exact_timing);
    }
    if (!saw_sample) {
      return unexpected(BitTimingError::sample_point_unreachable);
    }
    if (!saw_tolerance) {
      return unexpected(BitTimingError::oscillator_tolerance_unreachable);
    }
    if (!saw_propagation) {
      return unexpected(BitTimingError::propagation_unreachable);
    }
    return unexpected(BitTimingError::no_solution);
  }

 private:
  [[nodiscard]] static constexpr bool constraints_valid(
      const TimingConstraints& constraints) noexcept {
    if (constraints.clock_hz == 0u || constraints.bit_rate_hz == 0u) {
      return false;
    }
    if (constraints.sample_point_min_permille >
            constraints.sample_point_max_permille ||
        constraints.sample_point_max_permille > 1000u) {
      return false;
    }
    if (constraints.target_sample_point_permille <
            constraints.sample_point_min_permille ||
        constraints.target_sample_point_permille >
            constraints.sample_point_max_permille) {
      return false;
    }
    if (constraints.min_sjw == 0u || constraints.max_quanta < 8u ||
        constraints.max_quanta > 25u ||
        constraints.oscillator_tolerance_ppm > 1'000'000u) {
      return false;
    }
    return true;
  }
};

}  // namespace embedded::can