#include "can/bit_timing.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::can;

  const auto timing = make_bit_timing(80'000'000u, 500'000u);
  CHECK(timing.valid());
  CHECK(timing.prescaler == 8u);
  CHECK(timing.time_quanta_per_bit() == 20u);
  CHECK(timing.tseg1 == 15u);
  CHECK(timing.tseg2 == 4u);
  CHECK(timing.sjw == 4u);
  CHECK(timing.bit_rate() == 500'000u);
  CHECK(timing.sample_point_permille() == 800u);
  CHECK(timing.sjw <= timing.tseg2);

  const auto slow = make_bit_timing(16'000'000u, 250'000u);
  CHECK(slow.valid());
  CHECK(slow.bit_rate() == 250'000u);
  CHECK(slow.sample_point_permille() >= 750u);
  CHECK(slow.sample_point_permille() <= 850u);

  const auto impossible = make_bit_timing(80'000'000u, 33u);
  CHECK(!impossible.valid());
  CHECK(!make_bit_timing(0u, 500'000u).valid());
  CHECK(!make_bit_timing(80'000'000u, 0u).valid());

  // A manually assembled timing must agree with its own computed rate; this is
  // the invariant that prevents a register write from silently changing the
  // bus speed.
  const BitTiming mismatch{80'000'000u, 500'000u, 8u, 14u, 4u, 4u};
  CHECK(mismatch.bit_rate() == 526'315u);
  CHECK(!mismatch.valid());

  return embedded::test::finish("test_bit_timing");
}