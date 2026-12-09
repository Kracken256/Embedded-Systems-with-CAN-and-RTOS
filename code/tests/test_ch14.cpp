// ---------------------------------------------------------------------------
//  Host test for Chapter 14 — DBC, Serialization, Codegen.
//
//  The invariant: a signal's start bit, length, byte order, and scale are one
//  contract. Pack and unpack must be exact inverses for both conventions, the
//  two conventions must not be interchangeable, quantisation must round and
//  saturate deterministically, and the database must reject overlapping
//  signals at parse time. Each block fails when its part of the contract is
//  broken, not merely when it fails to execute.
// ---------------------------------------------------------------------------

#include "can/ch14_dbc_codec.hpp"
#include "test_support.hpp"

namespace {

using embedded::can::DbcDatabase;
using embedded::can::DbcError;
using embedded::can::DbcSignal;
using embedded::can::Dlc;
using embedded::can::Frame;
using embedded::can::SignalCodec;
using embedded::u16;
using embedded::u64;
using embedded::u8;

constexpr double kTolerance = 1.0e-9;

[[nodiscard]] constexpr bool close_to(double lhs, double rhs) noexcept {
  const double difference = (lhs > rhs) ? (lhs - rhs) : (rhs - lhs);
  return difference < kTolerance;
}

constexpr DbcSignal make_signal(u16 start, u8 length,
                                DbcSignal::ByteOrder order, bool is_signed,
                                double factor, double offset) {
  DbcSignal signal{};
  signal.start_bit = start;
  signal.length = length;
  signal.order = order;
  signal.is_signed = is_signed;
  signal.factor = factor;
  signal.offset = offset;
  return signal;
}

constexpr Frame classic_frame() {
  Frame frame{};
  frame.dlc = Dlc::d8;
  return frame;
}

// --- compile-time parts of the contract ------------------------------------

static_assert(SignalCodec::sign_extend(0x8000u, 16u) == -32768);
static_assert(SignalCodec::sign_extend(0x7FFFu, 16u) == 32767);
static_assert(SignalCodec::sign_extend(0xFFu, 8u) == -1);
static_assert(SignalCodec::sign_extend(0x80u, 8u) == -128);
static_assert(SignalCodec::mask_raw(12u, 0xFFFFu) == 0xFFFu);
static_assert(SignalCodec::mask_raw(64u, 0xFFFFu) == 0xFFFFu);

// Intel: start bit 3 is the LSB of the field, so 0b1011 lands at bit 3 = 1,
// bit 4 = 1, bit 5 = 0, bit 6 = 1 — byte 0 becomes 0x58.
constexpr bool intel_pattern_ok() {
  Frame frame = classic_frame();
  const DbcSignal signal =
      make_signal(3u, 4u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto packed = SignalCodec::pack_raw(signal, 0xBu, frame);
  return packed.has_value() && (static_cast<embedded::u8>(frame.data[0]) == 0x58u);
}

// Motorola: start bit 7 is the MSB of the field. The canonical 16-bit vector
// 0x1234 occupies bits 7..0 (0x12) then 15..8 (0x34).
constexpr bool motorola_pattern_ok() {
  Frame frame = classic_frame();
  const DbcSignal signal =
      make_signal(7u, 16u, DbcSignal::ByteOrder::motorola, false, 1.0, 0.0);
  const auto packed = SignalCodec::pack_raw(signal, 0x1234u, frame);
  return packed.has_value() &&
         (static_cast<embedded::u8>(frame.data[0]) == 0x12u) &&
         (static_cast<embedded::u8>(frame.data[1]) == 0x34u);
}

// Parse, find, and quantise the reference torque signal at compile time.
constexpr const char* kReferenceDbc =
    "VERSION \"\"\n"
    "NS_ :\n"
    "BO_ 291 TorqueStatus: 8 SteeringECU\n"
    " SG_ Torque : 7|16@0+ (0.1,-1000) [-1000|5500] \"N.m\" SteeringECU\n"
    " SG_ Speed : 23|16@0- (0.01,0) [0|250] \"km/h\" Gateway\n"
    "BO_ 512 BrakeStatus: 8 BrakeECU\n"
    " SG_ Pressure : 0|12@1+ (0.5,0) [0|2000] \"bar\" BrakeECU\n";

constexpr bool torque_quantise_ok() {
  const auto parsed = DbcDatabase::parse(kReferenceDbc);
  if (!parsed.has_value()) {
    return false;
  }
  const DbcSignal* torque = parsed.value().find(291u, "Torque");
  if (torque == nullptr) {
    return false;
  }
  const auto raw = SignalCodec::quantise(*torque, 0.0);
  return raw.has_value() && (raw.value() == 10000u);
}

static_assert(intel_pattern_ok());
static_assert(motorola_pattern_ok());
static_assert(torque_quantise_ok());

// --- round trips across starts, lengths, and conventions --------------------

struct RoundTrip {
  u16 start;
  u8 length;
  DbcSignal::ByteOrder order;
  bool is_signed;
  u64 raw;
};

constexpr RoundTrip kRoundTrips[] = {
    {0u, 1u, DbcSignal::ByteOrder::intel, false, 1u},
    {3u, 4u, DbcSignal::ByteOrder::intel, false, 0xBu},
    {4u, 16u, DbcSignal::ByteOrder::intel, false, 0xABCDu},
    {13u, 12u, DbcSignal::ByteOrder::intel, false, 0xFFFu},
    {55u, 8u, DbcSignal::ByteOrder::intel, false, 0xA5u},
    {0u, 64u, DbcSignal::ByteOrder::intel, false, 0xFEDC'BA98'7654'3210ULL},
    {7u, 16u, DbcSignal::ByteOrder::motorola, false, 0x1234u},
    {12u, 12u, DbcSignal::ByteOrder::motorola, false, 0xABCu},
    {23u, 16u, DbcSignal::ByteOrder::motorola, true, 0x8001u},
    {7u, 64u, DbcSignal::ByteOrder::motorola, false, 0xFEDC'BA98'7654'3210ULL},
    {63u, 8u, DbcSignal::ByteOrder::motorola, false, 0x5Au},
};

void check_round_trips() {
  for (const RoundTrip& vector : kRoundTrips) {
    Frame frame = classic_frame();
    const DbcSignal signal = make_signal(vector.start, vector.length,
                                         vector.order, vector.is_signed, 1.0,
                                         0.0);
    const auto packed = SignalCodec::pack_raw(signal, vector.raw, frame);
    CHECK(packed.has_value());
    const auto unpacked = SignalCodec::unpack_raw(signal, frame);
    CHECK(unpacked.has_value());
    if (unpacked.has_value()) {
      CHECK(unpacked.value() == SignalCodec::mask_raw(vector.length, vector.raw));
    }
  }
}

// An Intel field is little-endian on the wire; the same raw value under the
// Motorola convention is not. Pin both layouts so a swapped convention is a
// test failure, not a silent decode error.
void check_convention_is_not_interchangeable() {
  const DbcSignal motorola =
      make_signal(7u, 16u, DbcSignal::ByteOrder::motorola, false, 1.0, 0.0);
  const DbcSignal intel =
      make_signal(0u, 16u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);

  Frame motorola_frame = classic_frame();
  CHECK(SignalCodec::pack_raw(motorola, 0x1234u, motorola_frame).has_value());
  CHECK(static_cast<embedded::u8>(motorola_frame.data[0]) == 0x12u);
  CHECK(static_cast<embedded::u8>(motorola_frame.data[1]) == 0x34u);

  Frame intel_frame = classic_frame();
  CHECK(SignalCodec::pack_raw(intel, 0x1234u, intel_frame).has_value());
  CHECK(static_cast<embedded::u8>(intel_frame.data[0]) == 0x34u);
  CHECK(static_cast<embedded::u8>(intel_frame.data[1]) == 0x12u);

  // Reading a Motorola frame with the Intel rule must be detected as wrong.
  const auto mismatch = SignalCodec::unpack_raw(intel, motorola_frame);
  CHECK(mismatch.has_value());
  if (mismatch.has_value()) {
    CHECK(mismatch.value() == 0x3412u);
    CHECK(mismatch.value() != 0x1234u);
  }
}

// Signed fields are two's complement on the wire; decode must sign-extend.
void check_signed_two_complement() {
  const DbcSignal signed16 =
      make_signal(0u, 16u, DbcSignal::ByteOrder::intel, true, 0.1, -1000.0);

  const auto raw_low = SignalCodec::quantise(signed16, -1050.0);
  CHECK(raw_low.has_value());
  if (raw_low.has_value()) {
    CHECK(raw_low.value() == 0xFE0Cu);
    const auto value = SignalCodec::decode(signed16, raw_low.value());
    CHECK(value.has_value());
    if (value.has_value()) {
      CHECK(close_to(value.value(), -1050.0));
    }
  }

  Frame frame = classic_frame();
  CHECK(SignalCodec::pack_raw(signed16, 0xFE0Cu, frame).has_value());
  CHECK(static_cast<embedded::u8>(frame.data[0]) == 0x0Cu);
  CHECK(static_cast<embedded::u8>(frame.data[1]) == 0xFEu);
  const auto decoded = SignalCodec::unpack_physical(signed16, frame);
  CHECK(decoded.has_value());
  if (decoded.has_value()) {
    CHECK(close_to(decoded.value(), -1050.0));
  }
}

// Rounding is half away from zero; saturation clamps to the field range.
void check_quantisation_and_saturation() {
  const DbcSignal unsigned16 =
      make_signal(0u, 16u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto up = SignalCodec::quantise(unsigned16, 10.5);
  CHECK(up.has_value());
  if (up.has_value()) {
    CHECK(up.value() == 11u);
  }
  const auto lowered = SignalCodec::quantise(unsigned16, -0.4);
  CHECK(lowered.has_value());
  if (lowered.has_value()) {
    CHECK(lowered.value() == 0u);
  }

  const DbcSignal unsigned8 =
      make_signal(0u, 8u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto high = SignalCodec::quantise(unsigned8, 1.0e9);
  CHECK(high.has_value());
  if (high.has_value()) {
    CHECK(high.value() == 255u);
  }
  const auto low = SignalCodec::quantise(unsigned8, -1.0e9);
  CHECK(low.has_value());
  if (low.has_value()) {
    CHECK(low.value() == 0u);
  }

  const DbcSignal signed8 =
      make_signal(0u, 8u, DbcSignal::ByteOrder::intel, true, 1.0, 0.0);
  const auto signed_high = SignalCodec::quantise(signed8, 1.0e9);
  CHECK(signed_high.has_value());
  if (signed_high.has_value()) {
    CHECK(signed_high.value() == 0x7Fu);
  }
  const auto signed_low = SignalCodec::quantise(signed8, -1.0e9);
  CHECK(signed_low.has_value());
  if (signed_low.has_value()) {
    CHECK(signed_low.value() == 0x80u);
  }
}

// Errors are values: bad lengths, out-of-range starts, and small frames.
void check_error_paths() {
  Frame one_byte{};
  one_byte.dlc = Dlc::d1;

  const DbcSignal wide =
      make_signal(0u, 16u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto too_small = SignalCodec::pack_raw(wide, 1u, one_byte);
  CHECK(!too_small.has_value());
  CHECK(too_small.error() == DbcError::frame_too_small);

  const DbcSignal unaligned =
      make_signal(4u, 5u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto unaligned_result = SignalCodec::pack_raw(unaligned, 1u, one_byte);
  CHECK(!unaligned_result.has_value());
  CHECK(unaligned_result.error() == DbcError::frame_too_small);

  const DbcSignal zero =
      make_signal(0u, 0u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto zero_result = SignalCodec::quantise(zero, 1.0);
  CHECK(!zero_result.has_value());
  CHECK(zero_result.error() == DbcError::length_zero);

  DbcSignal over = make_signal(0u, 65u, DbcSignal::ByteOrder::intel, false,
                               1.0, 0.0);
  const auto over_result = SignalCodec::quantise(over, 9652.0);
  CHECK(!over_result.has_value());
  CHECK(over_result.error() == DbcError::length_too_long);

  const DbcSignal adrift =
      make_signal(500u, 16u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  const auto adrift_result = SignalCodec::quantise(adrift, 1.0);
  CHECK(!adrift_result.has_value());
  CHECK(adrift_result.error() == DbcError::start_out_of_range);

  const DbcSignal sawtooth_over =
      make_signal(500u, 16u, DbcSignal::ByteOrder::motorola, false, 1.0, 0.0);
  const auto sawtooth_result = SignalCodec::quantise(sawtooth_over, 1.0);
  CHECK(!sawtooth_result.has_value());
  CHECK(sawtooth_result.error() == DbcError::start_out_of_range);

  const DbcSignal bad_factor =
      make_signal(0u, 8u, DbcSignal::ByteOrder::intel, false, -1.0, 0.0);
  const auto bad_factor_result = SignalCodec::quantise(bad_factor, 1.0);
  CHECK(!bad_factor_result.has_value());
  CHECK(bad_factor_result.error() == DbcError::bad_scale);
}

// The database parses BO_/SG_ lines, resolves names, and rejects collisions.
void check_database() {
  const auto parsed = DbcDatabase::parse(kReferenceDbc);
  CHECK(parsed.has_value());
  if (!parsed.has_value()) {
    return;
  }
  const DbcDatabase& database = parsed.value();
  CHECK(database.message_count() == 2u);
  CHECK(database.signal_count() == 3u);
  CHECK(database.message_at(0u).id == 291u);
  CHECK(database.message_at(0u).dlc == 8u);
  CHECK(database.message_at(0u).signal_count == 2u);
  CHECK(database.message_at(1u).id == 512u);

  const DbcSignal* torque = database.find(291u, "Torque");
  CHECK(torque != nullptr);
  if (torque != nullptr) {
    CHECK(torque->start_bit == 7u);
    CHECK(torque->length == 16u);
    CHECK(torque->order == DbcSignal::ByteOrder::motorola);
    CHECK(!torque->is_signed);
    CHECK(close_to(torque->factor, 0.1));
    CHECK(close_to(torque->offset, -1000.0));
    CHECK(close_to(torque->minimum, -1000.0));
    CHECK(close_to(torque->maximum, 5500.0));
    CHECK(torque->unit[0] == 'N' && torque->unit[1] == '.' &&
          torque->unit[2] == 'm' && torque->unit[3] == '\0');
  }

  const DbcSignal* speed = database.find(291u, "Speed");
  CHECK(speed != nullptr);
  if (speed != nullptr) {
    CHECK(speed->is_signed);
    CHECK(speed->start_bit == 23u);
    CHECK(speed->length == 16u);
  }

  CHECK(database.find(291u, "Nope") == nullptr);
  CHECK(database.find(999u, "Torque") == nullptr);

  const DbcSignal* pressure = database.find(512u, "Pressure");
  CHECK(pressure != nullptr);
  if (pressure != nullptr) {
    CHECK(pressure->start_bit == 0u);
    CHECK(pressure->length == 12u);
    CHECK(pressure->order == DbcSignal::ByteOrder::intel);
  }
}

void check_database_rejects_collisions() {
  constexpr const char* kIntelOverlap =
      "BO_ 100 Clash: 8 ECU\n"
      " SG_ A : 0|8@1+ (1,0) [0|255] \"\" ECU\n"
      " SG_ B : 4|8@1+ (1,0) [0|255] \"\" ECU\n";
  const auto intel_result = DbcDatabase::parse(kIntelOverlap);
  CHECK(!intel_result.has_value());
  CHECK(intel_result.error() == DbcError::overlap);

  // A Motorola signal starting at bit 7 occupies bits 7..0, which collides
  // with any Intel signal in the low nibble.
  constexpr const char* kMixedOverlap =
      "BO_ 101 Clash: 8 ECU\n"
      " SG_ M : 7|8@0+ (1,0) [0|255] \"\" ECU\n"
      " SG_ I : 0|4@1+ (1,0) [0|15] \"\" ECU\n";
  const auto mixed_result = DbcDatabase::parse(kMixedOverlap);
  CHECK(!mixed_result.has_value());
  CHECK(mixed_result.error() == DbcError::overlap);

  constexpr const char* kAdjacent =
      "BO_ 102 Fine: 8 ECU\n"
      " SG_ A : 0|8@1+ (1,0) [0|255] \"\" ECU\n"
      " SG_ B : 8|8@1+ (1,0) [0|255] \"\" ECU\n";
  const auto adjacent_result = DbcDatabase::parse(kAdjacent);
  CHECK(adjacent_result.has_value());
  if (adjacent_result.has_value()) {
    CHECK(adjacent_result.value().signal_count() == 2u);
  }
}

void check_database_error_paths() {
  const auto orphan = DbcDatabase::parse(
      " SG_ X : 0|8@1+ (1,0) [0|255] \"\" ECU\n");
  CHECK(!orphan.has_value());
  CHECK(orphan.error() == DbcError::message_missing);

  const auto greedy = DbcDatabase::parse("BO_ 1 M: 65 ECU\n");
  CHECK(!greedy.has_value());
  CHECK(greedy.error() == DbcError::dlc_out_of_range);

  const auto spill = DbcDatabase::parse(
      "BO_ 1 M: 8 ECU\n"
      " SG_ X : 60|8@1+ (1,0) [0|255] \"\" ECU\n");
  CHECK(!spill.has_value());
  CHECK(spill.error() == DbcError::frame_too_small);

  const auto far = DbcDatabase::parse(
      "BO_ 1 M: 8 ECU\n"
      " SG_ X : 500|16@1+ (1,0) [0|1] \"\" ECU\n");
  CHECK(!far.has_value());
  CHECK(far.error() == DbcError::start_out_of_range);

  const auto broken = DbcDatabase::parse("BO_ 1 M 8\n");
  CHECK(!broken.has_value());
  CHECK(broken.error() == DbcError::bad_syntax);

  const auto odd_order = DbcDatabase::parse(
      "BO_ 1 M: 8 ECU\n"
      " SG_ X : 0|8@2+ (1,0) [0|255] \"\" ECU\n");
  CHECK(!odd_order.has_value());
  CHECK(odd_order.error() == DbcError::bad_syntax);

  const auto negative_factor = DbcDatabase::parse(
      "BO_ 1 M: 8 ECU\n"
      " SG_ X : 0|8@1+ (-1,0) [0|255] \"\" ECU\n");
  CHECK(!negative_factor.has_value());
  CHECK(negative_factor.error() == DbcError::bad_scale);
}

// CAN FD: a 480-bit offset still round-trips through the 64-byte frame.
void check_fd_frame() {
  Frame fd{};
  fd.dlc = Dlc::d64;
  fd.fd = true;

  const DbcSignal late =
      make_signal(480u, 16u, DbcSignal::ByteOrder::intel, false, 1.0, 0.0);
  CHECK(SignalCodec::pack_raw(late, 0xABCDu, fd).has_value());
  CHECK(static_cast<embedded::u8>(fd.data[60]) == 0xCDu);
  CHECK(static_cast<embedded::u8>(fd.data[61]) == 0xABu);
  const auto late_round = SignalCodec::unpack_raw(late, fd);
  CHECK(late_round.has_value());
  if (late_round.has_value()) {
    CHECK(late_round.value() == 0xABCDu);
  }

  const DbcSignal saw =
      make_signal(503u, 16u, DbcSignal::ByteOrder::motorola, false, 1.0, 0.0);
  CHECK(SignalCodec::pack_raw(saw, 0x1234u, fd).has_value());
  CHECK(static_cast<embedded::u8>(fd.data[62]) == 0x12u);
  CHECK(static_cast<embedded::u8>(fd.data[63]) == 0x34u);
}

// The reference torque signal: physical -> frame -> physical, exactly.
void check_physical_pipeline() {
  const auto parsed = DbcDatabase::parse(kReferenceDbc);
  CHECK(parsed.has_value());
  if (!parsed.has_value()) {
    return;
  }
  const DbcSignal* torque = parsed.value().find(291u, "Torque");
  CHECK(torque != nullptr);
  if (torque == nullptr) {
    return;
  }

  Frame frame = classic_frame();
  CHECK(SignalCodec::pack_physical(*torque, -1000.0, frame).has_value());
  CHECK(static_cast<embedded::u8>(frame.data[0]) == 0x00u);
  CHECK(static_cast<embedded::u8>(frame.data[1]) == 0x00u);

  CHECK(SignalCodec::pack_physical(*torque, 5500.0, frame).has_value());
  CHECK(static_cast<embedded::u8>(frame.data[0]) == 0xFDu);
  CHECK(static_cast<embedded::u8>(frame.data[1]) == 0xE8u);

  const auto decoded = SignalCodec::unpack_physical(*torque, frame);
  CHECK(decoded.has_value());
  if (decoded.has_value()) {
    CHECK(close_to(decoded.value(), 5500.0));
    CHECK(SignalCodec::window_ok(*torque, decoded.value()));
  }
}

}  // namespace

int main() {
  check_round_trips();
  check_convention_is_not_interchangeable();
  check_signed_two_complement();
  check_quantisation_and_saturation();
  check_error_paths();
  check_database();
  check_database_rejects_collisions();
  check_database_error_paths();
  check_fd_frame();
  check_physical_pipeline();
  return embedded::test::finish("test_ch14");
}
