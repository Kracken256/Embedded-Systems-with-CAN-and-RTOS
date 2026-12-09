#pragma once
// ---------------------------------------------------------------------------
//  DBC signal codec: bit-level pack/unpack, quantisation, and a fixed-capacity
//  database for the BO_/SG_ subset of a DBC file.
//
//  DBC bit numbering is not byte order, and it is not the same for the two
//  conventions:
//
//    Intel (little-endian) : the start bit is the LEAST significant bit of the
//                            signal; bit i of the raw value lands at
//                            start_bit + i.
//    Motorola (big-endian) : the start bit is the MOST significant bit of the
//                            signal; successive bits walk the DBC sawtooth,
//                            descending inside a byte and dropping 15 places at
//                            a byte boundary.
//
//  A raw field of `length` bits occupies `length` consecutive positions only
//  for Intel. For Motorola the occupancy is the sawtooth walk, which this
//  header materialises as a 512-bit orbit so the database can prove that two
//  signals never share a bit.
//
//  Physical value and raw value are related by
//
//      y = factor * x + offset,        x = (y - offset) / factor
//
//  with quantisation rounded half away from zero and saturated to the range the
//  field width can represent. The DBC minimum/maximum window is metadata,
//  checked by window_ok(); it is not silently applied by the codec.
//
//  Freestanding C++20: no exceptions, no RTTI, no dynamic allocation, no
//  virtual dispatch. `Frame` is the shared CAN/CAN FD frame; a classic frame
//  is 8 payload bytes, an FD frame is at most 64.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <type_traits>

#include "can/frame.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::can {

// ---------------------------------------------------------------------------
//  DbcError — every fallible operation returns Expected<T, DbcError>.
// ---------------------------------------------------------------------------
enum class DbcError : u8 {
  none = 0u,
  length_zero,        // a signal must be at least one bit wide
  length_too_long,    // more than 64 bits
  start_out_of_range, // the walk leaves the 512-bit address space
  bad_scale,          // factor <= 0 or minimum > maximum
  frame_too_small,    // the signal does not fit the frame's payload
  overlap,            // two signals in one message share a bit position
  bad_syntax,         // the parser met a token it does not understand
  capacity_full,      // database or signal storage exhausted
  message_missing,    // SG_ before the first BO_
  dlc_out_of_range,   // a message length above 64 bytes
  not_finite,         // quantise() received NaN
};

// ---------------------------------------------------------------------------
//  DbcSignal — one SG_ record. Names and units are bounded arrays so a parsed
//  signal is a value: copying the database never leaves a dangling pointer.
// ---------------------------------------------------------------------------
struct DbcSignal {
  enum class ByteOrder : u8 {
    intel,     // the @"1" form, LSB-first
    motorola,  // the @"0" form, MSB-first sawtooth
  };

  static constexpr usize kNameCapacity = 24u;
  static constexpr usize kUnitCapacity = 8u;
  static constexpr u16 kMaxBit = 511u;  // 64 FD bytes = 512 bits, 0..511

  std::array<char, kNameCapacity> name{};
  u16 start_bit{0u};
  u8 length{0u};
  ByteOrder order{ByteOrder::intel};
  bool is_signed{false};
  double factor{1.0};
  double offset{0.0};
  double minimum{0.0};
  double maximum{0.0};
  std::array<char, kUnitCapacity> unit{};

  [[nodiscard]] constexpr bool length_ok() const noexcept {
    return length >= 1u && length <= 64u;
  }

  [[nodiscard]] constexpr bool scale_ok() const noexcept {
    return factor > 0.0 && minimum <= maximum;
  }

  // The next DBC Motorola position: one place down inside the byte, and a
  // drop of 15 places (up one byte, then to bit 7) at a byte boundary.
  [[nodiscard]] static constexpr u16 next_motorola_bit(u16 position) noexcept {
    return ((position & 0x0007u) == 0u) ? static_cast<u16>(position + 15u)
                                        : static_cast<u16>(position - 1u);
  }

