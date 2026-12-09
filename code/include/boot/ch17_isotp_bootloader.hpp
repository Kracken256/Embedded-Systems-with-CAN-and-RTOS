#pragma once
// ---------------------------------------------------------------------------
//  Chapter 17 — ISO-TP segmentation and a dual-bank secure bootloader.
//
//  Four types carry the chapter:
//
//    IsoTpEngine<Capacity>       ISO 15765-2 single/first/consecutive frame
//                                handling with flow control, sequence
//                                validation, N_Bs/N_Cr deadlines, overflow
//                                and abort. Sender and receiver roles share
//                                one class; every buffer is statically sized.
//
//    ImageHeader                 The 128-byte signed image header: magic,
//                                header and image versions, length, load
//                                address, payload CRC-32, header CRC-32, and
//                                a 64-byte signature. The signature covers
//                                the serialized header with the signature
//                                field zeroed, followed by the payload.
//
//    DualBankManager<SlotBytes>  Two word-addressed flash slots with erase,
//                                program, commit, rollback, torn-update
//                                detection, and a monotonic rollback counter.
//                                The commit word is written last.
//
//    SecureBootloader<...>       Reassembles an image over ISO-TP, checks the
//                                header, the CRCs, the version policy, and the
//                                signature, and only then programs the
//                                inactive slot.
//
//  Freestanding C++20: no exceptions, no RTTI, no heap, no virtual dispatch.
//  The signature verifier is a policy type resolved at compile time, so the
//  host test supplies a deterministic verifier and production code supplies
//  the platform's ECDSA or Ed25519 verifier. MISRA C++:2023 intent: every
//  narrowing conversion is explicit, no pointer arithmetic leaves an array,
//  and a fallible operation returns Expected<T, E>.
// ---------------------------------------------------------------------------

#include <array>
#include <concepts>
#include <cstddef>
#include <span>
#include <type_traits>

#include "boot/isotp_types.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "proto/isotp.hpp"

namespace embedded::boot {

// ---------------------------------------------------------------------------
//  Shared constants
// ---------------------------------------------------------------------------

// A classical CAN frame carries at most eight ISO-TP bytes.
inline constexpr usize kIsoTpFrameSize = 8u;

// The consecutive-frame sequence number is four bits and wraps 15 -> 0.
inline constexpr u8 kMaxSequenceNumber = 15u;

// ISO 15765-2 network-layer timers: the sender waits N_Bs for a flow-control
// frame, the receiver waits N_Cr for the next consecutive frame.
inline constexpr u32 kDefaultNBsTimeoutUs = 1'000'000u;
inline constexpr u32 kDefaultNCrTimeoutUs = 1'000'000u;

// ---------------------------------------------------------------------------
//  IsoTpEngine — ISO 15765-2 segmentation and reassembly
// ---------------------------------------------------------------------------

enum class IsoTpState : u8 {
  idle = 0,
  receiving = 1,
  receive_complete = 2,
  sending = 3,
  send_complete = 4,
};

enum class IsoTpError : u8 {
  none = 0,
  malformed_frame,     // not an eight-byte classical CAN payload
  wrong_frame_type,    // the role does not accept this PCI type
  length_overflow,     // declared length exceeds the static buffer
  length_mismatch,     // zero or impossible single-frame length
  sequence_mismatch,   // consecutive frame out of order: reassembly aborted
  not_receiving,       // consecutive frame with no first frame
  not_sending,         // flow control with no transfer in progress
  not_ready,           // block size reached; wait for the next flow control
  invalid_flow_status, // flow status nibble outside 0..2
  invalid_stmin,       // reserved STmin encoding 0x80..0xF0
  aborted,             // the peer reported overflow
  busy,                // the engine is occupied by the other role
  timeout,             // N_Bs or N_Cr expired
};

enum class IsoTpEvent : u8 {
  started = 0,        // first frame stored (receiver) / emitted (sender)
  progressed = 1,     // consecutive frame stored or emitted
  complete = 2,       // the whole message is in the buffer
  flow_control = 3,   // continue-to-send flow control consumed
  wait = 4,           // wait flow control consumed; restart N_Bs
};

template <usize Capacity>
class IsoTpEngine {
  static_assert(Capacity >= 6u,
                "IsoTpEngine needs room for a first frame (six payload bytes)");
  static_assert(Capacity <= kMaxIsoTpPayload,
                "IsoTpEngine capacity exceeds the 12-bit message length");

 public:
  struct Config {
    u8 block_size{0};        // flow-control BS; 0 means send everything
    u8 separation_time{0};   // encoded STmin the receiver offers
    u32 n_bs_timeout_us{kDefaultNBsTimeoutUs};
    u32 n_cr_timeout_us{kDefaultNCrTimeoutUs};
  };

  constexpr IsoTpEngine() noexcept = default;

  constexpr explicit IsoTpEngine(const Config& config) noexcept {
    configure(config);
  }

  constexpr void configure(const Config& config) noexcept { config_ = config; }

  [[nodiscard]] constexpr const Config& config() const noexcept {
    return config_;
  }

