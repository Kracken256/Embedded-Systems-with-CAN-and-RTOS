#include "eth/ch31_ethernet_ip.hpp"

#include <array>
#include <span>

#include "test_support.hpp"

namespace {

using embedded::proto::ethernet_ip::CipPath;
using embedded::proto::ethernet_ip::CipSegmentWidth;
using embedded::proto::ethernet_ip::CipSession;
using embedded::proto::ethernet_ip::EipCommand;
using embedded::proto::ethernet_ip::EipConnection;
using embedded::proto::ethernet_ip::EipConnectionKind;
using embedded::proto::ethernet_ip::EipDatagram;
using embedded::proto::ethernet_ip::EipIoClass;
using embedded::proto::ethernet_ip::EipSessionState;
using embedded::proto::ethernet_ip::EncapsulationHeader;
using embedded::proto::ethernet_ip::EthernetIpEngine;
using embedded::proto::ethernet_ip::EthernetIpError;
using embedded::u16;
using embedded::u32;
using embedded::u64;
using embedded::u8;
using embedded::usize;

constexpr EncapsulationHeader kListServices{
    EipCommand::list_services, 0u, 0u, 0u, {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u},
    0u};

EipConnection make_implicit(u32 o_to_t_id, u32 t_to_o_id,
                            EipIoClass io_class, u32 rpi_us,
                            u32 jitter_tolerance_us, u32 watchdog_us) {
  EipConnection connection{};
  connection.o_to_t_id = o_to_t_id;
  connection.t_to_o_id = t_to_o_id;
  connection.kind = EipConnectionKind::implicit_io;
  connection.io_class = io_class;
  connection.rpi_us = rpi_us;
  connection.watchdog_us = watchdog_us;
  connection.jitter_tolerance_us = jitter_tolerance_us;
  connection.o_to_t_size = 32u;
  connection.t_to_o_size = 32u;
  return connection;
}

}  // namespace