  // True when every absolute position of the signal is inside 0..kMaxBit.
  [[nodiscard]] constexpr bool bits_ok() const noexcept {
    if (!length_ok()) {
      return false;
    }
    if (order == ByteOrder::intel) {
      return (static_cast<u32>(start_bit) + static_cast<u32>(length)) <= 512u;
    }
    u16 position = start_bit;
    for (u8 i = 0u; i < length; ++i) {
      if (position > kMaxBit) {
        return false;
      }
      position = next_motorola_bit(position);
    }
    return true;
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    return bits_ok() && scale_ok();
  }

  // The 512-bit footprint of the signal: eight 64-bit words, bit p set when
  // absolute position p is occupied. All-zero when !bits_ok().
  [[nodiscard]] constexpr std::array<u64, 8> occupancy() const noexcept {
    std::array<u64, 8> words{};
    if (!bits_ok()) {
      return words;
    }
    if (order == ByteOrder::intel) {
      for (u32 i = 0u; i < static_cast<u32>(length); ++i) {
        const u32 position = static_cast<u32>(start_bit) + i;
        words[static_cast<usize>(position / 64u)] |= (u64{1} << (position % 64u));
      }
    } else {
      u16 position = start_bit;
      for (u32 i = 0u; i < static_cast<u32>(length); ++i) {
        const u32 absolute = static_cast<u32>(position);
        words[static_cast<usize>(absolute / 64u)] |= (u64{1} << (absolute % 64u));
        position = next_motorola_bit(position);
      }
    }
    return words;
  }

  [[nodiscard]] constexpr bool name_equals(const char* other) const noexcept {
    for (usize i = 0u; i < kNameCapacity; ++i) {
      const char lhs = name[i];
      if (lhs != other[i]) {
        return false;
      }
      if (lhs == '\0') {
        return true;
      }
    }
    return false;
  }
};

// ---------------------------------------------------------------------------
//  SignalCodec — every operation is O(length), length <= 64, on statically
//  sized objects. No operation allocates or throws.
// ---------------------------------------------------------------------------
class SignalCodec {
 public:
  // Intrinsic validation, independent of any frame.
  [[nodiscard]] static constexpr DbcError validate(const DbcSignal& signal) noexcept {
    if (!signal.length_ok()) {
      return (signal.length == 0u) ? DbcError::length_zero
                                   : DbcError::length_too_long;
    }
    if (!signal.bits_ok()) {
      return DbcError::start_out_of_range;
    }
    if (!signal.scale_ok()) {
      return DbcError::bad_scale;
    }
    return DbcError::none;
  }

  // Validation against a payload of `payload_size` bytes.
  [[nodiscard]] static constexpr DbcError check(const DbcSignal& signal,
                                                u8 payload_size) noexcept {
    const DbcError intrinsic = validate(signal);
    if (intrinsic != DbcError::none) {
      return intrinsic;
    }
    const u32 window = static_cast<u32>(payload_size) * 8u;
    if (signal.order == DbcSignal::ByteOrder::intel) {
      const u32 last = static_cast<u32>(signal.start_bit) +
                       static_cast<u32>(signal.length - 1u);
      if (last >= window) {
        return DbcError::frame_too_small;
      }
      return DbcError::none;
    }
    u16 position = signal.start_bit;
    for (u32 i = 0u; i < static_cast<u32>(signal.length); ++i) {
      if (static_cast<u32>(position) >= window) {
        return DbcError::frame_too_small;
      }
      position = DbcSignal::next_motorola_bit(position);
    }
    return DbcError::none;
  }

  // raw & ((1 << length) - 1); a defensive mask, never a silent truncation
  // the caller was not told about.
  [[nodiscard]] static constexpr u64 mask_raw(u8 length, u64 raw) noexcept {
    if (length >= 64u) {
      return raw;
    }
    return raw & ((u64{1} << length) - 1u);
  }

