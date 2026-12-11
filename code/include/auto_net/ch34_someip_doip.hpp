#pragma once
// ---------------------------------------------------------------------------
//  Automotive Ethernet at the service and diagnostic layers.
//
//  Three mechanisms share the single twisted pair of an automotive link:
//
//    1. PAM3 at 66.67 MBd (100BASE-T1) or 750 MBd (1000BASE-T1), with an
//       adaptive echo canceller that separates the transmitter from the
//       receiver on the same pair.
//    2. SOME/IP, the 16-byte RPC header plus its big-endian payload, and
//       SOME/IP-SD, the 16-byte service-discovery entry with its TTL and
//       initial-wait/repetition schedule.
//    3. DoIP (ISO 13400-2), the 8-byte diagnostic header, the routing
//       activation handshake, and the logical-address routing table.
//
//  Every fallible operation returns Expected<T, AutoNetError>. The header is
//  allocation-free, exception-free, RTTI-free, and constexpr-friendly; the
//  echo canceller uses integer Q10 arithmetic only.
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, fixed
//  capacity, no pointer arithmetic outside std::span indexing, and no global
//  mutable state.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "auto_net/auto_net_types.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::proto::auto_net {

// ---------------------------------------------------------------------------
//  Shared byte-order helpers. SOME/IP and DoIP are big-endian on the wire.
// ---------------------------------------------------------------------------

[[nodiscard]] constexpr u16 someip_read_u16(const std::span<const u8> bytes,
                                            const usize offset) noexcept {
  return static_cast<u16>((static_cast<u16>(bytes[offset]) << 8) |
                          static_cast<u16>(bytes[offset + 1u]));
}

[[nodiscard]] constexpr u32 someip_read_u24(const std::span<const u8> bytes,
                                            const usize offset) noexcept {
  return (static_cast<u32>(bytes[offset]) << 16) |
         (static_cast<u32>(bytes[offset + 1u]) << 8) |
         static_cast<u32>(bytes[offset + 2u]);
}

[[nodiscard]] constexpr u32 someip_read_u32(const std::span<const u8> bytes,
                                            const usize offset) noexcept {
  return (static_cast<u32>(bytes[offset]) << 24) |
         (static_cast<u32>(bytes[offset + 1u]) << 16) |
         (static_cast<u32>(bytes[offset + 2u]) << 8) |
         static_cast<u32>(bytes[offset + 3u]);
}

constexpr void someip_write_u16(const std::span<u8> bytes, const usize offset,
                                const u16 value) noexcept {
  bytes[offset] = static_cast<u8>(value >> 8);
  bytes[offset + 1u] = static_cast<u8>(value & 0x00FFu);
}

constexpr void someip_write_u24(const std::span<u8> bytes, const usize offset,
                                const u32 value) noexcept {
  bytes[offset] = static_cast<u8>((value >> 16) & 0x000000FFu);
  bytes[offset + 1u] = static_cast<u8>((value >> 8) & 0x000000FFu);
  bytes[offset + 2u] = static_cast<u8>(value & 0x000000FFu);
}

constexpr void someip_write_u32(const std::span<u8> bytes, const usize offset,
                                const u32 value) noexcept {
  bytes[offset] = static_cast<u8>((value >> 24) & 0x000000FFu);
  bytes[offset + 1u] = static_cast<u8>((value >> 16) & 0x000000FFu);
  bytes[offset + 2u] = static_cast<u8>((value >> 8) & 0x000000FFu);
  bytes[offset + 3u] = static_cast<u8>(value & 0x000000FFu);
}

// ---------------------------------------------------------------------------
//  SOME/IP header.
//
//  Wire layout (16 bytes, all multi-byte fields big-endian):
//
//      0..1   service ID        8..9    client ID
//      2..3   method/event ID   10..11  session ID
//      4..7   length            12      protocol version
//                               13      interface version
//                               14      message type
//                               15      return code
//
//  The length field counts everything after itself: request ID, the four
//  one-byte fields, and the payload. Its minimum is therefore 8, and a
//  datagram of N bytes must carry length == N - 8.
// ---------------------------------------------------------------------------

inline constexpr usize kSomeIpHeaderSize = 16;
inline constexpr u32 kSomeIpMinLength = 8;
inline constexpr u8 kSomeIpProtocolVersion = 0x01u;
inline constexpr u16 kSomeIpEtherType =
    static_cast<u16>(hal::eth::EtherType::someip);

enum class SomeIpMessageType : u8 {
  request = 0x00u,
  request_no_return = 0x01u,
  notification = 0x02u,
  request_ack = 0x40u,
  request_no_return_ack = 0x41u,
  notification_ack = 0x42u,
  response = 0x80u,
  error = 0x81u,
  response_ack = 0xC0u,
  error_ack = 0xC1u,
};

[[nodiscard]] constexpr bool someip_message_type_known(const u8 raw) noexcept {
  switch (static_cast<SomeIpMessageType>(raw)) {
    case SomeIpMessageType::request:
    case SomeIpMessageType::request_no_return:
    case SomeIpMessageType::notification:
    case SomeIpMessageType::request_ack:
    case SomeIpMessageType::request_no_return_ack:
    case SomeIpMessageType::notification_ack:
    case SomeIpMessageType::response:
    case SomeIpMessageType::error:
    case SomeIpMessageType::response_ack:
    case SomeIpMessageType::error_ack:
      return true;
    default:
      return false;
  }
}

struct SomeIpHeader {
  u16 service_id{0};
  u16 method_id{0};
  // Counts request ID through the end of the payload, so it includes the
  // eight bytes that follow the length field itself.
  u32 length{kSomeIpMinLength};
  u16 client_id{0};
  u16 session_id{0};
  u8 protocol_version{kSomeIpProtocolVersion};
  u8 interface_version{0x01u};
  SomeIpMessageType message_type{SomeIpMessageType::request};
  u8 return_code{0};

  [[nodiscard]] constexpr u32 message_id() const noexcept {
    return (static_cast<u32>(service_id) << 16) |
           static_cast<u32>(method_id);
  }

  [[nodiscard]] constexpr u32 request_id() const noexcept {
    return (static_cast<u32>(client_id) << 16) |
           static_cast<u32>(session_id);
  }

