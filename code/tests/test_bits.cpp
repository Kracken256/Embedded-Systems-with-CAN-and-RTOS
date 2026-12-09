#include "hal/register.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::hal;

  CHECK(bit(0) == 1u);
  CHECK(bit(31) == 0x8000'0000u);
  CHECK(mask<1>() == 0x1u);
  CHECK(mask<4>() == 0xFu);
  CHECK(mask<8>() == 0xFFu);
  CHECK(mask<31>() == 0x7FFF'FFFFu);
  CHECK(mask<32>() == 0xFFFF'FFFFu);
  CHECK(field_value(0xABCDu, 0x00F0u, 4u) == 0xCu);
  CHECK(field_value(0xABCDu, 0x0F00u, 8u) == 0xBu);

  // The register types are compile-time checked; instantiating the read-only
  // type must not make read() ill-formed.
  using control = ro32<0xE000'ED08u>;
  using status = mmio32<0x4002'1000u>;
  CHECK(control::address == 0xE000'ED08u);
  CHECK(control::width == 4u);
  CHECK(control::access == Access::read_only);
  CHECK(status::access == Access::read_write);

  return embedded::test::finish("test_bits");
}