  // Two's-complement sign extension from `length` bits to i64.
  [[nodiscard]] static constexpr i64 sign_extend(u64 raw, u8 length) noexcept {
    if (length == 0u) {
      return 0;
    }
    if (length >= 64u) {
      return static_cast<i64>(raw);
    }
    const u64 payload_mask = (u64{1} << length) - 1u;
    const u64 value = raw & payload_mask;
    const u64 sign_bit = u64{1} << (length - 1u);
    if ((value & sign_bit) != 0u) {
      return static_cast<i64>(value | ~payload_mask);
    }
    return static_cast<i64>(value);
  }

  // Pack the low `length` bits of raw into the frame. Failures do not write.
  [[nodiscard]] static constexpr Expected<void, DbcError> pack_raw(
      const DbcSignal& signal, u64 raw, Frame& frame) noexcept {
    const DbcError error = check(signal, frame.size());
    if (error != DbcError::none) {
      return unexpected(error);
    }
    const u64 field = mask_raw(signal.length, raw);
    if (signal.order == DbcSignal::ByteOrder::intel) {
      for (u32 i = 0u; i < static_cast<u32>(signal.length); ++i) {
        const u16 position = static_cast<u16>(static_cast<u32>(signal.start_bit) + i);
        write_bit(frame, position, ((field >> i) & u64{1}) != 0u);
      }
    } else {
      u16 position = signal.start_bit;
      for (u32 i = 0u; i < static_cast<u32>(signal.length); ++i) {
        const u32 source = static_cast<u32>(signal.length) - 1u - i;
        write_bit(frame, position, ((field >> source) & u64{1}) != 0u);
        position = DbcSignal::next_motorola_bit(position);
      }
    }
    return Expected<void, DbcError>{};
  }

  // Unpack the raw bit pattern, zero-extended. Use decode() or sign_extend()
  // to interpret a signed field.
  [[nodiscard]] static constexpr Expected<u64, DbcError> unpack_raw(
      const DbcSignal& signal, const Frame& frame) noexcept {
    const DbcError error = check(signal, frame.size());
    if (error != DbcError::none) {
      return unexpected(error);
    }
    u64 value = 0u;
    if (signal.order == DbcSignal::ByteOrder::intel) {
      for (u32 i = 0u; i < static_cast<u32>(signal.length); ++i) {
        const u16 position = static_cast<u16>(static_cast<u32>(signal.start_bit) + i);
        if (read_bit(frame, position)) {
          value |= (u64{1} << i);
        }
      }
    } else {
      u16 position = signal.start_bit;
      for (u32 i = 0u; i < static_cast<u32>(signal.length); ++i) {
        value <<= 1u;
        if (read_bit(frame, position)) {
          value |= u64{1};
        }
        position = DbcSignal::next_motorola_bit(position);
      }
    }
    return value;
  }

  // physical -> raw bit pattern: scale, round half away from zero, saturate to
  // the field range. A signed field returns the two's-complement pattern in the
  // low `length` bits, exactly as the wire carries it.
  [[nodiscard]] static constexpr Expected<u64, DbcError> quantise(
      const DbcSignal& signal, double physical) noexcept {
    const DbcError error = validate(signal);
    if (error != DbcError::none) {
      return unexpected(error);
    }
    i64 low = 0;
    u64 high = 0u;
    raw_limits(signal, low, high);
    const double low_d = static_cast<double>(low);
    const double high_d = static_cast<double>(high);

    const double scaled = (physical - signal.offset) / signal.factor;
    const double rounded = (scaled >= 0.0) ? (scaled + 0.5) : (scaled - 0.5);

    // The negated comparisons are deliberate: they are the NaN-total form.
    if (!(rounded > low_d)) {
      if (!(rounded < high_d)) {
        return unexpected(DbcError::not_finite);
      }
      return mask_raw(signal.length, static_cast<u64>(low));
    }
    if (!(rounded < high_d)) {
      return mask_raw(signal.length, high);
    }
    if (signal.is_signed) {
      return mask_raw(signal.length,
                      static_cast<u64>(static_cast<i64>(rounded)));
    }
    return static_cast<u64>(rounded);
  }

