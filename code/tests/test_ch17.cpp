// Chapter 17 — ISO-TP segmentation and the dual-bank secure bootloader.
//
// The test is the executable form of the chapter invariant: nothing reaches
// flash until the signature over header + payload verifies, and an update
// torn between the last program word and the commit word rolls back to the
// previous slot. Five scenarios are proven to fail, not merely exercised:
//
//   1. a payload-only signature (header mutated, header CRC recomputed) is
//      refused with signature_invalid;
//   2. an out-of-sequence consecutive frame aborts reassembly;
//   3. a first frame declaring more than the static buffer is refused;
//   4. a power loss between the last program word and the commit rolls back;
//   5. reinstalling a version below the anti-rollback floor is refused.

#include "boot/ch17_isotp_bootloader.hpp"

#include "test_support.hpp"

namespace {

using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

using embedded::boot::BankError;
using embedded::boot::BootRefusal;
using embedded::boot::crc32;
using embedded::boot::DualBankManager;
using embedded::boot::FlowStatus;
using embedded::boot::ImageError;
using embedded::boot::ImageHeader;
using embedded::boot::IsoTpEngine;
using embedded::boot::IsoTpError;
using embedded::boot::IsoTpEvent;
using embedded::boot::IsoTpState;
using embedded::boot::kImageHeaderSize;
using embedded::boot::kImageSignatureSize;
using embedded::boot::SecureBootloader;
using embedded::boot::SlotId;
using embedded::boot::SlotState;
using embedded::boot::UpdateState;

constexpr u32 kSlotABase = 0x0802'0000u;
constexpr u32 kSlotBBase = 0x0804'0000u;

// ---- deterministic test signature -----------------------------------------

// A deterministic 64-byte stand-in for the platform's asymmetric verifier:
// FNV-1a over the canonical signing header and then the payload, expanded
// through an xorshift generator. The production policy type has the same call
// shape, so the bootloader template is unchanged.
[[nodiscard]] constexpr std::array<std::byte, kImageSignatureSize>
test_signature(std::span<const std::byte> signing_header,
               std::span<const std::byte> payload) noexcept {
  u32 hash = 0x811C'9DC5u;
  for (const std::byte value : signing_header) {
    hash = (hash ^ static_cast<u32>(std::to_integer<u8>(value))) * 16'777'619u;
  }
  hash = (hash ^ 0x5Au) * 16'777'619u;
  for (const std::byte value : payload) {
    hash = (hash ^ static_cast<u32>(std::to_integer<u8>(value))) * 16'777'619u;
  }
  std::array<std::byte, kImageSignatureSize> signature{};
  u32 state = hash;
  for (usize i = 0u; i < kImageSignatureSize; ++i) {
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    signature[i] = static_cast<std::byte>(state >> 24u);
  }
  return signature;
}

struct TestVerifier {
  [[nodiscard]] constexpr bool verify(
      std::span<const std::byte> signing_header,
      std::span<const std::byte> payload,
      const std::array<std::byte, kImageSignatureSize>& signature)
      const noexcept {
    return test_signature(signing_header, payload) == signature;
  }
};

// ---- image construction ----------------------------------------------------

constexpr usize kTestPayloadBytes = 300u;

[[nodiscard]] constexpr std::array<std::byte, kTestPayloadBytes> make_payload(
    u8 seed) noexcept {
  std::array<std::byte, kTestPayloadBytes> payload{};
  u8 state = seed;
  for (auto& value : payload) {
    state = static_cast<u8>(static_cast<u32>(state) * 7u + 3u);
    value = static_cast<std::byte>(state);
  }
  return payload;
}

struct BuiltImage {
  ImageHeader header{};
  std::array<std::byte, kTestPayloadBytes> payload{};
  std::array<std::byte, kImageHeaderSize + kTestPayloadBytes> message{};
};

[[nodiscard]] constexpr BuiltImage build_image(u16 version, u32 load_address,
                                               u8 seed) noexcept {
  BuiltImage image{};
  image.payload = make_payload(seed);
  image.header.image_version = version;
  image.header.length = static_cast<u32>(kTestPayloadBytes);
  image.header.load_address = load_address;
  image.header.payload_crc32 = crc32(image.payload);
  image.header.header_crc32 = image.header.compute_header_crc();
  image.header.signature =
      test_signature(image.header.signing_bytes(), image.payload);
  const auto header_bytes = image.header.serialize();
  for (usize i = 0u; i < kImageHeaderSize; ++i) {
    image.message[i] = header_bytes[i];
  }
  for (usize i = 0u; i < kTestPayloadBytes; ++i) {
    image.message[kImageHeaderSize + i] = image.payload[i];
  }
  return image;
}

// Drive a complete ISO-TP transfer from a sender engine into the bootloader
// receiver, answering every due flow-control frame. Timestamps advance by
// 100 us per frame, far inside the 1 s N_Cr and N_Bs deadlines.
template <typename Boot>
[[nodiscard]] bool transfer(Boot& boot, std::span<const std::byte> message) {
  IsoTpEngine<1024u> sender{};
  std::array<std::byte, 8> frame{};
  u32 now = 0u;
  const auto first = sender.begin_send(message, frame, now);
  if (!first.has_value()) {
    return false;
  }
  auto accepted = boot.accept_frame(frame, now);
  if (!accepted.has_value()) {
    return false;
  }
  now += 100u;
  while (sender.state() == IsoTpState::sending) {
    if (boot.flow_control_due()) {
      std::array<std::byte, 8> control_frame{};
      const auto control = boot.flow_control();
      control_frame[0] = static_cast<std::byte>(
          0x30u | embedded::boot::flow_control_status_code(control.status));
      control_frame[1] = static_cast<std::byte>(control.block_size);
      control_frame[2] = static_cast<std::byte>(control.separation_time);
      boot.flow_control_sent();
      const auto fc = sender.accept_flow_control(control_frame, now);
      if (!fc.has_value()) {
        return false;
      }
    }
    const auto emitted = sender.next_frame(frame, now);
    if (!emitted.has_value()) {
      return false;
    }
    accepted = boot.accept_frame(frame, now);
    if (!accepted.has_value()) {
      return false;
    }
    now += 100u;
  }
  return true;
}

}  // namespace

