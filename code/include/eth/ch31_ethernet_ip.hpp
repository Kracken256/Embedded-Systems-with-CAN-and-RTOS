#pragma once
// ---------------------------------------------------------------------------
//  EtherNet/IP encapsulation, CIP paths, sessions, and implicit I/O timing.
//
//  EtherNet/IP carries CIP over two transports:
//
//    explicit messaging : TCP port 44818, encapsulation commands 0x006F/0x0070
//    implicit I/O       : UDP port 2222, class 0/1 producer/consumer frames
//    discovery          : UDP port 44818, ListIdentity / ListServices
//
//  The encapsulation header is a fixed 24-byte little-endian record. The CIP
//  path is a sequence of logical segments (class, instance, attribute) whose
//  value width is encoded in the segment byte.
//
//  This header models the parts that determine determinism: the header
//  contract, the session handshake, the path encoding, and the RPI/watchdog
//  arithmetic of a fixed connection table. It does not touch a MAC, a socket,
//  or a PHY; those belong to `embedded::hal::eth` (Chapter 28).
//
//  MISRA C++:2023 intent: explicit-width types, explicit narrowing, no heap,
//  no exception, no RTTI, no virtual dispatch, no global mutable state. Every
//  fallible operation returns `Expected<T, EthernetIpError>`.
// ---------------------------------------------------------------------------

#include <array>
#include <span>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "eth/eth_types.hpp"

namespace embedded::proto::ethernet_ip {

// The 24-byte encapsulation header and the fixed engine buffers. The maximum
// encapsulation body is 65511 bytes (0xFFE7): the largest TCP payload minus
// the 24-byte header, which is the ODVA framing limit. The host-side engine
// keeps a smaller explicit buffer so a frame fits in SRAM without a pool.
inline constexpr usize kEncapsulationHeaderSize = 24u;
inline constexpr u16 kMaxEncapsulationPayload = 65511u;
inline constexpr usize kMaxExplicitPayload = 256u;
inline constexpr usize kMaxEncapsulationDatagram =
    kEncapsulationHeaderSize + kMaxExplicitPayload;
inline constexpr usize kMaxCipPathBytes = 16u;

// Error stages are ordered by the layer that rejects the request: header,
// session, path, connection, timing, CIP service, synchronization.
enum class EthernetIpError : u8 {
  none = 0,
  bad_command = 1,
  bad_length = 2,
  bad_session = 3,
  bad_path = 4,
  connection_closed = 5,
  rpi_violation = 6,
  jitter_exceeded = 7,
  cip_service = 8,
  duplicate_connection = 9,
  sync_lost = 10,
};

// Encapsulation commands carried in the first two header bytes. ListServices,
// ListIdentity, and ListInterfaces are discovery; RegisterSession and
// UnRegisterSession own the TCP session; SendRRData carries an unconnected
// explicit request or reply; SendUnitData carries a connected explicit
// message whose CPF address item names the connection ID.
enum class EipCommand : u16 {
  nop = 0x0000u,
  list_services = 0x0004u,
  list_identity = 0x0063u,
  list_interfaces = 0x0064u,
  register_session = 0x0065u,
  unregister_session = 0x0066u,
  send_rr_data = 0x006Fu,
  send_unit_data = 0x0070u,
};

// The TCP session state. A session is not usable until the RegisterSession
// reply has been accepted; the handle is the identity every later explicit
// request must carry.
enum class EipSessionState : u8 {
  closed = 0,
  registering = 1,
  open = 2,
  closing = 3,
};

// The 24-byte EtherNet/IP encapsulation header. Fields are stored in host
// order and encoded little-endian, one byte at a time, so the wire form does
// not depend on the compiler's structure layout.
//
// The `length` field counts the bytes after this header, not the header
// itself. `decode` enforces that relationship against the complete datagram.
struct EncapsulationHeader {
  EipCommand command{EipCommand::nop};
  u16 length{0};
  u32 session_handle{0};
  u32 status{0};
  std::array<u8, 8> sender_context{};
  u32 options{0};

