#include "serial/ch19_modbus.hpp"

#include "test_support.hpp"

#include <array>
#include <span>

namespace {

using embedded::proto::modbus::Crc16Ibm;
using embedded::proto::modbus::ModbusError;
using embedded::proto::modbus::ModbusException;
using embedded::proto::modbus::ModbusRtuEngine;
using embedded::proto::modbus::ModbusRtuState;
using embedded::proto::modbus::ModbusTcpFrame;
using embedded::proto::modbus::modbus_ascii_lrc;
using embedded::proto::modbus::modbus_exception;
using embedded::proto::modbus::modbus_exception_from_code;
using embedded::proto::modbus::modbus_function_supported;
using embedded::u32;
using embedded::u8;
using embedded::usize;

constexpr std::array<u8, 6u> kReadHolding{0x01u, 0x03u, 0x00u, 0x00u, 0x00u, 0x01u};
constexpr std::array<u8, 5u> kReadHoldingPdu{0x03u, 0x00u, 0x00u, 0x00u, 0x01u};
constexpr std::array<u8, 7u> kWrite{0x01u, 0x04u, 0x00u, 0x01u, 0x00u, 0x01u, 0x00u};

static_assert(Crc16Ibm::compute(std::span<const u8>(kReadHolding.data(), kReadHolding.size())) ==
                  0x0A84u,
              "CRC-16/IBM known vector");

}  // namespace