  constexpr void reset() noexcept {
    state_ = IsoTpState::idle;
    declared_length_ = 0u;
    received_ = 0u;
    expected_sequence_ = 0u;
    block_count_ = 0u;
    overflow_pending_ = false;
    message_ = {};
  }

  [[nodiscard]] constexpr IsoTpState state() const noexcept { return state_; }

  [[nodiscard]] constexpr bool complete() const noexcept {
    return state_ == IsoTpState::receive_complete;
  }

  [[nodiscard]] constexpr usize received() const noexcept {
    return static_cast<usize>(received_);
  }

  [[nodiscard]] constexpr u16 declared_length() const noexcept {
    return declared_length_;
  }

  // Precondition: state() is receiving or receive_complete.
  [[nodiscard]] constexpr std::span<const std::byte> payload() const noexcept {
    return std::span<const std::byte>(buffer_.data(),
                                      static_cast<usize>(received_));
  }

  // The flow-control frame the receiver should transmit for the current
  // message. After an oversized first frame the status is overflow, so the
  // sender learns that the message will not fit.
  [[nodiscard]] constexpr FlowControl flow_control_to_send() const noexcept {
    FlowControl control{};
    control.status = overflow_pending_ ? FlowStatus::overflow
                                       : FlowStatus::continue_to_send;
    control.block_size = config_.block_size;
    control.separation_time = config_.separation_time;
    return control;
  }

  // True when a configured block has been received and the next flow-control
  // frame is due.
  [[nodiscard]] constexpr bool flow_control_due() const noexcept {
    return state_ == IsoTpState::receiving && config_.block_size != 0u &&
           block_count_ >= config_.block_size;
  }

  [[nodiscard]] constexpr u8 blocks_since_flow_control() const noexcept {
    return block_count_;
  }

  constexpr void flow_control_sent() noexcept {
    block_count_ = 0u;
    overflow_pending_ = false;
  }

  // The N_Cr deadline (receiver) or N_Bs deadline (sender) has expired.
  [[nodiscard]] constexpr bool expired(u32 now_us) const noexcept {
    const u32 elapsed = now_us - last_activity_us_;
    if (state_ == IsoTpState::receiving) {
      return elapsed > config_.n_cr_timeout_us;
    }
    if (state_ == IsoTpState::sending) {
      return elapsed > config_.n_bs_timeout_us;
    }
    return false;
  }

  constexpr void abort() noexcept {
    state_ = IsoTpState::idle;
    declared_length_ = 0u;
    received_ = 0u;
    expected_sequence_ = 0u;
    block_count_ = 0u;
    overflow_pending_ = false;
  }

  // ---- receiver role ------------------------------------------------------

  // Consume one received classical CAN payload. A single frame is a complete
  // message; a first frame starts a reassembly; a consecutive frame must carry
  // the next sequence number. Any failure aborts the reassembly.
  [[nodiscard]] constexpr Expected<IsoTpEvent, IsoTpError>
  accept(std::span<const std::byte> frame, u32 now_us) noexcept {
    if (frame.size() != kIsoTpFrameSize) {
      return unexpected(IsoTpError::malformed_frame);
    }
    if (state_ == IsoTpState::sending) {
      return unexpected(IsoTpError::busy);
    }
    if (state_ == IsoTpState::receiving && expired(now_us)) {
      abort();
      return unexpected(IsoTpError::timeout);
    }

    std::array<std::byte, kIsoTpFrameSize> raw{};
    for (usize i = 0u; i < kIsoTpFrameSize; ++i) {
      raw[i] = frame[i];
    }
    const proto::isotp::Pci pci = proto::isotp::classify(raw);

    switch (pci.type) {
      case proto::isotp::FrameType::single_frame: {
        // A single frame mid-reassembly is a protocol violation, not a new
        // message: the peer abandoned the transfer without saying so.
        if (state_ == IsoTpState::receiving) {
          abort();
          return unexpected(IsoTpError::wrong_frame_type);
        }
        const usize count = static_cast<usize>(pci.length);
        if (count == 0u) {
          abort();
          return unexpected(IsoTpError::length_mismatch);
        }
        if (count > 7u) {
          abort();
          return unexpected(IsoTpError::length_overflow);
        }
        for (usize i = 0u; i < count; ++i) {
          buffer_[i] = raw[i + 1u];
        }
        declared_length_ = pci.length;
        received_ = pci.length;
        expected_sequence_ = 0u;
        block_count_ = 0u;
        state_ = IsoTpState::receive_complete;
        last_activity_us_ = now_us;
        return IsoTpEvent::complete;
      }

      case proto::isotp::FrameType::first_frame: {
        const u32 total = pci.total_length;
        if (total < 8u) {
          abort();
          return unexpected(IsoTpError::length_mismatch);
        }
        if (total > Capacity) {
          abort();
          overflow_pending_ = true;
          return unexpected(IsoTpError::length_overflow);
        }
        for (usize i = 0u; i < 6u; ++i) {
          buffer_[i] = raw[i + 2u];
        }
        declared_length_ = static_cast<u16>(total);
        received_ = 6u;
        expected_sequence_ = 1u;
        block_count_ = 0u;
        state_ = IsoTpState::receiving;
        last_activity_us_ = now_us;
        return IsoTpEvent::started;
      }

      case proto::isotp::FrameType::consecutive_frame: {
        if (state_ != IsoTpState::receiving) {
          return unexpected(IsoTpError::not_receiving);
        }
        if (pci.sequence != expected_sequence_) {
          abort();
          return unexpected(IsoTpError::sequence_mismatch);
        }
        const usize remaining =
            static_cast<usize>(declared_length_ - received_);
        const usize count = remaining < 7u ? remaining : 7u;
        for (usize i = 0u; i < count; ++i) {
          buffer_[static_cast<usize>(received_) + i] = raw[i + 1u];
        }
        received_ = static_cast<u16>(received_ + count);
        expected_sequence_ =
            static_cast<u8>((expected_sequence_ + 1u) & 0x0Fu);
        ++block_count_;
        last_activity_us_ = now_us;
        if (received_ == declared_length_) {
          state_ = IsoTpState::receive_complete;
          return IsoTpEvent::complete;
        }
        return IsoTpEvent::progressed;
      }

      case proto::isotp::FrameType::flow_control:
      default:
        return unexpected(IsoTpError::wrong_frame_type);
    }
  }

