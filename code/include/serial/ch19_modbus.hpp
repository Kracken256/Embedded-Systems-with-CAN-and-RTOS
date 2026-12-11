#pragma once
// ---------------------------------------------------------------------------
//  Modbus RTU, ASCII, TCP — framing, CRC-16/IBM, and the silent-interval
//  timer state machine.
//
//  The header is the single source of truth for three things a Modbus
//  endpoint must agree on before any register is read:
//
//    1. where a frame ends on a byte stream that has no frame delimiter;
//    2. whether the payload survived the wire (CRC-16/IBM);
//    3. how the same payload is wrapped when the transport is TCP (MBAP).
//
//  MISRA C++:2023 intent: explicit-width types, one static storage per
//  engine, no dynamic allocation, no exception, no RTTI, no virtual call.
//  Namespaces and public names are locked in SPEC.md section 16.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::proto::modbus {

// The reason a Modbus request or response could not be produced. The
// enumerators are ordered by the stage that rejected the request, not by
// severity: a framing failure precedes a checksum failure, which precedes a
// service failure.
enum class ModbusError : u8 {
  none = 0,
  invalid_frame = 1,
  crc_mismatch = 2,
  function_unsupported = 3,
  exception_code = 4,
  interval_violation = 5,
  mbap_length = 6,
};

// The receive state of every RTU engine. The state is stored, not inferred
// from a byte counter, so an interval violation is observable at the API.
enum class ModbusRtuState : u8 {
  idle = 0,
  receiving = 1,
  interval = 2,
  complete = 3,
};

// The function codes a Modbus server must implement (0x01 through 0x10).
enum class ModbusFunction : u8 {
  read_coils = 0x01,
  read_discrete_inputs = 0x02,
  read_holding_registers = 0x03,
  read_input_registers = 0x04,
  write_single_coil = 0x05,
  write_single_register = 0x06,
  read_exception_status = 0x07,
  diagnostics = 0x08,
  get_comm_event_counter = 0x0B,
  write_multiple_coils = 0x0F,
  write_multiple_registers = 0x10,
};

// The modifier that turns a function code into an exception response.
inline constexpr u8 kModbusExceptionFlag = 0x80u;

// Fixed capacity of the RTU receive buffer. A Modbus PDU is at most 253
// bytes; address, function, and CRC add four more.
inline constexpr usize kModbusRtuFrameCapacity = 256u;
inline constexpr usize kModbusRtuMinFrameSize = 4u;

// The character is 11 bit times: start, eight data, parity, stop. The two
// interval scales encode 3.5 and 1.5 character times in microseconds.
inline constexpr u8 kModbusCharBits = 11u;
inline constexpr u32 kModbusT35Scale = 3'500'000u;
inline constexpr u32 kModbusT15Scale = 1'500'000u;

// The timer never wraps silently: the accumulated gap saturates at this
// value, and the comparison against the interval is done afterwards.
inline constexpr u32 kModbusMaxTimeUs = 0xFFFF'FFFFu;

// The fixed interval rule above 19.2 kbit/s. Modbus revises the character
// based intervals to constants so that a fast line does not make the
// boundary shorter than the UART can resolve.
inline constexpr u32 kModbusFixedBaudLimit = 19'200u;
inline constexpr u32 kModbusFixedT35Us = 1'750u;
inline constexpr u32 kModbusFixedT15Us = 750u;
inline constexpr u32 kModbusResponseTimeoutFactor = 2u;

// ---------------------------------------------------------------------------
//  CRC-16/IBM (Modbus): reflected polynomial 0xA001, initial value 0xFFFF.
//
//  The bitwise algorithm shifts the register right and xors the reflected
//  polynomial when the shifted-out bit is one. The table algorithm replaces
//  eight shifts by one lookup; its index recurrence is derived in the
//  chapter. Appending the low byte first and then the high byte makes the
//  remainder over the extended frame zero — that is the whole check.
// ---------------------------------------------------------------------------
class Crc16Ibm {
 private:
  static constexpr u16 kPolynomial = 0xA001u;
  static constexpr u16 kInitial = 0xFFFFu;

  inline static constexpr std::array<u16, 256u> kTable = []() constexpr {
    std::array<u16, 256u> table{};
    for (usize index = 0u; index < 256u; ++index) {
      u16 crc = static_cast<u16>(index);
      for (u8 bit = 0u; bit < 8u; ++bit) {
        if ((crc & 0x0001u) != 0u) {
          crc = static_cast<u16>((crc >> 1) ^ kPolynomial);
        } else {
          crc = static_cast<u16>(crc >> 1);
        }
      }
      table[index] = crc;
    }
    return table;
  }();

