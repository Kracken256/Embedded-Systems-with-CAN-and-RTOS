#pragma once
// ---------------------------------------------------------------------------
//  Chapter 15 — SAE J1939 stack.
//
//  Three mechanisms share one invariant: an application parameter group is
//  handled only when its complete payload is present.
//
//    * AddressClaimer — the 64-bit NAME contention state machine. A claim is
//      not a transmission; it is a 250 ms observation window that ends in
//      either the claimed address or the null address.
//    * TransportProtocol — the J1939-21 reassembler. TP.CM opens a session,
//      TP.DT carries sequence 1..255 with seven payload bytes each, and the
//      session is the only object that knows the payload is complete.
//    * J1939Stack — the dispatch gate. It refuses an application PGN while a
//      transport session for that source is open, so a partial frame can
//      never be decoded as a full parameter group.
//
//  DmMessage decodes DM1/DM2 with the PGN checked first: a message that is
//  not the expected parameter group is an error, not a reinterpretation.
//
//  Freestanding subset: no exception, no RTTI, no allocation, no virtual
//  dispatch. All storage is fixed capacity; every fallible operation returns
//  embedded::Expected and is [[nodiscard]].
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "proto/j1939_types.hpp"

namespace embedded::proto::j1939 {

// ---------------------------------------------------------------------------
//  Parameter group numbers used by this stack. The identifier decomposition
//  itself lives in proto/j1939.hpp; these are the values it produces.
// ---------------------------------------------------------------------------
inline constexpr u32 kAddressClaimedPgn = 0x00EE00u;  // PDU1, global
inline constexpr u32 kTpCmPgn = 0x00EC00u;            // transport protocol CM
inline constexpr u32 kTpDtPgn = 0x00EB00u;            // transport protocol DT
inline constexpr u32 kDm1Pgn = 0x00FECAu;             // active DTCs
inline constexpr u32 kDm2Pgn = 0x00FECBu;             // previously active DTCs
inline constexpr u32 kEec1Pgn = 0x00F004u;            // electronic engine control 1
inline constexpr u32 kSoftwareIdPgn = 0x00FEDAu;      // 17 bytes, always TP
inline constexpr u32 kVehicleIdPgn = 0x00FEECu;       // 17 bytes, always TP

// ---------------------------------------------------------------------------
//  NAME — the 64-bit unique identifier of a controller application.
//
//  Bit 63 is the arbitrary-address-capable flag: a NAME with the bit set may
//  claim a different address after losing contention. The remaining fields
//  (industry group, function, manufacturer, identity) are not decoded here;
//  only the unsigned comparison decides the contention, because a lower NAME
//  wins the address.
// ---------------------------------------------------------------------------
struct Name {
  u64 value{0};

  [[nodiscard]] constexpr bool arbitrary_capable() const noexcept {
    return (value & (u64{1} << 63u)) != u64{0};
  }
};

[[nodiscard]] constexpr bool operator<(Name lhs, Name rhs) noexcept {
  return lhs.value < rhs.value;
}

[[nodiscard]] constexpr bool operator==(Name lhs, Name rhs) noexcept {
  return lhs.value == rhs.value;
}

// ---------------------------------------------------------------------------
//  Address claiming (J1939-81).
//
//  A controller application waits 250 ms after power-up before transmitting
//  Address Claimed, then waits a second 250 ms window. If a lower NAME claims
//  the same address inside the window, the claim is lost: an arbitrary-
//  capable NAME moves to the next address and claims again, anything else
//  transmits Cannot Claim from the null address. The state machine never
//  transmits application data before it reaches ClaimState::claimed.
// ---------------------------------------------------------------------------
enum class ClaimState : u8 {
  idle,
  waiting,
  claiming,
  claimed,
  cannot_claim,
};

enum class ClaimAction : u8 {
  none,
  send_claim,
  send_cannot_claim,
  use_address,
};

enum class ClaimError : u8 {
  none,
  invalid_name,
  reserved_address,
  not_started,
  duplicate_name,
};

class AddressClaimer {
 public:
  static constexpr u16 kClaimDelayMs = 250;
  static constexpr u8 kMaxClaimAttempts = 253;

  constexpr AddressClaimer() noexcept = default;

  explicit constexpr AddressClaimer(Name name) noexcept : name_{name} {}