  // raw bit pattern -> physical value: sign-extend when declared signed, then
  // y = factor * x + offset. Exact on the wire grid.
  [[nodiscard]] static constexpr Expected<double, DbcError> decode(
      const DbcSignal& signal, u64 raw) noexcept {
    const DbcError error = validate(signal);
    if (error != DbcError::none) {
      return unexpected(error);
    }
    const u64 field = mask_raw(signal.length, raw);
    const double raw_value =
        signal.is_signed
            ? static_cast<double>(sign_extend(field, signal.length))
            : static_cast<double>(field);
    return (raw_value * signal.factor) + signal.offset;
  }

  // True when a physical value lies inside the declared DBC window.
  [[nodiscard]] static constexpr bool window_ok(const DbcSignal& signal,
                                                double physical) noexcept {
    return (physical >= signal.minimum) && (physical <= signal.maximum);
  }

  // quantise + pack_raw.
  [[nodiscard]] static constexpr Expected<void, DbcError> pack_physical(
      const DbcSignal& signal, double physical, Frame& frame) noexcept {
    const auto raw = quantise(signal, physical);
    if (!raw.has_value()) {
      return unexpected(raw.error());
    }
    return pack_raw(signal, raw.value(), frame);
  }

  // unpack_raw + decode.
  [[nodiscard]] static constexpr Expected<double, DbcError> unpack_physical(
      const DbcSignal& signal, const Frame& frame) noexcept {
    const auto raw = unpack_raw(signal, frame);
    if (!raw.has_value()) {
      return unexpected(raw.error());
    }
    return decode(signal, raw.value());
  }

 private:
  // The representable raw range of the field width.
  static constexpr void raw_limits(const DbcSignal& signal, i64& low,
                                   u64& high) noexcept {
    if (signal.is_signed) {
      if (signal.length >= 64u) {
        low = -9223372036854775807LL - 1LL;
        high = 9223372036854775807ULL;
      } else {
        const u64 half = u64{1} << (signal.length - 1u);
        low = -static_cast<i64>(half);
        high = half - 1u;
      }
    } else {
      low = 0;
      high = (signal.length >= 64u) ? 0xFFFF'FFFF'FFFF'FFFFULL
                                    : (u64{1} << signal.length) - 1u;
    }
  }

  static constexpr void write_bit(Frame& frame, u16 position, bool value) noexcept {
    const usize index = static_cast<usize>(position / 8u);
    const u8 mask = static_cast<u8>(1u << (position % 8u));
    auto byte = static_cast<u8>(frame.data[index]);
    byte = value ? static_cast<u8>(byte | mask)
                 : static_cast<u8>(byte & static_cast<u8>(~mask));
    frame.data[index] = static_cast<std::byte>(byte);
  }

  [[nodiscard]] static constexpr bool read_bit(const Frame& frame,
                                               u16 position) noexcept {
    const usize index = static_cast<usize>(position / 8u);
    const u8 mask = static_cast<u8>(1u << (position % 8u));
    return (static_cast<u8>(frame.data[index]) & mask) != 0u;
  }
};

// ---------------------------------------------------------------------------
//  DbcDatabase — a fixed-capacity parse result for the BO_/SG_ subset:
//
//      BO_ 291 TorqueStatus: 8 SteeringECU
//       SG_ Torque : 7|16@0+ (0.1,-1000) [-1000|5500] "N.m" SteeringECU
//
//  The parser rejects a signal whose positions leave the message payload and a
//  signal whose footprint collides with an earlier signal of the same message.
//  The footprint test is convention-aware, so an Intel signal and a Motorola
//  signal that share a byte are still rejected.
// ---------------------------------------------------------------------------
class DbcDatabase {
 public:
  static constexpr usize kMaxMessages = 4u;
  static constexpr usize kMaxSignals = 16u;

