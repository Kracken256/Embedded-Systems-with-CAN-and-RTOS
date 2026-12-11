#pragma once
// ---------------------------------------------------------------------------
//  Black-channel safety: frame codec, SIL 3 validator, and fail-safe watchdog.
//
//  A black channel is a communication path that is not itself safety-rated.
//  The safety function is restored at the two endpoints by four measures that
//  cover the fault classes of IEC 61508-2, Table A.1:
//
//      CRC-32C          corruption, insertion, masquerade of payload bits
//      sequence number  repetition, loss, incorrect sequence
//      watchdog         loss, delay, stale data
//      connection ID    masquerade, wrong receiver
//
//  The frame carries a 32-bit connection ID, a 24-bit sequence number, a
//  two-bit SIL field, a payload length, up to 32 payload bytes, and a CRC-32C
//  over every field that precedes it. The CRC is computed over the implicitly
//  transmitted fields too: the connection ID, the sequence number, the status
//  byte, and the length are all inside the signature.
//
//  The validator is a stored state machine, not a set of free functions. A
//  sequence fault latches the validator into `faulted`; recovery requires an
//  explicit `restart()` from the fail-safe state and a frame with the
//  configured initial sequence. That restart rule is what turns a stale
//  command from the previous sequence epoch into a detected, latched fault
//  instead of a silent resynchronisation.
//
//  Everything is constexpr, allocation-free, exception-free, and free of
//  global mutable state. The CRC has a table-free bitwise form and a
//  constexpr-generated table form; both produce the CRC-32C check value
//  0xE3069283 for the nine ASCII bytes "123456789".
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no
//  pointer arithmetic, no reinterpret_cast, no dynamic storage, no exception,
//  no RTTI, and no magic number without a named constant.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "safety/black_channel_types.hpp"

namespace embedded::safety::black_channel {

// The payload capacity is a compile-time constant, not a negotiation. A frame
// larger than this is rejected at the codec boundary and never reassembled.
inline constexpr usize kBlackChannelPayloadCapacity = 32u;

// Wire overhead: four connection-ID bytes, three sequence bytes, one status
// byte, one length byte, and four CRC bytes.
inline constexpr usize kBlackChannelWireOverhead = 13u;
inline constexpr usize kBlackChannelMaxWireBytes =
    kBlackChannelWireOverhead + kBlackChannelPayloadCapacity;

// The transmitted sequence is 24 bits wide, matching the monitoring number of
// the PROFIsafe V2 profile. The modulus is a power of two, so the delta is a
// mask plus one conditional subtraction, never a division. At a 1 ms safety
// cycle the counter wraps after 4.66 hours, which is far longer than any
// process safety time in this book.
inline constexpr u32 kSilSequenceModulus = 1u << 24u;
inline constexpr u32 kSilSequenceMask = kSilSequenceModulus - 1u;
inline constexpr u8 kSilStatusSilMask = 0x03u;

// The maximum number of sequence steps the receiver accepts between two
// consecutive accepted frames. A larger forward step is a loss of
// synchronisation, not a tolerable packet loss. The default is deliberately
// smaller than half the modulus so that a forward gap and a stale frame from
// the previous epoch are two disjoint delta bands.
inline constexpr u32 kSilMaxFramesPerWindow = 8u;

// ---------------------------------------------------------------------------
//  CRC-32C (Castagnoli), width 32, initial value all ones, final XOR all
//  ones, reflected input and output. The shared profile stores the normal
//  polynomial 0x1EDC6F41; the reflected algorithm shifts right and therefore
//  uses the 32-bit reversal 0x82F63B78. A static assertion proves the two
//  constants are the same polynomial in two bit orders.
//
//  The table builder lives in `detail` because it is an implementation step,
//  not a second public CRC API. A nested class cannot host it: the enclosing
//  SilCrc is still incomplete when the static table initializer is parsed.
// ---------------------------------------------------------------------------
namespace detail {

[[nodiscard]] constexpr u32 reverse_bits(u32 value) noexcept {
  u32 result = 0u;
  for (u8 bit = 0u; bit < 32u; ++bit) {
    result = (result << 1u) | (value & 1u);
    value >>= 1u;
  }
  return result;
}

[[nodiscard]] constexpr std::array<u32, 256u> make_crc32c_table() noexcept {
  std::array<u32, 256u> table{};
  for (u32 index = 0u; index < 256u; ++index) {
    u32 value = index;
    for (u8 bit = 0u; bit < 8u; ++bit) {
      const u32 low = value & 1u;
      const u32 mask = 0u - low;
      value = (value >> 1u) ^
              (reverse_bits(kSil3Crc32.polynomial) & mask);
    }
    table[static_cast<usize>(index)] = value;
  }
  return table;
}

inline constexpr u32 kCrc32cReflectedPolynomial =
    reverse_bits(kSil3Crc32.polynomial);
inline constexpr std::array<u32, 256u> kCrc32cTable = make_crc32c_table();

}  // namespace detail

class SilCrc {
 public:
  static constexpr u32 kPolynomial = detail::kCrc32cReflectedPolynomial;
  static constexpr u32 kInitial = kSil3Crc32.initial;
  static constexpr u32 kFinalXor = 0xFFFFFFFFu;
  static constexpr u8 kWidth = kSil3Crc32.width;