  // Start the claim from the preferred address. A zero NAME or the null or
  // global address is rejected; the caller receives the reason, not a
  // silently repaired claim.
  [[nodiscard]] constexpr Expected<ClaimAction, ClaimError> begin(
      u8 preferred) noexcept {
    if (name_.value == 0u) {
      return unexpected(ClaimError::invalid_name);
    }
    if (preferred == kNullAddress || preferred == kGlobalAddress) {
      return unexpected(ClaimError::reserved_address);
    }
    address_ = preferred;
    state_ = ClaimState::waiting;
    timer_ms_ = kClaimDelayMs;
    attempts_ = 0u;
    return ClaimAction::none;
  }

  // Advance the observation window. Expiry of the power-up window asks for
  // the Address Claimed frame; expiry of the contention window confirms the
  // address.
  [[nodiscard]] constexpr Expected<ClaimAction, ClaimError> tick(
      u16 elapsed_ms) noexcept {
    if (state_ == ClaimState::idle) {
      return unexpected(ClaimError::not_started);
    }
    if (state_ == ClaimState::waiting || state_ == ClaimState::claiming) {
      if (elapsed_ms >= timer_ms_) {
        if (state_ == ClaimState::waiting) {
          state_ = ClaimState::claiming;
          timer_ms_ = kClaimDelayMs;
          return ClaimAction::send_claim;
        }
        state_ = ClaimState::claimed;
        timer_ms_ = 0u;
        return ClaimAction::use_address;
      }
      timer_ms_ = static_cast<u16>(timer_ms_ - elapsed_ms);
    }
    return ClaimAction::none;
  }

  // A competing Address Claimed frame was observed. Only the address we are
  // claiming matters, and only a strictly lower NAME wins.
  [[nodiscard]] constexpr Expected<ClaimAction, ClaimError> on_claim(
      u8 source, Name contender) noexcept {
    if (state_ == ClaimState::idle) {
      return unexpected(ClaimError::not_started);
    }
    if (source != address_) {
      return ClaimAction::none;
    }
    if (contender.value == name_.value) {
      return unexpected(ClaimError::duplicate_name);
    }
    if (contender.value < name_.value) {
      return lose();
    }
    return ClaimAction::none;
  }

  [[nodiscard]] constexpr ClaimState state() const noexcept { return state_; }

  [[nodiscard]] constexpr u8 address() const noexcept { return address_; }

  [[nodiscard]] constexpr Name name() const noexcept { return name_; }

  [[nodiscard]] constexpr u16 timer_ms() const noexcept { return timer_ms_; }

 private:
  [[nodiscard]] constexpr ClaimAction lose() noexcept {
    if (name_.arbitrary_capable() && attempts_ < kMaxClaimAttempts) {
      attempts_ = static_cast<u8>(attempts_ + 1u);
      auto candidate =
          static_cast<u8>(static_cast<unsigned int>(address_) + 1u);
      if (candidate == kNullAddress || candidate == kGlobalAddress) {
        candidate = 0u;
      }
      address_ = candidate;
      state_ = ClaimState::claiming;
      timer_ms_ = kClaimDelayMs;
      return ClaimAction::send_claim;
    }
    state_ = ClaimState::cannot_claim;
    address_ = kNullAddress;
    timer_ms_ = 0u;
    return ClaimAction::send_cannot_claim;
  }