  // ---- sender role --------------------------------------------------------

  // Emit the first frame (single frame or first frame) of a message.
  [[nodiscard]] constexpr Expected<IsoTpEvent, IsoTpError> begin_send(
      std::span<const std::byte> message,
      std::span<std::byte, kIsoTpFrameSize> out, u32 now_us) noexcept {
    if (state_ == IsoTpState::receiving ||
        state_ == IsoTpState::receive_complete) {
      return unexpected(IsoTpError::busy);
    }
    if (message.empty()) {
      return unexpected(IsoTpError::length_mismatch);
    }
    if (message.size() > Capacity) {
      return unexpected(IsoTpError::length_overflow);
    }
    for (usize i = 0u; i < kIsoTpFrameSize; ++i) {
      out[i] = std::byte{0};
    }
    message_ = message;
    send_index_ = 0u;
    block_count_ = 0u;
    block_size_ = config_.block_size;
    last_activity_us_ = now_us;

    const usize length = message.size();
    if (length <= 7u) {
      out[0] = static_cast<std::byte>(static_cast<u8>(length) << 4u);
      for (usize i = 0u; i < length; ++i) {
        out[i + 1u] = message[i];
      }
      state_ = IsoTpState::send_complete;
      send_index_ = length;
      return IsoTpEvent::complete;
    }

    out[0] = static_cast<std::byte>(
        0x10u | ((static_cast<u32>(length) >> 8u) & 0x0Fu));
    out[1] = static_cast<std::byte>(static_cast<u32>(length) & 0xFFu);
    for (usize i = 0u; i < 6u; ++i) {
      out[i + 2u] = message[i];
    }
    send_index_ = 6u;
    expected_sequence_ = 1u;
    state_ = IsoTpState::sending;
    return IsoTpEvent::started;
  }

  // Emit the next consecutive frame. Returns not_ready while the peer owes a
  // flow-control frame after a block.
  [[nodiscard]] constexpr Expected<IsoTpEvent, IsoTpError> next_frame(
      std::span<std::byte, kIsoTpFrameSize> out, u32 now_us) noexcept {
    if (state_ != IsoTpState::sending) {
      return unexpected(IsoTpError::not_sending);
    }
    if (block_size_ != 0u && block_count_ >= block_size_) {
      return unexpected(IsoTpError::not_ready);
    }
    const usize remaining = message_.size() - send_index_;
    const usize count = remaining < 7u ? remaining : 7u;
    for (usize i = 0u; i < kIsoTpFrameSize; ++i) {
      out[i] = std::byte{0};
    }
    out[0] =
        static_cast<std::byte>(0x20u | static_cast<u8>(expected_sequence_));
    for (usize i = 0u; i < count; ++i) {
      out[i + 1u] = message_[send_index_ + i];
    }
    send_index_ += count;
    expected_sequence_ =
        static_cast<u8>((expected_sequence_ + 1u) & 0x0Fu);
    ++block_count_;
    last_activity_us_ = now_us;
    if (send_index_ == message_.size()) {
      state_ = IsoTpState::send_complete;
      return IsoTpEvent::complete;
    }
    return IsoTpEvent::progressed;
  }

  // Consume a flow-control frame: restart N_Bs on wait, accept the new block
  // size and STmin on continue, abort on overflow.
  [[nodiscard]] constexpr Expected<IsoTpEvent, IsoTpError>
  accept_flow_control(std::span<const std::byte> frame, u32 now_us) noexcept {
    if (frame.size() != kIsoTpFrameSize) {
      return unexpected(IsoTpError::malformed_frame);
    }
    if (state_ != IsoTpState::sending) {
      return unexpected(IsoTpError::not_sending);
    }
    if (expired(now_us)) {
      abort();
      return unexpected(IsoTpError::timeout);
    }

    std::array<std::byte, kIsoTpFrameSize> raw{};
    for (usize i = 0u; i < kIsoTpFrameSize; ++i) {
      raw[i] = frame[i];
    }
    const proto::isotp::Pci pci = proto::isotp::classify(raw);
    if (pci.type != proto::isotp::FrameType::flow_control) {
      return unexpected(IsoTpError::wrong_frame_type);
    }
    if (pci.length > 2u) {
      return unexpected(IsoTpError::invalid_flow_status);
    }
    if (pci.length == 1u) {
      last_activity_us_ = now_us;
      return IsoTpEvent::wait;
    }
    if (pci.length == 2u) {
      abort();
      return unexpected(IsoTpError::aborted);
    }

    u32 st_min_us = 0u;
    if (!st_min_microseconds(static_cast<u8>(raw[2]), st_min_us)) {
      return unexpected(IsoTpError::invalid_stmin);
    }
    block_size_ = static_cast<u8>(raw[1]);
    separation_us_ = st_min_us;
    block_count_ = 0u;
    last_activity_us_ = now_us;
    return IsoTpEvent::flow_control;
  }