  // One unfinalized CRC step. `state` is the register before the final XOR.
  // The polynomial is applied with a mask, not a branch, so the generated
  // code is a shift, an AND, and an XOR per bit.
  [[nodiscard]] static constexpr u32 update(u32 state, u8 byte) noexcept {
    state ^= static_cast<u32>(byte);
    for (u8 bit = 0u; bit < 8u; ++bit) {
      const u32 low = state & 1u;
      const u32 mask = 0u - low;
      state = (state >> 1u) ^ (kPolynomial & mask);
    }
    return state;
  }

  // Apply the final XOR to an unfinalized state.
  [[nodiscard]] static constexpr u32 finish(u32 state) noexcept {
    return state ^ kFinalXor;
  }

  // Table-free reference implementation. This is the definition of the CRC in
  // this chapter: every other form must agree with it byte for byte.
  [[nodiscard]] static constexpr u32 compute(std::span<const u8> data) noexcept {
    u32 state = kInitial;
    for (const u8 byte : data) {
      state = update(state, byte);
    }
    return finish(state);
  }

  // The table form. The table is generated at compile time by the same
  // polynomial, so it cannot drift from the reference implementation. Its
  // per-byte work is one lookup, one shift, and one XOR.
  [[nodiscard]] static constexpr u32 table_compute(
      std::span<const u8> data) noexcept {
    u32 state = kInitial;
    for (const u8 byte : data) {
      const usize index =
          static_cast<usize>((state ^ static_cast<u32>(byte)) & 0xFFu);
      state = (state >> 8u) ^ detail::kCrc32cTable[index];
    }
    return finish(state);
  }
};

static_assert(SilCrc::kWidth == 32u,
              "the SIL 3 CRC profile must be 32 bits wide");
static_assert(SilCrc::kPolynomial == 0x82F63B78u,
              "the SIL 3 CRC profile must be CRC-32C");

// ---------------------------------------------------------------------------
//  Sequence arithmetic. The sequence is an element of Z_2^24, and the only
//  meaningful quantity is the forward delta from the last accepted value.
// ---------------------------------------------------------------------------
struct BlackChannelSequence {
  [[nodiscard]] static constexpr u32 advance(u32 sequence, u32 delta) noexcept {
    const u32 value = sequence & kSilSequenceMask;
    return (value + (delta & kSilSequenceMask)) & kSilSequenceMask;
  }

  [[nodiscard]] static constexpr u32 delta(u32 previous, u32 current) noexcept {
    const u32 before = previous & kSilSequenceMask;
    const u32 after = current & kSilSequenceMask;
    return (after + kSilSequenceModulus - before) & kSilSequenceMask;
  }
};

// ---------------------------------------------------------------------------
//  A serialized frame. `length` is the number of valid bytes in `bytes`, not
//  the array capacity; the array is fixed so the codec never allocates.
// ---------------------------------------------------------------------------
struct BlackChannelEncoded {
  std::array<u8, kBlackChannelMaxWireBytes> bytes{};
  u8 length{0};