 public:
  // Bitwise implementation: eight shifts per byte, no table in flash.
  [[nodiscard]] static constexpr u16 compute(std::span<const u8> data) noexcept {
    u16 crc = kInitial;
    for (const u8 byte : data) {
      crc = static_cast<u16>(crc ^ static_cast<u16>(byte));
      for (u8 bit = 0u; bit < 8u; ++bit) {
        if ((crc & 0x0001u) != 0u) {
          crc = static_cast<u16>((crc >> 1) ^ kPolynomial);
        } else {
          crc = static_cast<u16>(crc >> 1);
        }
      }
    }
    return crc;
  }

  // Table implementation: one lookup per byte. Same result, 512 bytes of
  // read-only table.
  [[nodiscard]] static constexpr u16 compute_table(std::span<const u8> data) noexcept {
    u16 crc = kInitial;
    for (const u8 byte : data) {
      const u8 index = static_cast<u8>(crc ^ static_cast<u16>(byte));
      crc = static_cast<u16>((crc >> 8) ^ kTable[index]);
    }
    return crc;
  }

  // Append the CRC to a caller-owned output span, low byte first. The
  // returned size includes the two CRC bytes.
  [[nodiscard]] static constexpr Expected<usize, ModbusError>
  append(std::span<const u8> data, std::span<u8> out) noexcept {
    if (out.size() < data.size() + 2u) {
      return unexpected(ModbusError::invalid_frame);
    }
    for (usize index = 0u; index < data.size(); ++index) {
      out[index] = data[index];
    }
    const u16 crc = compute(data);
    out[data.size()] = static_cast<u8>(crc & 0x00FFu);
    out[data.size() + 1u] = static_cast<u8>((crc >> 8) & 0x00FFu);
    return data.size() + 2u;
  }

  // Check a frame that carries its CRC in the last two bytes. Because the
  // CRC is appended low byte first, a valid frame leaves a zero remainder.
  [[nodiscard]] static constexpr bool check(std::span<const u8> frame) noexcept {
    if (frame.size() < 3u) {
      return false;
    }
    return compute(frame) == 0u;
  }
};

// ---------------------------------------------------------------------------
//  Modbus RTU receive engine.
//
//  t3.5 ends a frame; t1.5 separates characters. Both are derived from the
//  baud rate and the 11-bit character (start + 8 data + parity + stop),
//  except above 19.2 kbit/s where the fixed 1.75 ms / 750 us rule applies.
// ---------------------------------------------------------------------------
class ModbusRtuEngine {
 public:
  struct Config {
    u32 baud_rate{9'600u};
    u8 char_bits{kModbusCharBits};
  };

  // t3.5 in microseconds, rounded up so that the boundary is never early.
  [[nodiscard]] static constexpr u32 silent_interval_us(u32 baud_rate,
                                                        u8 char_bits = kModbusCharBits) noexcept {
    if (baud_rate == 0u) {
      return 0u;
    }
    if (baud_rate > kModbusFixedBaudLimit) {
      return kModbusFixedT35Us;
    }
    const u64 numerator = static_cast<u64>(char_bits) * kModbusT35Scale;
    return static_cast<u32>((numerator + static_cast<u64>(baud_rate) - 1ull) /
                            static_cast<u64>(baud_rate));
  }

  // t1.5 in microseconds, rounded up for the same reason.
  [[nodiscard]] static constexpr u32 char_interval_us(u32 baud_rate,
                                                      u8 char_bits = kModbusCharBits) noexcept {
    if (baud_rate == 0u) {
      return 0u;
    }
    if (baud_rate > kModbusFixedBaudLimit) {
      return kModbusFixedT15Us;
    }
    const u64 numerator = static_cast<u64>(char_bits) * kModbusT15Scale;
    return static_cast<u32>((numerator + static_cast<u64>(baud_rate) - 1ull) /
                            static_cast<u64>(baud_rate));
  }

  constexpr ModbusRtuEngine() noexcept : ModbusRtuEngine(Config{}) {}

  constexpr explicit ModbusRtuEngine(Config config) noexcept : config_{config} {
    silent_us_ = silent_interval_us(config_.baud_rate, config_.char_bits);
    char_us_ = char_interval_us(config_.baud_rate, config_.char_bits);
  }

  // Push one received byte. The byte is copied, the inter-character gap is
  // restarted, and the state becomes receiving. A full buffer is rejected.
  // A push in the idle or complete state starts a new frame and overwrites
  // the previous buffer, so a span returned by frame() is valid only until
  // the next push.
  [[nodiscard]] constexpr Expected<void, ModbusError> push(u8 byte) noexcept {
    if (state_ == ModbusRtuState::idle || state_ == ModbusRtuState::complete) {
      size_ = 0u;
      state_ = ModbusRtuState::receiving;
    }
    if (size_ >= kModbusRtuFrameCapacity) {
      return unexpected(ModbusError::invalid_frame);
    }
    buffer_[size_] = byte;
    ++size_;
    gap_us_ = 0u;
    return {};
  }

