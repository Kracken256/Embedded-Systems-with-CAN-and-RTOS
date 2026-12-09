// ---------------------------------------------------------------------------
//  test_ch15.cpp — executable form of the Chapter 15 invariants.
//
//  The chapter claims six things a reader can break:
//    1. The 29-bit identifier decomposes into priority, data page, PDU
//       format, PDU specific, and source address; the PGN is a function of
//       the PDU format, and only PDU2 folds PS into the PGN.
//    2. Address claiming is a contention resolved by the NAME: a lower NAME
//       wins, the loser stops transmitting, and only an arbitrary-capable
//       NAME may try the next address.
//    3. An application PGN is delivered only when its whole payload is
//       present. A transport session gates dispatch, and an out-of-order
//       TP.DT destroys the session instead of patching around the hole.
//    4. The connection table is fixed: it refuses a third session, frees a
//       slot on abort, and recovers a slot from a stalled transfer through
//       the T1 supervision timer.
//    5. DM1/DM2 decode the PGN before any field, and the DTC layout keeps
//       the 19-bit SPN, 5-bit FMI, conversion method, and occurrence count.
//    6. SPN scaling multiplies before it divides, so the milli-unit
//       resolution survives; the one-byte shift of an unreassembled TP.DT
//       frame produces a different, plausible engine speed.
//
//  Every check is a mutation detector: removing the dispatch gate, the
//  sequence comparison, the NAME comparison, or the resolution factor makes
//  the test fail rather than merely execute differently.
// ---------------------------------------------------------------------------

#include "proto/ch15_j1939_stack.hpp"

#include "test_support.hpp"