  [[nodiscard]] constexpr u32 payload_length() const noexcept {
    return (length >= kSomeIpMinLength) ? (length - kSomeIpMinLength) : 0u;
  }

  // The first failing field, in wire order. `none` means the header is
  // encodable and internally consistent.
  [[nodiscard]] constexpr AutoNetError check() const noexcept {
    if (length < kSomeIpMinLength) {
      return AutoNetError::bad_length;
    }
    if (protocol_version != kSomeIpProtocolVersion) {
      return AutoNetError::bad_version;
    }
    if (!someip_message_type_known(static_cast<u8>(message_type))) {
      return AutoNetError::bad_message_type;
    }
    return AutoNetError::none;
  }

  [[nodiscard]] constexpr Expected<std::array<u8, kSomeIpHeaderSize>,
                                   AutoNetError>
  encode() const noexcept {
    const AutoNetError fault = check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    std::array<u8, kSomeIpHeaderSize> out{};
    someip_write_u16(out, 0u, service_id);
    someip_write_u16(out, 2u, method_id);
    someip_write_u32(out, 4u, length);
    someip_write_u16(out, 8u, client_id);
    someip_write_u16(out, 10u, session_id);
    out[12] = protocol_version;
    out[13] = interface_version;
    out[14] = static_cast<u8>(message_type);
    out[15] = return_code;
    return out;
  }

  // Decode validates the datagram length against the length field before it
  // trusts any other field, because a length mismatch is the difference
  // between one complete message and two messages glued together.
  [[nodiscard]] static constexpr Expected<SomeIpHeader, AutoNetError>
  decode(const std::span<const u8> datagram) noexcept {
    if (datagram.size() < kSomeIpHeaderSize) {
      return unexpected(AutoNetError::bad_length);
    }
    const u32 wire_length = someip_read_u32(datagram, 4u);
    if (wire_length < kSomeIpMinLength) {
      return unexpected(AutoNetError::bad_length);
    }
    const u64 expected = static_cast<u64>(wire_length) +
                         static_cast<u64>(kSomeIpMinLength);
    if (expected != static_cast<u64>(datagram.size())) {
      return unexpected(AutoNetError::bad_length);
    }
    if (datagram[12] != kSomeIpProtocolVersion) {
      return unexpected(AutoNetError::bad_version);
    }
    if (!someip_message_type_known(datagram[14])) {
      return unexpected(AutoNetError::bad_message_type);
    }
    SomeIpHeader header{};
    header.service_id = someip_read_u16(datagram, 0u);
    header.method_id = someip_read_u16(datagram, 2u);
    header.length = wire_length;
    header.client_id = someip_read_u16(datagram, 8u);
    header.session_id = someip_read_u16(datagram, 10u);
    header.protocol_version = datagram[12];
    header.interface_version = datagram[13];
    header.message_type = static_cast<SomeIpMessageType>(datagram[14]);
    header.return_code = datagram[15];
    return header;
  }
};

// ---------------------------------------------------------------------------
//  SOME/IP payload writer.
//
//  SOME/IP serializes in big-endian order and aligns a field to its own size
//  relative to the start of the payload. A string is a 32-bit length that
//  includes the terminating zero, then the UTF-8 bytes, then the zero. An
//  array is a 32-bit element count followed by the elements. The writer keeps
//  the alignment rule explicit so a struct and a hand-written client agree
//  byte for byte.
// ---------------------------------------------------------------------------

class SomeIpWriter {
 public:
  constexpr explicit SomeIpWriter(const std::span<u8> buffer) noexcept
      : buffer_{buffer} {}