  struct Message {
    u32 id{0u};
    u8 dlc{0u};  // payload size in bytes, 0..64
    u8 first_signal{0u};
    u8 signal_count{0u};
  };

  [[nodiscard]] static constexpr Expected<DbcDatabase, DbcError> parse(
      const char* text) noexcept {
    DbcDatabase database{};
    std::array<std::array<u64, 8>, kMaxMessages> occupied{};
    Scan scan{text};
    i32 current = -1;
    while (*scan.cursor != '\0') {
      skip_spaces(scan);
      while (*scan.cursor == '\n' || *scan.cursor == '\r') {
        ++scan.cursor;
        skip_spaces(scan);
      }
      if (*scan.cursor == '\0') {
        break;
      }
      if (match_token(scan, "BO_")) {
        const DbcError header = parse_message(scan, database, current);
        if (header != DbcError::none) {
          return unexpected(header);
        }
      } else if (match_token(scan, "SG_")) {
        const DbcError signal_error =
            parse_signal(scan, database, occupied, current);
        if (signal_error != DbcError::none) {
          return unexpected(signal_error);
        }
      } else {
        skip_line(scan);
      }
    }
    return database;
  }

  [[nodiscard]] constexpr usize message_count() const noexcept {
    return message_count_;
  }

  [[nodiscard]] constexpr usize signal_count() const noexcept {
    return signal_count_;
  }

  [[nodiscard]] constexpr const Message& message_at(usize index) const noexcept {
    return messages_[index];
  }

  [[nodiscard]] constexpr const DbcSignal& signal_at(usize index) const noexcept {
    return signals_[index];
  }

  // nullptr when the message or the signal name is absent.
  [[nodiscard]] constexpr const DbcSignal* find(u32 message_id,
                                                const char* name) const noexcept {
    for (usize m = 0u; m < message_count_; ++m) {
      if (messages_[m].id != message_id) {
        continue;
      }
      const usize first = static_cast<usize>(messages_[m].first_signal);
      const usize count = static_cast<usize>(messages_[m].signal_count);
      for (usize k = 0u; k < count; ++k) {
        const DbcSignal& signal = signals_[first + k];
        if (signal.name_equals(name)) {
          return &signal;
        }
      }
    }
    return nullptr;
  }

 private:
  struct Scan {
    const char* cursor;
  };

  static constexpr bool is_digit(char c) noexcept {
    return c >= '0' && c <= '9';
  }

  static constexpr bool is_space(char c) noexcept {
    return c == ' ' || c == '\t';
  }

  // Consume `token` from the cursor when it matches; otherwise leave it.
  static constexpr bool match_token(Scan& scan, const char* token) noexcept {
    const char* cursor = scan.cursor;
    for (const char* expected = token; *expected != '\0'; ++expected, ++cursor) {
      if (*cursor != *expected) {
        return false;
      }
    }
    scan.cursor = cursor;
    return true;
  }

  static constexpr void skip_spaces(Scan& scan) noexcept {
    while (is_space(*scan.cursor)) {
      ++scan.cursor;
    }
  }

  static constexpr void skip_line(Scan& scan) noexcept {
    while (*scan.cursor != '\0' && *scan.cursor != '\n') {
      ++scan.cursor;
    }
  }

  static constexpr bool expect_char(Scan& scan, char c) noexcept {
    skip_spaces(scan);
    if (*scan.cursor != c) {
      return false;
    }
    ++scan.cursor;
    return true;
  }