  [[nodiscard]] constexpr std::span<const u8> view() const noexcept {
    return std::span<const u8>{bytes.data(), static_cast<usize>(length)};
  }
};

// ---------------------------------------------------------------------------
//  The frame the safety function signs and validates. The CRC field is part of
//  the in-memory object but not part of the CRC input; `compute_crc()` defines
//  exactly which bytes are covered.
// ---------------------------------------------------------------------------
struct BlackChannelFrame {
  u32 connection_id{0};
  u32 sequence{0};
  SilLevel sil{SilLevel::sil3};
  u8 payload_length{0};
  std::array<u8, kBlackChannelPayloadCapacity> payload{};
  u32 crc{0};

  // The SIL level travels in the low two bits of the status byte. The
  // sequence number has its own three bytes, so it is not packed with the SIL;
  // both are nevertheless inside the CRC, which is what makes a corrupted
  // sequence or SIL bit visible before the validator acts on it.
  [[nodiscard]] constexpr u8 status_byte() const noexcept {
    return static_cast<u8>(static_cast<u8>(sil) & kSilStatusSilMask);
  }

  [[nodiscard]] constexpr usize encoded_size() const noexcept {
    return kBlackChannelWireOverhead + static_cast<usize>(payload_length);
  }

  // CRC-32C over connection ID (little-endian), sequence (24-bit,
  // little-endian), status byte, payload length, and payload. The CRC field
  // itself is excluded, because a field cannot contain its own signature.
  [[nodiscard]] constexpr u32 compute_crc() const noexcept {
    u32 state = SilCrc::kInitial;
    for (u32 shift = 0u; shift < 32u; shift += 8u) {
      state = SilCrc::update(
          state, static_cast<u8>((connection_id >> shift) & 0xFFu));
    }
    for (u32 shift = 0u; shift < 24u; shift += 8u) {
      state = SilCrc::update(
          state, static_cast<u8>((sequence >> shift) & 0xFFu));
    }
    state = SilCrc::update(state, status_byte());
    state = SilCrc::update(state, payload_length);
    const usize length =
        (payload_length <= kBlackChannelPayloadCapacity)
            ? static_cast<usize>(payload_length)
            : kBlackChannelPayloadCapacity;
    for (usize index = 0u; index < length; ++index) {
      state = SilCrc::update(state, payload[index]);
    }
    return SilCrc::finish(state);
  }

  [[nodiscard]] constexpr Expected<BlackChannelEncoded, BlackChannelError>
  encode() const noexcept {
    if (payload_length > kBlackChannelPayloadCapacity) {
      return unexpected(BlackChannelError::bad_length);
    }
    if (sequence > kSilSequenceMask) {
      return unexpected(BlackChannelError::sequence_gap);
    }
    if (static_cast<u8>(sil) > static_cast<u8>(SilLevel::sil3)) {
      return unexpected(BlackChannelError::sil_mismatch);
    }

    BlackChannelEncoded out{};
    out.bytes[0] = static_cast<u8>(connection_id & 0xFFu);
    out.bytes[1] = static_cast<u8>((connection_id >> 8u) & 0xFFu);
    out.bytes[2] = static_cast<u8>((connection_id >> 16u) & 0xFFu);
    out.bytes[3] = static_cast<u8>((connection_id >> 24u) & 0xFFu);
    out.bytes[4] = static_cast<u8>(sequence & 0xFFu);
    out.bytes[5] = static_cast<u8>((sequence >> 8u) & 0xFFu);
    out.bytes[6] = static_cast<u8>((sequence >> 16u) & 0xFFu);
    out.bytes[7] = status_byte();
    out.bytes[8] = payload_length;

    const usize length = static_cast<usize>(payload_length);
    for (usize index = 0u; index < length; ++index) {
      out.bytes[9u + index] = payload[index];
    }

    const u32 checksum = compute_crc();
    out.bytes[9u + length] = static_cast<u8>(checksum & 0xFFu);
    out.bytes[10u + length] = static_cast<u8>((checksum >> 8u) & 0xFFu);
    out.bytes[11u + length] = static_cast<u8>((checksum >> 16u) & 0xFFu);
    out.bytes[12u + length] = static_cast<u8>((checksum >> 24u) & 0xFFu);
    out.length = static_cast<u8>(kBlackChannelWireOverhead + length);
    return out;
  }