  [[nodiscard]] constexpr usize send_index() const noexcept {
    return send_index_;
  }

  [[nodiscard]] constexpr usize message_length() const noexcept {
    return message_.size();
  }

  [[nodiscard]] constexpr u8 block_size() const noexcept {
    return block_size_;
  }

  [[nodiscard]] constexpr u32 separation_us() const noexcept {
    return separation_us_;
  }

 private:
  std::array<std::byte, Capacity> buffer_{};
  IsoTpState state_{IsoTpState::idle};
  Config config_{};
  u16 declared_length_{0};
  u16 received_{0};
  u8 expected_sequence_{0};
  u8 block_count_{0};
  u8 block_size_{0};
  u32 separation_us_{0};
  u32 last_activity_us_{0};
  bool overflow_pending_{false};
  std::span<const std::byte> message_{};
  usize send_index_{0};
};

// ---------------------------------------------------------------------------
//  CRC-32 (ISO-HDLC: reflected polynomial 0xEDB88320, init and final XOR
//  0xFFFFFFFF). Bitwise so it is constexpr, branch-free, and free of tables.
// ---------------------------------------------------------------------------

inline constexpr u32 kCrc32Polynomial = 0xEDB8'8320u;

[[nodiscard]] constexpr u32 crc32(std::span<const std::byte> data) noexcept {
  u32 crc = 0xFFFF'FFFFu;
  for (const std::byte value : data) {
    crc ^= static_cast<u32>(std::to_integer<u8>(value));
    for (u32 bit = 0u; bit < 8u; ++bit) {
      const u32 mask = 0u - (crc & 1u);
      crc = (crc >> 1u) ^ (kCrc32Polynomial & mask);
    }
  }
  return ~crc;
}

// ---------------------------------------------------------------------------
//  ImageHeader — the signed 128-byte image header
// ---------------------------------------------------------------------------

inline constexpr u32 kImageMagic = 0x31474D49u;  // bytes "IMG1" little-endian
inline constexpr u16 kImageHeaderVersion = 1u;
inline constexpr usize kImageHeaderSize = 128u;
inline constexpr usize kImageHashSize = 32u;       // SHA-256 digest size
inline constexpr usize kImageSignatureSize = 64u;  // Ed25519/P-256 raw size
inline constexpr usize kImageHeaderCrcOffset = 0x14u;
inline constexpr usize kImageSignatureOffset = 0x20u;

enum class ImageError : u8 {
  none = 0,
  bad_magic,
  unsupported_header_version,
  bad_length,
  bad_load_address,
  header_crc_mismatch,
  payload_crc_mismatch,
  version_rejected,
};

namespace detail {

constexpr void store_u16(std::span<std::byte> bytes, usize offset,
                         u16 value) noexcept {
  bytes[offset] = static_cast<std::byte>(value & 0xFFu);
  bytes[offset + 1u] = static_cast<std::byte>((value >> 8u) & 0xFFu);
}

constexpr void store_u32(std::span<std::byte> bytes, usize offset,
                         u32 value) noexcept {
  bytes[offset] = static_cast<std::byte>(value & 0xFFu);
  bytes[offset + 1u] = static_cast<std::byte>((value >> 8u) & 0xFFu);
  bytes[offset + 2u] = static_cast<std::byte>((value >> 16u) & 0xFFu);
  bytes[offset + 3u] = static_cast<std::byte>((value >> 24u) & 0xFFu);
}

[[nodiscard]] constexpr u16 load_u16(std::span<const std::byte> bytes,
                                     usize offset) noexcept {
  return static_cast<u16>(
      static_cast<u16>(std::to_integer<u8>(bytes[offset])) |
      static_cast<u16>(static_cast<u16>(std::to_integer<u8>(bytes[offset + 1u]))
                       << 8u));
}

[[nodiscard]] constexpr u32 load_u32(std::span<const std::byte> bytes,
                                     usize offset) noexcept {
  return static_cast<u32>(std::to_integer<u8>(bytes[offset])) |
         (static_cast<u32>(std::to_integer<u8>(bytes[offset + 1u])) << 8u) |
         (static_cast<u32>(std::to_integer<u8>(bytes[offset + 2u])) << 16u) |
         (static_cast<u32>(std::to_integer<u8>(bytes[offset + 3u])) << 24u);
}

}  // namespace detail

// Wire layout, little-endian:
//
//   0x00  u32  magic                    0x18..0x1F  reserved (zero)
//   0x04  u16  header_version           0x20..0x5F  signature[64]
//   0x06  u16  image_version            0x60..0x7F  reserved (zero)
//   0x08  u32  length
//   0x0C  u32  load_address
//   0x10  u32  payload_crc32
//   0x14  u32  header_crc32
struct ImageHeader {
  u32 magic{kImageMagic};
  u16 header_version{kImageHeaderVersion};
  u16 image_version{0};
  u32 length{0};
  u32 load_address{0};
  u32 payload_crc32{0};
  u32 header_crc32{0};
  std::array<std::byte, kImageSignatureSize> signature{};