  // Advance the silent-interval timer. Called from the UART receive ISR or
  // from the poll loop with the elapsed microseconds.
  constexpr void tick(u32 elapsed_us) noexcept {
    if (state_ == ModbusRtuState::idle || state_ == ModbusRtuState::complete) {
      return;
    }
    if (elapsed_us > (kModbusMaxTimeUs - gap_us_)) {
      gap_us_ = kModbusMaxTimeUs;
    } else {
      gap_us_ += elapsed_us;
    }
    if (silent_us_ == 0u) {
      state_ = ModbusRtuState::complete;
      return;
    }
    if (gap_us_ >= silent_us_) {
      state_ = ModbusRtuState::complete;
    } else if (char_us_ != 0u && gap_us_ >= char_us_) {
      state_ = ModbusRtuState::interval;
    }
  }

  // The completed frame, checked for capacity, minimum length, and CRC. The
  // returned span excludes the two CRC bytes and aliases the engine buffer;
  // it is valid only until the next push or reset.
  [[nodiscard]] constexpr Expected<std::span<const u8>, ModbusError> frame() const noexcept {
    if (state_ != ModbusRtuState::complete) {
      return unexpected(ModbusError::invalid_frame);
    }
    if (size_ < kModbusRtuMinFrameSize) {
      return unexpected(ModbusError::invalid_frame);
    }
    if (Crc16Ibm::compute(std::span<const u8>(buffer_.data(), size_)) != 0u) {
      return unexpected(ModbusError::crc_mismatch);
    }
    return std::span<const u8>(buffer_.data(), size_ - 2u);
  }

  // The master may issue the next request only after t3.5 has elapsed since
  // the response was received; an earlier request would be concatenated by
  // the slave's receiver.
  [[nodiscard]] constexpr Expected<void, ModbusError>
  validate_master_turnaround(u32 elapsed_us) const noexcept {
    if (elapsed_us < silent_us_) {
      return unexpected(ModbusError::interval_violation);
    }
    return {};
  }

  // Local policy: a slave must answer within two silent intervals.
  [[nodiscard]] constexpr u32 slave_response_timeout_us() const noexcept {
    return silent_us_ * kModbusResponseTimeoutFactor;
  }

  [[nodiscard]] constexpr ModbusRtuState state() const noexcept { return state_; }
  [[nodiscard]] constexpr usize size() const noexcept { return size_; }
  [[nodiscard]] constexpr u32 silent_interval() const noexcept { return silent_us_; }
  [[nodiscard]] constexpr u32 char_interval() const noexcept { return char_us_; }

  constexpr void reset() noexcept {
    state_ = ModbusRtuState::idle;
    size_ = 0u;
    gap_us_ = 0u;
  }

 private:
  Config config_{};
  std::array<u8, kModbusRtuFrameCapacity> buffer_{};
  usize size_{0u};
  u32 gap_us_{0u};
  u32 silent_us_{0u};
  u32 char_us_{0u};
  ModbusRtuState state_{ModbusRtuState::idle};
};

// ---------------------------------------------------------------------------
//  Modbus TCP MBAP framing.
//
//  On TCP the silent interval disappears: the length field delimits the
//  frame. MBAP is transaction id (2 bytes), protocol id (2 bytes, zero),
//  length (2 bytes, unit id plus PDU), and unit id (1 byte).
// ---------------------------------------------------------------------------
class ModbusTcpFrame {
 public:
  static constexpr usize kMbapHeaderSize = 7u;
  static constexpr usize kMaxPduSize = 253u;
  static constexpr usize kCapacity = kMbapHeaderSize + kMaxPduSize;

  constexpr ModbusTcpFrame() noexcept = default;

  // Encode a PDU under an MBAP header. Returns the total frame size. A PDU
  // longer than 253 bytes cannot be expressed by the length field.
  [[nodiscard]] constexpr Expected<usize, ModbusError>
  encode(u16 transaction_id, u8 unit_id, std::span<const u8> pdu) noexcept {
    if (pdu.size() > kMaxPduSize) {
      return unexpected(ModbusError::mbap_length);
    }
    const u16 length = static_cast<u16>(pdu.size() + 1u);
    buffer_[0] = static_cast<u8>((transaction_id >> 8) & 0x00FFu);
    buffer_[1] = static_cast<u8>(transaction_id & 0x00FFu);
    buffer_[2] = 0u;
    buffer_[3] = 0u;
    buffer_[4] = static_cast<u8>((length >> 8) & 0x00FFu);
    buffer_[5] = static_cast<u8>(length & 0x00FFu);
    buffer_[6] = unit_id;
    for (usize index = 0u; index < pdu.size(); ++index) {
      buffer_[kMbapHeaderSize + index] = pdu[index];
    }
    size_ = kMbapHeaderSize + pdu.size();
    transaction_id_ = transaction_id;
    unit_id_ = unit_id;
    return size_;
  }