  [[nodiscard]] static constexpr Expected<BlackChannelFrame, BlackChannelError>
  decode(std::span<const u8> wire) noexcept {
    if (wire.size() < kBlackChannelWireOverhead) {
      return unexpected(BlackChannelError::bad_length);
    }

    const u8 length = wire[8];
    if (length > kBlackChannelPayloadCapacity) {
      return unexpected(BlackChannelError::bad_length);
    }
    const usize expected = kBlackChannelWireOverhead + static_cast<usize>(length);
    if (wire.size() != expected) {
      return unexpected(BlackChannelError::bad_length);
    }

    const u8 status = wire[7];
    if ((status & static_cast<u8>(~kSilStatusSilMask)) != 0u) {
      return unexpected(BlackChannelError::sil_mismatch);
    }
    const u8 sil_bits = static_cast<u8>(status & kSilStatusSilMask);
    if (sil_bits > static_cast<u8>(SilLevel::sil3)) {
      return unexpected(BlackChannelError::sil_mismatch);
    }

    BlackChannelFrame frame{};
    frame.connection_id = static_cast<u32>(wire[0]) |
                          (static_cast<u32>(wire[1]) << 8u) |
                          (static_cast<u32>(wire[2]) << 16u) |
                          (static_cast<u32>(wire[3]) << 24u);
    frame.sequence = static_cast<u32>(wire[4]) |
                     (static_cast<u32>(wire[5]) << 8u) |
                     (static_cast<u32>(wire[6]) << 16u);
    frame.sil = static_cast<SilLevel>(sil_bits);
    frame.payload_length = length;
    for (usize index = 0u; index < static_cast<usize>(length); ++index) {
      frame.payload[index] = wire[9u + index];
    }
    const usize crc_at = 9u + static_cast<usize>(length);
    frame.crc = static_cast<u32>(wire[crc_at]) |
                (static_cast<u32>(wire[crc_at + 1u]) << 8u) |
                (static_cast<u32>(wire[crc_at + 2u]) << 16u) |
                (static_cast<u32>(wire[crc_at + 3u]) << 24u);

    if (frame.crc != frame.compute_crc()) {
      return unexpected(BlackChannelError::bad_crc);
    }
    return frame;
  }
};

// ---------------------------------------------------------------------------
//  Validator state. `idle` has no accepted sequence yet; `synchronized` has
//  one; `faulted` has seen a sequence fault and refuses every frame until an
//  explicit restart from the fail-safe state.
// ---------------------------------------------------------------------------
enum class SilValidatorState : u8 {
  idle = 0,
  synchronized = 1,
  faulted = 2,
};

struct Sil3ValidatorConfig {
  u32 connection_id{0};
  u32 initial_sequence{0};
  u32 max_frames_per_window{kSilMaxFramesPerWindow};
};

class Sil3Validator {
 public:
  constexpr Sil3Validator() noexcept = default;
  constexpr explicit Sil3Validator(const Sil3ValidatorConfig& config) noexcept
      : config_{config} {}