int main() {
  // ---- single frame: a complete message in one CAN frame -------------------
  {
    IsoTpEngine<64u> receiver{};
    std::array<std::byte, 8> frame{};
    frame[0] = static_cast<std::byte>(0x03u);
    frame[1] = static_cast<std::byte>(0xAAu);
    frame[2] = static_cast<std::byte>(0xBBu);
    frame[3] = static_cast<std::byte>(0xCCu);
    const auto event = receiver.accept(frame, 0u);
    CHECK(event.has_value());
    if (event.has_value()) {
      CHECK(event.value() == IsoTpEvent::complete);
    }
    CHECK(receiver.state() == IsoTpState::receive_complete);
    CHECK(receiver.payload().size() == 3u);
    CHECK(receiver.payload()[0] == std::byte{0xAA});
    CHECK(receiver.payload()[1] == std::byte{0xBB});
    CHECK(receiver.payload()[2] == std::byte{0xCC});
  }

  // ---- multi-frame reassembly with sequence wrap 15 -> 0 -------------------
  {
    std::array<std::byte, 130> message{};
    for (usize i = 0u; i < message.size(); ++i) {
      message[i] = static_cast<std::byte>(i & 0xFFu);
    }
    IsoTpEngine<256u> receiver{};
    std::array<std::byte, 8> frame{};
    frame[0] = static_cast<std::byte>(0x10u);
    frame[1] = static_cast<std::byte>(0x82u);  // 130 bytes total
    for (usize i = 0u; i < 6u; ++i) {
      frame[i + 2u] = message[i];
    }
    const auto started = receiver.accept(frame, 0u);
    CHECK(started.has_value());
    if (started.has_value()) {
      CHECK(started.value() == IsoTpEvent::started);
    }
    CHECK(receiver.declared_length() == 130u);

    usize offset = 6u;
    u8 sequence = 1u;
    u32 now = 0u;
    IsoTpEvent last = IsoTpEvent::started;
    while (offset < message.size()) {
      now += 100u;
      frame = {};
      frame[0] = static_cast<std::byte>(0x20u | sequence);
      const usize remaining = message.size() - offset;
      const usize count = remaining < 7u ? remaining : 7u;
      for (usize i = 0u; i < count; ++i) {
        frame[i + 1u] = message[offset + i];
      }
      const auto event = receiver.accept(frame, now);
      CHECK(event.has_value());
      if (event.has_value()) {
        last = event.value();
      }
      offset += count;
      sequence = static_cast<u8>((sequence + 1u) & 0x0Fu);
    }
    CHECK(last == IsoTpEvent::complete);
    CHECK(receiver.payload().size() == message.size());
    bool identical = receiver.payload().size() == message.size();
    for (usize i = 0u; identical && i < message.size(); ++i) {
      identical = receiver.payload()[i] == message[i];
    }
    CHECK(identical);
  }

  // ---- a consecutive frame out of order aborts the reassembly --------------
  {
    IsoTpEngine<256u> receiver{};
    std::array<std::byte, 8> frame{};
    frame[0] = static_cast<std::byte>(0x10u);
    frame[1] = static_cast<std::byte>(0x64u);  // 100 bytes declared
    CHECK(receiver.accept(frame, 0u).has_value());
    frame[0] = static_cast<std::byte>(0x23u);  // sequence 3, expected 1
    const auto event = receiver.accept(frame, 100u);
    CHECK(!event.has_value());
    if (!event.has_value()) {
      CHECK(event.error() == IsoTpError::sequence_mismatch);
    }
    CHECK(receiver.state() == IsoTpState::idle);
  }

  // ---- a single frame mid-reassembly is a protocol violation ---------------
  {
    IsoTpEngine<256u> receiver{};
    std::array<std::byte, 8> first_frame{};
    first_frame[0] = static_cast<std::byte>(0x10u);
    first_frame[1] = static_cast<std::byte>(0x64u);
    CHECK(receiver.accept(first_frame, 0u).has_value());
    std::array<std::byte, 8> single{};
    single[0] = static_cast<std::byte>(0x02u);
    const auto event = receiver.accept(single, 100u);
    CHECK(!event.has_value());
    if (!event.has_value()) {
      CHECK(event.error() == IsoTpError::wrong_frame_type);
    }
  }

  // ---- a first frame beyond the static buffer is refused -------------------
  {
    IsoTpEngine<128u> receiver{};
    std::array<std::byte, 8> frame{};
    frame[0] = static_cast<std::byte>(0x10u);
    frame[1] = static_cast<std::byte>(0xC8u);  // 200 > capacity
    const auto event = receiver.accept(frame, 0u);
    CHECK(!event.has_value());
    if (!event.has_value()) {
      CHECK(event.error() == IsoTpError::length_overflow);
    }
    CHECK(receiver.state() == IsoTpState::idle);
    CHECK(receiver.flow_control_to_send().status == FlowStatus::overflow);
  }

  // ---- N_Cr expiry aborts the reassembly -----------------------------------
  {
    IsoTpEngine<256u> receiver{};
    std::array<std::byte, 8> frame{};
    frame[0] = static_cast<std::byte>(0x10u);
    frame[1] = static_cast<std::byte>(0x64u);
    CHECK(receiver.accept(frame, 0u).has_value());
    const u32 late = embedded::boot::kDefaultNCrTimeoutUs + 2u;
    CHECK(receiver.expired(late));
    frame[0] = static_cast<std::byte>(0x21u);
    const auto event = receiver.accept(frame, late);
    CHECK(!event.has_value());
    if (!event.has_value()) {
      CHECK(event.error() == IsoTpError::timeout);
    }
    CHECK(receiver.state() == IsoTpState::idle);
  }

  // ---- sender flow control: STmin, wait, overflow, block size --------------
  {
    std::array<std::byte, 64> message{};
    message.fill(std::byte{0x5A});
    IsoTpEngine<64u> sender{};
    std::array<std::byte, 8> frame{};
    const auto first = sender.begin_send(message, frame, 0u);
    CHECK(first.has_value());
    CHECK(sender.state() == IsoTpState::sending);
    CHECK(frame[0] == std::byte{0x10});
    CHECK(frame[1] == std::byte{0x40});  // 64 bytes

    // Reserved STmin encodings 0x80..0xF0 are refused.
    std::array<std::byte, 8> control{};
    control[0] = static_cast<std::byte>(0x30u);
    control[1] = static_cast<std::byte>(0x00u);
    control[2] = static_cast<std::byte>(0x80u);
    const auto reserved = sender.accept_flow_control(control, 100u);
    CHECK(!reserved.has_value());
    if (!reserved.has_value()) {
      CHECK(reserved.error() == IsoTpError::invalid_stmin);
    }

    // Wait restarts N_Bs and leaves the transfer in progress.
    control[0] = static_cast<std::byte>(0x31u);
    const auto waiting = sender.accept_flow_control(control, 200u);
    CHECK(waiting.has_value());
    if (waiting.has_value()) {
      CHECK(waiting.value() == IsoTpEvent::wait);
    }

    // Overflow status aborts the transfer.
    control[0] = static_cast<std::byte>(0x32u);
    const auto overflow = sender.accept_flow_control(control, 300u);
    CHECK(!overflow.has_value());
    if (!overflow.has_value()) {
      CHECK(overflow.error() == IsoTpError::aborted);
    }
    CHECK(sender.state() == IsoTpState::idle);

    // A valid continue decodes 0xF1 as 100 us; the block size gates the
    // consecutive frames until the next flow-control frame arrives.
    const auto restart = sender.begin_send(message, frame, 1'000u);
    CHECK(restart.has_value());
    control[0] = static_cast<std::byte>(0x30u);
    control[1] = static_cast<std::byte>(0x08u);  // block size 8
    control[2] = static_cast<std::byte>(0xF1u);  // 100 us
    const auto resume = sender.accept_flow_control(control, 1'100u);
    CHECK(resume.has_value());
    if (resume.has_value()) {
      CHECK(resume.value() == IsoTpEvent::flow_control);
    }
    CHECK(sender.block_size() == 8u);
    CHECK(sender.separation_us() == 100u);
    for (u8 i = 0u; i < 8u; ++i) {
      const auto emitted = sender.next_frame(frame, 1'200u);
      CHECK(emitted.has_value());
    }
    const auto blocked = sender.next_frame(frame, 1'300u);
    CHECK(!blocked.has_value());
    if (!blocked.has_value()) {
      CHECK(blocked.error() == IsoTpError::not_ready);
    }
    control[1] = static_cast<std::byte>(0x00u);  // send everything remaining
    const auto unblocked = sender.accept_flow_control(control, 1'400u);
    CHECK(unblocked.has_value());
    const auto final_frame = sender.next_frame(frame, 1'500u);
    CHECK(final_frame.has_value());
    if (final_frame.has_value()) {
      CHECK(final_frame.value() == IsoTpEvent::complete);
    }
    CHECK(sender.state() == IsoTpState::send_complete);
    CHECK(frame[0] == std::byte{0x29});  // ninth consecutive frame
  }

  // ---- STmin decoding table ------------------------------------------------
  {
    u32 microseconds = 0u;
    CHECK(embedded::boot::st_min_microseconds(0x00u, microseconds));
    CHECK(microseconds == 0u);
    CHECK(embedded::boot::st_min_microseconds(0x7Fu, microseconds));
    CHECK(microseconds == 127'000u);
    CHECK(embedded::boot::st_min_microseconds(0xF1u, microseconds));
    CHECK(microseconds == 100u);
    CHECK(embedded::boot::st_min_microseconds(0xF9u, microseconds));
    CHECK(microseconds == 900u);
    CHECK(!embedded::boot::st_min_microseconds(0x80u, microseconds));
    CHECK(!embedded::boot::st_min_microseconds(0xF0u, microseconds));
    CHECK(!embedded::boot::st_min_microseconds(0xFAu, microseconds));
  }

  // ---- CRC-32 check value --------------------------------------------------
  {
    constexpr std::array<std::byte, 9> check = {
        static_cast<std::byte>('1'), static_cast<std::byte>('2'),
        static_cast<std::byte>('3'), static_cast<std::byte>('4'),
        static_cast<std::byte>('5'), static_cast<std::byte>('6'),
        static_cast<std::byte>('7'), static_cast<std::byte>('8'),
        static_cast<std::byte>('9')};
    CHECK(crc32(check) == 0xCBF4'3926u);
  }

  // ---- image header round trip and structural verification -----------------
  {
    const auto image = build_image(7u, kSlotABase, 0x5Au);
    const auto bytes = image.header.serialize();
    const auto parsed = ImageHeader::deserialize(bytes);
    CHECK(parsed.magic == embedded::boot::kImageMagic);
    CHECK(parsed.image_version == 7u);
    CHECK(parsed.length == static_cast<u32>(kTestPayloadBytes));
    CHECK(parsed.load_address == kSlotABase);
    CHECK(parsed.payload_crc32 == image.header.payload_crc32);
    CHECK(parsed.header_crc32 == image.header.header_crc32);
    CHECK(parsed.header_crc_ok());
    CHECK(parsed.signature == image.header.signature);

    // The canonical signing bytes zero the signature field.
    const auto signing = parsed.signing_bytes();
    bool zeroed = true;
    for (usize i = 0u; i < kImageSignatureSize; ++i) {
      zeroed = zeroed && signing[embedded::boot::kImageSignatureOffset + i] ==
                             std::byte{0};
    }
    CHECK(zeroed);
    CHECK(test_signature(signing, image.payload) == image.header.signature);

    // Version policy: the same image passes at floor 7, fails at floor 8.
    const auto accepted_image = parsed.verify(image.payload, 7u);
    CHECK(accepted_image.has_value());
    const auto rejected_image = parsed.verify(image.payload, 8u);
    CHECK(!rejected_image.has_value());
    if (!rejected_image.has_value()) {
      CHECK(rejected_image.error() == ImageError::version_rejected);
    }

    // A corrupted magic is caught before anything else.
    auto broken = parsed;
    broken.magic = 0u;
    const auto bad_magic = broken.verify(image.payload, 0u);
    CHECK(!bad_magic.has_value());
    if (!bad_magic.has_value()) {
      CHECK(bad_magic.error() == ImageError::bad_magic);
    }
  }

  // ---- flash programming rules ---------------------------------------------
  {
    DualBankManager<256u> manager{};
    CHECK(manager.is_erased(SlotId::a));
    CHECK(manager.rollback_count() == 0u);
    const auto no_boot = manager.select_boot_slot();
    CHECK(!no_boot.has_value());
    if (!no_boot.has_value()) {
      CHECK(no_boot.error() == BankError::no_bootable_slot);
    }

    CHECK(manager.program_word(SlotId::a, 0u, 0xCAFE'0001u).has_value());
    const auto twice = manager.program_word(SlotId::a, 0u, 0xCAFE'0002u);
    CHECK(!twice.has_value());
    if (!twice.has_value()) {
      CHECK(twice.error() == BankError::not_erased);
    }
    const auto in_commit_record = manager.program_word(
        SlotId::a, DualBankManager<256u>::kProgramWords, 0u);
    CHECK(!in_commit_record.has_value());
    if (!in_commit_record.has_value()) {
      CHECK(in_commit_record.error() == BankError::commit_record);
    }
    const auto commit_empty = manager.commit(SlotId::b, 1u, 0u);
    CHECK(!commit_empty.has_value());
    if (!commit_empty.has_value()) {
      CHECK(commit_empty.error() == BankError::erased);
    }

    CHECK(manager.commit(SlotId::a, 3u, 0xDEAD'0001u).has_value());
    CHECK(manager.committed(SlotId::a));
    CHECK(!manager.committed(SlotId::b));
    CHECK(manager.status(SlotId::a).state == SlotState::valid);
    CHECK(manager.status(SlotId::a).version == 3u);
    CHECK(manager.status(SlotId::a).payload_crc32 == 0xDEAD'0001u);
    const auto boot_slot = manager.select_boot_slot();
    CHECK(boot_slot.has_value());
    if (boot_slot.has_value()) {
      CHECK(boot_slot.value() == SlotId::a);
    }
    const auto after_commit = manager.program_word(SlotId::a, 1u, 0u);
    CHECK(!after_commit.has_value());
    if (!after_commit.has_value()) {
      CHECK(after_commit.error() == BankError::already_committed);
    }
  }

  // ---- secure bootloader: install, refuse, and roll back -------------------
  {
    using Boot = SecureBootloader<TestVerifier, 4096u>;
    Boot boot{};
    Boot::Config config{};
    config.block_size = static_cast<u8>(4u);
    config.separation_time = static_cast<u8>(10u);
    boot.configure(config);
    CHECK(boot.config().block_size == 4u);

    // v1 installs into slot A (no committed slot yet).
    const auto v1 = build_image(1u, kSlotABase, 0x11u);
    CHECK(transfer(boot, v1.message));
    CHECK(boot.state() == UpdateState::staged);
    const auto installed = boot.install(TestVerifier{});
    CHECK(installed.has_value());
    if (installed.has_value()) {
      CHECK(installed.value().slot == SlotId::a);
      CHECK(installed.value().version == 1u);
      CHECK(installed.value().payload_crc32 == v1.header.payload_crc32);
    }
    CHECK(boot.state() == UpdateState::installed);
    CHECK(boot.manager().committed(SlotId::a));
    CHECK(!boot.manager().committed(SlotId::b));
    CHECK(boot.minimum_version() == 2u);

    // After install the session is closed: another frame is refused.
    std::array<std::byte, 8> stray{};
    stray[0] = static_cast<std::byte>(0x01u);
    const auto closed = boot.accept_frame(stray, 1u);
    CHECK(!closed.has_value());
    if (!closed.has_value()) {
      CHECK(closed.error() == IsoTpError::busy);
    }

    // Attack 1: flip one payload byte, leave the CRCs alone. The payload CRC
    // catches it without the verifier, and flash stays untouched.
    boot.reset();
    auto tampered = build_image(2u, kSlotBBase, 0x22u);
    tampered.message[kImageHeaderSize] = static_cast<std::byte>(
        std::to_integer<u8>(tampered.message[kImageHeaderSize]) ^ 0x01u);
    CHECK(transfer(boot, tampered.message));
    const auto crc_refusal = boot.install(TestVerifier{});
    CHECK(!crc_refusal.has_value());
    if (!crc_refusal.has_value()) {
      CHECK(crc_refusal.error() == BootRefusal::payload_crc_mismatch);
    }
    CHECK(boot.state() == UpdateState::refused);
    CHECK(boot.minimum_version() == 2u);
    CHECK(boot.manager().is_erased(SlotId::b));
    CHECK(!boot.manager().committed(SlotId::b));

    // Attack 2: raise the image version and repair the header CRC. Only the
    // signature can catch this; a payload-only signature would accept it.
    boot.reset();
    auto forged = build_image(2u, kSlotBBase, 0x33u);
    forged.header.image_version = 3u;
    forged.header.header_crc32 = forged.header.compute_header_crc();
    const auto forged_header = forged.header.serialize();
    for (usize i = 0u; i < kImageHeaderSize; ++i) {
      forged.message[i] = forged_header[i];
    }
    CHECK(transfer(boot, forged.message));
    const auto forged_refusal = boot.install(TestVerifier{});
    CHECK(!forged_refusal.has_value());
    if (!forged_refusal.has_value()) {
      CHECK(forged_refusal.error() == BootRefusal::signature_invalid);
    }
    CHECK(boot.state() == UpdateState::refused);
    CHECK(boot.minimum_version() == 2u);
    CHECK(boot.manager().is_erased(SlotId::b));
    CHECK(!boot.manager().committed(SlotId::b));

    // The genuine v2 image installs into slot B.
    boot.reset();
    const auto v2 = build_image(2u, kSlotBBase, 0x44u);
    CHECK(transfer(boot, v2.message));
    const auto second = boot.install(TestVerifier{});
    CHECK(second.has_value());
    if (second.has_value()) {
      CHECK(second.value().slot == SlotId::b);
      CHECK(second.value().version == 2u);
    }
    CHECK(boot.manager().committed(SlotId::b));
    CHECK(boot.manager().status(SlotId::b).version == 2u);
    CHECK(boot.manager().status(SlotId::b).payload_crc32 ==
          v2.header.payload_crc32);
    CHECK(boot.minimum_version() == 3u);
    const auto boot_slot = boot.manager().select_boot_slot();
    CHECK(boot_slot.has_value());
    if (boot_slot.has_value()) {
      CHECK(boot_slot.value() == SlotId::b);
    }

    // Anti-rollback: version 2 is now below the floor of 3.
    boot.reset();
    const auto replay = build_image(2u, kSlotABase, 0x55u);
    CHECK(transfer(boot, replay.message));
    const auto replay_refusal = boot.install(TestVerifier{});
    CHECK(!replay_refusal.has_value());
    if (!replay_refusal.has_value()) {
      CHECK(replay_refusal.error() == BootRefusal::version_rejected);
    }
    CHECK(boot.minimum_version() == 3u);

    // An oversized transfer is refused with overflow flow control and never
    // reaches flash.
    boot.reset();
    const auto before_a = boot.manager().status(SlotId::a);
    const auto before_b = boot.manager().status(SlotId::b);
    std::array<std::byte, 8> oversized{};
    oversized[0] = static_cast<std::byte>(0x1Fu);
    oversized[1] = static_cast<std::byte>(0xA0u);  // 4000 > engine capacity
    const auto too_big = boot.accept_frame(oversized, 0u);
    CHECK(!too_big.has_value());
    if (!too_big.has_value()) {
      CHECK(too_big.error() == IsoTpError::length_overflow);
    }
    CHECK(boot.state() == UpdateState::refused);
    CHECK(boot.flow_control().status == FlowStatus::overflow);
    CHECK(boot.manager().status(SlotId::a).version == before_a.version);
    CHECK(boot.manager().status(SlotId::b).version == before_b.version);
    CHECK(boot.minimum_version() == 3u);

    // Power loss mid-update: slot A is erased and partially programmed for a
    // v3 image, then the device loses power before the commit word. Recovery
    // erases the torn slot and boots the committed v2 in slot B.
    boot.reset();
    boot.manager().erase(SlotId::a);
    CHECK(boot.manager().program_word(SlotId::a, 0u, 0xDEAD'BEEFu).has_value());
    CHECK(boot.manager().program_word(SlotId::a, 1u, 0x1234'5678u).has_value());
    CHECK(boot.manager().torn(SlotId::a));
    CHECK(!boot.manager().committed(SlotId::a));
    const auto recovered = boot.recover();
    CHECK(recovered.has_value());
    if (recovered.has_value()) {
      CHECK(recovered.value() == SlotId::b);
    }
    CHECK(boot.manager().rollback_count() == 1u);
    CHECK(boot.manager().is_erased(SlotId::a));
    CHECK(boot.manager().committed(SlotId::b));
    CHECK(boot.manager().status(SlotId::b).version == 2u);

    // The rollback counter is monotonic: a second torn cycle increments it
    // again, and a rollback with nothing torn fails without moving it.
    CHECK(boot.manager().program_word(SlotId::a, 0u, 0xAAAA'5555u).has_value());
    const auto second_recovery = boot.recover();
    CHECK(second_recovery.has_value());
    if (second_recovery.has_value()) {
      CHECK(second_recovery.value() == SlotId::b);
    }
    CHECK(boot.manager().rollback_count() == 2u);
    const auto nothing = boot.recover();
    CHECK(!nothing.has_value());
    if (!nothing.has_value()) {
      CHECK(nothing.error() == BankError::nothing_to_roll_back);
    }
    CHECK(boot.manager().rollback_count() == 2u);
    CHECK(boot.manager().status(SlotId::b).version == 2u);
  }

  return embedded::test::finish("test_ch17");
}