  // Decode an MBAP frame. Returns the PDU size, or an error when the header
  // is short, the protocol id is not zero, or the length field does not
  // match the received byte count.
  [[nodiscard]] constexpr Expected<usize, ModbusError>
  decode(std::span<const u8> frame) noexcept {
    if (frame.size() < kMbapHeaderSize) {
      return unexpected(ModbusError::invalid_frame);
    }
    if (frame.size() > kCapacity) {
      return unexpected(ModbusError::mbap_length);
    }
    const u16 protocol_id =
        static_cast<u16>((static_cast<u16>(frame[2]) << 8) | static_cast<u16>(frame[3]));
    if (protocol_id != 0u) {
      return unexpected(ModbusError::invalid_frame);
    }
    const u16 length =
        static_cast<u16>((static_cast<u16>(frame[4]) << 8) | static_cast<u16>(frame[5]));
    if (static_cast<usize>(length) != frame.size() - 6u) {
      return unexpected(ModbusError::mbap_length);
    }
    for (usize index = 0u; index < frame.size(); ++index) {
      buffer_[index] = frame[index];
    }
    size_ = frame.size();
    transaction_id_ =
        static_cast<u16>((static_cast<u16>(frame[0]) << 8) | static_cast<u16>(frame[1]));
    unit_id_ = frame[6];
    return frame.size() - kMbapHeaderSize;
  }

  [[nodiscard]] constexpr u16 transaction_id() const noexcept { return transaction_id_; }
  [[nodiscard]] constexpr u8 unit_id() const noexcept { return unit_id_; }

  [[nodiscard]] constexpr std::span<const u8> data() const noexcept {
    return std::span<const u8>(buffer_.data(), size_);
  }

  [[nodiscard]] constexpr std::span<const u8> pdu() const noexcept {
    if (size_ < kMbapHeaderSize) {
      return {};
    }
    return data().subspan(kMbapHeaderSize);
  }

 private:
  std::array<u8, kCapacity> buffer_{};
  usize size_{0u};
  u16 transaction_id_{0u};
  u8 unit_id_{0u};
};

// ---------------------------------------------------------------------------
//  Exception responses.
//
//  A server that cannot service a request answers with function code 0x80 +
//  the original code and one standard exception code. The mapping helper
//  turns the wire byte into an enumerated reason without a global error; it
//  covers the four most common codes and rejects the rest as unknown.
// ---------------------------------------------------------------------------
enum class ModbusException : u8 {
  illegal_function = 0x01,
  illegal_data_address = 0x02,
  illegal_data_value = 0x03,
  server_device_failure = 0x04,
};

[[nodiscard]] constexpr bool modbus_exception(u8 function_code) noexcept {
  return (function_code & kModbusExceptionFlag) != 0u;
}

[[nodiscard]] constexpr Expected<ModbusException, ModbusError>
modbus_exception_from_code(u8 code) noexcept {
  switch (code) {
    case 0x01u:
      return ModbusException::illegal_function;
    case 0x02u:
      return ModbusException::illegal_data_address;
    case 0x03u:
      return ModbusException::illegal_data_value;
    case 0x04u:
      return ModbusException::server_device_failure;
    default:
      return unexpected(ModbusError::exception_code);
  }
}

// A function code is supported when its base (without the exception flag)
// is one of the function codes the protocol defines. Anything else is a
// protocol violation.
[[nodiscard]] constexpr Expected<void, ModbusError>
modbus_function_supported(u8 function_code) noexcept {
  const u8 base = static_cast<u8>(function_code & 0x7Fu);
  switch (base) {
    case 0x01u:
    case 0x02u:
    case 0x03u:
    case 0x04u:
    case 0x05u:
    case 0x06u:
    case 0x07u:
    case 0x08u:
    case 0x0Bu:
    case 0x0Fu:
    case 0x10u:
      return {};
    default:
      return unexpected(ModbusError::function_unsupported);
  }
}

// ASCII framing: `:` start, two hex digits per byte, LRC, CR LF. The LRC is
// the two's complement of the unsigned sum of the payload bytes.
[[nodiscard]] constexpr u8 modbus_ascii_lrc(std::span<const u8> data) noexcept {
  u32 sum = 0u;
  for (const u8 byte : data) {
    sum += static_cast<u32>(byte);
  }
  return static_cast<u8>(0u - sum);
}

}  // namespace embedded::proto::modbus