  [[nodiscard]] static constexpr ImageHeader deserialize(
      std::span<const std::byte, kImageHeaderSize> bytes) noexcept {
    ImageHeader header{};
    header.magic = detail::load_u32(bytes, 0x00u);
    header.header_version = detail::load_u16(bytes, 0x04u);
    header.image_version = detail::load_u16(bytes, 0x06u);
    header.length = detail::load_u32(bytes, 0x08u);
    header.load_address = detail::load_u32(bytes, 0x0Cu);
    header.payload_crc32 = detail::load_u32(bytes, 0x10u);
    header.header_crc32 = detail::load_u32(bytes, 0x14u);
    for (usize i = 0u; i < kImageSignatureSize; ++i) {
      header.signature[i] = bytes[kImageSignatureOffset + i];
    }
    return header;
  }

  [[nodiscard]] constexpr std::array<std::byte, kImageHeaderSize>
  serialize() const noexcept {
    std::array<std::byte, kImageHeaderSize> bytes{};
    detail::store_u32(bytes, 0x00u, magic);
    detail::store_u16(bytes, 0x04u, header_version);
    detail::store_u16(bytes, 0x06u, image_version);
    detail::store_u32(bytes, 0x08u, length);
    detail::store_u32(bytes, 0x0Cu, load_address);
    detail::store_u32(bytes, 0x10u, payload_crc32);
    detail::store_u32(bytes, 0x14u, header_crc32);
    for (usize i = 0u; i < kImageSignatureSize; ++i) {
      bytes[kImageSignatureOffset + i] = signature[i];
    }
    return bytes;
  }

  // CRC-32 over the serialized header with the header_crc32 and signature
  // fields zeroed.
  [[nodiscard]] constexpr u32 compute_header_crc() const noexcept {
    auto bytes = serialize();
    detail::store_u32(bytes, kImageHeaderCrcOffset, 0u);
    for (usize i = 0u; i < kImageSignatureSize; ++i) {
      bytes[kImageSignatureOffset + i] = std::byte{0};
    }
    return crc32(bytes);
  }

  [[nodiscard]] constexpr bool header_crc_ok() const noexcept {
    return compute_header_crc() == header_crc32;
  }

  // The canonical signed message prefix: the serialized header with the
  // signature field zeroed. The verifier hashes this, then the payload, so
  // the length, version, and load address are all inside the signature.
  [[nodiscard]] constexpr std::array<std::byte, kImageHeaderSize>
  signing_bytes() const noexcept {
    auto bytes = serialize();
    for (usize i = 0u; i < kImageSignatureSize; ++i) {
      bytes[kImageSignatureOffset + i] = std::byte{0};
    }
    return bytes;
  }

  // Structural verification: magic, header version, declared length, load
  // address, both CRCs, and the anti-rollback version policy. Authenticity is
  // the verifier policy's job; this check runs first and is public.
  [[nodiscard]] constexpr Expected<void, ImageError> verify(
      std::span<const std::byte> payload, u16 minimum_version) const noexcept {
    if (magic != kImageMagic) {
      return unexpected(ImageError::bad_magic);
    }
    if (header_version != kImageHeaderVersion) {
      return unexpected(ImageError::unsupported_header_version);
    }
    if (length == 0u || static_cast<usize>(length) != payload.size()) {
      return unexpected(ImageError::bad_length);
    }
    if (load_address == 0u || (load_address & 0x7u) != 0u) {
      return unexpected(ImageError::bad_load_address);
    }
    if (!header_crc_ok()) {
      return unexpected(ImageError::header_crc_mismatch);
    }
    if (crc32(payload) != payload_crc32) {
      return unexpected(ImageError::payload_crc_mismatch);
    }
    if (image_version < minimum_version) {
      return unexpected(ImageError::version_rejected);
    }
    return {};
  }
};

// ---------------------------------------------------------------------------
//  DualBankManager — two flash slots, commit word written last
// ---------------------------------------------------------------------------

enum class SlotId : u8 { a = 0, b = 1 };

enum class SlotState : u8 {
  erased = 0,
  staging = 1,  // words written, no commit word: a torn update
  valid = 2,    // commit word present
};

enum class BankError : u8 {
  none = 0,
  out_of_range,        // word index beyond the slot
  commit_record,       // the commit record is written only by commit()
  not_erased,          // a flash word is programmed once per erase cycle
  already_committed,   // the slot already carries a commit word
  erased,              // commit on a slot with no content
  no_bootable_slot,    // neither slot carries a commit word
  nothing_to_roll_back,
};

struct SlotStatus {
  SlotState state{SlotState::erased};
  u32 version{0};
  u32 payload_crc32{0};