  [[nodiscard]] static constexpr bool is_known_command(u16 raw) noexcept {
    switch (raw) {
      case static_cast<u16>(EipCommand::nop):
      case static_cast<u16>(EipCommand::list_services):
      case static_cast<u16>(EipCommand::list_identity):
      case static_cast<u16>(EipCommand::list_interfaces):
      case static_cast<u16>(EipCommand::register_session):
      case static_cast<u16>(EipCommand::unregister_session):
      case static_cast<u16>(EipCommand::send_rr_data):
      case static_cast<u16>(EipCommand::send_unit_data):
        return true;
      default:
        return false;
    }
  }

  [[nodiscard]] constexpr bool length_matches(usize payload_size) const noexcept {
    return static_cast<usize>(length) == payload_size;
  }

  // Encode the header into its 24-byte wire form. A header whose command is
  // not in the command set, or whose body length exceeds the ODVA limit, is
  // rejected before a single byte is produced.
  [[nodiscard]] constexpr Expected<std::array<u8, kEncapsulationHeaderSize>,
                                   EthernetIpError>
  encode() const noexcept {
    if (!is_known_command(static_cast<u16>(command))) {
      return unexpected(EthernetIpError::bad_command);
    }
    if (length > kMaxEncapsulationPayload) {
      return unexpected(EthernetIpError::bad_length);
    }

    std::array<u8, kEncapsulationHeaderSize> out{};
    write_u16(out, 0u, static_cast<u16>(command));
    write_u16(out, 2u, length);
    write_u32(out, 4u, session_handle);
    write_u32(out, 8u, status);
    for (usize i = 0u; i < sender_context.size(); ++i) {
      out[12u + i] = sender_context[i];
    }
    write_u32(out, 20u, options);
    return out;
  }

  // Decode a complete encapsulation datagram. The span must contain exactly
  // the 24-byte header plus `length` body bytes; a short header, an unknown
  // command, and a mismatched length are distinct errors.
  [[nodiscard]] static constexpr Expected<EncapsulationHeader, EthernetIpError>
  decode(std::span<const u8> datagram) noexcept {
    if (datagram.size() < kEncapsulationHeaderSize) {
      return unexpected(EthernetIpError::bad_length);
    }
    const u16 raw_command = read_u16(datagram, 0u);
    if (!is_known_command(raw_command)) {
      return unexpected(EthernetIpError::bad_command);
    }
    const u16 body_length = read_u16(datagram, 2u);
    if (body_length > kMaxEncapsulationPayload) {
      return unexpected(EthernetIpError::bad_length);
    }
    const usize expected_size =
        kEncapsulationHeaderSize + static_cast<usize>(body_length);
    if (datagram.size() != expected_size) {
      return unexpected(EthernetIpError::bad_length);
    }

    EncapsulationHeader header{};
    header.command = static_cast<EipCommand>(raw_command);
    header.length = body_length;
    header.session_handle = read_u32(datagram, 4u);
    header.status = read_u32(datagram, 8u);
    for (usize i = 0u; i < header.sender_context.size(); ++i) {
      header.sender_context[i] = datagram[12u + i];
    }
    header.options = read_u32(datagram, 20u);
    return header;
  }

 private:
  static constexpr void write_u16(
      std::array<u8, kEncapsulationHeaderSize>& out, usize offset,
      u16 value) noexcept {
    out[offset] = static_cast<u8>(value & 0xFFu);
    out[offset + 1u] = static_cast<u8>((value >> 8u) & 0xFFu);
  }

  static constexpr void write_u32(
      std::array<u8, kEncapsulationHeaderSize>& out, usize offset,
      u32 value) noexcept {
    for (usize i = 0u; i < 4u; ++i) {
      out[offset + i] =
          static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu);
    }
  }

  [[nodiscard]] static constexpr u16 read_u16(std::span<const u8> in,
                                               usize offset) noexcept {
    const u16 low = static_cast<u16>(in[offset]);
    const u16 high = static_cast<u16>(in[offset + 1u]);
    return static_cast<u16>(low | static_cast<u16>(high << 8u));
  }

