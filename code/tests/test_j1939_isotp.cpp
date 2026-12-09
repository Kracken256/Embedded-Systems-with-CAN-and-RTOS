#include <array>
#include <cstddef>

#include "proto/isotp.hpp"
#include "proto/j1939.hpp"
#include "test_support.hpp"

int main() {
  using namespace embedded;
  using namespace embedded::proto;

  // J1939: priority 6, PGN 0xEA00 (PDU1), destination 0x21, source 0x81.
  const u32 id = (6u << 26u) | (0xEAu << 16u) | (0x21u << 8u) | 0x81u;
  const auto pgn = j1939::pgn_from_id(id);
  CHECK(pgn.value == 0x00EA00u);
  CHECK(pgn.pdu1());
  CHECK(j1939::source_address(id) == 0x81u);
  CHECK(j1939::destination_address(id) == 0x21u);

  // PDU2: PS belongs to the PGN.
  const u32 pdu2_id = (6u << 26u) | (0xF0u << 16u) | (0x55u << 8u) | 0x81u;
  const auto pdu2 = j1939::pgn_from_id(pdu2_id);
  CHECK(pdu2.value == 0x00F055u);
  CHECK(!pdu2.pdu1());
  CHECK(j1939::destination_address(pdu2_id) == 0xFFu);

  std::array<std::byte, 8> single{};
  single[0] = std::byte{0x05};
  const auto sf = isotp::classify(single);
  CHECK(sf.type == isotp::FrameType::single_frame);
  CHECK(sf.length == 5u);

  std::array<std::byte, 8> first{};
  first[0] = std::byte{0x10};
  first[1] = std::byte{0x2A};
  const auto ff = isotp::classify(first);
  CHECK(ff.type == isotp::FrameType::first_frame);
  CHECK(ff.total_length == 42u);

  std::array<std::byte, 8> consecutive{};
  consecutive[0] = std::byte{0x23};
  const auto cf = isotp::classify(consecutive);
  CHECK(cf.type == isotp::FrameType::consecutive_frame);
  CHECK(cf.sequence == 3u);

  std::array<std::byte, 8> flow{};
  flow[0] = std::byte{0x30};
  const auto fc = isotp::classify(flow);
  CHECK(fc.type == isotp::FrameType::flow_control);
  CHECK(fc.length == 0u);

  return embedded::test::finish("test_j1939_isotp");
}