  [[nodiscard]] constexpr bool bootable() const noexcept {
    return state == SlotState::valid;
  }
};

template <usize SlotBytes>
class DualBankManager {
  static_assert(SlotBytes >= 128u, "a slot holds at least one header");
  static_assert(SlotBytes % 4u == 0u, "a slot is word-aligned");

 public:
  static constexpr usize kWords = SlotBytes / 4u;
  static constexpr usize kCommitRecordWords = 3u;
  static constexpr usize kProgramWords = kWords - kCommitRecordWords;
  static constexpr usize kCommitCrcIndex = kProgramWords;
  static constexpr usize kCommitVersionIndex = kProgramWords + 1u;
  static constexpr usize kCommitWordIndex = kProgramWords + 2u;
  static constexpr u32 kErasedWord = 0xFFFF'FFFFu;
  // Little-endian byte sequence 'V', 'A', 'L', 'I'.
  static constexpr u32 kCommitWord = 0x494C'4156u;

  using SlotWords = std::array<u32, kWords>;
  using Image = std::array<SlotWords, 2u>;

  constexpr DualBankManager() noexcept {
    for (SlotWords& slot : flash_) {
      slot.fill(kErasedWord);
    }
  }

  constexpr explicit DualBankManager(const Image& image) noexcept
      : flash_{image} {}

  [[nodiscard]] static constexpr usize index_of(SlotId slot) noexcept {
    return static_cast<usize>(slot);
  }

  [[nodiscard]] static constexpr SlotId other(SlotId slot) noexcept {
    return slot == SlotId::a ? SlotId::b : SlotId::a;
  }

  [[nodiscard]] constexpr const Image& image() const noexcept {
    return flash_;
  }

  [[nodiscard]] constexpr u32 rollback_count() const noexcept {
    return rollback_count_;
  }

  [[nodiscard]] constexpr bool is_erased(SlotId slot) const noexcept {
    for (const u32 word : flash_[index_of(slot)]) {
      if (word != kErasedWord) {
        return false;
      }
    }
    return true;
  }

  [[nodiscard]] constexpr bool committed(SlotId slot) const noexcept {
    return flash_[index_of(slot)][kCommitWordIndex] == kCommitWord;
  }

  // Programmed words and no commit word: the signature of a power loss
  // between the last program word and the commit word.
  [[nodiscard]] constexpr bool torn(SlotId slot) const noexcept {
    return !is_erased(slot) && !committed(slot);
  }

  [[nodiscard]] constexpr SlotStatus status(SlotId slot) const noexcept {
    SlotStatus result{};
    if (committed(slot)) {
      result.state = SlotState::valid;
      result.version = flash_[index_of(slot)][kCommitVersionIndex];
      result.payload_crc32 = flash_[index_of(slot)][kCommitCrcIndex];
    } else if (!is_erased(slot)) {
      result.state = SlotState::staging;
    }
    return result;
  }

  // Erase is idempotent and never fails in the model; a real driver returns
  // the flash controller's status word here.
  constexpr void erase(SlotId slot) noexcept {
    flash_[index_of(slot)].fill(kErasedWord);
  }

  // Program one word outside the commit record. A flash cell is written once
  // per erase cycle; programming an erased value is a no-op.
  [[nodiscard]] constexpr Expected<void, BankError> program_word(
      SlotId slot, usize word_index, u32 value) noexcept {
    if (word_index >= kProgramWords) {
      return unexpected(BankError::commit_record);
    }
    if (committed(slot)) {
      return unexpected(BankError::already_committed);
    }
    u32& cell = flash_[index_of(slot)][word_index];
    if (value != kErasedWord && cell != kErasedWord) {
      return unexpected(BankError::not_erased);
    }
    cell = value;
    return {};
  }

  // Write the commit record: payload CRC, then version, then the commit word.
  // The commit word is one atomic write and is written last, so a power loss
  // anywhere earlier leaves the slot staging, never valid.
  [[nodiscard]] constexpr Expected<void, BankError> commit(
      SlotId slot, u32 version, u32 payload_crc32) noexcept {
    if (committed(slot)) {
      return unexpected(BankError::already_committed);
    }
    if (is_erased(slot)) {
      return unexpected(BankError::erased);
    }
    u32* words = flash_[index_of(slot)].data();
    if (words[kCommitCrcIndex] != kErasedWord ||
        words[kCommitVersionIndex] != kErasedWord) {
      return unexpected(BankError::not_erased);
    }
    words[kCommitCrcIndex] = payload_crc32;
    words[kCommitVersionIndex] = version;
    words[kCommitWordIndex] = kCommitWord;
    return {};
  }

  // The committed slot with the highest version, or an error when neither
  // slot is valid.
  [[nodiscard]] constexpr Expected<SlotId, BankError>
  select_boot_slot() const noexcept {
    const bool a = committed(SlotId::a);
    const bool b = committed(SlotId::b);
    if (a && b) {
      return flash_[0u][kCommitVersionIndex] >= flash_[1u][kCommitVersionIndex]
                 ? SlotId::a
                 : SlotId::b;
    }
    if (a) {
      return SlotId::a;
    }
    if (b) {
      return SlotId::b;
    }
    return unexpected(BankError::no_bootable_slot);
  }