  [[nodiscard]] static constexpr u32 read_u32(std::span<const u8> in,
                                               usize offset) noexcept {
    u32 value = 0u;
    for (usize i = 0u; i < 4u; ++i) {
      value |= static_cast<u32>(in[offset + i])
               << (8u * static_cast<u32>(i));
    }
    return value;
  }
};

// A CIP logical-segment value width. The low two bits of the segment byte
// select one, two, or four value bytes; the reserved code 3 is rejected.
enum class CipSegmentWidth : u8 {
  eight_bit = 0,
  sixteen_bit = 1,
  thirty_two_bit = 2,
};

// The encoded path plus its actual length. The array is one byte larger than
// the largest legal three-segment path (3 x (1 + 4) = 15 bytes) so a sentinel
// is never needed.
struct CipPathBytes {
  std::array<u8, kMaxCipPathBytes> bytes{};
  u8 length{0};
};

// A CIP class/instance/attribute path. The declared widths are part of the
// encoding: a value that does not fit its declared width is rejected instead
// of being silently widened. `make` selects the smallest legal width.
//
// The format byte is 0x20 | (logical type << 2) | width code. This model uses
// logical type 0 for class (0x20/0x21/0x22), type 1 for instance
// (0x24/0x25/0x26), and type 4 for attribute (0x30/0x31/0x32).
struct CipPath {
  u32 class_id{0};
  u32 instance_id{0};
  u32 attribute_id{0};
  CipSegmentWidth class_width{CipSegmentWidth::eight_bit};
  CipSegmentWidth instance_width{CipSegmentWidth::eight_bit};
  CipSegmentWidth attribute_width{CipSegmentWidth::eight_bit};
  bool has_attribute{false};

  [[nodiscard]] static constexpr CipSegmentWidth width_for(
      u32 value) noexcept {
    if (value <= 0xFFu) {
      return CipSegmentWidth::eight_bit;
    }
    if (value <= 0xFFFFu) {
      return CipSegmentWidth::sixteen_bit;
    }
    return CipSegmentWidth::thirty_two_bit;
  }

  [[nodiscard]] static constexpr CipPath make(u32 class_id, u32 instance_id,
                                              u32 attribute_id = 0u,
                                              bool has_attribute = false) noexcept {
    CipPath path{};
    path.class_id = class_id;
    path.instance_id = instance_id;
    path.attribute_id = attribute_id;
    path.class_width = width_for(class_id);
    path.instance_width = width_for(instance_id);
    path.attribute_width = width_for(attribute_id);
    path.has_attribute = has_attribute;
    return path;
  }

  // Encode class, instance, and (when present) attribute as logical segments.
  // The order is fixed: class before instance before attribute. A zero class,
  // a reserved width, or a value wider than its declared segment is bad_path.
  [[nodiscard]] constexpr Expected<CipPathBytes, EthernetIpError>
  encode() const noexcept {
    if (class_id == 0u) {
      return unexpected(EthernetIpError::bad_path);
    }
    if (!value_fits(class_id, class_width) ||
        !value_fits(instance_id, instance_width) ||
        (has_attribute && !value_fits(attribute_id, attribute_width))) {
      return unexpected(EthernetIpError::bad_path);
    }

    CipPathBytes out{};
    usize position = 0u;
    if (!append_segment(out, position, 0u, class_id, class_width) ||
        !append_segment(out, position, 1u, instance_id, instance_width)) {
      return unexpected(EthernetIpError::bad_path);
    }
    if (has_attribute) {
      if (!append_segment(out, position, 4u, attribute_id, attribute_width)) {
        return unexpected(EthernetIpError::bad_path);
      }
    }
    out.length = static_cast<u8>(position);
    return out;
  }