int main() {
  // 1. Known CRC vector and the two algorithms agree.
  CHECK(Crc16Ibm::compute(std::span<const u8>(kReadHolding.data(), kReadHolding.size())) ==
        0x0A84u);
  CHECK(Crc16Ibm::compute_table(std::span<const u8>(kReadHolding.data(), kReadHolding.size())) ==
        0x0A84u);
  CHECK(Crc16Ibm::compute(std::span<const u8>(kWrite.data(), kWrite.size())) ==
        Crc16Ibm::compute_table(std::span<const u8>(kWrite.data(), kWrite.size())));

  // 2. Appending the CRC yields zero remainder, and a corrupt frame is caught.
  std::array<u8, 8u> crc_frame{};
  const auto appended = Crc16Ibm::append(
      std::span<const u8>(kReadHolding.data(), kReadHolding.size()),
      std::span<u8>(crc_frame.data(), crc_frame.size()));
  CHECK(appended.has_value());
  CHECK(appended.value() == 8u);
  CHECK(Crc16Ibm::compute(std::span<const u8>(crc_frame.data(), crc_frame.size())) == 0u);
  CHECK(Crc16Ibm::check(std::span<const u8>(crc_frame.data(), crc_frame.size())));
  crc_frame[0] = static_cast<u8>(crc_frame[0] ^ 0x01u);
  CHECK(!Crc16Ibm::check(std::span<const u8>(crc_frame.data(), crc_frame.size())));

  // 3. Silent interval at 9600 baud: t3.5 = 4011 us, t1.5 = 1719 us.
  CHECK(ModbusRtuEngine::silent_interval_us(9'600u, 11u) == 4'011u);
  CHECK(ModbusRtuEngine::char_interval_us(9'600u, 11u) == 1'719u);

  ModbusRtuEngine engine({9'600u, 11u});
  CHECK(engine.state() == ModbusRtuState::idle);
  CHECK(engine.push(0x01u).has_value());
  const u32 t3_5 = engine.silent_interval();
  const u32 t1_5 = engine.char_interval();
  CHECK(t3_5 == 4'011u);
  CHECK(t1_5 == 1'719u);

  // 4. Frame boundary at exactly t1.5 and t3.5, both sides.
  engine.tick(t1_5 - 1u);
  CHECK(engine.state() == ModbusRtuState::receiving);
  engine.tick(1u);
  CHECK(engine.state() == ModbusRtuState::interval);
  engine.tick(t3_5 - t1_5 - 1u);
  CHECK(engine.state() == ModbusRtuState::interval);
  engine.tick(1u);
  CHECK(engine.state() == ModbusRtuState::complete);

  // 5. A complete but too-short frame is rejected, not returned.
  const auto too_short = engine.frame();
  CHECK(!too_short.has_value());
  CHECK(too_short.error() == ModbusError::invalid_frame);

  // 6. A valid frame is handed over without its CRC bytes.
  ModbusRtuEngine slave({9'600u, 11u});
  std::array<u8, 8u> valid_frame{};
  const auto built = Crc16Ibm::append(
      std::span<const u8>(kReadHolding.data(), kReadHolding.size()),
      std::span<u8>(valid_frame.data(), valid_frame.size()));
  CHECK(built.has_value());
  bool pushed_all = true;
  for (usize index = 0u; index < valid_frame.size(); ++index) {
    pushed_all = pushed_all && slave.push(valid_frame[index]).has_value();
  }
  CHECK(pushed_all);
  slave.tick(t3_5);
  CHECK(slave.state() == ModbusRtuState::complete);
  const auto completed = slave.frame();
  CHECK(completed.has_value());
  CHECK(completed.value().size() == 6u);
  CHECK(completed.value()[0] == 0x01u);
  CHECK(completed.value()[1] == 0x03u);

  // 7. A frame with a broken CRC is rejected with crc_mismatch.
  std::array<u8, 8u> corrupt_frame = valid_frame;
  corrupt_frame[2] = static_cast<u8>(corrupt_frame[2] ^ 0x40u);
  ModbusRtuEngine broken({9'600u, 11u});
  for (usize index = 0u; index < corrupt_frame.size(); ++index) {
    CHECK(broken.push(corrupt_frame[index]).has_value());
  }
  broken.tick(t3_5);
  const auto bad_crc = broken.frame();
  CHECK(!bad_crc.has_value());
  CHECK(bad_crc.error() == ModbusError::crc_mismatch);

  // 8. The buffer is fixed: one byte beyond capacity is invalid_frame.
  ModbusRtuEngine full({115'200u, 11u});
  bool filled = true;
  for (usize index = 0u; index < 256u; ++index) {
    filled = filled && full.push(static_cast<u8>(index & 0x7Fu)).has_value();
  }
  CHECK(filled);
  const auto overflow = full.push(0x00u);
  CHECK(!overflow.has_value());
  CHECK(overflow.error() == ModbusError::invalid_frame);

  // 9. Turnaround: the master may not poll before t3.5 has elapsed.
  const auto early = engine.validate_master_turnaround(t3_5 - 1u);
  CHECK(!early.has_value());
  CHECK(early.error() == ModbusError::interval_violation);
  CHECK(engine.validate_master_turnaround(t3_5).has_value());
  CHECK(engine.slave_response_timeout_us() == 2u * t3_5);

  // 10. Second baud rate: 19200 computed, 115200 fixed by the 1.75 ms rule.
  CHECK(ModbusRtuEngine::silent_interval_us(19'200u, 11u) == 2'006u);
  CHECK(ModbusRtuEngine::char_interval_us(19'200u, 11u) == 860u);
  CHECK(ModbusRtuEngine::silent_interval_us(115'200u, 11u) == 1'750u);
  CHECK(ModbusRtuEngine::char_interval_us(115'200u, 11u) == 750u);

  ModbusRtuEngine fast({115'200u, 11u});
  CHECK(fast.push(0x01u).has_value());
  fast.tick(1'749u);
  CHECK(fast.state() == ModbusRtuState::interval);
  fast.tick(1u);
  CHECK(fast.state() == ModbusRtuState::complete);

  // 11. MBAP round trip: transaction id, unit id, and PDU survive.
  ModbusTcpFrame tcp;
  const auto encoded = tcp.encode(0x1234u, 0x11u,
                                  std::span<const u8>(kReadHoldingPdu.data(),
                                                      kReadHoldingPdu.size()));
  CHECK(encoded.has_value());
  CHECK(encoded.value() == 12u);
  CHECK(tcp.transaction_id() == 0x1234u);
  CHECK(tcp.unit_id() == 0x11u);

  ModbusTcpFrame decoded;
  const auto decoded_size = decoded.decode(tcp.data());
  CHECK(decoded_size.has_value());
  CHECK(decoded_size.value() == 5u);
  CHECK(decoded.transaction_id() == 0x1234u);
  CHECK(decoded.unit_id() == 0x11u);
  const auto pdu = decoded.pdu();
  CHECK(pdu.size() == 5u);
  bool pdu_matches = true;
  for (usize index = 0u; index < pdu.size(); ++index) {
    pdu_matches = pdu_matches && (pdu[index] == kReadHoldingPdu[index]);
  }
  CHECK(pdu_matches);

  // 12. MBAP length validation: a wrong length field is mbap_length, a short
  // frame is invalid_frame, and an oversized PDU cannot be encoded.
  std::array<u8, 12u> bad_length{};
  for (usize index = 0u; index < bad_length.size(); ++index) {
    bad_length[index] = tcp.data()[index];
  }
  bad_length[5] = 0x08u;
  const auto wrong_length = decoded.decode(std::span<const u8>(bad_length.data(), bad_length.size()));
  CHECK(!wrong_length.has_value());
  CHECK(wrong_length.error() == ModbusError::mbap_length);

  std::array<u8, 5u> short_tcp{};
  const auto too_short_tcp = decoded.decode(std::span<const u8>(short_tcp.data(), short_tcp.size()));
  CHECK(!too_short_tcp.has_value());
  CHECK(too_short_tcp.error() == ModbusError::invalid_frame);

  std::array<u8, 254u> oversized{};
  const auto cannot_encode = tcp.encode(
      0x0001u, 0x11u, std::span<const u8>(oversized.data(), oversized.size()));
  CHECK(!cannot_encode.has_value());
  CHECK(cannot_encode.error() == ModbusError::mbap_length);

  // 13. Exception-code mapping and the function-code gate.
  const auto illegal_address = modbus_exception_from_code(0x02u);
  CHECK(illegal_address.has_value());
  CHECK(illegal_address.value() == ModbusException::illegal_data_address);
  const auto unknown_code = modbus_exception_from_code(0x05u);
  CHECK(!unknown_code.has_value());
  CHECK(unknown_code.error() == ModbusError::exception_code);
  CHECK(modbus_exception(0x83u));
  CHECK(!modbus_exception(0x03u));
  CHECK(modbus_function_supported(0x03u).has_value());
  const auto unsupported = modbus_function_supported(0x11u);
  CHECK(!unsupported.has_value());
  CHECK(unsupported.error() == ModbusError::function_unsupported);

  // 14. ASCII LRC: two's complement of the byte sum.
  CHECK(modbus_ascii_lrc(std::span<const u8>(kReadHolding.data(), kReadHolding.size())) == 0xFBu);

  return embedded::test::finish("test_ch19");
}