  // Validation order is the order of the fault classes: structure, corruption,
  // masquerade, SIL, sequence. A CRC failure is a discarded frame, not a
  // desynchronisation; the next good frame may still be accepted. A sequence
  // failure is a loss of synchronisation and latches the validator.
  [[nodiscard]] constexpr Expected<void, BlackChannelError> validate(
      const BlackChannelFrame& frame) noexcept {
    if (state_ == SilValidatorState::faulted) {
      return fail(BlackChannelError::state_invalid);
    }
    if (frame.payload_length > kBlackChannelPayloadCapacity) {
      return fail(BlackChannelError::bad_length);
    }
    if (frame.sequence > kSilSequenceMask) {
      return fault(BlackChannelError::sequence_gap);
    }
    if (config_.max_frames_per_window == 0u ||
        config_.max_frames_per_window >= (kSilSequenceModulus / 2u)) {
      return fail(BlackChannelError::state_invalid);
    }
    if (frame.crc != frame.compute_crc()) {
      return fail(BlackChannelError::bad_crc);
    }
    if (frame.connection_id != config_.connection_id) {
      return fail(BlackChannelError::masquerade);
    }
    if (frame.sil != SilLevel::sil3) {
      return fail(BlackChannelError::sil_mismatch);
    }

    if (!has_sequence_) {
      if (frame.sequence != (config_.initial_sequence & kSilSequenceMask)) {
        return fault(BlackChannelError::sequence_gap);
      }
      return accept(frame.sequence);
    }

    const u32 step = BlackChannelSequence::delta(last_sequence_, frame.sequence);
    if (step == 1u) {
      return accept(frame.sequence);
    }
    if (step == 0u) {
      return fault(BlackChannelError::sequence_replay);
    }
    if (step <= config_.max_frames_per_window) {
      return fault(BlackChannelError::sequence_gap);
    }
    // A delta in the backward window means the frame is older than the last
    // accepted one: it belongs to the previous sequence epoch and has crossed
    // the wrap. This is the case a monotonic integer comparison misses.
    if (step >= (kSilSequenceModulus - config_.max_frames_per_window)) {
      return fault(BlackChannelError::sequence_wrap);
    }
    return fault(BlackChannelError::sequence_gap);
  }

  // Recovery is explicit and gated by the safety state. A synchronized
  // validator may not be restarted while the safety function is live; the
  // caller must first reach the fail-safe state. Restart returns the expected
  // sequence to the configured cold-start value, never to the last received
  // value, because adopting the sender's current number is exactly the silent
  // resynchronisation the black channel must not perform.
  [[nodiscard]] constexpr Expected<void, BlackChannelError> restart(
      SafetyState observed_state) noexcept {
    if (!is_fail_safe(observed_state)) {
      return unexpected(BlackChannelError::state_invalid);
    }
    state_ = SilValidatorState::idle;
    has_sequence_ = false;
    last_sequence_ = 0u;
    last_error_ = BlackChannelError::none;
    return {};
  }

  [[nodiscard]] constexpr SilValidatorState state() const noexcept {
    return state_;
  }
  [[nodiscard]] constexpr bool synchronized() const noexcept {
    return state_ == SilValidatorState::synchronized;
  }
  [[nodiscard]] constexpr u32 last_sequence() const noexcept {
    return last_sequence_;
  }
  [[nodiscard]] constexpr u32 accepted_count() const noexcept {
    return accepted_count_;
  }
  [[nodiscard]] constexpr u32 rejected_count() const noexcept {
    return rejected_count_;
  }
  [[nodiscard]] constexpr BlackChannelError last_error() const noexcept {
    return last_error_;
  }

 private:
  [[nodiscard]] constexpr Expected<void, BlackChannelError> accept(
      u32 sequence) noexcept {
    state_ = SilValidatorState::synchronized;
    has_sequence_ = true;
    last_sequence_ = sequence & kSilSequenceMask;
    last_error_ = BlackChannelError::none;
    ++accepted_count_;
    return {};
  }

  // A rejected frame that does not desynchronise the receiver.
  [[nodiscard]] constexpr Expected<void, BlackChannelError> fail(
      BlackChannelError error) noexcept {
    last_error_ = error;
    ++rejected_count_;
    return unexpected(error);
  }

  // A rejected frame that latches the receiver into the safe state.
  [[nodiscard]] constexpr Expected<void, BlackChannelError> fault(
      BlackChannelError error) noexcept {
    state_ = SilValidatorState::faulted;
    last_error_ = error;
    ++rejected_count_;
    return unexpected(error);
  }