  // Decode a path made only of logical segments. The class segment is
  // mandatory, the instance segment is mandatory, and the attribute segment
  // is optional but must follow the instance in order. Any other segment
  // type, a duplicate, or a trailing byte is bad_path.
  [[nodiscard]] static constexpr Expected<CipPath, EthernetIpError>
  decode(std::span<const u8> bytes) noexcept {
    if (bytes.empty()) {
      return unexpected(EthernetIpError::bad_path);
    }

    CipPath path{};
    usize position = 0u;
    u8 stage = 0u;  // 0 = expect class, 1 = instance, 2 = attribute, 3 = done
    while (position < bytes.size()) {
      const u8 segment = bytes[position];
      if ((segment & 0xE0u) != 0x20u) {
        return unexpected(EthernetIpError::bad_path);
      }
      const u8 type = static_cast<u8>((segment >> 2u) & 0x07u);
      const u8 size_code = static_cast<u8>(segment & 0x03u);
      if (size_code == 3u) {
        return unexpected(EthernetIpError::bad_path);
      }
      const usize value_bytes = (size_code == 0u) ? 1u
                                : (size_code == 1u) ? 2u
                                                    : 4u;
      if (position + 1u + value_bytes > bytes.size()) {
        return unexpected(EthernetIpError::bad_path);
      }

      u32 value = 0u;
      for (usize i = 0u; i < value_bytes; ++i) {
        value |= static_cast<u32>(bytes[position + 1u + i])
                 << (8u * static_cast<u32>(i));
      }
      position += 1u + value_bytes;
      const CipSegmentWidth width =
          static_cast<CipSegmentWidth>(size_code);

      if (type == 0u) {
        if (stage != 0u || value == 0u) {
          return unexpected(EthernetIpError::bad_path);
        }
        path.class_id = value;
        path.class_width = width;
        stage = 1u;
      } else if (type == 1u) {
        if (stage != 1u) {
          return unexpected(EthernetIpError::bad_path);
        }
        path.instance_id = value;
        path.instance_width = width;
        stage = 2u;
      } else if (type == 4u) {
        if (stage != 2u) {
          return unexpected(EthernetIpError::bad_path);
        }
        path.attribute_id = value;
        path.attribute_width = width;
        path.has_attribute = true;
        stage = 3u;
      } else {
        return unexpected(EthernetIpError::bad_path);
      }
    }

    if (stage < 2u) {
      return unexpected(EthernetIpError::bad_path);
    }
    return path;
  }

 private:
  [[nodiscard]] static constexpr usize width_bytes(
      CipSegmentWidth width) noexcept {
    switch (width) {
      case CipSegmentWidth::eight_bit:
        return 1u;
      case CipSegmentWidth::sixteen_bit:
        return 2u;
      case CipSegmentWidth::thirty_two_bit:
        return 4u;
    }
    return 0u;
  }

  [[nodiscard]] static constexpr bool value_fits(u32 value,
                                                  CipSegmentWidth width) noexcept {
    switch (width) {
      case CipSegmentWidth::eight_bit:
        return value <= 0xFFu;
      case CipSegmentWidth::sixteen_bit:
        return value <= 0xFFFFu;
      case CipSegmentWidth::thirty_two_bit:
        return true;
    }
    return false;
  }

  [[nodiscard]] static constexpr bool append_segment(
      CipPathBytes& out, usize& position, u8 type, u32 value,
      CipSegmentWidth width) noexcept {
    const u8 width_code = static_cast<u8>(width);
    if (width_code > 2u) {
      return false;
    }
    const usize value_bytes = width_bytes(width);
    if (value_bytes == 0u ||
        position + 1u + value_bytes > kMaxCipPathBytes) {
      return false;
    }
    out.bytes[position] =
        static_cast<u8>(0x20u | (static_cast<u8>(type) << 2u) | width_code);
    ++position;
    for (usize i = 0u; i < value_bytes; ++i) {
      out.bytes[position] =
          static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu);
      ++position;
    }
    return true;
  }
};

// The type of a registered connection. Explicit messaging is class 3 and
// runs over TCP; implicit I/O is class 0 or 1 and runs over UDP port 2222.
enum class EipConnectionKind : u8 {
  explicit_messaging = 0,
  implicit_io = 1,
};

enum class EipIoClass : u8 {
  class_0 = 0,
  class_1 = 1,
  class_3 = 3,
};

