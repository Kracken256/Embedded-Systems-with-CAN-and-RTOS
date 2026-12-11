#pragma once
// ---------------------------------------------------------------------------
//  BACnet MS/TP over RS-485, and the LonTalk predictive p-persistent MAC.
//
//  Two fieldbus mechanisms are modelled here, because they are the two ways a
//  building-automation segment stays alive:
//
//    1. The MS/TP master state machine. A token, not a collision, grants the
//       right to transmit. The machine stores the phase, the next station, the
//       retry counter, the poll counter, and the deadline of the timer that
//       governs the current phase. The timing constants are the ones named by
//       Addendum G: Tno_token, Tslot, Treply_timeout, Tusage_timeout, Npoll,
//       and Nretry. A fixed-capacity table holds the masters that have been
//       discovered; a duplicate MAC is rejected before it can join the ring.
//
//    2. The MS/TP frame and the BACnet APDU tag. The frame is preamble, frame
//       type, destination, source, length, header CRC-8, data, and data CRC-16.
//       The header CRC covers only the five header octets after the preamble;
//       the data CRC covers only the data field. The APDU tag encoder makes
//       the context/application class, the extended tag number, and the
//       opening/closing forms explicit, so a decoded tag cannot silently
//       alias a different property.
//
//    3. The LonTalk MAC. LonTalk is not a token bus; it is a predictive
//       p-persistent CSMA/CD scheme. The backlog estimate sets p, priority
//       levels occupy the first sixteen slots, and a deterministic LCG draws
//       the backoff slot. The object stores the LCG state, so a host test can
//       reproduce a collision sequence exactly.
//
//  All operations are constexpr, allocation-free, and exception-free. No
//  global state exists. Footprint and complexity are stated in Chapter 26.
//
//  MISRA C++:2023 intent: explicit conversions at every narrowing, no pointer
//  arithmetic, no dynamic storage, no implicit fall-through, one return path
//  per error stage. Timer values are named constants rather than magic numbers.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "fieldbus/fieldbus_types.hpp"