  // Recovery after an interrupted update: erase every staging slot, leave the
  // committed slot untouched, and increment the monotonic rollback counter.
  [[nodiscard]] constexpr Expected<SlotId, BankError> rollback() noexcept {
    const auto boot = select_boot_slot();
    if (!boot.has_value()) {
      return unexpected(BankError::no_bootable_slot);
    }
    bool rolled = false;
    if (torn(SlotId::a)) {
      erase(SlotId::a);
      rolled = true;
    }
    if (torn(SlotId::b)) {
      erase(SlotId::b);
      rolled = true;
    }
    if (!rolled) {
      return unexpected(BankError::nothing_to_roll_back);
    }
    ++rollback_count_;
    return boot.value();
  }

 private:
  Image flash_{};
  u32 rollback_count_{0};
};

// ---------------------------------------------------------------------------
//  SecureBootloader — reassemble, verify, then program
// ---------------------------------------------------------------------------

enum class UpdateState : u8 {
  idle = 0,
  receiving = 1,
  staged = 2,     // complete image in RAM, unverified
  installed = 3,  // verified and committed to a slot
  refused = 4,
};

enum class BootRefusal : u8 {
  none = 0,
  incomplete_transfer,
  bad_magic,
  unsupported_header_version,
  bad_length,
  bad_load_address,
  header_crc_mismatch,
  payload_crc_mismatch,
  version_rejected,
  signature_invalid,
  flash_error,
};

struct InstallReport {
  SlotId slot{SlotId::a};
  u16 version{0};
  u32 payload_crc32{0};
  usize words_programmed{0};
};

// The policy seam: production supplies the platform's ECDSA/Ed25519 verifier
// with the same call shape, so the bootloader dispatches statically and takes
// no virtual call.
template <typename Verifier>
concept SignatureVerifier = requires(
    const Verifier& verifier, std::span<const std::byte> signing_header,
    std::span<const std::byte> payload,
    const std::array<std::byte, kImageSignatureSize>& signature) {
  {
    verifier.verify(signing_header, payload, signature)
  } -> std::convertible_to<bool>;
};

[[nodiscard]] constexpr BootRefusal refusal_of(ImageError error) noexcept {
  switch (error) {
    case ImageError::none:
      return BootRefusal::none;
    case ImageError::bad_magic:
      return BootRefusal::bad_magic;
    case ImageError::unsupported_header_version:
      return BootRefusal::unsupported_header_version;
    case ImageError::bad_length:
      return BootRefusal::bad_length;
    case ImageError::bad_load_address:
      return BootRefusal::bad_load_address;
    case ImageError::header_crc_mismatch:
      return BootRefusal::header_crc_mismatch;
    case ImageError::payload_crc_mismatch:
      return BootRefusal::payload_crc_mismatch;
    case ImageError::version_rejected:
      return BootRefusal::version_rejected;
  }
  return BootRefusal::incomplete_transfer;
}

template <SignatureVerifier Verifier, usize SlotBytes, usize MaxImageBytes = 3840u>
class SecureBootloader {
  static_assert(kImageHeaderSize + MaxImageBytes <= kMaxIsoTpPayload,
                "header plus image must fit the 12-bit ISO-TP length");
  static_assert(SlotBytes >= kImageHeaderSize + MaxImageBytes + 3u * sizeof(u32),
                "the slot must hold the header, the image, and the commit "
                "record");

 public:
  using Manager = DualBankManager<SlotBytes>;
  using Engine = IsoTpEngine<kImageHeaderSize + MaxImageBytes>;