// One row of the fixed connection table. The first group is configuration;
// the second group is state that `EthernetIpEngine::service` advances.
//
// For an implicit connection `o_to_t_id` is the ID allocated by the
// originator and carried on originator-to-target frames; `t_to_o_id` is the
// ID allocated by the target and carried on target-to-originator frames. Both
// are nonzero and distinct. An explicit connection uses the engine's session
// handle instead and leaves `t_to_o_id` at zero.
struct EipConnection {
  u32 o_to_t_id{0};
  u32 t_to_o_id{0};
  EipConnectionKind kind{EipConnectionKind::explicit_messaging};
  EipIoClass io_class{EipIoClass::class_3};
  u32 rpi_us{0};
  u32 watchdog_us{0};
  u32 jitter_tolerance_us{0};
  u16 o_to_t_size{0};
  u16 t_to_o_size{0};

  u64 expected_us{0};
  u64 last_service_us{0};
  u32 max_jitter_us{0};
  u32 service_count{0};
  bool open{false};
  bool armed{false};

  [[nodiscard]] static constexpr u32 watchdog_us_for(u32 rpi_us,
                                                      u8 multiplier) noexcept {
    if (rpi_us == 0u || multiplier == 0u) {
      return 0u;
    }
    const u64 product = static_cast<u64>(rpi_us) *
                        static_cast<u64>(multiplier);
    return product > 0xFFFF'FFFFull ? 0xFFFF'FFFFu
                                    : static_cast<u32>(product);
  }

  [[nodiscard]] constexpr u64 next_expected_us() const noexcept {
    return expected_us;
  }

  [[nodiscard]] constexpr u64 watchdog_deadline_us() const noexcept {
    return last_service_us + static_cast<u64>(watchdog_us);
  }

  // The validation stage, exposed so the engine and the host test agree on
  // which parameter was refused. A zero connection ID, a class 3 implicit
  // connection, and a zero or reused reverse ID are CIP connection-manager
  // refusals; a zero RPI, a jitter tolerance at least as large as the RPI, or
  // an impossible watchdog is rpi_violation; a zero frame size is bad_length.
  [[nodiscard]] static constexpr EthernetIpError validation_error(
      const EipConnection& connection) noexcept {
    if (connection.o_to_t_id == 0u) {
      return EthernetIpError::cip_service;
    }
    if (connection.kind == EipConnectionKind::explicit_messaging) {
      if (connection.io_class != EipIoClass::class_3) {
        return EthernetIpError::cip_service;
      }
      return EthernetIpError::none;
    }
    if (connection.io_class != EipIoClass::class_0 &&
        connection.io_class != EipIoClass::class_1) {
      return EthernetIpError::cip_service;
    }
    if (connection.rpi_us == 0u ||
        connection.jitter_tolerance_us >= connection.rpi_us ||
        connection.watchdog_us < connection.rpi_us) {
      return EthernetIpError::rpi_violation;
    }
    if (connection.t_to_o_id == 0u ||
        connection.t_to_o_id == connection.o_to_t_id) {
      return EthernetIpError::cip_service;
    }
    if (connection.o_to_t_size == 0u || connection.t_to_o_size == 0u) {
      return EthernetIpError::bad_length;
    }
    return EthernetIpError::none;
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    return validation_error(*this) == EthernetIpError::none;
  }
};

// A complete explicit-message datagram. The engine owns the storage; the
// caller never sees a heap allocation. `size` counts the header and payload.
struct EipDatagram {
  std::array<u8, kMaxEncapsulationDatagram> bytes{};
  u16 size{0};
};

// The TCP session handshake and handle generation. The handle is a nonzero
// monotonic token, not a security capability: it proves that the sender has
// completed RegisterSession, nothing more.
class CipSession {
 public:
  static constexpr u32 kDefaultHandleSeed = 0x0000'0001u;

  constexpr CipSession() noexcept = default;

  constexpr explicit CipSession(u32 handle_seed) noexcept
      : next_handle_(handle_seed == 0u ? kDefaultHandleSeed : handle_seed) {}