namespace embedded::proto::fieldbus {

// FieldbusError is the shared Volume V error contract. It lives in
// fieldbus/fieldbus_types.hpp so every fieldbus chapter returns one type.

// MS/TP octets and limits. The preamble is two octets; the header is five
// octets plus its CRC; the largest data field is 480 octets.
inline constexpr u8 kMstpPreamble = 0x55u;
inline constexpr u8 kMstpPreambleComplement = 0xFFu;
inline constexpr u8 kMstpMaxMaster = 127u;
inline constexpr u8 kMstpBroadcast = 255u;
inline constexpr u16 kMstpMaxData = 480u;
inline constexpr usize kMstpHeaderOctets = 5u;
inline constexpr usize kMstpPreambleOctets = 2u;
inline constexpr usize kMstpCrcOctets = 2u;
inline constexpr usize kMstpMinFrameOctets = 8u;
inline constexpr usize kMstpMaxFrameOctets =
    kMstpPreambleOctets + kMstpHeaderOctets + 1u + kMstpMaxData + kMstpCrcOctets;

// Segment rules from the RS-485 physical layer. They are topology limits, not
// table sizes: 32 nodes per segment, 1200 m of cable, and 1/8 unit-load
// transceivers. The limit is stated here so the prose and the code agree.
inline constexpr u16 kMstpSegmentMeters = 1200u;
inline constexpr u8 kMstpSegmentNodes = 32u;
inline constexpr u8 kMstpUnitLoadEighths = 8u;

enum class BacnetFrameType : u8 {
  token = 0,
  poll_for_master = 1,
  reply_to_poll_for_master = 2,
  test_request = 3,
  test_response = 4,
  data_expecting_reply = 5,
  data_not_expecting_reply = 6,
  reply_to_data_request = 7,
  encapsulated_npdu = 8,
};

inline constexpr std::array<u32, 4> kMstpBaudRates{9600u, 19200u, 38400u,
                                                    76800u};

[[nodiscard]] constexpr bool mstp_baud_supported(u32 baud) noexcept {
  for (const u32 rate : kMstpBaudRates) {
    if (rate == baud) {
      return true;
    }
  }
  return false;
}

// The frame in decoded form. `data_length` is the number of valid octets in
// `data`; the remaining capacity is deliberately left as zero so a frame that
// is copied or logged cannot leak stale bytes.
struct BacnetFrame {
  BacnetFrameType type{BacnetFrameType::token};
  u8 destination{0u};
  u8 source{0u};
  u16 data_length{0u};
  std::array<u8, kMstpMaxData> data{};
};

// MS/TP header CRC-8. The recurrence is the one in Annex G: initialise to
// 0xFF, feed each octet least-significant bit first, and transmit the ones
// complement. The CRC covers the five octets after the preamble and before
// the CRC itself.
[[nodiscard]] constexpr u8 mstp_header_crc(
    std::span<const u8> header) noexcept {
  u8 crc = 0xFFu;
  for (const u8 octet : header) {
    crc = static_cast<u8>(crc ^ octet);
    for (u8 bit = 0u; bit < 8u; ++bit) {
      if ((crc & 0x01u) != 0u) {
        crc = static_cast<u8>((crc >> 1u) ^ 0x81u);
      } else {
        crc = static_cast<u8>(crc >> 1u);
      }
    }
  }
  return static_cast<u8>(~crc);
}

// MS/TP data CRC-16. The reflected recurrence is the CCITT polynomial 0x1021
// with initial value 0xFFFF and a complemented result. The two result octets
// are transmitted low byte first.
[[nodiscard]] constexpr u16 mstp_data_crc(std::span<const u8> data) noexcept {
  u16 crc = 0xFFFFu;
  for (const u8 octet : data) {
    crc = static_cast<u16>(crc ^ octet);
    for (u8 bit = 0u; bit < 8u; ++bit) {
      if ((crc & 0x0001u) != 0u) {
        crc = static_cast<u16>((crc >> 1u) ^ 0x8408u);
      } else {
        crc = static_cast<u16>(crc >> 1u);
      }
    }
  }
  return static_cast<u16>(~crc);
}

// Timing constants from Addendum G. Tno_token is the silence that declares the
// token lost; Tslot is one poll slot; Treply_delay is the minimum turnaround
// before a reply; Treply_timeout is the maximum wait for that reply; and
// Tusage_timeout is the maximum time a master may hold the token before it
// must use it. Tpoll_for_master is the silence after which a master rebuilds
// the ring, Tno_token + Tslot * (Nmax_master + 1).
inline constexpr u32 kMstpNoTokenMs = 500u;
inline constexpr u32 kMstpSlotMs = 10u;
inline constexpr u32 kMstpReplyDelayMs = 250u;
inline constexpr u32 kMstpReplyTimeoutMs = 255u;
inline constexpr u32 kMstpUsageTimeoutMs = 20u;
inline constexpr u32 kMstpPollForMasterMs =
    kMstpNoTokenMs + kMstpSlotMs * (static_cast<u32>(kMstpMaxMaster) + 1u);
inline constexpr u8 kMstpNpoll = 50u;
inline constexpr u8 kMstpNretry = 1u;
inline constexpr u32 kMstpTurnaroundBits = 40u;
inline constexpr u32 kMstpFrameGapBits = 20u;

// Tframe_abort is the time after an error event before the receiver abandons
// the frame. It grows as the bit rate falls: 1 ms plus 60,000 bit periods.
[[nodiscard]] constexpr u32 mstp_frame_abort_ms(u32 baud) noexcept {
  if (baud == 0u) {
    return 0u;
  }
  return 1u + (60'000u / baud);
}

// A token-rotation budget. The token is eight octets on the wire (preamble,
// header, header CRC), and a data frame is eight octets of framing plus the
// data and its two CRC octets. Every octet carries ten bits: one start bit,
// eight data bits, and one stop bit. The reply delay is charged once per
// master, which is the worst case in which every master expects a reply.
struct BacnetTokenBudget {
  u32 baud{9600u};
  u8 masters{2u};
  u16 data_bytes{50u};

  [[nodiscard]] constexpr u32 frame_octets() const noexcept {
    if (data_bytes == 0u) {
      return static_cast<u32>(kMstpMinFrameOctets);
    }
    return static_cast<u32>(kMstpMinFrameOctets) +
           static_cast<u32>(data_bytes) + static_cast<u32>(kMstpCrcOctets);
  }

  [[nodiscard]] constexpr u64 rotation_us() const noexcept {
    if (baud == 0u || masters == 0u) {
      return 0u;
    }
    const u64 token_us =
        (static_cast<u64>(kMstpMinFrameOctets) * 10u * 1'000'000u) / baud;
    const u64 data_us =
        (static_cast<u64>(frame_octets()) * 10u * 1'000'000u) / baud;
    const u64 reply_us = static_cast<u64>(kMstpReplyDelayMs) * 1'000u;
    return (token_us + data_us + reply_us) * static_cast<u64>(masters);
  }

  [[nodiscard]] constexpr u64 rotation_ms() const noexcept {
    return rotation_us() / 1'000u;
  }
};

enum class BacnetMasterPhase : u8 {
  idle = 0,
  use_token = 1,
  wait_for_reply = 2,
  done_with_token = 3,
  pass_token = 4,
  no_token = 5,
  poll_for_master = 6,
};

// The stored token machine. Every transition is a named function, every timer
// is a deadline in milliseconds, and an invalid transition returns an error
// rather than leaving the phase in a state the caller did not ask for.
class BacnetTokenState {
 public:
  constexpr explicit BacnetTokenState(u8 own_mac = 0u) noexcept
      : phase_{BacnetMasterPhase::idle},
        own_mac_{static_cast<u8>(own_mac > kMstpMaxMaster ? 0u : own_mac)},
        next_mac_{static_cast<u8>(own_mac > kMstpMaxMaster ? 0u : own_mac)},
        poll_target_{static_cast<u8>(own_mac > kMstpMaxMaster ? 0u : own_mac)},
        replies_{0u},
        reply_timeouts_{0u},
        token_retries_{0u},
        tokens_since_poll_{0u},
        deadline_ms_{0u} {}

  [[nodiscard]] constexpr BacnetMasterPhase phase() const noexcept {
    return phase_;
  }

  [[nodiscard]] constexpr u8 own_mac() const noexcept { return own_mac_; }

  [[nodiscard]] constexpr u8 next_mac() const noexcept { return next_mac_; }

  [[nodiscard]] constexpr u8 poll_target() const noexcept {
    return poll_target_;
  }

  [[nodiscard]] constexpr u8 replies() const noexcept { return replies_; }

  [[nodiscard]] constexpr u8 reply_timeouts() const noexcept {
    return reply_timeouts_;
  }

  [[nodiscard]] constexpr u8 token_retries() const noexcept {
    return token_retries_;
  }

  [[nodiscard]] constexpr u16 tokens_since_poll() const noexcept {
    return tokens_since_poll_;
  }

  [[nodiscard]] constexpr u32 deadline_ms() const noexcept {
    return deadline_ms_;
  }

  [[nodiscard]] constexpr bool poll_due() const noexcept {
    return tokens_since_poll_ >= static_cast<u16>(kMstpNpoll);
  }

  // The delay before this master may poll, measured from the moment the token
  // was declared lost. The slot index is the station address, so two masters
  // that lose the token at the same instant do not poll in lockstep.
  [[nodiscard]] constexpr u32 poll_delay_ms() const noexcept {
    return kMstpNoTokenMs +
           kMstpSlotMs * static_cast<u32>(own_mac_);
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> start(
      u32 now_ms) noexcept {
    phase_ = BacnetMasterPhase::no_token;
    deadline_ms_ = now_ms + kMstpNoTokenMs;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> receive_token(
      u8 from, u32 now_ms) noexcept {
    if (from > kMstpMaxMaster) {
      return unexpected(FieldbusError::bad_length);
    }
    if (phase_ == BacnetMasterPhase::use_token ||
        phase_ == BacnetMasterPhase::wait_for_reply) {
      return unexpected(FieldbusError::token_lost);
    }
    phase_ = BacnetMasterPhase::use_token;
    deadline_ms_ = now_ms + kMstpUsageTimeoutMs;
    token_retries_ = 0u;
    if (tokens_since_poll_ < 0xFFFFu) {
      ++tokens_since_poll_;
    }
    return {};
  }

  // The master has finished its data frame. If a reply is expected it enters
  // Treply_timeout; otherwise it may pass the token immediately.
  [[nodiscard]] constexpr Expected<void, FieldbusError> use_complete(
      bool reply_expected, u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::use_token) {
      return unexpected(FieldbusError::token_lost);
    }
    if (reply_expected) {
      phase_ = BacnetMasterPhase::wait_for_reply;
      deadline_ms_ = now_ms + kMstpReplyTimeoutMs;
    } else {
      phase_ = BacnetMasterPhase::done_with_token;
      deadline_ms_ = now_ms;
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> reply_received(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::wait_for_reply) {
      return unexpected(FieldbusError::token_lost);
    }
    phase_ = BacnetMasterPhase::done_with_token;
    deadline_ms_ = now_ms;
    if (replies_ < 0xFFu) {
      ++replies_;
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> reply_timeout(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::wait_for_reply) {
      return unexpected(FieldbusError::timeout);
    }
    phase_ = BacnetMasterPhase::done_with_token;
    deadline_ms_ = now_ms;
    if (reply_timeouts_ < 0xFFu) {
      ++reply_timeouts_;
    }
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> pass_token(
      u8 next, u32 now_ms) noexcept {
    if (next > kMstpMaxMaster) {
      return unexpected(FieldbusError::bad_length);
    }
    if (phase_ != BacnetMasterPhase::use_token &&
        phase_ != BacnetMasterPhase::done_with_token) {
      return unexpected(FieldbusError::token_lost);
    }
    next_mac_ = next;
    phase_ = BacnetMasterPhase::pass_token;
    token_retries_ = 0u;
    deadline_ms_ = now_ms + kMstpNoTokenMs;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> token_seen(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::pass_token &&
        phase_ != BacnetMasterPhase::no_token) {
      return unexpected(FieldbusError::token_lost);
    }
    phase_ = BacnetMasterPhase::idle;
    deadline_ms_ = now_ms + kMstpNoTokenMs;
    return {};
  }

  // Silence handling. A token pass is retried Nretry times before the token is
  // declared lost. Entering no_token arms the longer Tpoll_for_master window;
  // the caller may then begin polling when the window expires.
  [[nodiscard]] constexpr Expected<void, FieldbusError> on_silence(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::pass_token &&
        phase_ != BacnetMasterPhase::idle &&
        phase_ != BacnetMasterPhase::no_token) {
      return unexpected(FieldbusError::timeout);
    }
    if (now_ms < deadline_ms_) {
      return unexpected(FieldbusError::timeout);
    }
    if (phase_ == BacnetMasterPhase::pass_token &&
        token_retries_ < kMstpNretry) {
      ++token_retries_;
      deadline_ms_ = now_ms + kMstpNoTokenMs;
      return {};
    }
    phase_ = BacnetMasterPhase::no_token;
    deadline_ms_ = now_ms + kMstpPollForMasterMs;
    return unexpected(FieldbusError::token_lost);
  }

  // A master in no_token may begin a Poll-For-Master cycle. The first target
  // is the successor of this station; each unanswered poll advances by one
  // address and waits one Tslot before the next.
  [[nodiscard]] constexpr Expected<void, FieldbusError> poll_for_master(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::no_token) {
      return unexpected(FieldbusError::token_lost);
    }
    if (now_ms < deadline_ms_) {
      return unexpected(FieldbusError::timeout);
    }
    phase_ = BacnetMasterPhase::poll_for_master;
    poll_target_ = static_cast<u8>((static_cast<u16>(own_mac_) + 1u) %
                                   (static_cast<u16>(kMstpMaxMaster) + 1u));
    deadline_ms_ = now_ms + kMstpSlotMs;
    return {};
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> poll_reply(
      u8 from, u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::poll_for_master ||
        from != poll_target_ || from > kMstpMaxMaster) {
      return unexpected(FieldbusError::token_lost);
    }
    next_mac_ = from;
    phase_ = BacnetMasterPhase::pass_token;
    deadline_ms_ = now_ms + kMstpNoTokenMs;
    return {};
  }

  // One poll slot elapsed with no Reply to Poll For Master. Advance the target;
  // when the search wraps to this station, no other master answered, so the
  // ring is marked lost and the long poll window is armed again.
  [[nodiscard]] constexpr Expected<void, FieldbusError> poll_timeout(
      u32 now_ms) noexcept {
    if (phase_ != BacnetMasterPhase::poll_for_master) {
      return unexpected(FieldbusError::timeout);
    }
    if (now_ms < deadline_ms_) {
      return unexpected(FieldbusError::timeout);
    }
    poll_target_ = static_cast<u8>((static_cast<u16>(poll_target_) + 1u) %
                                   (static_cast<u16>(kMstpMaxMaster) + 1u));
    if (poll_target_ == own_mac_) {
      phase_ = BacnetMasterPhase::no_token;
      deadline_ms_ = now_ms + kMstpPollForMasterMs;
      if (token_retries_ < 0xFFu) {
        ++token_retries_;
      }
      return unexpected(FieldbusError::token_lost);
    }
    deadline_ms_ = now_ms + kMstpSlotMs;
    return {};
  }

 private:
  BacnetMasterPhase phase_;
  u8 own_mac_;
  u8 next_mac_;
  u8 poll_target_;
  u8 replies_;
  u8 reply_timeouts_;
  u8 token_retries_;
  u16 tokens_since_poll_;
  u32 deadline_ms_;
};

// The master table and the encode/decode functions. The table is a fixed array
// of 128 flags, one for every legal master address; the duplicate check is the
// table lookup itself, so a second claimant at the same address cannot both be
// present.
class BacnetMstp {
 public:
  static constexpr usize kMaxMasters = 128u;
  static constexpr usize kMaxData = kMstpMaxData;

  constexpr explicit BacnetMstp(u8 own_mac = 0u) noexcept
      : token_{own_mac}, masters_{}, master_count_{1u} {
    masters_[token_.own_mac()] = true;
  }

  [[nodiscard]] constexpr const BacnetTokenState& token() const noexcept {
    return token_;
  }

  [[nodiscard]] constexpr BacnetTokenState& token() noexcept { return token_; }

  [[nodiscard]] constexpr u8 own_mac() const noexcept {
    return token_.own_mac();
  }

  [[nodiscard]] constexpr usize master_count() const noexcept {
    return master_count_;
  }

  [[nodiscard]] constexpr bool has_master(u8 mac) const noexcept {
    return mac <= kMstpMaxMaster && masters_[mac];
  }

  [[nodiscard]] constexpr Expected<void, FieldbusError> add_master(
      u8 mac) noexcept {
    if (mac > kMstpMaxMaster) {
      return unexpected(FieldbusError::bad_length);
    }
    if (masters_[mac]) {
      return unexpected(FieldbusError::duplicate_mac);
    }
    masters_[mac] = true;
    ++master_count_;
    return {};
  }

  // The successor of this station in the discovered ring. When no other master
  // exists the token returns to this station; the ring is then a single node.
  [[nodiscard]] constexpr u8 next_master() const noexcept {
    for (u16 offset = 1u; offset <= static_cast<u16>(kMstpMaxMaster);
         ++offset) {
      const u8 candidate = static_cast<u8>(
          (static_cast<u16>(own_mac()) + offset) %
          (static_cast<u16>(kMstpMaxMaster) + 1u));
      if (masters_[candidate]) {
        return candidate;
      }
    }
    return own_mac();
  }

  [[nodiscard]] constexpr Expected<u8, FieldbusError> pass_token(
      u32 now_ms) noexcept {
    const u8 next = next_master();
    const Expected<void, FieldbusError> result = token_.pass_token(next, now_ms);
    if (!result.has_value()) {
      return unexpected(result.error());
    }
    return next;
  }

  // The eight-octet minimum frame is preamble, five header octets, and the
  // header CRC. A data frame adds the data and a two-octet CRC. The output
  // buffer is caller-owned and must hold the whole frame.
  [[nodiscard]] static constexpr Expected<usize, FieldbusError> encode(
      const BacnetFrame& frame, std::span<u8> out) noexcept {
    if (frame.data_length > kMstpMaxData) {
      return unexpected(FieldbusError::bad_length);
    }
    const usize data_length = static_cast<usize>(frame.data_length);
    const usize total = kMstpMinFrameOctets + data_length +
                        (data_length > 0u ? kMstpCrcOctets : 0u);
    if (out.size() < total) {
      return unexpected(FieldbusError::bad_length);
    }
    out[0] = kMstpPreamble;
    out[1] = kMstpPreambleComplement;
    out[2] = static_cast<u8>(frame.type);
    out[3] = frame.destination;
    out[4] = frame.source;
    out[5] = static_cast<u8>((frame.data_length >> 8u) & 0x00FFu);
    out[6] = static_cast<u8>(frame.data_length & 0x00FFu);
    out[7] = mstp_header_crc(out.subspan(2u, kMstpHeaderOctets));
    for (usize index = 0u; index < data_length; ++index) {
      out[8u + index] = frame.data[index];
    }
    if (data_length > 0u) {
      const u16 crc =
          mstp_data_crc(std::span<const u8>(out.data() + 8u, data_length));
      out[8u + data_length] = static_cast<u8>(crc & 0x00FFu);
      out[9u + data_length] = static_cast<u8>((crc >> 8u) & 0x00FFu);
    }
    return total;
  }

  [[nodiscard]] static constexpr Expected<BacnetFrame, FieldbusError> decode(
      std::span<const u8> bytes) noexcept {
    if (bytes.size() < kMstpMinFrameOctets) {
      return unexpected(FieldbusError::bad_length);
    }
    if (bytes[0] != kMstpPreamble ||
        bytes[1] != kMstpPreambleComplement) {
      return unexpected(FieldbusError::bad_preamble);
    }
    const u16 data_length =
        static_cast<u16>(static_cast<u16>(bytes[5]) << 8u) |
        static_cast<u16>(bytes[6]);
    if (data_length > kMstpMaxData) {
      return unexpected(FieldbusError::bad_length);
    }
    const usize data_octets = static_cast<usize>(data_length);
    const usize total = kMstpMinFrameOctets + data_octets +
                        (data_octets > 0u ? kMstpCrcOctets : 0u);
    if (bytes.size() != total) {
      return unexpected(FieldbusError::bad_length);
    }
    if (mstp_header_crc(bytes.subspan(2u, kMstpHeaderOctets)) != bytes[7]) {
      return unexpected(FieldbusError::bad_header_crc);
    }
    if (data_octets > 0u) {
      const u16 expected =
          mstp_data_crc(bytes.subspan(8u, data_octets));
      const u16 received = static_cast<u16>(
          static_cast<u16>(bytes[8u + data_octets]) |
          static_cast<u16>(static_cast<u16>(bytes[9u + data_octets]) << 8u));
      if (expected != received) {
        return unexpected(FieldbusError::bad_data_crc);
      }
    }
    BacnetFrame frame{};
    frame.type = static_cast<BacnetFrameType>(bytes[2]);
    frame.destination = bytes[3];
    frame.source = bytes[4];
    frame.data_length = data_length;
    for (usize index = 0u; index < data_octets; ++index) {
      frame.data[index] = bytes[8u + index];
    }
    return frame;
  }

 private:
  BacnetTokenState token_;
  std::array<bool, kMaxMasters> masters_;
  usize master_count_;
};

// BACnet APDU tags. The first octet carries the tag number in bits 7..4, the
// class in bit 3, and the length/value/type field in bits 2..0. Values 0..4
// are lengths; 5 means an extended length octet follows; 6 is an opening tag;
// 7 is a closing tag. A tag number of 15 means one extended tag-number octet
// follows.
enum class ApduTagClass : u8 {
  application = 0,
  context = 1,
};

enum class ApduTagType : u8 {
  primitive = 0,
  opening = 1,
  closing = 2,
};

inline constexpr u8 kApduExtendedTagNumber = 15u;
inline constexpr u8 kApduExtendedLength = 5u;
inline constexpr u8 kApduOpeningTag = 6u;
inline constexpr u8 kApduClosingTag = 7u;
inline constexpr u8 kApduMaxTagNumber = 254u;
inline constexpr u8 kApduMaxValue = 32u;

struct ApduTag {
  u8 number{0u};
  ApduTagClass tag_class{ApduTagClass::context};
  ApduTagType type{ApduTagType::primitive};
  u8 length{0u};
  std::array<u8, kApduMaxValue> value{};

  // Returns the number of octets written. Opening and closing tags have no
  // value; a primitive tag with a length above four uses the extended-length
  // form, which carries one length octet because this type caps values at 32.
  [[nodiscard]] constexpr Expected<usize, FieldbusError> encode(
      std::span<u8> out) const noexcept {
    if (number > kApduMaxTagNumber) {
      return unexpected(FieldbusError::bad_tag);
    }
    if (type != ApduTagType::primitive && length != 0u) {
      return unexpected(FieldbusError::bad_tag);
    }
    if (length > kApduMaxValue) {
      return unexpected(FieldbusError::bad_tag);
    }
    usize cursor = 0u;
    const u8 number_octet =
        (number < kApduExtendedTagNumber)
            ? static_cast<u8>(static_cast<u8>(number << 4u) |
                              (tag_class == ApduTagClass::context ? 0x08u
                                                                  : 0x00u))
            : static_cast<u8>(0xF0u | (tag_class == ApduTagClass::context
                                           ? 0x08u
                                           : 0x00u));
    u8 lvt = 0u;
    if (type == ApduTagType::opening) {
      lvt = kApduOpeningTag;
    } else if (type == ApduTagType::closing) {
      lvt = kApduClosingTag;
    } else if (length <= 4u) {
      lvt = length;
    } else {
      lvt = kApduExtendedLength;
    }
    const usize header_octets =
        1u + (number >= kApduExtendedTagNumber ? 1u : 0u) +
        (lvt == kApduExtendedLength ? 1u : 0u);
    const usize value_octets =
        (type == ApduTagType::primitive) ? static_cast<usize>(length) : 0u;
    if (out.size() < header_octets + value_octets) {
      return unexpected(FieldbusError::bad_length);
    }
    out[cursor] = static_cast<u8>(number_octet | lvt);
    ++cursor;
    if (number >= kApduExtendedTagNumber) {
      out[cursor] = number;
      ++cursor;
    }
    if (lvt == kApduExtendedLength) {
      out[cursor] = length;
      ++cursor;
    }
    for (usize index = 0u; index < value_octets; ++index) {
      out[cursor] = value[index];
      ++cursor;
    }
    return cursor;
  }

  // Decodes one tag from the front of `bytes` and reports how many octets it
  // consumed. A primitive tag whose declared length exceeds the remaining
  // input is rejected, never silently truncated.
  [[nodiscard]] static constexpr Expected<usize, FieldbusError> decode(
      std::span<const u8> bytes, ApduTag& tag) noexcept {
    if (bytes.empty()) {
      return unexpected(FieldbusError::bad_tag);
    }
    usize cursor = 0u;
    const u8 first = bytes[cursor];
    u8 number = static_cast<u8>((first >> 4u) & 0x0Fu);
    ++cursor;
    if (number == kApduExtendedTagNumber) {
      if (bytes.size() <= cursor) {
        return unexpected(FieldbusError::bad_tag);
      }
      number = bytes[cursor];
      ++cursor;
      if (number == 0xFFu) {
        return unexpected(FieldbusError::bad_tag);
      }
    }
    const ApduTagClass tag_class =
        ((first & 0x08u) != 0u) ? ApduTagClass::context
                                : ApduTagClass::application;
    const u8 lvt = static_cast<u8>(first & 0x07u);
    ApduTagType type = ApduTagType::primitive;
    u8 length = 0u;
    if (lvt == kApduOpeningTag) {
      type = ApduTagType::opening;
    } else if (lvt == kApduClosingTag) {
      type = ApduTagType::closing;
    } else if (lvt <= 4u) {
      length = lvt;
    } else if (lvt == kApduExtendedLength) {
      if (bytes.size() <= cursor) {
        return unexpected(FieldbusError::bad_tag);
      }
      length = bytes[cursor];
      ++cursor;
      if (length >= 254u) {
        return unexpected(FieldbusError::bad_tag);
      }
    } else {
      return unexpected(FieldbusError::bad_tag);
    }
    const usize value_octets = static_cast<usize>(length);
    if (value_octets > kApduMaxValue) {
      return unexpected(FieldbusError::bad_length);
    }
    if (bytes.size() < cursor + value_octets) {
      return unexpected(FieldbusError::bad_length);
    }
    ApduTag result{};
    result.number = number;
    result.tag_class = tag_class;
    result.type = type;
    result.length = length;
    for (usize index = 0u; index < value_octets; ++index) {
      result.value[index] = bytes[cursor + index];
    }
    tag = result;
    return cursor + value_octets;
  }
};

// LonTalk's predictive p-persistent MAC. The backlog estimate is the number of
// nodes believed to be waiting. p is 256/(backlog+1) on a 0..256 scale, so a
// quiet channel always permits the first draw and a busy channel depresses it.
// Priorities 0..15 occupy the first sixteen slots; a losing draw falls into the
// sixty-four backoff slots above them. The LCG is the Numerical Recipes 32-bit
// generator, chosen because its state is one word and its sequence is easy to
// reproduce in a host test.
inline constexpr u8 kLonTalkPrioritySlots = 16u;
inline constexpr u8 kLonTalkBackoffSlots = 64u;
inline constexpr u8 kLonTalkMaxPriority = 15u;
inline constexpr u8 kLonTalkMaxBacklog = 63u;
inline constexpr u32 kLonTalkLcgMultiplier = 1'664'525u;
inline constexpr u32 kLonTalkLcgIncrement = 1'013'904'223u;
inline constexpr u16 kLonTalkSlotTimeUs = 128u;  // ten bit times at 78.125 kbit/s

class LonTalkCsma {
 public:
  constexpr explicit LonTalkCsma(u32 seed = 1u, u8 priority = 2u) noexcept
      : seed_{seed == 0u ? 1u : seed},
        priority_{priority > kLonTalkMaxPriority ? kLonTalkMaxPriority
                                                 : priority},
        backlog_{0u},
        attempts_{0u},
        collisions_{0u},
        last_slot_{priority_} {}

  [[nodiscard]] constexpr u32 seed() const noexcept { return seed_; }

  [[nodiscard]] constexpr u8 priority() const noexcept { return priority_; }

  [[nodiscard]] constexpr u8 backlog() const noexcept { return backlog_; }

  [[nodiscard]] constexpr u8 attempts() const noexcept { return attempts_; }

  [[nodiscard]] constexpr u8 collisions() const noexcept {
    return collisions_;
  }

  [[nodiscard]] constexpr u8 last_slot() const noexcept { return last_slot_; }

  [[nodiscard]] constexpr u16 probability_256() const noexcept {
    const u16 denominator = static_cast<u16>(backlog_) + 1u;
    return static_cast<u16>(256u / denominator);
  }

  // Draws the next contention slot. The first draw is compared with p; a win
  // selects this node's priority slot, a loss selects one of the backoff slots.
  [[nodiscard]] constexpr u8 next_slot() noexcept {
    const u16 p = probability_256();
    const u8 draw = draw_octet();
    if (static_cast<u16>(draw) < p) {
      last_slot_ = priority_;
    } else {
      last_slot_ = static_cast<u8>(
          kLonTalkPrioritySlots +
          static_cast<u8>(draw % kLonTalkBackoffSlots));
    }
    if (attempts_ < 0xFFu) {
      ++attempts_;
    }
    return last_slot_;
  }

  [[nodiscard]] constexpr u32 slot_delay_us(u8 slot) const noexcept {
    return static_cast<u32>(slot) * static_cast<u32>(kLonTalkSlotTimeUs);
  }

  // A collision means at least one other node chose the same slot. The backlog
  // rises, p falls, and the next draw is biased toward the backoff range.
  constexpr void on_collision() noexcept {
    if (backlog_ < kLonTalkMaxBacklog) {
      ++backlog_;
    }
    if (collisions_ < 0xFFu) {
      ++collisions_;
    }
  }

  constexpr void on_success() noexcept {
    if (backlog_ > 0u) {
      --backlog_;
    }
    attempts_ = 0u;
  }

  constexpr void reset(u32 seed) noexcept {
    seed_ = seed == 0u ? 1u : seed;
    backlog_ = 0u;
    attempts_ = 0u;
    collisions_ = 0u;
    last_slot_ = priority_;
  }

 private:
  [[nodiscard]] constexpr u8 draw_octet() noexcept {
    seed_ = seed_ * kLonTalkLcgMultiplier + kLonTalkLcgIncrement;
    return static_cast<u8>((seed_ >> 24u) & 0xFFu);
  }

  u32 seed_;
  u8 priority_;
  u8 backlog_;
  u8 attempts_;
  u8 collisions_;
  u8 last_slot_;
};

}  // namespace embedded::proto::fieldbus