  Name name_{};
  u8 address_{kNullAddress};
  ClaimState state_{ClaimState::idle};
  u16 timer_ms_{0};
  u8 attempts_{0};
};

// ---------------------------------------------------------------------------
//  Transport protocol control bytes and supervision timers (J1939-21).
// ---------------------------------------------------------------------------
inline constexpr u8 kTpRts = 0x10u;
inline constexpr u8 kTpCts = 0x11u;
inline constexpr u8 kTpEoma = 0x13u;
inline constexpr u8 kTpBam = 0x20u;
inline constexpr u8 kTpAbort = 0xFFu;

inline constexpr u8 kTpDataBytes = 7u;
inline constexpr u16 kTpMaxPackets = 255u;
inline constexpr u16 kTpMaxSize = 1785u;  // kTpMaxPackets * kTpDataBytes
inline constexpr u16 kTpMinSize = 9u;     // one byte more than a frame

inline constexpr u16 kTpTimeoutT1Ms = 750u;  // gap between TP.DT frames
inline constexpr u16 kTpTimeoutT2Ms = 1250u; // CTS sent, no data arrived
inline constexpr u16 kTpTimeoutT3Ms = 1250u; // last TP.DT, no CTS or EOMA
inline constexpr u16 kTpTimeoutT4Ms = 1050u; // hold CTS, no follow-up CTS
inline constexpr u16 kTpResponseMs = 200u;   // Tr, response time
inline constexpr u16 kTpHoldMs = 500u;       // Th, holding time

// ---------------------------------------------------------------------------
//  Frames the receiver builds. Both transport PGNs are PDU1, so the
//  destination travels in the identifier's PS field and the transported PGN
//  sits little-endian in bytes 5..7 of the payload.
// ---------------------------------------------------------------------------
inline constexpr u8 kTransportPriority = 6u;

[[nodiscard]] constexpr u32 transport_id(Pgn pgn, u8 source,
                                         u8 destination) noexcept {
  return (static_cast<u32>(kTransportPriority) << 26u) |
         ((pgn.value & 0x0003'FFFFu) << 8u) |
         (static_cast<u32>(destination) << 8u) | static_cast<u32>(source);
}

[[nodiscard]] constexpr Packet make_cts(u8 source, u8 destination, u8 count,
                                        u8 next, Pgn pgn) noexcept {
  Packet frame{};
  frame.id = transport_id(Pgn{kTpCmPgn}, source, destination);
  frame.length = 8u;
  frame.data[0] = std::byte{kTpCts};
  frame.data[1] = std::byte{count};
  frame.data[2] = std::byte{next};
  frame.data[3] = std::byte{0xFF};
  frame.data[4] = std::byte{0xFF};
  frame.data[5] = std::byte{static_cast<u8>(pgn.value & 0xFFu)};
  frame.data[6] = std::byte{static_cast<u8>((pgn.value >> 8u) & 0xFFu)};
  frame.data[7] = std::byte{static_cast<u8>((pgn.value >> 16u) & 0xFFu)};
  return frame;
}

[[nodiscard]] constexpr Packet make_eoma(u8 source, u8 destination, u16 size,
                                         u8 total, Pgn pgn) noexcept {
  Packet frame{};
  frame.id = transport_id(Pgn{kTpCmPgn}, source, destination);
  frame.length = 8u;
  frame.data[0] = std::byte{kTpEoma};
  frame.data[1] = std::byte{static_cast<u8>(size & 0xFFu)};
  frame.data[2] = std::byte{static_cast<u8>((size >> 8u) & 0xFFu)};
  frame.data[3] = std::byte{total};
  frame.data[4] = std::byte{0xFF};
  frame.data[5] = std::byte{static_cast<u8>(pgn.value & 0xFFu)};
  frame.data[6] = std::byte{static_cast<u8>((pgn.value >> 8u) & 0xFFu)};
  frame.data[7] = std::byte{static_cast<u8>((pgn.value >> 16u) & 0xFFu)};
  return frame;
}

[[nodiscard]] constexpr Packet make_abort(u8 source, u8 destination, u8 reason,
                                          Pgn pgn) noexcept {
  Packet frame{};
  frame.id = transport_id(Pgn{kTpCmPgn}, source, destination);
  frame.length = 8u;
  frame.data[0] = std::byte{kTpAbort};
  frame.data[1] = std::byte{reason};
  frame.data[2] = std::byte{0xFF};
  frame.data[3] = std::byte{0xFF};
  frame.data[4] = std::byte{0xFF};
  frame.data[5] = std::byte{static_cast<u8>(pgn.value & 0xFFu)};
  frame.data[6] = std::byte{static_cast<u8>((pgn.value >> 8u) & 0xFFu)};
  frame.data[7] = std::byte{static_cast<u8>((pgn.value >> 16u) & 0xFFu)};
  return frame;
}

enum class TpEventKind : u8 {
  none,
  opened,
  flow_control,
  complete,
  aborted,
};

enum class TpError : u8 {
  none,
  not_transport,
  malformed,
  bad_size,
  table_full,
  duplicate_session,
  no_session,
  bad_sequence,
  unexpected_control,
};

struct TpEvent {
  TpEventKind kind{TpEventKind::none};
  Pgn pgn{};
  u8 source{0};
  u8 destination{0};
  u8 total_packets{0};
  u8 next_sequence{0};
  u16 length{0};
  const std::byte* data{nullptr};
};

// ---------------------------------------------------------------------------
//  TransportProtocol — a receive-only J1939-21 reassembler.
//
//  The connection table is fixed at kMaxConnections sessions, one per source
//  address; a session is created by BAM or RTS and destroyed by the final
//  TP.DT, by Connection Abort, or by a sequence fault. TP.DT payload bytes
//  start at index 1 because index 0 is the sequence number — the off-by-one
//  that produces plausible but wrong signal values when a decoder skips
//  reassembly.
// ---------------------------------------------------------------------------
class TransportProtocol {
 public:
  static constexpr usize kMaxConnections = 2;
  static constexpr u16 kMaxMessageSize = kTpMaxSize;

  constexpr TransportProtocol() noexcept = default;

  [[nodiscard]] constexpr Expected<TpEvent, TpError> on_frame(
      const Packet& frame) noexcept {
    const Pgn pgn = pgn_from_id(frame.id);
    if (pgn.value == kTpCmPgn) {
      return on_control(frame);
    }
    if (pgn.value == kTpDtPgn) {
      return on_data(frame);
    }
    return unexpected(TpError::not_transport);
  }

  [[nodiscard]] constexpr bool session_open(u8 source,
                                            u32 pgn_value) const noexcept {
    const Session* session = find_by_source(source);
    return session != nullptr && session->pgn.value == pgn_value;
  }

  [[nodiscard]] constexpr u8 active_sessions() const noexcept {
    u8 count = 0u;
    for (usize i = 0; i < kMaxConnections; ++i) {
      if (sessions_[i].active) {
        count = static_cast<u8>(count + 1u);
      }
    }
    return count;
  }

  // Supervise the gap between packets. A session that goes quiet for longer
  // than T1 still occupies a table slot another transfer needs, so expiry
  // destroys the session and reports it as an abort. One expiry is reported
  // per call; a caller that ticks faster than the timeout sees them all.
  [[nodiscard]] constexpr TpEvent on_tick(u16 elapsed_ms) noexcept {
    for (usize i = 0; i < kMaxConnections; ++i) {
      Session& session = sessions_[i];
      if (!session.active) {
        continue;
      }
      session.idle_ms = static_cast<u16>(session.idle_ms + elapsed_ms);
      if (session.idle_ms > kTpTimeoutT1Ms) {
        session.active = false;
        TpEvent event{};
        event.kind = TpEventKind::aborted;
        event.pgn = session.pgn;
        event.source = session.source;
        event.destination = session.destination;
        return event;
      }
    }
    return TpEvent{};
  }

 private:
  struct Session {
    bool active{false};
    Pgn pgn{};
    u8 source{0};
    u8 destination{0};
    u16 size{0};
    u8 total_packets{0};
    u8 next_packet{1};
    u16 received{0};
    u16 idle_ms{0};
    std::array<std::byte, kTpMaxSize> data{};
  };

  [[nodiscard]] static constexpr u8 byte_at(const Packet& frame,
                                            usize index) noexcept {
    return std::to_integer<u8>(frame.data[index]);
  }

  [[nodiscard]] static constexpr u16 le16(u8 low, u8 high) noexcept {
    return static_cast<u16>(static_cast<u16>(low) |
                            static_cast<u16>(static_cast<u16>(high) << 8u));
  }

  [[nodiscard]] static constexpr u32 le24(u8 b0, u8 b1, u8 b2) noexcept {
    return static_cast<u32>(b0) | (static_cast<u32>(b1) << 8u) |
           (static_cast<u32>(b2) << 16u);
  }

  [[nodiscard]] constexpr Session* find_by_source_mut(u8 source) noexcept {
    for (usize i = 0; i < kMaxConnections; ++i) {
      if (sessions_[i].active && sessions_[i].source == source) {
        return &sessions_[i];
      }
    }
    return nullptr;
  }

  [[nodiscard]] constexpr const Session* find_by_source(
      u8 source) const noexcept {
    for (usize i = 0; i < kMaxConnections; ++i) {
      if (sessions_[i].active && sessions_[i].source == source) {
        return &sessions_[i];
      }
    }
    return nullptr;
  }

  [[nodiscard]] constexpr Session* find_free() noexcept {
    for (usize i = 0; i < kMaxConnections; ++i) {
      if (!sessions_[i].active) {
        return &sessions_[i];
      }
    }
    return nullptr;
  }

  [[nodiscard]] constexpr TpError open_session(u8 source, u8 destination,
                                               Pgn pgn, u16 size,
                                               u8 total) noexcept {
    if (pgn.value == 0u) {
      return TpError::malformed;
    }
    if (size < kTpMinSize || size > kTpMaxSize) {
      return TpError::bad_size;
    }
    const auto expected = static_cast<u16>(
        (static_cast<u32>(size) + static_cast<u32>(kTpDataBytes) - 1u) /
        static_cast<u32>(kTpDataBytes));
    if (total == 0u || static_cast<u16>(total) != expected) {
      return TpError::bad_size;
    }
    Session* session = find_by_source_mut(source);
    if (session != nullptr) {
      if (session->pgn.value != pgn.value) {
        return TpError::duplicate_session;
      }
    } else {
      session = find_free();
      if (session == nullptr) {
        return TpError::table_full;
      }
    }
    session->active = true;
    session->pgn = pgn;
    session->source = source;
    session->destination = destination;
    session->size = size;
    session->total_packets = total;
    session->next_packet = 1u;
    session->received = 0u;
    session->idle_ms = 0u;
    for (usize i = 0; i < static_cast<usize>(kTpMaxSize); ++i) {
      session->data[i] = std::byte{0};
    }
    return TpError::none;
  }

  [[nodiscard]] constexpr Expected<TpEvent, TpError> on_control(
      const Packet& frame) noexcept {
    if (frame.length != 8u) {
      return unexpected(TpError::malformed);
    }
    const u8 control = byte_at(frame, 0u);
    const u8 source = source_address(frame.id);
    const u8 destination = destination_address(frame.id);
    if (control == kTpBam || control == kTpRts) {
      const u16 size = le16(byte_at(frame, 1u), byte_at(frame, 2u));
      const u8 total = byte_at(frame, 3u);
      const u32 transported =
          le24(byte_at(frame, 5u), byte_at(frame, 6u), byte_at(frame, 7u));
      const TpError opened =
          open_session(source, destination, Pgn{transported}, size, total);
      if (opened != TpError::none) {
        return unexpected(opened);
      }
      TpEvent event{};
      event.pgn = Pgn{transported};
      event.source = source;
      event.destination = destination;
      event.total_packets = total;
      if (control == kTpBam) {
        event.kind = TpEventKind::opened;
      } else {
        event.kind = TpEventKind::flow_control;
        event.next_sequence = 1u;
      }
      return event;
    }
    if (control == kTpAbort) {
      Session* session = find_by_source_mut(source);
      if (session == nullptr) {
        return unexpected(TpError::no_session);
      }
      const u32 transported =
          le24(byte_at(frame, 5u), byte_at(frame, 6u), byte_at(frame, 7u));
      if (transported != 0u && session->pgn.value != transported) {
        return unexpected(TpError::no_session);
      }
      session->active = false;
      TpEvent event{};
      event.kind = TpEventKind::aborted;
      event.pgn = session->pgn;
      event.source = session->source;
      event.destination = session->destination;
      return event;
    }
    return unexpected(TpError::unexpected_control);
  }

  [[nodiscard]] constexpr Expected<TpEvent, TpError> on_data(
      const Packet& frame) noexcept {
    if (frame.length != 8u) {
      return unexpected(TpError::malformed);
    }
    const u8 source = source_address(frame.id);
    Session* session = find_by_source_mut(source);
    if (session == nullptr) {
      return unexpected(TpError::no_session);
    }
    const u8 sequence = byte_at(frame, 0u);
    if (sequence != session->next_packet) {
      session->active = false;
      return unexpected(TpError::bad_sequence);
    }
    const u16 offset = static_cast<u16>(
        (static_cast<u32>(sequence) - 1u) * static_cast<u32>(kTpDataBytes));
    const u16 remaining = static_cast<u16>(session->size - offset);
    const u16 count = (remaining < kTpDataBytes) ? remaining : kTpDataBytes;
    for (u16 i = 0u; i < count; ++i) {
      session->data[static_cast<usize>(offset) + static_cast<usize>(i)] =
          frame.data[static_cast<usize>(i) + 1u];
    }
    session->received = static_cast<u16>(session->received + count);
    session->idle_ms = 0u;
    session->next_packet =
        static_cast<u8>(static_cast<unsigned int>(sequence) + 1u);
    TpEvent event{};
    event.pgn = session->pgn;
    event.source = session->source;
    event.destination = session->destination;
    event.total_packets = session->total_packets;
    event.next_sequence = session->next_packet;
    event.length = session->size;
    event.data = session->data.data();
    if (session->received >= session->size) {
      session->active = false;
      event.kind = TpEventKind::complete;
    }
    return event;
  }

  std::array<Session, kMaxConnections> sessions_{};
};

// ---------------------------------------------------------------------------
//  Message and Delivery — the interface between the transport layer and the
//  application layer. The span points into the stack's own storage — the
//  copy of a single frame, or the session buffer of a reassembled transfer —
//  and stays valid until the next call on the same object.
// ---------------------------------------------------------------------------
struct Message {
  Pgn pgn{};
  u8 source{0};
  u8 destination{0};
  std::span<const std::byte> data{};
};

struct Delivery {
  bool delivered{false};
  Message message{};
};

enum class StackError : u8 {
  none,
  transport,
  premature_dispatch,
};

// ---------------------------------------------------------------------------
//  J1939Stack — the dispatch gate.
//
//  A transport frame opens or advances a session and never produces an
//  application message itself. A single-frame application PGN is delivered
//  immediately unless (a) a session for the same source and PGN is open, or
//  (b) the PGN is fixed-length multi-packet by definition. Either case
//  returns premature_dispatch, which is the defect the chapter diagnoses.
// ---------------------------------------------------------------------------
class J1939Stack {
 public:
  constexpr J1939Stack() noexcept = default;

  [[nodiscard]] constexpr Expected<Delivery, StackError> on_frame(
      const Packet& frame) noexcept {
    const Pgn pgn = pgn_from_id(frame.id);
    const u8 source = source_address(frame.id);
    if (pgn.value == kTpCmPgn || pgn.value == kTpDtPgn) {
      const auto event = transport_.on_frame(frame);
      if (!event.has_value()) {
        return unexpected(StackError::transport);
      }
      if (event.value().kind != TpEventKind::complete) {
        return Delivery{false, Message{}};
      }
      const Message message{
          event.value().pgn, event.value().source, event.value().destination,
          std::span<const std::byte>(event.value().data, event.value().length)};
      return Delivery{true, message};
    }
    if (transport_.session_open(source, pgn.value)) {
      return unexpected(StackError::premature_dispatch);
    }
    if (requires_transport(pgn)) {
      return unexpected(StackError::premature_dispatch);
    }
    // Copy before dispatching: the span a caller receives must not depend on
    // the storage of the frame that produced it.
    const u8 length =
        (frame.length < static_cast<u8>(8u)) ? frame.length : static_cast<u8>(8u);
    for (usize i = 0; i < static_cast<usize>(length); ++i) {
      single_frame_[i] = frame.data[i];
    }
    const Message message{
        pgn, source, destination_address(frame.id),
        std::span<const std::byte>(single_frame_.data(),
                                   static_cast<usize>(length))};
    return Delivery{true, message};
  }

  // The application-layer entry used by callers that hold a payload instead
  // of a frame. It applies the same gate: while a transport session for the
  // source is open, no partial payload may be dispatched.
  [[nodiscard]] constexpr Expected<Message, StackError> dispatch(
      Pgn pgn, u8 source, u8 destination,
      std::span<const std::byte> payload) noexcept {
    if (transport_.session_open(source, pgn.value)) {
      return unexpected(StackError::premature_dispatch);
    }
    return Message{pgn, source, destination, payload};
  }

  // Parameter groups defined as longer than one frame. A single frame that
  // carries one of these is incomplete by definition.
  [[nodiscard]] static constexpr bool requires_transport(Pgn pgn) noexcept {
    return pgn.value == kSoftwareIdPgn || pgn.value == kVehicleIdPgn;
  }

  [[nodiscard]] constexpr const TransportProtocol& transport() const noexcept {
    return transport_;
  }

  [[nodiscard]] constexpr TpEvent on_tick(u16 elapsed_ms) noexcept {
    return transport_.on_tick(elapsed_ms);
  }

 private:
  std::array<std::byte, 8> single_frame_{};
  TransportProtocol transport_{};
};

// ---------------------------------------------------------------------------
//  SPN scaling. Engineering value = raw * resolution + offset, carried in
//  integer milli-units so no floating point is needed in the interrupt path.
//  Engine speed (SPN 190, EEC1) has a 0.125 rpm/bit resolution; a 1 rpm
//  resolution is 1000 milli-units per bit. The multiplication happens before
//  any division, so the result keeps its thousandths.
// ---------------------------------------------------------------------------
struct SpnScale {
  u32 resolution_milli{0};  // engineering units x 1000 per bit
  i32 offset_milli{0};      // engineering units x 1000
};

inline constexpr SpnScale kEngineSpeedScale{125u, 0};

[[nodiscard]] constexpr i64 scale_spn(u32 raw, SpnScale scale) noexcept {
  return static_cast<i64>(raw) * static_cast<i64>(scale.resolution_milli) +
         static_cast<i64>(scale.offset_milli);
}

// ---------------------------------------------------------------------------
//  DmMessage — DM1/DM2 diagnostics with the PGN checked first.
//
//  The payload starts with two lamp bytes, then up to kMaxFaults four-byte
//  trouble codes: 19-bit SPN, 5-bit FMI, 1-bit conversion method, 7-bit
//  occurrence count, least significant byte first. A decode against a
//  different PGN fails with wrong_pgn instead of reading shifted fields.
// ---------------------------------------------------------------------------
struct DiagnosticTroubleCode {
  u32 spn{0};
  u8 fmi{0};
  u8 occurrence_count{0};
  bool conversion_method{false};
};

enum class DmError : u8 {
  none,
  wrong_pgn,
  bad_length,
  too_many_faults,
};

class DmMessage {
 public:
  static constexpr usize kMaxFaults = 4;
  static constexpr usize kHeaderBytes = 2;

  u8 lamp_status{0};
  u8 flash_status{0};
  std::array<DiagnosticTroubleCode, kMaxFaults> faults{};
  u8 fault_count{0};

  [[nodiscard]] static constexpr Expected<DmMessage, DmError> decode(
      Pgn expected, const Message& message) noexcept {
    if (message.pgn.value != expected.value) {
      return unexpected(DmError::wrong_pgn);
    }
    if (message.data.size() < kHeaderBytes) {
      return unexpected(DmError::bad_length);
    }
    // A single-frame DM1 is eight bytes: two lamp bytes, one four-byte code,
    // and two pad bytes, so the trailing remainder below four is not an error.
    const usize count = (message.data.size() - kHeaderBytes) / 4u;
    if (count > kMaxFaults) {
      return unexpected(DmError::too_many_faults);
    }
    DmMessage out{};
    out.lamp_status = std::to_integer<u8>(message.data[0]);
    out.flash_status = std::to_integer<u8>(message.data[1]);
    out.fault_count = static_cast<u8>(count);
    for (usize i = 0; i < count; ++i) {
      const usize base = kHeaderBytes + i * 4u;
      const u8 b0 = std::to_integer<u8>(message.data[base]);
      const u8 b1 = std::to_integer<u8>(message.data[base + 1u]);
      const u8 b2 = std::to_integer<u8>(message.data[base + 2u]);
      const u8 b3 = std::to_integer<u8>(message.data[base + 3u]);
      DiagnosticTroubleCode dtc{};
      dtc.spn = static_cast<u32>(b0) | (static_cast<u32>(b1) << 8u) |
                (static_cast<u32>(static_cast<u8>((b2 >> 5u) & 0x07u))
                 << 16u);
      dtc.fmi = static_cast<u8>(b2 & 0x1Fu);
      dtc.occurrence_count = static_cast<u8>(b3 & 0x7Fu);
      dtc.conversion_method = (b3 & 0x80u) != 0u;
      out.faults[i] = dtc;
    }
    return out;
  }
};

}  // namespace embedded::proto::j1939