  // closed -> registering. The returned handle is the value the server puts
  // in the RegisterSession reply; it becomes valid only after confirm_open().
  [[nodiscard]] constexpr Expected<u32, EthernetIpError> open() noexcept {
    switch (state_) {
      case EipSessionState::closed:
        state_ = EipSessionState::registering;
        handle_ = next_handle();
        return handle_;
      case EipSessionState::registering:
      case EipSessionState::open:
      case EipSessionState::closing:
        return unexpected(EthernetIpError::bad_session);
    }
    return unexpected(EthernetIpError::bad_session);
  }

  // registering -> open, after the RegisterSession reply has been checked.
  [[nodiscard]] constexpr Expected<void, EthernetIpError>
  confirm_open() noexcept {
    switch (state_) {
      case EipSessionState::registering:
        state_ = EipSessionState::open;
        return {};
      case EipSessionState::closed:
      case EipSessionState::open:
      case EipSessionState::closing:
        return unexpected(EthernetIpError::bad_session);
    }
    return unexpected(EthernetIpError::bad_session);
  }

  // open -> closing, after UnRegisterSession has been queued.
  [[nodiscard]] constexpr Expected<void, EthernetIpError> close() noexcept {
    switch (state_) {
      case EipSessionState::open:
        state_ = EipSessionState::closing;
        return {};
      case EipSessionState::closed:
      case EipSessionState::registering:
      case EipSessionState::closing:
        return unexpected(EthernetIpError::bad_session);
    }
    return unexpected(EthernetIpError::bad_session);
  }

  // closing -> closed. The handle is cleared only when the local close is
  // complete, so a late explicit reply can still be matched to its session.
  [[nodiscard]] constexpr Expected<void, EthernetIpError>
  confirm_close() noexcept {
    switch (state_) {
      case EipSessionState::closing:
        state_ = EipSessionState::closed;
        handle_ = 0u;
        return {};
      case EipSessionState::closed:
      case EipSessionState::registering:
      case EipSessionState::open:
        return unexpected(EthernetIpError::bad_session);
    }
    return unexpected(EthernetIpError::bad_session);
  }

  [[nodiscard]] constexpr EipSessionState state() const noexcept {
    return state_;
  }

  [[nodiscard]] constexpr u32 handle() const noexcept { return handle_; }

 private:
  [[nodiscard]] constexpr u32 next_handle() noexcept {
    u32 candidate = next_handle_;
    ++next_handle_;
    if (next_handle_ == 0u) {
      next_handle_ = kDefaultHandleSeed;
    }
    if (candidate == 0u) {
      candidate = kDefaultHandleSeed;
    }
    return candidate;
  }

  EipSessionState state_{EipSessionState::closed};
  u32 handle_{0};
  u32 next_handle_{kDefaultHandleSeed};
};

// A fixed-capacity connection table plus one TCP session. The engine is a
// value type: copying it copies the table, which makes a host test and a
// rollback snapshot deterministic. Capacity is a compile-time bound, never a
// heap request.
//
// `register_connection` performs the CIP connection-manager admission check,
// `service` performs the per-RPI timing check, and `send_explicit` builds the
// encapsulation datagram that the TCP transport would hand to the MAC.
template <usize Capacity = 16u>
class EthernetIpEngine {
 public:
  static_assert(Capacity > 0u,
                "EthernetIpEngine needs at least one connection slot");
  static_assert(Capacity <= 0xFFFFu,
                "EthernetIpEngine indices are 16-bit");

  constexpr EthernetIpEngine() noexcept = default;

  [[nodiscard]] constexpr Expected<u32, EthernetIpError>
  open_session() noexcept {
    const auto handle = session_.open();
    if (!handle.has_value()) {
      return unexpected(handle.error());
    }
    const auto confirmed = session_.confirm_open();
    if (!confirmed.has_value()) {
      return unexpected(confirmed.error());
    }
    return handle;
  }

  [[nodiscard]] constexpr Expected<void, EthernetIpError>
  close_session() noexcept {
    const auto closing = session_.close();
    if (!closing.has_value()) {
      return unexpected(closing.error());
    }
    return session_.confirm_close();
  }