  Sil3ValidatorConfig config_{};
  SilValidatorState state_{SilValidatorState::idle};
  u32 last_sequence_{0};
  bool has_sequence_{false};
  u32 accepted_count_{0};
  u32 rejected_count_{0};
  BlackChannelError last_error_{BlackChannelError::none};
};

// ---------------------------------------------------------------------------
//  Fail-safe watchdog. The process safety time is split into the watchdog
//  window and the reaction/diagnostic budget; the watchdog expires at the
//  exact deadline (elapsed == process safety time), not one tick later.
//
//  Timestamps are 64-bit microseconds so a 32-bit hardware counter wrap is not
//  visible here; the caller extends the hardware counter before calling.
// ---------------------------------------------------------------------------
enum class SafetWatchdogState : u8 {
  disarmed = 0,
  armed = 1,
  expired = 2,
};

class FailsafeWatchdog {
 public:
  constexpr FailsafeWatchdog() noexcept = default;
  constexpr explicit FailsafeWatchdog(u32 process_safety_time_us) noexcept
      : process_safety_time_us_{process_safety_time_us} {}

  [[nodiscard]] constexpr Expected<void, BlackChannelError> arm(
      u64 now_us) noexcept {
    if (process_safety_time_us_ == 0u ||
        state_ == SafetWatchdogState::armed) {
      return unexpected(BlackChannelError::state_invalid);
    }
    last_kick_us_ = now_us;
    deadline_us_ = now_us + static_cast<u64>(process_safety_time_us_);
    state_ = SafetWatchdogState::armed;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, BlackChannelError> kick(
      u64 now_us) noexcept {
    if (state_ == SafetWatchdogState::disarmed) {
      return unexpected(BlackChannelError::not_armed);
    }
    if (state_ == SafetWatchdogState::expired) {
      return unexpected(BlackChannelError::watchdog_expired);
    }
    if (now_us < last_kick_us_) {
      state_ = SafetWatchdogState::expired;
      return unexpected(BlackChannelError::stale_timestamp);
    }
    if ((now_us - last_kick_us_) >=
        static_cast<u64>(process_safety_time_us_)) {
      state_ = SafetWatchdogState::expired;
      return unexpected(BlackChannelError::watchdog_expired);
    }
    last_kick_us_ = now_us;
    deadline_us_ = now_us + static_cast<u64>(process_safety_time_us_);
    return {};
  }

  [[nodiscard]] constexpr Expected<void, BlackChannelError> expire(
      u64 now_us) noexcept {
    if (state_ == SafetWatchdogState::disarmed) {
      return unexpected(BlackChannelError::not_armed);
    }
    if (state_ == SafetWatchdogState::expired) {
      return unexpected(BlackChannelError::watchdog_expired);
    }
    if (now_us < last_kick_us_) {
      state_ = SafetWatchdogState::expired;
      return unexpected(BlackChannelError::stale_timestamp);
    }
    if ((now_us - last_kick_us_) >=
        static_cast<u64>(process_safety_time_us_)) {
      state_ = SafetWatchdogState::expired;
      return unexpected(BlackChannelError::watchdog_expired);
    }
    return {};
  }

  [[nodiscard]] constexpr bool armed() const noexcept {
    return state_ == SafetWatchdogState::armed;
  }
  [[nodiscard]] constexpr bool expired() const noexcept {
    return state_ == SafetWatchdogState::expired;
  }
  [[nodiscard]] constexpr SafetWatchdogState state() const noexcept {
    return state_;
  }
  [[nodiscard]] constexpr u32 process_safety_time_us() const noexcept {
    return process_safety_time_us_;
  }
  [[nodiscard]] constexpr u64 deadline_us() const noexcept {
    return deadline_us_;
  }
  [[nodiscard]] constexpr u32 remaining_us(u64 now_us) const noexcept {
    if (state_ != SafetWatchdogState::armed || now_us >= deadline_us_) {
      return 0u;
    }
    return static_cast<u32>(deadline_us_ - now_us);
  }

 private:
  u32 process_safety_time_us_{0};
  u64 last_kick_us_{0};
  u64 deadline_us_{0};
  SafetWatchdogState state_{SafetWatchdogState::disarmed};
};

}  // namespace embedded::safety::black_channel