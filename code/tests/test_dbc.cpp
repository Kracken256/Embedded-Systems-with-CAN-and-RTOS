#include <array>
#include <cstddef>

#include "proto/dbc.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::proto::dbc;

  const Signal rpm{"EngineSpeed", 0u, 16u, ByteOrder::little_endian,
                   0.125, 0.0, 0.0, 8000.0, "rpm"};
  CHECK(rpm.valid());
  CHECK(pack_raw(rpm, 0x1234u) == 0x1234u);

  std::array<std::byte, 8> little_payload{};
  little_payload[0] = std::byte{0x34};
  little_payload[1] = std::byte{0x12};
  CHECK(unpack_raw(rpm, little_payload) == 0x1234u);
  CHECK(decode(rpm, 0x1234u) == 0x1234u * 0.125);

  const Signal motorola{"Torque", 7u, 16u, ByteOrder::big_endian,
                        1.0, -100.0, -100.0, 100.0, "Nm"};
  CHECK(motorola.valid());
  CHECK(pack_raw(motorola, 0x1234u) == 0x3412u);

  std::array<std::byte, 8> big_payload{};
  big_payload[0] = std::byte{0x12};
  big_payload[1] = std::byte{0x34};
  CHECK(unpack_raw(motorola, big_payload) == 0x1234u);
  CHECK(decode(motorola, 0u) == -100.0);

  // The DBC start bit is the MSB for big-endian signals. With start bit 7 the
  // first byte holds the high byte of a 16-bit value and the second byte the
  // low byte, which is the Motorola sawtooth.
  const Signal motorola8{"Mode", 7u, 8u, ByteOrder::big_endian,
                         1.0, 0.0, 0.0, 255.0, ""};
  CHECK(motorola8.valid());
  CHECK(pack_raw(motorola8, 0xA5u) == 0xA5u);

  const Signal bit{"Enable", 3u, 1u, ByteOrder::little_endian,
                   1.0, 0.0, 0.0, 1.0, ""};
  CHECK(bit.valid());
  CHECK(pack_raw(bit, 1u) == 0x08u);

  const Signal crossing{"Cross", 6u, 4u, ByteOrder::little_endian,
                        1.0, 0.0, 0.0, 15.0, ""};
  CHECK(crossing.valid());
  CHECK(pack_raw(crossing, 0xFu) == 0x03C0u);

  const Signal invalid{"Bad", 63u, 2u, ByteOrder::little_endian,
                       1.0, 0.0, 0.0, 1.0, ""};
  CHECK(!invalid.valid());
  CHECK(pack_raw(invalid, 0u) == 0u);
  CHECK(unpack_raw(invalid, little_payload) == 0u);

  return embedded::test::finish("test_dbc");
}