  [[nodiscard]] constexpr EipSessionState session_state() const noexcept {
    return session_.state();
  }

  [[nodiscard]] constexpr u32 session_handle() const noexcept {
    return session_.handle();
  }

  // Admit a connection if its parameters pass the protocol checks and neither
  // of its identifiers is already live. The returned index is stable until the
  // slot is closed and reused.
  [[nodiscard]] constexpr Expected<u16, EthernetIpError>
  register_connection(const EipConnection& connection) noexcept {
    const EthernetIpError validation =
        EipConnection::validation_error(connection);
    if (validation != EthernetIpError::none) {
      return unexpected(validation);
    }
    for (usize i = 0u; i < Capacity; ++i) {
      if (!connections_[i].open) {
        continue;
      }
      if (connections_[i].o_to_t_id == connection.o_to_t_id ||
          (connection.t_to_o_id != 0u &&
           connections_[i].t_to_o_id == connection.t_to_o_id)) {
        return unexpected(EthernetIpError::duplicate_connection);
      }
    }

    usize slot = Capacity;
    for (usize i = 0u; i < Capacity; ++i) {
      if (!connections_[i].open) {
        slot = i;
        break;
      }
    }
    if (slot == Capacity) {
      return unexpected(EthernetIpError::cip_service);
    }

    EipConnection stored = connection;
    stored.open = true;
    stored.armed = false;
    stored.expected_us = 0u;
    stored.last_service_us = 0u;
    stored.max_jitter_us = 0u;
    stored.service_count = 0u;
    connections_[slot] = stored;
    ++connection_count_;
    return static_cast<u16>(slot);
  }

  // Advance one connection. The first implicit call arms the RPI and records
  // the first expected production instant; every later call measures the
  // arrival against that free-running schedule, rejects an arrival that has
  // passed the watchdog, rejects a sample whose absolute error exceeds the
  // consumer's jitter tolerance, and closes the connection on either fault.
  // The expected instant advances by exactly one RPI per accepted frame, so a
  // single late frame does not permanently shift the comparison phase.
  // Explicit connections only refresh their activity timestamp.
  [[nodiscard]] constexpr Expected<void, EthernetIpError>
  service(u16 index, u64 now_us) noexcept {
    if (static_cast<usize>(index) >= Capacity) {
      return unexpected(EthernetIpError::connection_closed);
    }
    EipConnection& connection = connections_[static_cast<usize>(index)];
    if (!connection.open) {
      return unexpected(EthernetIpError::connection_closed);
    }

    if (connection.kind == EipConnectionKind::explicit_messaging) {
      if (session_.state() != EipSessionState::open) {
        return unexpected(EthernetIpError::bad_session);
      }
      connection.last_service_us = now_us;
      ++connection.service_count;
      return {};
    }

    if (!connection.armed) {
      connection.armed = true;
      connection.last_service_us = now_us;
      connection.expected_us =
          now_us + static_cast<u64>(connection.rpi_us);
      ++connection.service_count;
      return {};
    }

    if (now_us < connection.last_service_us) {
      close_slot(connection);
      ++rpi_violations_;
      return unexpected(EthernetIpError::rpi_violation);
    }

    const u64 elapsed = now_us - connection.last_service_us;
    if (elapsed > static_cast<u64>(connection.watchdog_us)) {
      close_slot(connection);
      ++rpi_violations_;
      return unexpected(EthernetIpError::rpi_violation);
    }

    const u64 rpi = static_cast<u64>(connection.rpi_us);
    const u64 jitter = (now_us > connection.expected_us)
                           ? (now_us - connection.expected_us)
                           : (connection.expected_us - now_us);
    record_jitter(connection, jitter);
    if (jitter > static_cast<u64>(connection.jitter_tolerance_us)) {
      close_slot(connection);
      ++jitter_violations_;
      return unexpected(EthernetIpError::jitter_exceeded);
    }

    connection.last_service_us = now_us;
    connection.expected_us += rpi;
    ++connection.service_count;
    return {};
  }