int main() {
  // 1. Encapsulation header round-trip: ListServices is a 24-byte datagram
  // with no body. The sender context must survive byte for byte.
  const auto list_bytes = kListServices.encode();
  CHECK(list_bytes.has_value());
  if (list_bytes.has_value()) {
    CHECK(list_bytes.value()[0] == 0x04u);
    CHECK(list_bytes.value()[1] == 0x00u);
    const std::span<const u8> view{list_bytes.value()};
    const auto decoded = EncapsulationHeader::decode(view);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().command == EipCommand::list_services);
      CHECK(decoded.value().length == 0u);
      CHECK(decoded.value().session_handle == 0u);
      CHECK(decoded.value().status == 0u);
      CHECK(decoded.value().sender_context[0] == 1u);
      CHECK(decoded.value().sender_context[7] == 8u);
      CHECK(decoded.value().options == 0u);
      CHECK(decoded.value().length_matches(0u));
    }
  }

  // 2. A body length one greater than the datagram is refused, as is a
  // truncated header and a header whose command is outside the command set.
  std::array<u8, 24> mismatched{};
  mismatched[0] = 0x04u;
  mismatched[1] = 0x00u;
  mismatched[2] = 0x04u;
  mismatched[3] = 0x00u;
  const auto short_body = EncapsulationHeader::decode(mismatched);
  CHECK(!short_body.has_value());
  if (!short_body.has_value()) {
    CHECK(short_body.error() == EthernetIpError::bad_length);
  }

  std::array<u8, 23> truncated{};
  const auto truncated_result = EncapsulationHeader::decode(truncated);
  CHECK(!truncated_result.has_value());
  if (!truncated_result.has_value()) {
    CHECK(truncated_result.error() == EthernetIpError::bad_length);
  }

  std::array<u8, 24> unknown_command{};
  unknown_command[0] = 0x34u;
  unknown_command[1] = 0x12u;
  const auto unknown_result = EncapsulationHeader::decode(unknown_command);
  CHECK(!unknown_result.has_value());
  if (!unknown_result.has_value()) {
    CHECK(unknown_result.error() == EthernetIpError::bad_command);
  }

  // A header whose length field is outside the ODVA body limit is refused
  // before it is encoded.
  EncapsulationHeader oversized{};
  oversized.command = EipCommand::send_rr_data;
  oversized.length = 65'535u;
  const auto oversized_result = oversized.encode();
  CHECK(!oversized_result.has_value());
  if (!oversized_result.has_value()) {
    CHECK(oversized_result.error() == EthernetIpError::bad_length);
  }

  // 3. The session state machine and handle generation. The handle is valid
  // only after confirm_open and is cleared only after confirm_close.
  CipSession session;
  CHECK(session.state() == EipSessionState::closed);
  const auto first_handle = session.open();
  CHECK(first_handle.has_value());
  if (first_handle.has_value()) {
    CHECK(first_handle.value() != 0u);
    CHECK(session.handle() == first_handle.value());
    CHECK(session.state() == EipSessionState::registering);
    const auto duplicate_open = session.open();
    CHECK(!duplicate_open.has_value());
    if (!duplicate_open.has_value()) {
      CHECK(duplicate_open.error() == EthernetIpError::bad_session);
    }
    CHECK(session.confirm_open().has_value());
    CHECK(session.state() == EipSessionState::open);
    CHECK(session.close().has_value());
    CHECK(session.state() == EipSessionState::closing);
    CHECK(session.confirm_close().has_value());
    CHECK(session.state() == EipSessionState::closed);
    CHECK(session.handle() == 0u);

    const auto second_handle = session.open();
    CHECK(second_handle.has_value());
    if (second_handle.has_value()) {
      CHECK(second_handle.value() != first_handle.value());
    }
  }

  // 4. CIP path round-trip with 8-bit segments: class 0x04, instance 0x64,
  // attribute 0x03 is six bytes.
  constexpr CipPath kAssembly = CipPath::make(0x04u, 0x64u, 0x03u, true);
  const auto path_bytes = kAssembly.encode();
  CHECK(path_bytes.has_value());
  if (path_bytes.has_value()) {
    CHECK(path_bytes.value().length == 6u);
    CHECK(path_bytes.value().bytes[0] == 0x20u);
    CHECK(path_bytes.value().bytes[1] == 0x04u);
    CHECK(path_bytes.value().bytes[2] == 0x24u);
    CHECK(path_bytes.value().bytes[3] == 0x64u);
    CHECK(path_bytes.value().bytes[4] == 0x30u);
    CHECK(path_bytes.value().bytes[5] == 0x03u);
    const std::span<const u8> view{path_bytes.value().bytes.data(),
                                   static_cast<usize>(path_bytes.value().length)};
    const auto decoded = CipPath::decode(view);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().class_id == 0x04u);
      CHECK(decoded.value().instance_id == 0x64u);
      CHECK(decoded.value().attribute_id == 0x03u);
      CHECK(decoded.value().has_attribute);
      CHECK(decoded.value().class_width == CipSegmentWidth::eight_bit);
    }
  }

  // 5. A second path configuration uses 16-bit segments for every field. The
  // format bytes are 0x21, 0x25, and 0x31 and the path is nine bytes.
  CipPath wide = CipPath::make(0x0004u, 0x0064u, 0x0003u, true);
  wide.class_width = CipSegmentWidth::sixteen_bit;
  wide.instance_width = CipSegmentWidth::sixteen_bit;
  wide.attribute_width = CipSegmentWidth::sixteen_bit;
  const auto wide_bytes = wide.encode();
  CHECK(wide_bytes.has_value());
  if (wide_bytes.has_value()) {
    CHECK(wide_bytes.value().length == 9u);
    CHECK(wide_bytes.value().bytes[0] == 0x21u);
    CHECK(wide_bytes.value().bytes[2] == 0x00u);
    CHECK(wide_bytes.value().bytes[3] == 0x25u);
    CHECK(wide_bytes.value().bytes[5] == 0x00u);
    CHECK(wide_bytes.value().bytes[6] == 0x31u);
    const std::span<const u8> view{wide_bytes.value().bytes.data(),
                                   static_cast<usize>(wide_bytes.value().length)};
    const auto decoded = CipPath::decode(view);
    CHECK(decoded.has_value());
    if (decoded.has_value()) {
      CHECK(decoded.value().class_id == 0x0004u);
      CHECK(decoded.value().instance_id == 0x0064u);
      CHECK(decoded.value().attribute_id == 0x0003u);
      CHECK(decoded.value().class_width == CipSegmentWidth::sixteen_bit);
      CHECK(decoded.value().instance_width == CipSegmentWidth::sixteen_bit);
      CHECK(decoded.value().attribute_width == CipSegmentWidth::sixteen_bit);
    }
  }

  // 6. Path rejection: a zero class, a value too wide for its declared
  // segment, an instance before a class, and a class without an instance.
  const CipPath zero_class = CipPath::make(0u, 1u);
  const auto zero_class_result = zero_class.encode();
  CHECK(!zero_class_result.has_value());
  if (!zero_class_result.has_value()) {
    CHECK(zero_class_result.error() == EthernetIpError::bad_path);
  }

  CipPath narrow = CipPath::make(0x0100u, 1u);
  narrow.class_width = CipSegmentWidth::eight_bit;
  const auto narrow_result = narrow.encode();
  CHECK(!narrow_result.has_value());
  if (!narrow_result.has_value()) {
    CHECK(narrow_result.error() == EthernetIpError::bad_path);
  }

  std::array<u8, 2> instance_first{0x24u, 0x01u};
  const auto instance_first_result = CipPath::decode(instance_first);
  CHECK(!instance_first_result.has_value());
  if (!instance_first_result.has_value()) {
    CHECK(instance_first_result.error() == EthernetIpError::bad_path);
  }

  std::array<u8, 2> class_only{0x20u, 0x04u};
  const auto class_only_result = CipPath::decode(class_only);
  CHECK(!class_only_result.has_value());
  if (!class_only_result.has_value()) {
    CHECK(class_only_result.error() == EthernetIpError::bad_path);
  }

  CHECK(CipPath::width_for(0xFFu) == CipSegmentWidth::eight_bit);
  CHECK(CipPath::width_for(0x100u) == CipSegmentWidth::sixteen_bit);
  CHECK(CipPath::width_for(0x10000u) == CipSegmentWidth::thirty_two_bit);

  // 7. Implicit I/O at a 10 ms RPI with a 500 microsecond jitter tolerance.
  // The exact boundary is accepted; one microsecond beyond it is rejected and
  // the connection is closed to the safe state.
  EthernetIpEngine<8u> engine;
  EipConnection io_a = make_implicit(0x0000'0101u, 0x0000'0202u,
                                     EipIoClass::class_1, 10'000u, 500u,
                                     30'000u);
  const auto id_a = engine.register_connection(io_a);
  CHECK(id_a.has_value());
  if (id_a.has_value()) {
    CHECK(id_a.value() == 0u);
    CHECK(engine.connection_count() == 1u);
    const auto duplicate = engine.register_connection(io_a);
    CHECK(!duplicate.has_value());
    if (!duplicate.has_value()) {
      CHECK(duplicate.error() == EthernetIpError::duplicate_connection);
    }

    CHECK(engine.service(id_a.value(), 1'000'000u).has_value());
    const auto* armed = engine.connection(id_a.value());
    CHECK(armed != nullptr);
    if (armed != nullptr) {
      CHECK(armed->armed);
      CHECK(armed->next_expected_us() == 1'010'000u);
      CHECK(armed->watchdog_deadline_us() == 1'030'000u);
    }

    CHECK(engine.service(id_a.value(), 1'010'500u).has_value());
    CHECK(engine.service(id_a.value(), 1'019'500u).has_value());
    CHECK(engine.service(id_a.value(), 1'030'000u).has_value());
    CHECK(engine.service(id_a.value(), 1'040'500u).has_value());
    const auto exact = engine.service(id_a.value(), 1'050'501u);
    CHECK(!exact.has_value());
    if (!exact.has_value()) {
      CHECK(exact.error() == EthernetIpError::jitter_exceeded);
    }
    CHECK(engine.jitter_violations() == 1u);
    CHECK(engine.max_observed_jitter_us() == 501u);
    CHECK(engine.connection(id_a.value()) != nullptr);
    if (engine.connection(id_a.value()) != nullptr) {
      CHECK(!engine.connection(id_a.value())->open);
      CHECK(engine.connection(id_a.value())->max_jitter_us == 501u);
    }
    CHECK(engine.connection_count() == 0u);
  }

  // 8. A second RPI and a second class: class 0 at a 5 ms RPI and a 100
  // microsecond tolerance. The same arithmetic repeats with a shorter period.
  EipConnection io_b = make_implicit(0x0000'0303u, 0x0000'0404u,
                                     EipIoClass::class_0, 5'000u, 100u,
                                     15'000u);
  const auto id_b = engine.register_connection(io_b);
  CHECK(id_b.has_value());
  if (id_b.has_value()) {
    CHECK(engine.service(id_b.value(), 2'000'000u).has_value());
    CHECK(engine.service(id_b.value(), 2'005'000u).has_value());
    CHECK(engine.service(id_b.value(), 2'010'100u).has_value());
    const auto over = engine.service(id_b.value(), 2'015'201u);
    CHECK(!over.has_value());
    if (!over.has_value()) {
      CHECK(over.error() == EthernetIpError::jitter_exceeded);
    }
    CHECK(engine.jitter_violations() == 2u);
    CHECK(engine.max_observed_jitter_us() == 501u);
  }

  // 9. A watchdog miss is rpi_violation, not jitter_exceeded: the 25 ms
  // watchdog expires before the interval can be compared with the 10 ms RPI.
  EipConnection io_c = make_implicit(0x0000'0505u, 0x0000'0606u,
                                     EipIoClass::class_1, 10'000u, 1'000u,
                                     25'000u);
  const auto id_c = engine.register_connection(io_c);
  CHECK(id_c.has_value());
  if (id_c.has_value()) {
    CHECK(engine.service(id_c.value(), 3'000'000u).has_value());
    const auto late = engine.service(id_c.value(), 3'026'000u);
    CHECK(!late.has_value());
    if (!late.has_value()) {
      CHECK(late.error() == EthernetIpError::rpi_violation);
    }
    CHECK(engine.rpi_violations() == 1u);
    CHECK(engine.connection_count() == 0u);
  }

  // 10. The named failure's number: a 10 ms RPI with a 2 ms tolerance and a
  // 14 ms consumer interval misses by 2 ms, so the connection faults.
  EipConnection io_d = make_implicit(0x0000'0707u, 0x0000'0808u,
                                     EipIoClass::class_1, 10'000u, 2'000u,
                                     30'000u);
  const auto id_d = engine.register_connection(io_d);
  CHECK(id_d.has_value());
  if (id_d.has_value()) {
    CHECK(engine.service(id_d.value(), 4'000'000u).has_value());
    const auto jitter_14ms = engine.service(id_d.value(), 4'014'000u);
    CHECK(!jitter_14ms.has_value());
    if (!jitter_14ms.has_value()) {
      CHECK(jitter_14ms.error() == EthernetIpError::jitter_exceeded);
    }
    CHECK(engine.max_observed_jitter_us() == 4'000u);
  }

  // 11. Explicit messaging round-trip. The session handle, command, body
  // length, sender context, and payload all survive the datagram encoding.
  const auto session_handle = engine.open_session();
  CHECK(session_handle.has_value());
  if (session_handle.has_value()) {
    EipConnection explicit_connection{};
    explicit_connection.o_to_t_id = 0x0000'0909u;
    explicit_connection.kind = EipConnectionKind::explicit_messaging;
    explicit_connection.io_class = EipIoClass::class_3;
    const auto explicit_id = engine.register_connection(explicit_connection);
    CHECK(explicit_id.has_value());
    if (explicit_id.has_value()) {
      EncapsulationHeader header{};
      header.command = EipCommand::send_rr_data;
      header.length = 8u;
      header.session_handle = session_handle.value();
      header.sender_context = {0x10u, 0x20u, 0x30u, 0x40u,
                               0x50u, 0x60u, 0x70u, 0x80u};
      const std::array<u8, 8> payload{0xA0u, 0xA1u, 0xA2u, 0xA3u,
                                      0xA4u, 0xA5u, 0xA6u, 0xA7u};
      const auto datagram =
          engine.send_explicit(explicit_id.value(), header, payload, 5'000'000u);
      CHECK(datagram.has_value());
      if (datagram.has_value()) {
        CHECK(datagram.value().size == 32u);
        CHECK(datagram.value().bytes[0] == 0x6Fu);
        CHECK(datagram.value().bytes[2] == 0x08u);
        CHECK(datagram.value().bytes[3] == 0x00u);
        CHECK(datagram.value().bytes[24] == 0xA0u);
        CHECK(datagram.value().bytes[31] == 0xA7u);

        const std::span<const u8> view{
            datagram.value().bytes.data(),
            static_cast<usize>(datagram.value().size)};
        const auto decoded = EncapsulationHeader::decode(view);
        CHECK(decoded.has_value());
        if (decoded.has_value()) {
          CHECK(decoded.value().command == EipCommand::send_rr_data);
          CHECK(decoded.value().length == 8u);
          CHECK(decoded.value().session_handle == session_handle.value());
          CHECK(decoded.value().sender_context[0] == 0x10u);
          CHECK(decoded.value().sender_context[7] == 0x80u);
        }
      }

      EncapsulationHeader unit_header = header;
      unit_header.command = EipCommand::send_unit_data;
      const auto unit_datagram =
          engine.send_explicit(explicit_id.value(), unit_header, payload,
                               5'000'001u);
      CHECK(unit_datagram.has_value());
      if (unit_datagram.has_value()) {
        CHECK(unit_datagram.value().bytes[0] == 0x70u);
        CHECK(unit_datagram.value().bytes[1] == 0x00u);
        CHECK(unit_datagram.value().bytes[24] == 0xA0u);
      }

      EncapsulationHeader wrong_session = header;
      wrong_session.session_handle = session_handle.value() + 1u;
      const auto bad_session =
          engine.send_explicit(explicit_id.value(), wrong_session, payload,
                               5'000'002u);
      CHECK(!bad_session.has_value());
      if (!bad_session.has_value()) {
        CHECK(bad_session.error() == EthernetIpError::bad_session);
      }

      EncapsulationHeader wrong_length = header;
      wrong_length.length = 7u;
      const auto bad_length =
          engine.send_explicit(explicit_id.value(), wrong_length, payload,
                               5'000'003u);
      CHECK(!bad_length.has_value());
      if (!bad_length.has_value()) {
        CHECK(bad_length.error() == EthernetIpError::bad_length);
      }

      EncapsulationHeader wrong_command = header;
      wrong_command.command = EipCommand::register_session;
      const auto bad_command =
          engine.send_explicit(explicit_id.value(), wrong_command, payload,
                               5'000'004u);
      CHECK(!bad_command.has_value());
      if (!bad_command.has_value()) {
        CHECK(bad_command.error() == EthernetIpError::bad_command);
      }

      CHECK(engine.service(explicit_id.value(), 5'000'005u).has_value());
      CHECK(engine.close_session().has_value());
      const auto closed =
          engine.send_explicit(explicit_id.value(), header, payload,
                               5'000'006u);
      CHECK(!closed.has_value());
      if (!closed.has_value()) {
        CHECK(closed.error() == EthernetIpError::bad_session);
      }
    }
  }

  // 12. Arithmetic identities used by the derivation: a watchdog is a
  // multiple of the RPI, a zero RPI has no watchdog, and a product that
  // exceeds 32 bits saturates instead of wrapping.
  CHECK(EipConnection::watchdog_us_for(10'000u, 3u) == 30'000u);
  CHECK(EipConnection::watchdog_us_for(5'000u, 4u) == 20'000u);
  CHECK(EipConnection::watchdog_us_for(0u, 3u) == 0u);
  CHECK(EipConnection::watchdog_us_for(1'500'000'000u, 3u) == 0xFFFF'FFFFu);

  return embedded::test::finish("test_ch31");
}