  // Decimal u32, saturating at 2^32 - 1 on overflow instead of wrapping.
  static constexpr bool scan_u32(Scan& scan, u32& out) noexcept {
    skip_spaces(scan);
    if (!is_digit(*scan.cursor)) {
      return false;
    }
    u32 value = 0u;
    while (is_digit(*scan.cursor)) {
      const u32 digit = static_cast<u32>(*scan.cursor - '0');
      value = (value > ((0xFFFF'FFFFu - digit) / 10u))
                  ? 0xFFFF'FFFFu
                  : (value * 10u) + digit;
      ++scan.cursor;
    }
    out = value;
    return true;
  }

  // Decimal double: [+-] digits [ '.' digits ]. No exponent, by design.
  static constexpr bool scan_double(Scan& scan, double& out) noexcept {
    skip_spaces(scan);
    bool negative = false;
    if (*scan.cursor == '-') {
      negative = true;
      ++scan.cursor;
    } else if (*scan.cursor == '+') {
      ++scan.cursor;
    }
    bool any_digit = false;
    double magnitude = 0.0;
    while (is_digit(*scan.cursor)) {
      magnitude = (magnitude * 10.0) + static_cast<double>(*scan.cursor - '0');
      any_digit = true;
      ++scan.cursor;
    }
    if (*scan.cursor == '.') {
      ++scan.cursor;
      double weight = 0.1;
      while (is_digit(*scan.cursor)) {
        magnitude += static_cast<double>(*scan.cursor - '0') * weight;
        weight *= 0.1;
        any_digit = true;
        ++scan.cursor;
      }
    }
    if (!any_digit) {
      return false;
    }
    out = negative ? -magnitude : magnitude;
    return true;
  }

  // Name token: up to a space, tab, newline, carriage return, or ':'. The
  // result is always NUL-terminated when capacity is at least one.
  static constexpr bool scan_word(Scan& scan, char* out, usize capacity) noexcept {
    skip_spaces(scan);
    usize count = 0u;
    while (*scan.cursor != '\0' && *scan.cursor != ' ' &&
           *scan.cursor != '\t' && *scan.cursor != '\n' &&
           *scan.cursor != '\r' && *scan.cursor != ':') {
      if ((count + 1u) < capacity) {
        out[count] = *scan.cursor;
        ++count;
      }
      ++scan.cursor;
    }
    out[count] = '\0';
    return count > 0u;
  }

  static constexpr bool scan_quoted(Scan& scan, char* out,
                                    usize capacity) noexcept {
    if (!expect_char(scan, '"')) {
      return false;
    }
    usize count = 0u;
    while (*scan.cursor != '\0' && *scan.cursor != '"' &&
           *scan.cursor != '\n') {
      if ((count + 1u) < capacity) {
        out[count] = *scan.cursor;
        ++count;
      }
      ++scan.cursor;
    }
    out[count] = '\0';
    if (*scan.cursor != '"') {
      return false;
    }
    ++scan.cursor;
    return true;
  }

  static constexpr DbcError parse_message(Scan& scan, DbcDatabase& database,
                                          i32& current) noexcept {
    u32 id = 0u;
    if (!scan_u32(scan, id)) {
      return DbcError::bad_syntax;
    }
    while (*scan.cursor != '\0' && *scan.cursor != ':' &&
           *scan.cursor != '\n') {
      ++scan.cursor;
    }
    if (!expect_char(scan, ':')) {
      return DbcError::bad_syntax;
    }
    u32 dlc = 0u;
    if (!scan_u32(scan, dlc)) {
      return DbcError::bad_syntax;
    }
    if (dlc > 64u) {
      return DbcError::dlc_out_of_range;
    }
    if (database.message_count_ >= kMaxMessages) {
      return DbcError::capacity_full;
    }
    Message& message = database.messages_[database.message_count_];
    message.id = id;
    message.dlc = static_cast<u8>(dlc);
    message.first_signal = static_cast<u8>(database.signal_count_);
    message.signal_count = 0u;
    current = static_cast<i32>(database.message_count_);
    ++database.message_count_;
    skip_line(scan);
    return DbcError::none;
  }

  static constexpr DbcError parse_signal(
      Scan& scan, DbcDatabase& database,
      std::array<std::array<u64, 8>, kMaxMessages>& occupied,
      i32 current) noexcept {
    if (current < 0) {
      return DbcError::message_missing;
    }
    if (database.signal_count_ >= kMaxSignals) {
      return DbcError::capacity_full;
    }
    DbcSignal signal{};
    if (!scan_word(scan, signal.name.data(), DbcSignal::kNameCapacity)) {
      return DbcError::bad_syntax;
    }
    if (!expect_char(scan, ':')) {
      return DbcError::bad_syntax;
    }
    u32 start = 0u;
    u32 length = 0u;
    if (!scan_u32(scan, start)) {
      return DbcError::bad_syntax;
    }
    if (!expect_char(scan, '|')) {
      return DbcError::bad_syntax;
    }
    if (!scan_u32(scan, length)) {
      return DbcError::bad_syntax;
    }
    if (!expect_char(scan, '@')) {
      return DbcError::bad_syntax;
    }
    if (*scan.cursor == '0') {
      signal.order = DbcSignal::ByteOrder::motorola;
      ++scan.cursor;
    } else if (*scan.cursor == '1') {
      signal.order = DbcSignal::ByteOrder::intel;
      ++scan.cursor;
    } else {
      return DbcError::bad_syntax;
    }
    if (*scan.cursor == '+') {
      signal.is_signed = false;
      ++scan.cursor;
    } else if (*scan.cursor == '-') {
      signal.is_signed = true;
      ++scan.cursor;
    } else {
      return DbcError::bad_syntax;
    }
    double factor = 0.0;
    double offset = 0.0;
    double minimum = 0.0;
    double maximum = 0.0;
    if (!expect_char(scan, '(') || !scan_double(scan, factor) ||
        !expect_char(scan, ',') || !scan_double(scan, offset) ||
        !expect_char(scan, ')')) {
      return DbcError::bad_syntax;
    }
    if (!expect_char(scan, '[') || !scan_double(scan, minimum) ||
        !expect_char(scan, '|') || !scan_double(scan, maximum) ||
        !expect_char(scan, ']')) {
      return DbcError::bad_syntax;
    }
    if (!scan_quoted(scan, signal.unit.data(), DbcSignal::kUnitCapacity)) {
      return DbcError::bad_syntax;
    }
    if (start > DbcSignal::kMaxBit) {
      return DbcError::start_out_of_range;
    }
    if (length == 0u) {
      return DbcError::length_zero;
    }
    if (length > 64u) {
      return DbcError::length_too_long;
    }
    signal.start_bit = static_cast<u16>(start);
    signal.length = static_cast<u8>(length);
    signal.factor = factor;
    signal.offset = offset;
    signal.minimum = minimum;
    signal.maximum = maximum;

    const usize message_index = static_cast<usize>(current);
    const DbcError fit =
        SignalCodec::check(signal, database.messages_[message_index].dlc);
    if (fit != DbcError::none) {
      return fit;
    }
    const std::array<u64, 8> footprint = signal.occupancy();
    for (usize w = 0u; w < 8u; ++w) {
      if ((occupied[message_index][w] & footprint[w]) != 0u) {
        return DbcError::overlap;
      }
    }
    for (usize w = 0u; w < 8u; ++w) {
      occupied[message_index][w] |= footprint[w];
    }
    database.signals_[database.signal_count_] = signal;
    ++database.signal_count_;
    ++database.messages_[message_index].signal_count;
    skip_line(scan);
    return DbcError::none;
  }

  std::array<Message, kMaxMessages> messages_{};
  std::array<DbcSignal, kMaxSignals> signals_{};
  usize message_count_{0u};
  usize signal_count_{0u};
};

static_assert(std::is_trivially_copyable_v<DbcSignal>,
              "DbcSignal must be trivially copyable for storage and Expected");
static_assert(std::is_trivially_copyable_v<DbcDatabase>,
              "DbcDatabase must be trivially copyable for Expected");

}  // namespace embedded::can