  // Build an encapsulation datagram for an explicit message. The session must
  // be open and the header must carry its handle, a SendRRData or SendUnitData
  // command, and a length equal to the payload size. The payload is treated as
  // an opaque CPF body; the caller has already built the address and data
  // items.
  [[nodiscard]] constexpr Expected<EipDatagram, EthernetIpError>
  send_explicit(u16 index, const EncapsulationHeader& header,
                std::span<const u8> payload, u64 now_us) noexcept {
    if (static_cast<usize>(index) >= Capacity) {
      return unexpected(EthernetIpError::connection_closed);
    }
    EipConnection& connection = connections_[static_cast<usize>(index)];
    if (!connection.open ||
        connection.kind != EipConnectionKind::explicit_messaging) {
      return unexpected(EthernetIpError::connection_closed);
    }
    if (session_.state() != EipSessionState::open) {
      return unexpected(EthernetIpError::bad_session);
    }
    if (header.session_handle != session_.handle()) {
      return unexpected(EthernetIpError::bad_session);
    }
    if (header.command != EipCommand::send_rr_data &&
        header.command != EipCommand::send_unit_data) {
      return unexpected(EthernetIpError::bad_command);
    }
    if (payload.size() > kMaxExplicitPayload ||
        !header.length_matches(payload.size())) {
      return unexpected(EthernetIpError::bad_length);
    }

    const auto encoded = header.encode();
    if (!encoded.has_value()) {
      return unexpected(encoded.error());
    }

    EipDatagram datagram{};
    for (usize i = 0u; i < kEncapsulationHeaderSize; ++i) {
      datagram.bytes[i] = encoded.value()[i];
    }
    for (usize i = 0u; i < payload.size(); ++i) {
      datagram.bytes[kEncapsulationHeaderSize + i] = payload[i];
    }
    datagram.size =
        static_cast<u16>(kEncapsulationHeaderSize + payload.size());
    connection.last_service_us = now_us;
    ++connection.service_count;
    return datagram;
  }

  [[nodiscard]] constexpr Expected<void, EthernetIpError>
  close_connection(u16 index) noexcept {
    if (static_cast<usize>(index) >= Capacity) {
      return unexpected(EthernetIpError::connection_closed);
    }
    EipConnection& connection = connections_[static_cast<usize>(index)];
    if (!connection.open) {
      return unexpected(EthernetIpError::connection_closed);
    }
    close_slot(connection);
    return {};
  }

  [[nodiscard]] constexpr const EipConnection* connection(
      u16 index) const noexcept {
    if (static_cast<usize>(index) >= Capacity) {
      return nullptr;
    }
    return &connections_[static_cast<usize>(index)];
  }

  [[nodiscard]] constexpr u16 connection_count() const noexcept {
    return connection_count_;
  }

  [[nodiscard]] constexpr u32 max_observed_jitter_us() const noexcept {
    return max_observed_jitter_us_;
  }

  [[nodiscard]] constexpr u32 jitter_violations() const noexcept {
    return jitter_violations_;
  }

  [[nodiscard]] constexpr u32 rpi_violations() const noexcept {
    return rpi_violations_;
  }

 private:
  constexpr void close_slot(EipConnection& connection) noexcept {
    connection.open = false;
    if (connection_count_ > 0u) {
      --connection_count_;
    }
  }

  constexpr void record_jitter(EipConnection& connection,
                               u64 jitter) noexcept {
    const u32 sample = (jitter > 0xFFFF'FFFFull)
                           ? 0xFFFF'FFFFu
                           : static_cast<u32>(jitter);
    if (sample > connection.max_jitter_us) {
      connection.max_jitter_us = sample;
    }
    if (sample > max_observed_jitter_us_) {
      max_observed_jitter_us_ = sample;
    }
  }

  std::array<EipConnection, Capacity> connections_{};
  u16 connection_count_{0};
  CipSession session_{};
  u32 max_observed_jitter_us_{0};
  u32 jitter_violations_{0};
  u32 rpi_violations_{0};
};

}  // namespace embedded::proto::ethernet_ip