namespace {

using embedded::i64;
using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::u64;
using embedded::usize;
using embedded::proto::j1939::AddressClaimer;
using embedded::proto::j1939::ClaimAction;
using embedded::proto::j1939::ClaimError;
using embedded::proto::j1939::ClaimState;
using embedded::proto::j1939::DmError;
using embedded::proto::j1939::DmMessage;
using embedded::proto::j1939::J1939Stack;
using embedded::proto::j1939::Message;
using embedded::proto::j1939::Name;
using embedded::proto::j1939::Packet;
using embedded::proto::j1939::Pgn;
using embedded::proto::j1939::SpnScale;
using embedded::proto::j1939::StackError;
using embedded::proto::j1939::TransportProtocol;
using embedded::proto::j1939::TpError;
using embedded::proto::j1939::TpEventKind;
using embedded::proto::j1939::destination_address;
using embedded::proto::j1939::kDm1Pgn;
using embedded::proto::j1939::kDm2Pgn;
using embedded::proto::j1939::kEec1Pgn;
using embedded::proto::j1939::kEngineSpeedScale;
using embedded::proto::j1939::kGlobalAddress;
using embedded::proto::j1939::kNullAddress;
using embedded::proto::j1939::kSoftwareIdPgn;
using embedded::proto::j1939::kTpAbort;
using embedded::proto::j1939::kTpBam;
using embedded::proto::j1939::kTpCmPgn;
using embedded::proto::j1939::kTpCts;
using embedded::proto::j1939::kTpDataBytes;
using embedded::proto::j1939::kTpDtPgn;
using embedded::proto::j1939::kTpEoma;
using embedded::proto::j1939::kTpMaxPackets;
using embedded::proto::j1939::kTpMaxSize;
using embedded::proto::j1939::kTpRts;
using embedded::proto::j1939::kTpTimeoutT1Ms;
using embedded::proto::j1939::make_abort;
using embedded::proto::j1939::make_cts;
using embedded::proto::j1939::make_eoma;
using embedded::proto::j1939::pgn_from_id;
using embedded::proto::j1939::scale_spn;
using embedded::proto::j1939::source_address;

// The identifier a PDU1 frame needs: PS carries the destination. A PDU2
// frame has no destination field, so passing one changes the PGN; refuse it.
constexpr u32 make_id(u8 priority, u32 pgn, u8 source, u8 destination) noexcept {
  const u8 pf = static_cast<u8>((pgn >> 8u) & 0xFFu);
  u32 id = (static_cast<u32>(priority) << 26u) |
           ((pgn & 0x0003'FFFFu) << 8u) | static_cast<u32>(source);
  if (pf < static_cast<u8>(240u)) {
    id |= static_cast<u32>(destination) << 8u;
  }
  return id;
}

Packet make_frame(u32 id, const u8 (&bytes)[8], u8 length = 8u) noexcept {
  Packet frame{};
  frame.id = id;
  frame.length = length;
  for (usize i = 0u; i < static_cast<usize>(length); ++i) {
    frame.data[i] = std::byte{bytes[i]};
  }
  return frame;
}

Packet tp_cm(u8 control, u8 source, u8 destination, u16 size, u8 total,
             u32 pgn) noexcept {
  Packet frame{};
  frame.id = make_id(6u, kTpCmPgn, source, destination);
  frame.length = 8u;
  frame.data[0] = std::byte{control};
  frame.data[1] = std::byte{static_cast<u8>(size & 0xFFu)};
  frame.data[2] = std::byte{static_cast<u8>((size >> 8u) & 0xFFu)};
  frame.data[3] = std::byte{total};
  frame.data[4] = std::byte{0xFF};
  frame.data[5] = std::byte{static_cast<u8>(pgn & 0xFFu)};
  frame.data[6] = std::byte{static_cast<u8>((pgn >> 8u) & 0xFFu)};
  frame.data[7] = std::byte{static_cast<u8>((pgn >> 16u) & 0xFFu)};
  return frame;
}

Packet tp_dt(u8 source, u8 destination, u8 sequence,
             const u8* payload7) noexcept {
  Packet frame{};
  frame.id = make_id(6u, kTpDtPgn, source, destination);
  frame.length = 8u;
  frame.data[0] = std::byte{sequence};
  for (usize i = 0u; i < 7u; ++i) {
    frame.data[i + 1u] = std::byte{payload7[i]};
  }
  return frame;
}

void check_identifier_decode() {
  // Address Claimed: PDU1, global destination in PS.
  constexpr u32 kAddressClaimId = 0x18EE'FF03u;
  CHECK(pgn_from_id(kAddressClaimId).value == 0x00EE00u);
  CHECK(source_address(kAddressClaimId) == 0x03u);
  CHECK(destination_address(kAddressClaimId) == kGlobalAddress);

  // TP.CM to a specific tool: PS is the destination, not part of the PGN.
  constexpr u32 kTpCmId = 0x18EC'6103u;
  CHECK(pgn_from_id(kTpCmId).value == kTpCmPgn);
  CHECK(destination_address(kTpCmId) == 0x61u);

  // EEC1: PDU2, PS belongs to the PGN, destination is the global address.
  constexpr u32 kEec1Id = 0x18F0'0403u;
  CHECK(pgn_from_id(kEec1Id).value == kEec1Pgn);
  CHECK(destination_address(kEec1Id) == kGlobalAddress);

  // The PGN ignores the priority field.
  CHECK(pgn_from_id(0x0CF0'0403u).value == kEec1Pgn);

  // The helper round-trips the PDU1/PDU2 rule.
  CHECK(pgn_from_id(make_id(6u, kEec1Pgn, 0x03u, kGlobalAddress)).value ==
        kEec1Pgn);
  CHECK(pgn_from_id(make_id(6u, kTpCmPgn, 0x03u, 0x61u)).value == kTpCmPgn);
}

void check_address_claim() {
  constexpr Name kFixed{0x0000'0000'0000'0200u};
  constexpr Name kEngine{0x0000'0000'0000'0100u};  // lower value, wins
  constexpr Name kTool{0x0000'0000'0000'0300u};    // higher value, loses

  AddressClaimer claimer{kFixed};
  CHECK(claimer.state() == ClaimState::idle);
  CHECK(claimer.begin(0x80u).has_value());
  CHECK(claimer.state() == ClaimState::waiting);
  CHECK(claimer.timer_ms() == AddressClaimer::kClaimDelayMs);
  CHECK(claimer.tick(249u).value() == ClaimAction::none);
  CHECK(claimer.tick(1u).value() == ClaimAction::send_claim);
  CHECK(claimer.state() == ClaimState::claiming);
  CHECK(claimer.tick(250u).value() == ClaimAction::use_address);
  CHECK(claimer.state() == ClaimState::claimed);
  CHECK(claimer.address() == 0x80u);

  // Another address is not our contention; a higher NAME loses to us.
  CHECK(claimer.on_claim(0x81u, kEngine).value() == ClaimAction::none);
  CHECK(claimer.on_claim(0x80u, kTool).value() == ClaimAction::none);
  CHECK(claimer.state() == ClaimState::claimed);

  // A fixed NAME that loses contention stops at the null address.
  AddressClaimer fixed{kFixed};
  CHECK(fixed.begin(0x80u).has_value());
  CHECK(fixed.tick(250u).value() == ClaimAction::send_claim);
  CHECK(fixed.on_claim(0x80u, kEngine).value() ==
        ClaimAction::send_cannot_claim);
  CHECK(fixed.state() == ClaimState::cannot_claim);
  CHECK(fixed.address() == kNullAddress);

  // The failure mode the chapter removes: a loser that keeps transmitting.
  CHECK(fixed.tick(1000u).value() == ClaimAction::none);
  CHECK(fixed.on_claim(0x80u, kEngine).value() == ClaimAction::none);

  // An arbitrary-capable NAME moves to the next address and claims again.
  constexpr Name kArbitrary{0x8000'0000'0000'0400u};
  AddressClaimer mover{kArbitrary};
  CHECK(mover.begin(0x80u).has_value());
  CHECK(mover.tick(250u).value() == ClaimAction::send_claim);
  CHECK(mover.on_claim(0x80u, kEngine).value() == ClaimAction::send_claim);
  CHECK(mover.state() == ClaimState::claiming);
  CHECK(mover.address() == 0x81u);
  CHECK(mover.tick(250u).value() == ClaimAction::use_address);
  CHECK(mover.state() == ClaimState::claimed);

  // The same NAME seen from another node is a configuration fault.
  AddressClaimer twin{kFixed};
  CHECK(twin.begin(0x80u).has_value());
  const auto duplicate = twin.on_claim(0x80u, kFixed);
  CHECK(!duplicate.has_value());
  if (!duplicate.has_value()) {
    CHECK(duplicate.error() == ClaimError::duplicate_name);
  }

  // Illegal claims are refused with a reason, never silently repaired.
  AddressClaimer unnamed{Name{0u}};
  const auto no_name = unnamed.begin(0x80u);
  CHECK(!no_name.has_value());
  if (!no_name.has_value()) {
    CHECK(no_name.error() == ClaimError::invalid_name);
  }
  AddressClaimer late{kFixed};
  const auto not_started = late.tick(1u);
  CHECK(!not_started.has_value());
  if (!not_started.has_value()) {
    CHECK(not_started.error() == ClaimError::not_started);
  }
  const auto reserved = late.begin(kNullAddress);
  CHECK(!reserved.has_value());
  if (!reserved.has_value()) {
    CHECK(reserved.error() == ClaimError::reserved_address);
  }
}

void check_transport_reassembly() {
  TransportProtocol tp;

  constexpr u16 kSoftwareIdSize = 17u;
  const u8 page0[7] = {0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x46u, 0x47u};
  const u8 page1[7] = {0x48u, 0x49u, 0x4Au, 0x4Bu, 0x4Cu, 0x4Du, 0x4Eu};
  const u8 page2[7] = {0x4Fu, 0x50u, 0x51u, 0xFFu, 0xFFu, 0xFFu, 0xFFu};

  // BAM opens the session; the event is not an application message.
  const Packet bam =
      tp_cm(kTpBam, 0x03u, kGlobalAddress, kSoftwareIdSize, 3u, kSoftwareIdPgn);
  const auto opened = tp.on_frame(bam);
  CHECK(opened.has_value());
  CHECK(opened.value().kind == TpEventKind::opened);
  CHECK(tp.active_sessions() == 1u);
  CHECK(tp.session_open(0x03u, kSoftwareIdPgn));

  const auto first = tp.on_frame(tp_dt(0x03u, kGlobalAddress, 1u, page0));
  CHECK(first.has_value());
  CHECK(first.value().kind == TpEventKind::none);
  CHECK(first.value().next_sequence == 2u);

  // An out-of-order packet is not patched over: the session is destroyed.
  const auto jumped = tp.on_frame(tp_dt(0x03u, kGlobalAddress, 3u, page2));
  CHECK(!jumped.has_value());
  if (!jumped.has_value()) {
    CHECK(jumped.error() == TpError::bad_sequence);
  }
  CHECK(tp.active_sessions() == 0u);
  const auto orphan = tp.on_frame(tp_dt(0x03u, kGlobalAddress, 2u, page1));
  CHECK(!orphan.has_value());
  if (!orphan.has_value()) {
    CHECK(orphan.error() == TpError::no_session);
  }

  // A clean run completes exactly once, on the last packet.
  CHECK(tp.on_frame(bam).has_value());
  CHECK(tp.on_frame(tp_dt(0x03u, kGlobalAddress, 1u, page0)).value().kind ==
        TpEventKind::none);
  CHECK(tp.on_frame(tp_dt(0x03u, kGlobalAddress, 2u, page1)).value().kind ==
        TpEventKind::none);
  const auto complete = tp.on_frame(tp_dt(0x03u, kGlobalAddress, 3u, page2));
  CHECK(complete.has_value());
  CHECK(complete.value().kind == TpEventKind::complete);
  CHECK(complete.value().length == kSoftwareIdSize);
  CHECK(tp.active_sessions() == 0u);
  CHECK(complete.value().data != nullptr);
  if (complete.has_value() && complete.value().data != nullptr) {
    const std::byte* data = complete.value().data;
    CHECK(std::to_integer<u8>(data[0]) == 0x41u);
    CHECK(std::to_integer<u8>(data[6]) == 0x47u);
    CHECK(std::to_integer<u8>(data[7]) == 0x48u);
    CHECK(std::to_integer<u8>(data[16]) == 0x51u);
  }

  // An RTS opens a point-to-point session and asks for a CTS response.
  TransportProtocol cmdt;
  const auto request =
      cmdt.on_frame(tp_cm(kTpRts, 0x61u, 0x03u, 17u, 3u, kSoftwareIdPgn));
  CHECK(request.has_value());
  CHECK(request.value().kind == TpEventKind::flow_control);
  CHECK(request.value().next_sequence == 1u);
  const Packet cts =
      make_cts(0x03u, 0x61u, 2u, request.value().next_sequence,
               Pgn{kSoftwareIdPgn});
  CHECK(std::to_integer<u8>(cts.data[0]) == kTpCts);
  CHECK(cmdt.session_open(0x61u, kSoftwareIdPgn));

  // The table is fixed: a third source cannot open a session.
  TransportProtocol table;
  CHECK(table
            .on_frame(tp_cm(kTpBam, 0x10u, kGlobalAddress, 9u, 2u, 0x00FF10u))
            .has_value());
  CHECK(table
            .on_frame(tp_cm(kTpBam, 0x11u, kGlobalAddress, 9u, 2u, 0x00FF11u))
            .has_value());
  const auto full =
      table.on_frame(tp_cm(kTpBam, 0x12u, kGlobalAddress, 9u, 2u, 0x00FF12u));
  CHECK(!full.has_value());
  if (!full.has_value()) {
    CHECK(full.error() == TpError::table_full);
  }
  CHECK(table.active_sessions() == 2u);

  // Connection abort frees the slot; the frame builder matches the parser.
  const auto aborted =
      table.on_frame(make_abort(0x10u, kGlobalAddress, 1u, Pgn{0x00FF10u}));
  CHECK(aborted.has_value());
  CHECK(aborted.value().kind == TpEventKind::aborted);
  CHECK(table.active_sessions() == 1u);

  // Malformed announcements are refused with a reason.
  Packet short_cm = tp_cm(kTpBam, 0x20u, kGlobalAddress, 9u, 2u, 0x00FF10u);
  short_cm.length = 7u;
  const auto malformed = tp.on_frame(short_cm);
  CHECK(!malformed.has_value());
  if (!malformed.has_value()) {
    CHECK(malformed.error() == TpError::malformed);
  }
  const auto too_small =
      tp.on_frame(tp_cm(kTpBam, 0x21u, kGlobalAddress, 8u, 2u, 0x00FF10u));
  CHECK(!too_small.has_value());
  if (!too_small.has_value()) {
    CHECK(too_small.error() == TpError::bad_size);
  }
  const auto miscounted =
      tp.on_frame(tp_cm(kTpBam, 0x22u, kGlobalAddress, 17u, 4u, kSoftwareIdPgn));
  CHECK(!miscounted.has_value());
  if (!miscounted.has_value()) {
    CHECK(miscounted.error() == TpError::bad_size);
  }

  // T1 expires with no packet, and the slot is recovered for a new transfer.
  TransportProtocol supervised;
  CHECK(supervised
            .on_frame(tp_cm(kTpBam, 0x30u, kGlobalAddress, 9u, 2u, 0x00FF10u))
            .has_value());
  CHECK(supervised.on_tick(kTpTimeoutT1Ms).kind == TpEventKind::none);
  CHECK(supervised.active_sessions() == 1u);
  const auto expired = supervised.on_tick(1u);
  CHECK(expired.kind == TpEventKind::aborted);
  CHECK(supervised.active_sessions() == 0u);
  CHECK(supervised.on_tick(1000u).kind == TpEventKind::none);
}

void check_response_frames() {
  const Packet cts = make_cts(0x61u, 0x03u, 2u, 1u, Pgn{kSoftwareIdPgn});
  CHECK(cts.length == 8u);
  CHECK(pgn_from_id(cts.id).value == kTpCmPgn);
  CHECK(source_address(cts.id) == 0x61u);
  CHECK(destination_address(cts.id) == 0x03u);
  CHECK(std::to_integer<u8>(cts.data[0]) == kTpCts);
  CHECK(std::to_integer<u8>(cts.data[1]) == 2u);
  CHECK(std::to_integer<u8>(cts.data[2]) == 1u);
  CHECK(std::to_integer<u8>(cts.data[5]) == 0xDAu);
  CHECK(std::to_integer<u8>(cts.data[6]) == 0xFEu);
  CHECK(std::to_integer<u8>(cts.data[7]) == 0x00u);

  const Packet eoma = make_eoma(0x61u, 0x03u, 17u, 3u, Pgn{kSoftwareIdPgn});
  CHECK(std::to_integer<u8>(eoma.data[0]) == kTpEoma);
  CHECK(std::to_integer<u8>(eoma.data[1]) == 17u);
  CHECK(std::to_integer<u8>(eoma.data[2]) == 0u);
  CHECK(std::to_integer<u8>(eoma.data[3]) == 3u);
  CHECK(std::to_integer<u8>(eoma.data[5]) == 0xDAu);

  const Packet abort_frame =
      make_abort(0x61u, 0x03u, 1u, Pgn{kSoftwareIdPgn});
  CHECK(std::to_integer<u8>(abort_frame.data[0]) == kTpAbort);
  CHECK(std::to_integer<u8>(abort_frame.data[1]) == 1u);
  CHECK(std::to_integer<u8>(abort_frame.data[5]) == 0xDAu);
}

void check_dispatch_gate() {
  J1939Stack stack;

  constexpr u32 kStatusPgn = 0x00FF20u;  // 12-byte proprietary status block
  constexpr u16 kStatusSize = 12u;

  // The status block carries engine speed at bytes 3..4 (0-based): 0x2E2E,
  // that is 11 822 counts, or 1477.750 rpm.
  const u8 block1[7] = {0x11u, 0x22u, 0x00u, 0x2Eu,
                        0x2Eu, 0x33u, 0x44u};
  const u8 block2[7] = {0x55u, 0x66u, 0x77u, 0x88u,
                        0x99u, 0xAAu, 0xBBu};

  const Packet bam =
      tp_cm(kTpBam, 0x03u, kGlobalAddress, kStatusSize, 2u, kStatusPgn);
  CHECK(stack.on_frame(bam).has_value());
  const Packet packet1 = tp_dt(0x03u, kGlobalAddress, 1u, block1);
  const auto mid = stack.on_frame(packet1);
  CHECK(mid.has_value());
  CHECK(!mid.value().delivered);

  // The gate refuses the announced PGN while the transfer is incomplete.
  const u8 single_block[8] = {0x00u, 0x01u, 0x02u, 0x03u,
                              0x04u, 0x05u, 0x06u, 0x07u};
  const Packet partial =
      make_frame(make_id(6u, kStatusPgn, 0x03u, kGlobalAddress), single_block);
  const auto refused = stack.on_frame(partial);
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == StackError::premature_dispatch);
  }

  // Unrelated single-frame traffic is still delivered during the transfer.
  const u8 eec1_bytes[8] = {0x00u, 0x00u, 0x00u, 0xE0u,
                            0x2Eu, 0x00u, 0x00u, 0x00u};
  const auto concurrent =
      stack.on_frame(make_frame(make_id(6u, kEec1Pgn, 0x03u, kGlobalAddress),
                                eec1_bytes));
  CHECK(concurrent.has_value());
  CHECK(concurrent.value().delivered);
  CHECK(concurrent.value().message.pgn.value == kEec1Pgn);

  // Completion delivers the whole payload; the padding of the last packet
  // is not part of it.
  const auto done = stack.on_frame(tp_dt(0x03u, kGlobalAddress, 2u, block2));
  CHECK(done.has_value());
  CHECK(done.value().delivered);
  CHECK(done.value().message.pgn.value == kStatusPgn);
  CHECK(done.value().message.data.size() == static_cast<usize>(kStatusSize));

  // The correct decode reads the reassembled payload; the naive decode reads
  // the raw TP.DT frame, where the sequence byte has shifted every field.
  const u32 correct_raw =
      static_cast<u32>(std::to_integer<u8>(done.value().message.data[3])) |
      (static_cast<u32>(std::to_integer<u8>(done.value().message.data[4]))
       << 8u);
  const u32 naive_raw =
      static_cast<u32>(std::to_integer<u8>(packet1.data[3])) |
      (static_cast<u32>(std::to_integer<u8>(packet1.data[4])) << 8u);
  CHECK(correct_raw == 0x2E2Eu);
  CHECK(naive_raw == 0x2E00u);
  CHECK(scale_spn(correct_raw, kEngineSpeedScale) == 1'477'750);
  CHECK(scale_spn(naive_raw, kEngineSpeedScale) == 1'472'000);
  CHECK(scale_spn(correct_raw, kEngineSpeedScale) !=
        scale_spn(naive_raw, kEngineSpeedScale));

  // EEC1 is single-frame, and the same SPN 190 scaling applies: 12 000
  // counts at 0.125 rpm/bit is 1500.000 rpm.
  const u32 eec1_raw =
      static_cast<u32>(
          std::to_integer<u8>(concurrent.value().message.data[3])) |
      (static_cast<u32>(
           std::to_integer<u8>(concurrent.value().message.data[4]))
       << 8u);
  CHECK(eec1_raw == 12'000u);
  CHECK(scale_spn(eec1_raw, kEngineSpeedScale) == 1'500'000);

  // A PGN defined as multi-packet is refused even with no session open.
  J1939Stack fresh;
  const auto single_software = fresh.on_frame(
      make_frame(make_id(6u, kSoftwareIdPgn, 0x07u, kGlobalAddress),
                 single_block));
  CHECK(!single_software.has_value());
  if (!single_software.has_value()) {
    CHECK(single_software.error() == StackError::premature_dispatch);
  }

  // The payload entry applies the same gate.
  std::array<std::byte, 4> payload{std::byte{0x01u}, std::byte{0x02u},
                                   std::byte{0x03u}, std::byte{0x04u}};
  J1939Stack entry;
  CHECK(entry.on_frame(bam).has_value());
  const auto blocked = entry.dispatch(Pgn{kStatusPgn}, 0x03u, kGlobalAddress,
                                      std::span<const std::byte>(payload));
  CHECK(!blocked.has_value());
  if (!blocked.has_value()) {
    CHECK(blocked.error() == StackError::premature_dispatch);
  }
  CHECK(entry
            .dispatch(Pgn{kEec1Pgn}, 0x03u, kGlobalAddress,
                      std::span<const std::byte>(payload))
            .has_value());
}

void check_dm_decode() {
  // An 8-byte DM1: two lamp bytes, one DTC, two pad bytes.
  const u8 dm1[8] = {0x30u, 0x00u, 0xBEu, 0x00u,
                     0x04u, 0x03u, 0xFFu, 0xFFu};
  const Packet dm_frame =
      make_frame(make_id(6u, kDm1Pgn, 0x03u, kGlobalAddress), dm1);
  const Message message{
      Pgn{kDm1Pgn}, 0x03u, kGlobalAddress,
      std::span<const std::byte>(dm_frame.data.data(), dm_frame.length)};

  const auto decoded = DmMessage::decode(Pgn{kDm1Pgn}, message);
  CHECK(decoded.has_value());
  CHECK(decoded.value().lamp_status == 0x30u);
  CHECK(decoded.value().flash_status == 0x00u);
  CHECK(decoded.value().fault_count == 1u);
  CHECK(decoded.value().faults[0].spn == 190u);
  CHECK(decoded.value().faults[0].fmi == 4u);
  CHECK(decoded.value().faults[0].occurrence_count == 3u);
  CHECK(!decoded.value().faults[0].conversion_method);

  // The PGN is checked before any field is read.
  const auto wrong = DmMessage::decode(Pgn{kDm2Pgn}, message);
  CHECK(!wrong.has_value());
  if (!wrong.has_value()) {
    CHECK(wrong.error() == DmError::wrong_pgn);
  }

  // A 19-bit SPN keeps its top three bits; the CM flag is bit 7 of byte 4.
  const u8 wide[8] = {0x00u, 0x00u, 0x10u, 0x00u,
                      0x8Cu, 0x85u, 0xFFu, 0xFFu};
  const Packet wide_frame =
      make_frame(make_id(6u, kDm1Pgn, 0x03u, kGlobalAddress), wide);
  const auto wide_decoded = DmMessage::decode(
      Pgn{kDm1Pgn},
      Message{Pgn{kDm1Pgn}, 0x03u, kGlobalAddress,
              std::span<const std::byte>(wide_frame.data.data(),
                                         wide_frame.length)});
  CHECK(wide_decoded.has_value());
  CHECK(wide_decoded.value().faults[0].spn == 0x40010u);
  CHECK(wide_decoded.value().faults[0].fmi == 0x0Cu);
  CHECK(wide_decoded.value().faults[0].occurrence_count == 5u);
  CHECK(wide_decoded.value().faults[0].conversion_method);

  // Two codes in one decoded payload.
  const std::array<std::byte, 10> two = {
      std::byte{0x20u}, std::byte{0x00u}, std::byte{0x01u}, std::byte{0x00u},
      std::byte{0x01u}, std::byte{0x01u}, std::byte{0x02u}, std::byte{0x00u},
      std::byte{0x02u}, std::byte{0x02u}};
  const auto pair = DmMessage::decode(
      Pgn{kDm1Pgn},
      Message{Pgn{kDm1Pgn}, 0x03u, kGlobalAddress,
              std::span<const std::byte>(two)});
  CHECK(pair.has_value());
  CHECK(pair.value().fault_count == 2u);
  CHECK(pair.value().faults[0].spn == 1u);
  CHECK(pair.value().faults[1].spn == 2u);
  CHECK(pair.value().faults[1].fmi == 2u);

  // Shorter than the lamp bytes is a length error, not a silent zero.
  const std::array<std::byte, 1> tiny{std::byte{0x00u}};
  const auto short_message = DmMessage::decode(
      Pgn{kDm1Pgn},
      Message{Pgn{kDm1Pgn}, 0x03u, kGlobalAddress,
              std::span<const std::byte>(tiny)});
  CHECK(!short_message.has_value());
  if (!short_message.has_value()) {
    CHECK(short_message.error() == DmError::bad_length);
  }

  // More than the fixed fault table is an overflow error, not a truncation.
  std::array<std::byte, 22> many{};
  const auto overflow = DmMessage::decode(
      Pgn{kDm1Pgn},
      Message{Pgn{kDm1Pgn}, 0x03u, kGlobalAddress,
              std::span<const std::byte>(many)});
  CHECK(!overflow.has_value());
  if (!overflow.has_value()) {
    CHECK(overflow.error() == DmError::too_many_faults);
  }
}

void check_spn_scaling() {
  // SPN 190: 0.125 rpm per bit, no offset.
  CHECK(scale_spn(0u, kEngineSpeedScale) == 0);
  CHECK(scale_spn(8u, kEngineSpeedScale) == 1'000);
  CHECK(scale_spn(12'000u, kEngineSpeedScale) == 1'500'000);

  // An offset is milli-units too: percent torque spans -125.000 %.
  constexpr SpnScale kTorque{1000u, -125'000};
  CHECK(scale_spn(0u, kTorque) == -125'000);
  CHECK(scale_spn(125u, kTorque) == 0);
  CHECK(scale_spn(200u, kTorque) == 75'000);
}

void check_layout() {
  static_assert(kTpMaxPackets == 255u,
                "the sequence byte addresses 255 packets");
  static_assert(kTpMaxSize == static_cast<u16>(kTpMaxPackets * kTpDataBytes),
                "1785 bytes is 255 packets of seven data bytes");
  static_assert(TransportProtocol::kMaxMessageSize == 1785u,
                "the transport window is seven packets per 255 sequences");
  CHECK(sizeof(AddressClaimer) <= 16u);
  CHECK(sizeof(DmMessage) <= 40u);
  CHECK(sizeof(J1939Stack) <= 4096u);
  CHECK(TransportProtocol::kMaxConnections == 2u);
}

}  // namespace

int main() {
  check_identifier_decode();
  check_address_claim();
  check_transport_reassembly();
  check_response_frames();
  check_dispatch_gate();
  check_dm_decode();
  check_spn_scaling();
  check_layout();
  return embedded::test::finish("test_ch15");
}