  struct Config {
    u32 slot_a_base{0x0802'0000u};
    u32 slot_b_base{0x0804'0000u};
    u16 minimum_version{1u};
    u8 block_size{0};
    u8 separation_time{0};
    u32 n_bs_timeout_us{kDefaultNBsTimeoutUs};
    u32 n_cr_timeout_us{kDefaultNCrTimeoutUs};
  };

  constexpr SecureBootloader() noexcept = default;

  constexpr explicit SecureBootloader(const Manager& manager) noexcept
      : manager_{manager} {}

  constexpr void configure(const Config& config) noexcept {
    config_ = config;
    typename Engine::Config engine_config{};
    engine_config.block_size = config.block_size;
    engine_config.separation_time = config.separation_time;
    engine_config.n_bs_timeout_us = config.n_bs_timeout_us;
    engine_config.n_cr_timeout_us = config.n_cr_timeout_us;
    engine_.configure(engine_config);
  }

  [[nodiscard]] constexpr const Config& config() const noexcept {
    return config_;
  }

  [[nodiscard]] constexpr UpdateState state() const noexcept { return state_; }

  [[nodiscard]] constexpr const Manager& manager() const noexcept {
    return manager_;
  }

  // Direct flash access for the platform's programming path and for tests
  // that simulate a power loss between the last program word and the commit.
  [[nodiscard]] constexpr Manager& manager() noexcept { return manager_; }

  [[nodiscard]] constexpr u16 minimum_version() const noexcept {
    return minimum_version_;
  }

  [[nodiscard]] constexpr FlowControl flow_control() const noexcept {
    return engine_.flow_control_to_send();
  }

  [[nodiscard]] constexpr bool flow_control_due() const noexcept {
    return engine_.flow_control_due();
  }

  constexpr void flow_control_sent() noexcept { engine_.flow_control_sent(); }

  // A refused or completed session ends; reset re-arms the engine for the
  // next transfer. The anti-rollback floor in minimum_version_ persists.
  constexpr void reset() noexcept {
    engine_.reset();
    state_ = UpdateState::idle;
  }

  // One received frame from the bus. Frames are accepted only while a session
  // is idle or mid-reassembly; after staging, install, or refusal the session
  // must be reset. Transport failures abort the update and leave flash
  // untouched.
  [[nodiscard]] constexpr Expected<IsoTpEvent, IsoTpError> accept_frame(
      std::span<const std::byte> frame, u32 now_us) noexcept {
    if (state_ != UpdateState::idle && state_ != UpdateState::receiving) {
      return unexpected(IsoTpError::busy);
    }
    const auto result = engine_.accept(frame, now_us);
    if (!result.has_value()) {
      state_ = UpdateState::refused;
      return result;
    }
    switch (result.value()) {
      case IsoTpEvent::started:
      case IsoTpEvent::progressed:
        state_ = UpdateState::receiving;
        break;
      case IsoTpEvent::complete:
        state_ = UpdateState::staged;
        break;
      case IsoTpEvent::flow_control:
      case IsoTpEvent::wait:
      default:
        break;
    }
    return result;
  }

  // The one gate to flash: structural checks, load address, version policy,
  // then the signature. Nothing is erased or programmed before the verifier
  // returns true.
  [[nodiscard]] constexpr Expected<InstallReport, BootRefusal> install(
      const Verifier& verifier) noexcept {
    if (state_ != UpdateState::staged) {
      return unexpected(BootRefusal::incomplete_transfer);
    }
    const std::span<const std::byte> bytes = engine_.payload();
    if (bytes.size() < kImageHeaderSize) {
      state_ = UpdateState::refused;
      return unexpected(BootRefusal::bad_length);
    }
    const ImageHeader header =
        ImageHeader::deserialize(bytes.first<kImageHeaderSize>());
    const std::span<const std::byte> payload = bytes.subspan(kImageHeaderSize);

    const auto structural = header.verify(payload, minimum_version_);
    if (!structural.has_value()) {
      state_ = UpdateState::refused;
      return unexpected(refusal_of(structural.error()));
    }

    const auto target = manager_.select_boot_slot();
    const SlotId destination =
        target.has_value() ? Manager::other(target.value()) : SlotId::a;
    const u32 base = destination == SlotId::a ? config_.slot_a_base
                                              : config_.slot_b_base;
    if (header.load_address != base) {
      state_ = UpdateState::refused;
      return unexpected(BootRefusal::bad_load_address);
    }

    if (!verifier.verify(header.signing_bytes(), payload, header.signature)) {
      state_ = UpdateState::refused;
      return unexpected(BootRefusal::signature_invalid);
    }

    // Signature verified: only now may flash be touched.
    manager_.erase(destination);
    usize words = 0u;
    const auto header_bytes = header.serialize();
    for (usize i = 0u; i < kImageHeaderSize / 4u; ++i) {
      const auto written =
          manager_.program_word(destination, i,
                                detail::load_u32(header_bytes, i * 4u));
      if (!written.has_value()) {
        state_ = UpdateState::refused;
        return unexpected(BootRefusal::flash_error);
      }
      ++words;
    }
    for (usize offset = 0u; offset < payload.size(); offset += 4u) {
      u32 word = 0xFFFF'FFFFu;
      for (usize i = 0u; i < 4u && offset + i < payload.size(); ++i) {
        const u32 shift = static_cast<u32>(i) * 8u;
        word = (word & ~(0xFFu << shift)) |
               (static_cast<u32>(std::to_integer<u8>(payload[offset + i]))
                << shift);
      }
      const auto written = manager_.program_word(
          destination, (kImageHeaderSize + offset) / 4u, word);
      if (!written.has_value()) {
        state_ = UpdateState::refused;
        return unexpected(BootRefusal::flash_error);
      }
      ++words;
    }
    const auto committed = manager_.commit(
        destination, static_cast<u32>(header.image_version), header.payload_crc32);
    if (!committed.has_value()) {
      state_ = UpdateState::refused;
      return unexpected(BootRefusal::flash_error);
    }
    if (header.image_version < 0xFFFFu) {
      minimum_version_ = static_cast<u16>(header.image_version + 1u);
    }
    state_ = UpdateState::installed;
    return InstallReport{destination, header.image_version, header.payload_crc32,
                         words};
  }

  // Boot-time recovery: erase a torn staging slot and report the slot to run.
  [[nodiscard]] constexpr Expected<SlotId, BankError> recover() noexcept {
    return manager_.rollback();
  }

 private:
  Manager manager_{};
  Engine engine_{};
  Config config_{};
  UpdateState state_{UpdateState::idle};
  u16 minimum_version_{1u};
};

}  // namespace embedded::boot