  [[nodiscard]] constexpr Expected<void, AutoNetError> put_u8(
      const u8 value) noexcept {
    if (size_ + 1u > buffer_.size()) {
      return unexpected(AutoNetError::bad_length);
    }
    buffer_[size_] = value;
    ++size_;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, AutoNetError> put_u16(
      const u16 value) noexcept {
    if (size_ + 2u > buffer_.size()) {
      return unexpected(AutoNetError::bad_length);
    }
    someip_write_u16(buffer_, size_, value);
    size_ += 2u;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, AutoNetError> put_u32(
      const u32 value) noexcept {
    if (size_ + 4u > buffer_.size()) {
      return unexpected(AutoNetError::bad_length);
    }
    someip_write_u32(buffer_, size_, value);
    size_ += 4u;
    return {};
  }

  // Pad to the next multiple of `alignment` bytes. A zero or non-power-of-two
  // alignment is a configuration error, not a request to guess.
  [[nodiscard]] constexpr Expected<void, AutoNetError> align(
      const usize alignment) noexcept {
    if (alignment == 0u || (alignment & (alignment - 1u)) != 0u) {
      return unexpected(AutoNetError::bad_length);
    }
    const usize remainder = size_ % alignment;
    if (remainder == 0u) {
      return {};
    }
    const usize padding = alignment - remainder;
    for (usize i = 0u; i < padding; ++i) {
      if (put_u8(0u).has_value() == false) {
        return unexpected(AutoNetError::bad_length);
      }
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, AutoNetError> put_string(
      const std::span<const char> text) noexcept {
    const u64 with_terminator = static_cast<u64>(text.size()) + 1u;
    if (with_terminator > 0xFFFF'FFFFull) {
      return unexpected(AutoNetError::bad_length);
    }
    const auto length_result =
        put_u32(static_cast<u32>(with_terminator));
    if (!length_result.has_value()) {
      return unexpected(length_result.error());
    }
    for (const char character : text) {
      const auto written =
          put_u8(static_cast<u8>(static_cast<unsigned char>(character)));
      if (!written.has_value()) {
        return unexpected(written.error());
      }
    }
    return put_u8(0u);
  }

  [[nodiscard]] constexpr usize size() const noexcept { return size_; }

  [[nodiscard]] constexpr std::span<const u8> bytes() const noexcept {
    return buffer_.first(size_);
  }

 private:
  std::span<u8> buffer_;
  usize size_{0};
};

// ---------------------------------------------------------------------------
//  SOME/IP-SD entries.
//
//  Entry wire layout (16 bytes):
//
//      0      entry type          8      major version
//      1      first option run    9..11  TTL (24 bits)
//      2      second option run   12..15 minor version
//      3      option count high nibble, reserved low nibble
//      4..5   service ID
//      6..7   instance ID
//
//  TTL is in seconds. Zero is a StopOffer/StopSubscribe and is legal on the
//  wire; the service table refuses it as an offer because an offer that
//  expires immediately is a configuration defect.
// ---------------------------------------------------------------------------

inline constexpr usize kSomeIpSdEntrySize = 16;
inline constexpr u32 kSomeIpSdMaxTtl = 0x00FF'FFFFu;

enum class SomeIpSdEntryType : u8 {
  find_service = 0x00u,
  offer_service = 0x01u,
  subscribe_eventgroup = 0x06u,
  subscribe_eventgroup_ack = 0x07u,
};

[[nodiscard]] constexpr bool someip_sd_type_known(const u8 raw) noexcept {
  switch (static_cast<SomeIpSdEntryType>(raw)) {
    case SomeIpSdEntryType::find_service:
    case SomeIpSdEntryType::offer_service:
    case SomeIpSdEntryType::subscribe_eventgroup:
    case SomeIpSdEntryType::subscribe_eventgroup_ack:
      return true;
    default:
      return false;
  }
}

struct SomeIpSdEntry {
  SomeIpSdEntryType type{SomeIpSdEntryType::offer_service};
  u8 index_first_option_run{0};
  u8 index_second_option_run{0};
  u8 options_count{0};
  u16 service_id{0};
  u16 instance_id{0};
  u8 major_version{1};
  u32 minor_version{0};
  u32 ttl{0};

  [[nodiscard]] constexpr bool is_stop_offer() const noexcept {
    return ttl == 0u;
  }

  [[nodiscard]] constexpr AutoNetError check() const noexcept {
    if (!someip_sd_type_known(static_cast<u8>(type))) {
      return AutoNetError::sd_entry;
    }
    if (service_id == 0u) {
      return AutoNetError::sd_entry;
    }
    if (ttl > kSomeIpSdMaxTtl) {
      return AutoNetError::sd_ttl;
    }
    if (major_version == 0xFFu) {
      return AutoNetError::sd_entry;
    }
    return AutoNetError::none;
  }

  [[nodiscard]] constexpr Expected<std::array<u8, kSomeIpSdEntrySize>,
                                   AutoNetError>
  encode() const noexcept {
    const AutoNetError fault = check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    std::array<u8, kSomeIpSdEntrySize> out{};
    out[0] = static_cast<u8>(type);
    out[1] = index_first_option_run;
    out[2] = index_second_option_run;
    out[3] = static_cast<u8>((options_count & 0x0Fu) << 4);
    someip_write_u16(out, 4u, service_id);
    someip_write_u16(out, 6u, instance_id);
    out[8] = major_version;
    someip_write_u24(out, 9u, ttl);
    someip_write_u32(out, 12u, minor_version);
    return out;
  }

  [[nodiscard]] static constexpr Expected<SomeIpSdEntry, AutoNetError>
  decode(const std::span<const u8> bytes) noexcept {
    if (bytes.size() < kSomeIpSdEntrySize) {
      return unexpected(AutoNetError::sd_entry);
    }
    if (!someip_sd_type_known(bytes[0])) {
      return unexpected(AutoNetError::sd_entry);
    }
    SomeIpSdEntry entry{};
    entry.type = static_cast<SomeIpSdEntryType>(bytes[0]);
    entry.index_first_option_run = bytes[1];
    entry.index_second_option_run = bytes[2];
    entry.options_count = static_cast<u8>(bytes[3] >> 4);
    entry.service_id = someip_read_u16(bytes, 4u);
    entry.instance_id = someip_read_u16(bytes, 6u);
    entry.major_version = bytes[8];
    entry.ttl = someip_read_u24(bytes, 9u);
    entry.minor_version = someip_read_u32(bytes, 12u);
    const AutoNetError fault = entry.check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    return entry;
  }
};

// Fixed-capacity service directory. An offer of the same service/instance
// refreshes the entry in place, which is what a cyclic OfferService does; a
// new pair consumes a slot. A full table is an error, never an eviction,
// because silently dropping another ECU's offer breaks that ECU's clients.
template <usize Capacity>
class SomeIpSdTable {
  static_assert(Capacity > 0u, "SomeIpSdTable needs at least one slot");

 public:
  constexpr SomeIpSdTable() noexcept = default;

  [[nodiscard]] constexpr Expected<usize, AutoNetError> offer(
      const SomeIpSdEntry& entry) noexcept {
    if (entry.type != SomeIpSdEntryType::offer_service) {
      return unexpected(AutoNetError::sd_entry);
    }
    if (entry.service_id == 0u) {
      return unexpected(AutoNetError::bad_service);
    }
    if (entry.ttl == 0u || entry.ttl > kSomeIpSdMaxTtl) {
      return unexpected(AutoNetError::sd_ttl);
    }
    for (usize i = 0u; i < size_; ++i) {
      if (entries_[i].service_id == entry.service_id &&
          entries_[i].instance_id == entry.instance_id) {
        entries_[i] = entry;
        return i;
      }
    }
    if (size_ >= Capacity) {
      return unexpected(AutoNetError::sd_entry);
    }
    entries_[size_] = entry;
    ++size_;
    return size_ - 1u;
  }

  [[nodiscard]] constexpr Expected<SomeIpSdEntry, AutoNetError> find(
      const u16 service_id, const u16 instance_id) const noexcept {
    for (usize i = 0u; i < size_; ++i) {
      if (entries_[i].service_id == service_id &&
          entries_[i].instance_id == instance_id) {
        return entries_[i];
      }
    }
    return unexpected(AutoNetError::sd_entry);
  }

  // A FindService query uses 0xFFFF as the wildcard for service and/or
  // instance. The table answers with the first matching offer, which the
  // caller serializes back as an OfferService entry. A malformed query is
  // sd_entry, not an empty result: the two are different protocol outcomes.
  [[nodiscard]] constexpr Expected<SomeIpSdEntry, AutoNetError> handle_find(
      const SomeIpSdEntry& query) const noexcept {
    if (query.type != SomeIpSdEntryType::find_service ||
        query.service_id == 0u) {
      return unexpected(AutoNetError::sd_entry);
    }
    for (usize i = 0u; i < size_; ++i) {
      const bool service_matches =
          query.service_id == 0xFFFFu ||
          query.service_id == entries_[i].service_id;
      const bool instance_matches =
          query.instance_id == 0xFFFFu ||
          query.instance_id == entries_[i].instance_id;
      if (service_matches && instance_matches) {
        return entries_[i];
      }
    }
    return unexpected(AutoNetError::sd_entry);
  }

  [[nodiscard]] constexpr Expected<void, AutoNetError> withdraw(
      const u16 service_id, const u16 instance_id) noexcept {
    for (usize i = 0u; i < size_; ++i) {
      if (entries_[i].service_id == service_id &&
          entries_[i].instance_id == instance_id) {
        for (usize j = i; j + 1u < size_; ++j) {
          entries_[j] = entries_[j + 1u];
        }
        --size_;
        return {};
      }
    }
    return unexpected(AutoNetError::sd_entry);
  }

  [[nodiscard]] constexpr usize size() const noexcept { return size_; }
  [[nodiscard]] constexpr usize capacity() const noexcept { return Capacity; }

  [[nodiscard]] constexpr const SomeIpSdEntry& at(
      const usize index) const noexcept {
    return entries_[index];
  }

 private:
  std::array<SomeIpSdEntry, Capacity> entries_{};
  usize size_{0};
};

// ---------------------------------------------------------------------------
//  SOME/IP-SD timing.
//
//  After link-up the server waits a random time in [initial_min, initial_max]
//  so a whole subnet does not answer in one burst, then sends `repetitions`
//  offers with a doubling delay, then settles into the cyclic main phase.
//  The defaults are the representative AUTOSAR SOME/IP-SD class values used
//  in this book; an OEM may scale them, but the phase order stays the same.
// ---------------------------------------------------------------------------

struct SomeIpSdTiming {
  u32 initial_wait_min_ms{10};
  u32 initial_wait_max_ms{100};
  u32 repetition_base_ms{30};
  u32 repetition_max_ms{2400};
  u32 cyclic_offer_ms{1000};
  u8 repetitions{3};

  [[nodiscard]] constexpr u32 repetition_delay_ms(const u8 index) const noexcept {
    u64 delay = static_cast<u64>(repetition_base_ms);
    for (u8 i = 0u; i < index; ++i) {
      delay *= 2u;
      if (delay >= static_cast<u64>(repetition_max_ms)) {
        return repetition_max_ms;
      }
    }
    return (delay > static_cast<u64>(repetition_max_ms))
               ? repetition_max_ms
               : static_cast<u32>(delay);
  }

  [[nodiscard]] constexpr u32 repetition_phase_ms() const noexcept {
    u64 sum = 0u;
    for (u8 i = 0u; i < repetitions; ++i) {
      sum += static_cast<u64>(repetition_delay_ms(i));
    }
    return static_cast<u32>(sum);
  }

  [[nodiscard]] constexpr u32 time_to_main_phase_ms() const noexcept {
    return initial_wait_max_ms + repetition_phase_ms();
  }

  // Deterministic substitute for the random initial wait: a caller supplies
  // the draw (a hardware RNG word, or a test vector) and gets a value in the
  // inclusive interval. The modulo bias is bounded by one part in the span.
  [[nodiscard]] constexpr u32 initial_delay_ms(const u32 draw) const noexcept {
    if (initial_wait_max_ms < initial_wait_min_ms) {
      return initial_wait_min_ms;
    }
    const u32 span = initial_wait_max_ms - initial_wait_min_ms + 1u;
    return initial_wait_min_ms + (draw % span);
  }

  [[nodiscard]] constexpr AutoNetError check() const noexcept {
    if (initial_wait_min_ms > initial_wait_max_ms) {
      return AutoNetError::sd_ttl;
    }
    if (repetition_base_ms == 0u || repetition_max_ms == 0u ||
        cyclic_offer_ms == 0u || repetitions == 0u) {
      return AutoNetError::sd_ttl;
    }
    if (repetition_base_ms > repetition_max_ms) {
      return AutoNetError::sd_ttl;
    }
    return AutoNetError::none;
  }
};

// ---------------------------------------------------------------------------
//  PAM3 symbol rate.
//
//  PAM3 has three levels, so the theoretical alphabet carries log2(3) bits per
//  symbol. The two automotive PHYs use a rational payload-to-symbol ratio so
//  the bit rate and the symbol rate are exactly related:
//
//      100BASE-T1   4B/3B then 3B/2T at 66.67 MBd  -> 100 Mbit/s
//      1000BASE-T1  80B/81B, RS(450,406), 3B/2T at 750 MBd;
//                   the payload ratio after coding overhead is 4/3
//
//  The 1000BASE-T1 line code is still 3B/2T. Its 80B/81B block code and
//  Reed-Solomon FEC add overhead, which is why 750 MBd carries 1 Gbit/s of
//  payload at an effective 4 bits per 3 symbols rather than 3 bits per
//  2 symbols.
//
//  The Nyquist frequency is half the symbol rate: 33.33 MHz for 100BASE-T1 and
//  375 MHz for 1000BASE-T1.
// ---------------------------------------------------------------------------

inline constexpr u32 kPam3Levels = 3u;

struct Pam3Rate {
  u32 bit_rate_hz{0};
  u32 code_bits{0};
  u32 code_symbols{0};
  u32 baud_rate{0};
  u32 symbol_period_ps{0};

  [[nodiscard]] constexpr u32 nyquist_hz() const noexcept {
    return baud_rate / 2u;
  }

  [[nodiscard]] constexpr u32 bits_per_symbol_milli() const noexcept {
    return (code_symbols == 0u)
               ? 0u
               : ((code_bits * 1000u) / code_symbols);
  }

  [[nodiscard]] constexpr u32 symbol_rate_kbaud() const noexcept {
    return baud_rate / 1000u;
  }
};

[[nodiscard]] constexpr Expected<Pam3Rate, AutoNetError> pam3_rate(
    const u32 bit_rate_hz, const u32 code_bits,
    const u32 code_symbols) noexcept {
  if (bit_rate_hz == 0u || code_bits == 0u || code_symbols == 0u) {
    return unexpected(AutoNetError::symbol_rate);
  }
  const bool three_b_two_t = (code_bits == 3u) && (code_symbols == 2u);
  const bool effective_four_thirds = (code_bits == 4u) && (code_symbols == 3u);
  if (!three_b_two_t && !effective_four_thirds) {
    return unexpected(AutoNetError::symbol_rate);
  }
  const u64 numerator = static_cast<u64>(bit_rate_hz) *
                        static_cast<u64>(code_symbols);
  const u64 baud = (numerator + (static_cast<u64>(code_bits) / 2u)) /
                   static_cast<u64>(code_bits);
  if (baud == 0u || baud > 0xFFFF'FFFFull) {
    return unexpected(AutoNetError::symbol_rate);
  }
  const u64 period = (1'000'000'000'000ull * static_cast<u64>(code_bits)) /
                     (static_cast<u64>(bit_rate_hz) *
                      static_cast<u64>(code_symbols));
  if (period == 0u || period > 0xFFFF'FFFFull) {
    return unexpected(AutoNetError::symbol_rate);
  }
  Pam3Rate rate{};
  rate.bit_rate_hz = bit_rate_hz;
  rate.code_bits = code_bits;
  rate.code_symbols = code_symbols;
  rate.baud_rate = static_cast<u32>(baud);
  rate.symbol_period_ps = static_cast<u32>(period);
  return rate;
}

// The single-pair channel. The echo of a transmitted symbol returns after the
// round trip to the reflecting end, so a harness change moves the echo in
// symbol periods even when the bit rate is unchanged.
struct Pam3Channel {
  u32 length_m{15};
  u32 velocity_m_per_s{200'000'000};

  [[nodiscard]] constexpr u32 round_trip_ns() const noexcept {
    if (velocity_m_per_s == 0u) {
      return 0u;
    }
    return static_cast<u32>((2ull * static_cast<u64>(length_m) *
                             1'000'000'000ull) /
                            static_cast<u64>(velocity_m_per_s));
  }

  [[nodiscard]] constexpr u32 echo_symbols(
      const u32 symbol_period_ps) const noexcept {
    if (symbol_period_ps == 0u) {
      return 0u;
    }
    const u64 echo_ps = static_cast<u64>(round_trip_ns()) * 1000ull;
    return static_cast<u32>((echo_ps + static_cast<u64>(symbol_period_ps) -
                             1ull) /
                            static_cast<u64>(symbol_period_ps));
  }
};

// ---------------------------------------------------------------------------
//  Adaptive PAM3 echo canceller.
//
//  The hybrid couples the transmitter onto the pair and the receiver off it,
//  but its directivity is finite: a fraction of every transmitted symbol leaks
//  straight into the receiver, plus the reflections from the harness. The
//  canceller models that leak as an N-tap FIR filter and updates it with the
//  integer LMS rule
//
//      w[k] <- w[k] + (mu_q10 * e[n] * x[n-k]) / 1024
//
//  where e[n] is the residual after subtracting the estimate. The step is Q10,
//  so 64 means mu = 1/16. Training must be repeated whenever the echo path
//  changes; a coefficient set learned on a bench cable is not a property of
//  the vehicle harness.
// ---------------------------------------------------------------------------

class Pam3Echo {
 public:
  // 160 taps cover 15 m at both rates: 10 to 12 symbol periods at 66.67 MBd
  // and 121 to 128 at 750 MBd, with a quarter-window margin for connector
  // reflections. A 64-tap design is sufficient for 100BASE-T1 only.
  static constexpr usize kMaxTaps = 160;

  constexpr Pam3Echo() noexcept = default;

  [[nodiscard]] static constexpr Expected<Pam3Echo, AutoNetError> make(
      const u16 taps, const u16 step_q10,
      const i32 residual_threshold) noexcept {
    if (taps == 0u || static_cast<usize>(taps) > kMaxTaps ||
        step_q10 == 0u || step_q10 > 1024u || residual_threshold <= 0) {
      return unexpected(AutoNetError::echo_unconverged);
    }
    Pam3Echo echo{};
    echo.taps_ = taps;
    echo.step_q10_ = step_q10;
    echo.threshold_ = residual_threshold;
    return echo;
  }

  // One training symbol. `reference` is the transmitted ternary symbol
  // (-1, 0, +1); `echo_sample` is what the receiver saw after the hybrid.
  // Returns the residual, saturated to i32. Convergence is declared only
  // after the filter has seen at least one full window of taps and the last
  // residual is at or below the threshold.
  [[nodiscard]] constexpr i32 train(const i32 reference,
                                   const i32 echo_sample) noexcept {
    if (taps_ == 0u) {
      return 0;
    }
    const usize taps = static_cast<usize>(taps_);
    history_[write_index_] = reference;
    i64 estimate = 0;
    for (usize k = 0u; k < taps; ++k) {
      const usize index = (write_index_ + taps - k) % taps;
      estimate += static_cast<i64>(coefficients_[k]) *
                  static_cast<i64>(history_[index]);
    }
    const i64 error = static_cast<i64>(echo_sample) - estimate;
    for (usize k = 0u; k < taps; ++k) {
      const usize index = (write_index_ + taps - k) % taps;
      const i64 product = static_cast<i64>(step_q10_) * error *
                          static_cast<i64>(history_[index]);
      const i64 updated = static_cast<i64>(coefficients_[k]) +
                          (product / 1024);
      coefficients_[k] = static_cast<i32>(updated);
    }
    write_index_ = (write_index_ + 1u) % taps;
    ++samples_;
    residual_ = saturate(error);
    const i64 magnitude = (error < 0) ? -error : error;
    const i64 threshold = static_cast<i64>(threshold_);
    converged_ = (samples_ >= static_cast<u32>(taps_)) &&
                 (magnitude <= threshold);
    return saturate(error);
  }

  [[nodiscard]] constexpr bool converged() const noexcept {
    return converged_;
  }

  [[nodiscard]] constexpr Expected<void, AutoNetError> validate()
      const noexcept {
    if (taps_ == 0u || !converged_) {
      return unexpected(AutoNetError::echo_unconverged);
    }
    return {};
  }

  [[nodiscard]] constexpr u32 samples() const noexcept { return samples_; }
  [[nodiscard]] constexpr u16 taps() const noexcept { return taps_; }
  [[nodiscard]] constexpr u16 step_q10() const noexcept { return step_q10_; }
  [[nodiscard]] constexpr i32 residual() const noexcept {
    return saturate(residual_);
  }

  constexpr void reset() noexcept {
    coefficients_.fill(0);
    history_.fill(0);
    write_index_ = 0u;
    samples_ = 0u;
    residual_ = 0;
    converged_ = false;
  }

  // Symbols needed for the coefficient error to fall by `attenuation_db`,
  // derived from the sequential-update model in the chapter:
  //
  //     n = N * ln(10^(A/20)) / ln(1/(1-mu))
  //       ~ N * A * 0.115129 / mu
  //
  // ln(10^(A/20)) is approximated as A * 115 / 1000 in integer arithmetic,
  // which is within 0.3 percent over 0..80 dB. The result is a training
  // budget, not a guarantee: the harness sets the true echo length.
  [[nodiscard]] static constexpr u32 convergence_symbols(
      const u16 taps, const u16 step_q10, const u32 attenuation_db) noexcept {
    if (taps == 0u || step_q10 == 0u) {
      return 0u;
    }
    const u64 numerator = static_cast<u64>(taps) *
                          static_cast<u64>(attenuation_db) * 115ull * 1024ull;
    const u64 denominator = static_cast<u64>(step_q10) * 1000ull;
    const u64 symbols = (numerator + denominator - 1ull) / denominator;
    return (symbols > 0xFFFF'FFFFull) ? 0xFFFF'FFFFu
                                      : static_cast<u32>(symbols);
  }

 private:
  [[nodiscard]] static constexpr i32 saturate(const i64 value) noexcept {
    if (value > 2'147'483'647ll) {
      return 2'147'483'647;
    }
    if (value < -2'147'483'647ll) {
      return -2'147'483'647;
    }
    return static_cast<i32>(value);
  }

  std::array<i32, kMaxTaps> coefficients_{};
  std::array<i32, kMaxTaps> history_{};
  usize write_index_{0};
  u16 taps_{0};
  u16 step_q10_{0};
  i32 threshold_{0};
  i32 residual_{0};
  u32 samples_{0};
  bool converged_{false};
};

// ---------------------------------------------------------------------------
//  DoIP (ISO 13400-2).
//
//  Header (8 bytes):
//
//      0      protocol version (0x02 = 2012, 0x03 = 2019)
//      1      inverse protocol version (version XOR 0xFF)
//      2..3   payload type
//      4..7   payload length
//
//  The inverse byte is a one-byte check: a receiver that sees a version it
//  does not implement can still tell a real DoIP frame from a coincidental
//  TCP stream because the two version bytes must be complements.
// ---------------------------------------------------------------------------

inline constexpr usize kDoIpHeaderSize = 8;
inline constexpr u8 kDoIpVersion2012 = 0x02u;
inline constexpr u8 kDoIpVersion2019 = 0x03u;
inline constexpr usize kDoIpActivationRequestSize = 11;
inline constexpr usize kDoIpActivationResponseSize = 13;

inline constexpr u16 kDoIpTesterAddressFirst = 0x0E00u;
inline constexpr u16 kDoIpTesterAddressLast = 0x0EFFu;
inline constexpr u16 kDoIpEcuAddressFirst = 0x1000u;
inline constexpr u16 kDoIpEcuAddressLast = 0xDFFFu;
inline constexpr u16 kDoIpFunctionalAddressFirst = 0xE000u;
inline constexpr u16 kDoIpFunctionalAddressLast = 0xE3FFu;

inline constexpr u8 kDoIpActivationDefault = 0x00u;
inline constexpr u8 kDoIpActivationWhhObd = 0x01u;
inline constexpr u8 kDoIpActivationOem = 0xE0u;

enum class DoIpPayloadType : u16 {
  generic_negative_ack = 0x0000u,
  vehicle_id_request = 0x0001u,
  vehicle_id_request_eid = 0x0002u,
  vehicle_id_request_vin = 0x0003u,
  vehicle_announcement = 0x0004u,
  routing_activation_request = 0x0005u,
  routing_activation_response = 0x0006u,
  alive_check_request = 0x0007u,
  alive_check_response = 0x0008u,
  entity_status_request = 0x4001u,
  entity_status_response = 0x4002u,
  power_mode_request = 0x4003u,
  power_mode_response = 0x4004u,
  diagnostic_message = 0x8001u,
  diagnostic_ack = 0x8002u,
  diagnostic_nack = 0x8003u,
};

[[nodiscard]] constexpr bool doip_payload_type_known(const u16 raw) noexcept {
  switch (static_cast<DoIpPayloadType>(raw)) {
    case DoIpPayloadType::generic_negative_ack:
    case DoIpPayloadType::vehicle_id_request:
    case DoIpPayloadType::vehicle_id_request_eid:
    case DoIpPayloadType::vehicle_id_request_vin:
    case DoIpPayloadType::vehicle_announcement:
    case DoIpPayloadType::routing_activation_request:
    case DoIpPayloadType::routing_activation_response:
    case DoIpPayloadType::alive_check_request:
    case DoIpPayloadType::alive_check_response:
    case DoIpPayloadType::entity_status_request:
    case DoIpPayloadType::entity_status_response:
    case DoIpPayloadType::power_mode_request:
    case DoIpPayloadType::power_mode_response:
    case DoIpPayloadType::diagnostic_message:
    case DoIpPayloadType::diagnostic_ack:
    case DoIpPayloadType::diagnostic_nack:
      return true;
    default:
      return false;
  }
}

[[nodiscard]] constexpr bool doip_is_tester_address(
    const u16 address) noexcept {
  return address >= kDoIpTesterAddressFirst &&
         address <= kDoIpTesterAddressLast;
}

[[nodiscard]] constexpr bool doip_is_ecu_address(const u16 address) noexcept {
  return address >= kDoIpEcuAddressFirst && address <= kDoIpEcuAddressLast;
}

[[nodiscard]] constexpr bool doip_is_functional_address(
    const u16 address) noexcept {
  return address >= kDoIpFunctionalAddressFirst &&
         address <= kDoIpFunctionalAddressLast;
}

[[nodiscard]] constexpr bool doip_activation_type_known(
    const u8 activation_type) noexcept {
  return activation_type == kDoIpActivationDefault ||
         activation_type == kDoIpActivationWhhObd ||
         activation_type == kDoIpActivationOem;
}

struct DoIpHeader {
  u8 protocol_version{kDoIpVersion2019};
  u8 inverse_version{static_cast<u8>(kDoIpVersion2019 ^ 0xFFu)};
  u16 payload_type{static_cast<u16>(DoIpPayloadType::vehicle_id_request)};
  u32 payload_length{0};

  [[nodiscard]] constexpr AutoNetError check() const noexcept {
    if (protocol_version != kDoIpVersion2012 &&
        protocol_version != kDoIpVersion2019) {
      return AutoNetError::doip_version;
    }
    if (inverse_version !=
        static_cast<u8>(protocol_version ^ 0xFFu)) {
      return AutoNetError::doip_version;
    }
    if (!doip_payload_type_known(payload_type)) {
      return AutoNetError::bad_message_type;
    }
    return AutoNetError::none;
  }

  [[nodiscard]] constexpr Expected<std::array<u8, kDoIpHeaderSize>,
                                   AutoNetError>
  encode() const noexcept {
    const AutoNetError fault = check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    std::array<u8, kDoIpHeaderSize> out{};
    out[0] = protocol_version;
    out[1] = inverse_version;
    someip_write_u16(out, 2u, payload_type);
    someip_write_u32(out, 4u, payload_length);
    return out;
  }

  [[nodiscard]] static constexpr Expected<DoIpHeader, AutoNetError>
  decode(const std::span<const u8> datagram) noexcept {
    if (datagram.size() < kDoIpHeaderSize) {
      return unexpected(AutoNetError::bad_length);
    }
    const u8 version = datagram[0];
    if (version != kDoIpVersion2012 && version != kDoIpVersion2019) {
      return unexpected(AutoNetError::doip_version);
    }
    if (datagram[1] != static_cast<u8>(version ^ 0xFFu)) {
      return unexpected(AutoNetError::doip_version);
    }
    const u16 type = someip_read_u16(datagram, 2u);
    if (!doip_payload_type_known(type)) {
      return unexpected(AutoNetError::bad_message_type);
    }
    const u32 length = someip_read_u32(datagram, 4u);
    const u64 expected = static_cast<u64>(length) +
                         static_cast<u64>(kDoIpHeaderSize);
    if (expected != static_cast<u64>(datagram.size())) {
      return unexpected(AutoNetError::bad_length);
    }
    DoIpHeader header{};
    header.protocol_version = version;
    header.inverse_version = datagram[1];
    header.payload_type = type;
    header.payload_length = length;
    return header;
  }
};

struct DoIpActivationRequest {
  u16 source_address{0};
  u8 activation_type{kDoIpActivationDefault};

  [[nodiscard]] constexpr AutoNetError check() const noexcept {
    if (!doip_is_tester_address(source_address)) {
      return AutoNetError::doip_route;
    }
    if (!doip_activation_type_known(activation_type)) {
      return AutoNetError::doip_activation;
    }
    return AutoNetError::none;
  }

  // Payload: source address (2), activation type (1), ISO-reserved (4),
  // OEM-reserved (4). The reserved bytes are zero here; an OEM build fills
  // them through a separate, explicitly versioned configuration.
  [[nodiscard]] constexpr Expected<
      std::array<u8, kDoIpActivationRequestSize>, AutoNetError>
  encode() const noexcept {
    const AutoNetError fault = check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    std::array<u8, kDoIpActivationRequestSize> out{};
    someip_write_u16(out, 0u, source_address);
    out[2] = activation_type;
    return out;
  }

  [[nodiscard]] static constexpr Expected<DoIpActivationRequest, AutoNetError>
  decode(const std::span<const u8> payload) noexcept {
    if (payload.size() < kDoIpActivationRequestSize) {
      return unexpected(AutoNetError::bad_length);
    }
    DoIpActivationRequest request{};
    request.source_address = someip_read_u16(payload, 0u);
    request.activation_type = payload[2];
    const AutoNetError fault = request.check();
    if (fault != AutoNetError::none) {
      return unexpected(fault);
    }
    return request;
  }
};

enum class DoIpActivationCode : u8 {
  denied_unknown_source = 0x00u,
  denied_all_sockets = 0x01u,
  denied_different_source = 0x02u,
  denied_missing_authentication = 0x03u,
  rejected_confirmation = 0x04u,
  denied_unsupported_type = 0x05u,
  denied_socket_limit = 0x06u,
  accepted = 0x10u,
  accepted_confirmation_required = 0x11u,
};

struct DoIpActivationResponse {
  u16 tester_address{0};
  u16 entity_address{0};
  DoIpActivationCode response_code{DoIpActivationCode::accepted};

  // Payload: tester address (2), entity address (2), response code (1),
  // ISO-reserved (4), OEM-reserved (4).
  [[nodiscard]] constexpr std::array<u8, kDoIpActivationResponseSize>
  encode() const noexcept {
    std::array<u8, kDoIpActivationResponseSize> out{};
    someip_write_u16(out, 0u, tester_address);
    someip_write_u16(out, 2u, entity_address);
    out[4] = static_cast<u8>(response_code);
    return out;
  }
};

struct DoIpRoute {
  u16 source_address{0};
  u16 target_address{0};
  u32 payload_length{0};
};

struct DoIpAddressPair {
  u16 tester_address{0};
  u16 ecu_address{0};
};

// The routing activation state is stored, not inferred from a socket handle.
// A rejected activation returns the machine to `closed` so a second tester
// can try; a protocol violation parks it in `fault`, where only an explicit
// reset can move it.
enum class DoIpState : u8 {
  closed = 0,
  routing_requested = 1,
  activated = 2,
  fault = 3,
};

template <usize Capacity = 8>
class DoIpEngine {
  static_assert(Capacity > 0u, "DoIpEngine needs at least one route");

 public:
  constexpr DoIpEngine() noexcept = default;

  [[nodiscard]] constexpr Expected<void, AutoNetError> add_route(
      const u16 tester_address, const u16 ecu_address) noexcept {
    if (!doip_is_tester_address(tester_address) ||
        !doip_is_ecu_address(ecu_address)) {
      return unexpected(AutoNetError::doip_route);
    }
    for (usize i = 0u; i < size_; ++i) {
      if (pairs_[i].tester_address == tester_address &&
          pairs_[i].ecu_address == ecu_address) {
        return {};
      }
    }
    if (size_ >= Capacity) {
      return unexpected(AutoNetError::doip_route);
    }
    pairs_[size_] = DoIpAddressPair{tester_address, ecu_address};
    ++size_;
    return {};
  }

  [[nodiscard]] constexpr Expected<DoIpActivationResponse, AutoNetError>
  activate(const DoIpActivationRequest& request) noexcept {
    switch (state_) {
      case DoIpState::closed:
        break;
      case DoIpState::routing_requested:
      case DoIpState::activated:
      case DoIpState::fault:
        return unexpected(AutoNetError::doip_activation);
    }
    if (!doip_activation_type_known(request.activation_type)) {
      state_ = DoIpState::fault;
      return unexpected(AutoNetError::doip_activation);
    }
    if (!doip_is_tester_address(request.source_address)) {
      return unexpected(AutoNetError::doip_route);
    }
    const DoIpAddressPair* pair = find_pair(request.source_address);
    if (pair == nullptr) {
      return unexpected(AutoNetError::doip_activation);
    }
    state_ = DoIpState::routing_requested;
    active_tester_ = request.source_address;
    active_target_ = pair->ecu_address;
    state_ = DoIpState::activated;
    DoIpActivationResponse response{};
    response.tester_address = active_tester_;
    response.entity_address = active_target_;
    response.response_code = DoIpActivationCode::accepted;
    return response;
  }

  [[nodiscard]] constexpr Expected<DoIpRoute, AutoNetError> route(
      const DoIpHeader& header,
      const std::span<const u8> payload) noexcept {
    if (state_ != DoIpState::activated) {
      return unexpected(AutoNetError::doip_activation);
    }
    if (header.payload_type !=
        static_cast<u16>(DoIpPayloadType::diagnostic_message)) {
      return unexpected(AutoNetError::bad_message_type);
    }
    if (static_cast<u64>(header.payload_length) !=
        static_cast<u64>(payload.size())) {
      return unexpected(AutoNetError::bad_length);
    }
    if (payload.size() < 4u) {
      return unexpected(AutoNetError::bad_length);
    }
    if (payload.size() > 0xFFFF'FFFFull) {
      return unexpected(AutoNetError::bad_length);
    }
    const u16 source = someip_read_u16(payload, 0u);
    const u16 target = someip_read_u16(payload, 2u);
    if (source != active_tester_) {
      return unexpected(AutoNetError::doip_route);
    }
    if (!target_allowed(target)) {
      return unexpected(AutoNetError::doip_route);
    }
    DoIpRoute route{};
    route.source_address = source;
    route.target_address = target;
    route.payload_length = static_cast<u32>(payload.size() - 4u);
    return route;
  }

  constexpr void reset() noexcept {
    state_ = DoIpState::closed;
    active_tester_ = 0u;
    active_target_ = 0u;
  }

  [[nodiscard]] constexpr DoIpState state() const noexcept { return state_; }
  [[nodiscard]] constexpr u16 active_tester() const noexcept {
    return active_tester_;
  }
  [[nodiscard]] constexpr u16 active_target() const noexcept {
    return active_target_;
  }
  [[nodiscard]] constexpr usize route_count() const noexcept { return size_; }

 private:
  [[nodiscard]] constexpr const DoIpAddressPair* find_pair(
      const u16 tester_address) const noexcept {
    for (usize i = 0u; i < size_; ++i) {
      if (pairs_[i].tester_address == tester_address) {
        return &pairs_[i];
      }
    }
    return nullptr;
  }

  [[nodiscard]] constexpr bool target_allowed(const u16 target) const noexcept {
    if (target == active_target_) {
      return true;
    }
    if (doip_is_functional_address(target)) {
      return true;
    }
    return false;
  }

  std::array<DoIpAddressPair, Capacity> pairs_{};
  usize size_{0};
  DoIpState state_{DoIpState::closed};
  u16 active_tester_{0};
  u16 active_target_{0};
};

// ---------------------------------------------------------------------------
//  DoIP latency budget.
//
//  The wire time of a DoIP message is tiny compared with the ECU's diagnostic
//  stack: at 100 Mbit/s a 64-byte diagnostic payload is under 6 us on the
//  wire, while UDS P2 is 50 ms. The budget therefore models two frame times
//  plus the processing term, and checks that a tester-present keepalive of
//  2 s still fits around the diagnostic round trip.
// ---------------------------------------------------------------------------

struct DoIpLatencyBudget {
  u32 link_bit_rate_hz{100'000'000};
  u32 routing_processing_us{500};
  u32 ecu_processing_us{50'000};
  u32 tester_present_ms{2000};

  // Precondition: link_bit_rate_hz > 0. The engine validates the header; this
  // helper answers the arithmetic question for a known-good link.
  [[nodiscard]] constexpr u32 frame_time_us(
      const usize payload_bytes) const noexcept {
    if (link_bit_rate_hz == 0u) {
      return 0u;
    }
    const u64 bits = (static_cast<u64>(kDoIpHeaderSize) +
                      static_cast<u64>(payload_bytes)) *
                     8ull;
    return static_cast<u32>(
        (bits * 1'000'000ull +
         static_cast<u64>(link_bit_rate_hz) - 1ull) /
        static_cast<u64>(link_bit_rate_hz));
  }

  [[nodiscard]] constexpr u32 activation_round_trip_us(
      const usize request_bytes, const usize response_bytes) const noexcept {
    return frame_time_us(request_bytes) + frame_time_us(response_bytes) +
           2u * routing_processing_us;
  }

  [[nodiscard]] constexpr u32 diagnostic_round_trip_us(
      const usize request_bytes, const usize response_bytes) const noexcept {
    return frame_time_us(request_bytes) + frame_time_us(response_bytes) +
           ecu_processing_us;
  }

  [[nodiscard]] constexpr u32 tester_present_period_us() const noexcept {
    return tester_present_ms * 1000u;
  }

  [[nodiscard]] constexpr bool fits_tester_present(
      const usize request_bytes, const usize response_bytes) const noexcept {
    return diagnostic_round_trip_us(request_bytes, response_bytes) <
           tester_present_period_us();
  }
};

}  // namespace embedded::proto::auto_net