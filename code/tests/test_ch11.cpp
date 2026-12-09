#include "can/ch11_bit_timing_calc.hpp"

#include "test_support.hpp"

namespace {

using embedded::can::BitTiming;
using embedded::can::BitTimingCalculator;
using embedded::can::BitTimingError;
using embedded::can::BitTimingSolution;
using embedded::can::BusTopology;
using embedded::can::TimingConstraints;
using embedded::u16;
using embedded::u32;

constexpr BusTopology kLine4Bus{20u, static_cast<u16>(11u), 120u, 5u, 1u};

constexpr TimingConstraints kCorrected{
    160'000'000u, 500'000u, 750u, 800u, 750u, 30u,
    static_cast<u16>(4u), static_cast<u16>(25u)};

constexpr TimingConstraints kLine4{
    170'000'000u, 500'000u, 750u, 800u, 750u, 15'000u,
    static_cast<u16>(4u), static_cast<u16>(25u)};

constexpr TimingConstraints kData{
    160'000'000u, 2'000'000u, 750u, 800u, 750u, 30u,
    static_cast<u16>(4u), static_cast<u16>(25u)};

}  // namespace

int main() {
  // The corrected nominal timing on the 160 MHz kernel clock: 20 quanta of
  // 100 ns, a 75 percent sample point, and SJW = 4 quanta.
  constexpr auto corrected = BitTimingCalculator::solve(kCorrected, kLine4Bus);
  CHECK(corrected.has_value());
  if (corrected.has_value()) {
    const auto& timing = corrected.value();
    CHECK(timing.prescaler == static_cast<u16>(16u));
    CHECK(timing.tseg1 == static_cast<u16>(14u));
    CHECK(timing.tseg2 == static_cast<u16>(5u));
    CHECK(timing.sjw == static_cast<u16>(4u));
    CHECK(timing.time_quanta_per_bit() == 20u);
    CHECK(timing.sample_point_permille() == 750u);
    CHECK(timing.tolerance_ppm() == 10'000u);
    CHECK(timing.time_quantum_ps() == 100'000ull);
    CHECK(timing.valid());
    CHECK(timing.as_bit_timing().valid());
    CHECK(timing.nbtp() == 0x060F0D04u);
    CHECK(kLine4Bus.fits(timing));
  }

  // The same shape at 2 Mbit/s in the data phase: 20 quanta of 25 ns. The
  // 20 m topology fits with tseg1 = 14; a 24 m trunk does not.
  constexpr auto data = BitTimingCalculator::solve(kData, kLine4Bus);
  CHECK(data.has_value());
  if (data.has_value()) {
    const auto& timing = data.value();
    CHECK(timing.prescaler == static_cast<u16>(4u));
    CHECK(timing.tseg1 == static_cast<u16>(14u));
    CHECK(timing.tseg2 == static_cast<u16>(5u));
    CHECK(timing.sjw == static_cast<u16>(4u));
    CHECK(timing.time_quanta_per_bit() == 20u);
    CHECK(timing.sample_point_permille() == 750u);
    CHECK(timing.time_quantum_ps() == 25'000ull);
    CHECK(timing.valid());
    CHECK(kLine4Bus.fits(timing));

    constexpr BusTopology kTwentyFourMetres{
        24u, static_cast<u16>(11u), 120u, 5u, 1u};
    CHECK(kTwentyFourMetres.propagation_budget_ns() == 371u);
    CHECK(!kTwentyFourMetres.fits(timing));
  }

  // Line 4's original tuple is register-valid but tolerance-invalid. The
  // 87.5 percent design target is not representable at 17 quanta, and the
  // drive filter rejected 88.2 percent, so the integration programmed the
  // 13/17 = 76.5 percent split with SJW = 1.
  constexpr BitTiming line4_original{
      170'000'000u, 500'000u, static_cast<u16>(20u),
      static_cast<u16>(12u), static_cast<u16>(4u), static_cast<u16>(1u)};
  CHECK(line4_original.valid());
  CHECK(line4_original.time_quanta_per_bit() == 17u);
  CHECK(line4_original.sample_point_permille() == 764u);
  CHECK(BitTimingSolution::tolerance_ppm_of(line4_original) == 2'941u);

  constexpr BitTimingSolution line4_registers{
      170'000'000u, 500'000u, static_cast<u16>(20u),
      static_cast<u16>(12u), static_cast<u16>(4u), static_cast<u16>(1u)};
  CHECK(line4_registers.nbtp() == 0x0013'0B03u);

  constexpr auto rejected = BitTimingCalculator::solve(kLine4, kLine4Bus);
  CHECK(!rejected.has_value());
  if (!rejected.has_value()) {
    CHECK(rejected.error() == BitTimingError::oscillator_tolerance_unreachable);
  }

  // Exact boundary: 1.25 percent is reachable at SJW = 5 of 20 quanta;
  // one ppm above it is not, because SJW would have to be 6 and phase 2
  // holds only 5 quanta at the 75 percent sample point.
  constexpr TimingConstraints kBoundary{
      160'000'000u, 500'000u, 750u, 800u, 750u, 12'500u,
      static_cast<u16>(4u), static_cast<u16>(25u)};
  constexpr auto boundary = BitTimingCalculator::solve(kBoundary, kLine4Bus);
  CHECK(boundary.has_value());
  if (boundary.has_value()) {
    CHECK(boundary.value().sjw == static_cast<u16>(5u));
    CHECK(boundary.value().tolerance_ppm() == 12'500u);
    CHECK(boundary.value().sample_point_permille() == 750u);
  }

  constexpr TimingConstraints kAboveBoundary{
      160'000'000u, 500'000u, 750u, 800u, 750u, 12'501u,
      static_cast<u16>(4u), static_cast<u16>(25u)};
  constexpr auto above = BitTimingCalculator::solve(kAboveBoundary, kLine4Bus);
  CHECK(!above.has_value());
  if (!above.has_value()) {
    CHECK(above.error() == BitTimingError::oscillator_tolerance_unreachable);
  }

  // A window with no exact split is rejected at the sample-point stage.
  constexpr TimingConstraints kNoWindow{
      160'000'000u, 500'000u, 820u, 840u, 830u, 30u,
      static_cast<u16>(2u), static_cast<u16>(25u)};
  constexpr auto no_window = BitTimingCalculator::solve(kNoWindow, kLine4Bus);
  CHECK(!no_window.has_value());
  if (!no_window.has_value()) {
    CHECK(no_window.error() == BitTimingError::sample_point_unreachable);
  }

  // A 150 m trunk needs 17 quanta before the sample point at 500 kbit/s.
  // No split in the window can supply them, so propagation is the reason.
  constexpr BusTopology kFarBus{150u, static_cast<u16>(11u), 120u, 5u, 1u};
  constexpr auto far = BitTimingCalculator::solve(kCorrected, kFarBus);
  CHECK(!far.has_value());
  if (!far.has_value()) {
    CHECK(far.error() == BitTimingError::propagation_unreachable);
  }

  // The topology arithmetic: 20 m, 11 taps, 120 ns loop delay = 331 ns.
  CHECK(kLine4Bus.propagation_budget_ns() == 331u);
  CHECK(kLine4Bus.required_tseg1_quanta(100'000ull) == 4u);
  CHECK(kLine4Bus.required_tseg1_quanta(25'000ull) == 14u);

  constexpr BusTopology kNoNodes{20u, static_cast<u16>(0u), 120u, 5u, 1u};
  CHECK(kNoNodes.propagation_budget_ns() == 320u);

  // 126 m still fits the 14-quantum pre-sample window; 127 m does not.
  constexpr BusTopology kEdgeOk{126u, static_cast<u16>(11u), 120u, 5u, 1u};
  constexpr BusTopology kEdgeFail{127u, static_cast<u16>(11u), 120u, 5u, 1u};
  CHECK(kEdgeOk.propagation_budget_ns() == 1'391u);
  CHECK(kEdgeFail.propagation_budget_ns() == 1'401u);
  if (corrected.has_value()) {
    CHECK(kEdgeOk.fits(corrected.value()));
    CHECK(!kEdgeFail.fits(corrected.value()));
  }

  constexpr BitTimingSolution empty{};
  CHECK(!kLine4Bus.fits(empty));

  // Constraint validation and the arithmetic dead end.
  constexpr TimingConstraints kZeroClock{
      0u, 500'000u, 750u, 800u, 750u, 30u,
      static_cast<u16>(4u), static_cast<u16>(25u)};
  constexpr auto zero_clock = BitTimingCalculator::solve(kZeroClock, kLine4Bus);
  CHECK(!zero_clock.has_value());
  if (!zero_clock.has_value()) {
    CHECK(zero_clock.error() == BitTimingError::invalid_constraints);
  }

  constexpr TimingConstraints kBadWindow{
      160'000'000u, 500'000u, 850u, 800u, 820u, 30u,
      static_cast<u16>(4u), static_cast<u16>(25u)};
  constexpr auto bad_window = BitTimingCalculator::solve(kBadWindow, kLine4Bus);
  CHECK(!bad_window.has_value());
  if (!bad_window.has_value()) {
    CHECK(bad_window.error() == BitTimingError::invalid_constraints);
  }

  constexpr TimingConstraints kNoRate{
      160'000'000u, 1'000'003u, 750u, 800u, 750u, 30u,
      static_cast<u16>(4u), static_cast<u16>(25u)};
  constexpr auto no_rate = BitTimingCalculator::solve(kNoRate, kLine4Bus);
  CHECK(!no_rate.has_value());
  if (!no_rate.has_value()) {
    CHECK(no_rate.error() == BitTimingError::no_exact_timing);
  }

  return embedded::test::finish("test_ch11");
}