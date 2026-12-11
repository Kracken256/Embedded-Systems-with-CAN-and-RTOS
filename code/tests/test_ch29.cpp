// Host test for Chapter 29: the EtherCAT slave invariant.
//
// The chapter claims three things that can be checked without a wire:
//   * a datagram survives encode/decode unchanged;
//   * the working counter is the sum of the operations each slave served;
//   * an FMMU that maps the wrong window still serves the frame, so only a
//     read-back comparison catches the firmware-update failure.
#include <array>
#include <span>

#include "eth/ch29_ethercat.hpp"
#include "test_support.hpp"

namespace {

namespace ecat = embedded::proto::ethercat;

using ecat::CoeAccess;
using ecat::CoeObjectDict;
using ecat::EcatCommand;
using ecat::EcatDatagram;
using ecat::EcatDirection;
using ecat::EcatDistributedClock;
using ecat::EcatSlaveController;
using ecat::EcatSlaveEvent;
using ecat::EcatSlaveState;
using ecat::EthercatError;
using ecat::FmmuConfig;
using ecat::SyncDirection;
using ecat::SyncManager;

using embedded::u16;
using embedded::u32;
using embedded::u8;
using embedded::usize;

// A slave only leaves PREOP when both mailbox sync managers are active, and
// only enters OP when the process-data sync managers are active too.
void configure_sm(EcatSlaveController& slave, u8 slot, u16 start, u16 length,
                  SyncDirection direction) {
  SyncManager manager{};
  manager.start_address = start;
  manager.length = length;
  manager.direction = direction;
  manager.control = static_cast<u8>(direction);
  CHECK(slave.configure_sm(slot, manager).has_value());
  CHECK(slave.activate_sm(slot).has_value());
}

void bring_operational(EcatSlaveController& slave) {
  configure_sm(slave, 0u, 0x0100u, 0x0040u, SyncDirection::master_read);
  configure_sm(slave, 1u, 0x0180u, 0x0040u, SyncDirection::master_write);
  configure_sm(slave, 2u, 0x0200u, 0x0020u, SyncDirection::master_write);
  configure_sm(slave, 3u, 0x0280u, 0x0020u, SyncDirection::master_read);

  CHECK(slave.advance(EcatSlaveEvent::configure).has_value());
  CHECK(slave.advance(EcatSlaveEvent::start_inputs).has_value());
  CHECK(slave.advance(EcatSlaveEvent::start_outputs).has_value());
  CHECK(slave.state() == EcatSlaveState::operational);
}

void map_process_data(EcatSlaveController& slave) {
  FmmuConfig outputs{};
  CHECK(outputs
            .map(0x1800u, static_cast<u16>(8u), 0x0200u,
                 static_cast<u16>(8u), EcatDirection::write, 2u)
            .has_value());
  CHECK(slave.configure_fmmu(0u, outputs).has_value());

  FmmuConfig inputs{};
  CHECK(inputs
            .map(0x1C00u, static_cast<u16>(8u), 0x0280u,
                 static_cast<u16>(8u), EcatDirection::read, 3u)
            .has_value());
  CHECK(slave.configure_fmmu(1u, inputs).has_value());

  FmmuConfig bidirectional{};
  CHECK(bidirectional
            .map(0x2000u, static_cast<u16>(8u), 0x0200u,
                 static_cast<u16>(8u), EcatDirection::read_write, 2u)
            .has_value());
  CHECK(slave.configure_fmmu(2u, bidirectional).has_value());
}

void test_datagram_round_trip() {
  EcatDatagram outgoing{};
  outgoing.command = EcatCommand::lrw;
  outgoing.index = 7u;
  outgoing.address = 0x1800u;
  outgoing.length = static_cast<u16>(4u);
  outgoing.interrupt = 0x1234u;
  outgoing.circulating = true;
  outgoing.more = true;
  outgoing.working_counter = 0x0102u;
  outgoing.payload = {0xDEu, 0xADu, 0xBEu, 0xEFu};

  std::array<u8, 32u> wire{};
  const auto encoded = outgoing.encode(wire);
  CHECK(encoded.has_value());
  CHECK(encoded.value() == static_cast<usize>(16u));
  CHECK(wire[0] == 0x0Cu);
  CHECK(wire[6] == 0x04u);
  CHECK(wire[7] == 0xC0u);

  const auto decoded = EcatDatagram::decode(
      std::span<const u8>(wire.data(), encoded.value()));
  CHECK(decoded.has_value());
  CHECK(decoded.value().command == EcatCommand::lrw);
  CHECK(decoded.value().index == 7u);
  CHECK(decoded.value().address == 0x1800u);
  CHECK(decoded.value().length == 4u);
  CHECK(decoded.value().interrupt == 0x1234u);
  CHECK(decoded.value().circulating);
  CHECK(decoded.value().more);
  CHECK(decoded.value().working_counter == 0x0102u);
  CHECK(decoded.value().payload[0] == 0xDEu);
  CHECK(decoded.value().payload[3] == 0xEFu);

  EcatDatagram oversized{};
  oversized.command = EcatCommand::brd;
  oversized.length = static_cast<u16>(ecat::kEcatMaxDatagramPayload + 1u);
  const auto too_long = oversized.validate();
  CHECK(!too_long.has_value());
  CHECK(too_long.error() == EthercatError::bad_length);

  std::array<u8, 4u> tiny{};
  const auto truncated = EcatDatagram::decode(tiny);
  CHECK(!truncated.has_value());
  CHECK(truncated.error() == EthercatError::bad_length);

  std::array<u8, 12u> unknown{};
  unknown[0] = 0x1Fu;
  const auto bad_command = EcatDatagram::decode(unknown);
  CHECK(!bad_command.has_value());
  CHECK(bad_command.error() == EthercatError::bad_command);
}

void test_frame_length() {
  std::array<u8, 20u> frame{};
  ecat::ecat_store_u16(frame, 12u, ecat::kEcatEtherType);
  ecat::ecat_store_u16(frame, 14u, 0x1004u);
  const auto length = ecat::ecat_frame_length(frame);
  CHECK(length.has_value());
  CHECK(length.value() == 4u);

  std::array<u8, 20u> wrong_type{};
  ecat::ecat_store_u16(wrong_type, 12u, 0x0800u);
  ecat::ecat_store_u16(wrong_type, 14u, 0x1004u);
  const auto not_ecat = ecat::ecat_frame_length(wrong_type);
  CHECK(!not_ecat.has_value());
  CHECK(not_ecat.error() == EthercatError::bad_ethertype);

  std::array<u8, 20u> wrong_frame_type{};
  ecat::ecat_store_u16(wrong_frame_type, 12u, ecat::kEcatEtherType);
  ecat::ecat_store_u16(wrong_frame_type, 14u, 0x2004u);
  const auto not_command_frame = ecat::ecat_frame_length(wrong_frame_type);
  CHECK(!not_command_frame.has_value());
  CHECK(not_command_frame.error() == EthercatError::bad_ethertype);

  std::array<u8, 20u> empty{};
  ecat::ecat_store_u16(empty, 12u, ecat::kEcatEtherType);
  ecat::ecat_store_u16(empty, 14u, ecat::kEcatFrameTypeEthercat);
  const auto zero_length = ecat::ecat_frame_length(empty);
  CHECK(!zero_length.has_value());
  CHECK(zero_length.error() == EthercatError::bad_length);

  const auto short_frame = ecat::ecat_frame_length(
      std::span<const u8>(frame.data(), static_cast<usize>(16u)));
  CHECK(!short_frame.has_value());
  CHECK(short_frame.error() == EthercatError::bad_length);
}

void test_broadcast_working_counter() {
  std::array<EcatSlaveController, 4u> chain{};
  for (usize i = 0u; i < chain.size(); ++i) {
    chain[i] = EcatSlaveController(static_cast<u16>(i + 1u));
  }

  EcatDatagram read_frame{};
  read_frame.command = EcatCommand::brd;
  read_frame.length = static_cast<u16>(2u);
  for (usize i = 0u; i < chain.size(); ++i) {
    const auto served = chain[i].process(read_frame);
    CHECK(served.has_value());
    CHECK(served.value() == 1u);
  }
  CHECK(read_frame.working_counter == 4u);
  CHECK(ecat::ecat_check_working_counter(read_frame, 4u).has_value());
  CHECK(!ecat::ecat_check_working_counter(read_frame, 3u).has_value());
  CHECK(ecat::ecat_check_working_counter(read_frame, 3u).error() ==
        EthercatError::wc_mismatch);

  // A second topology: two slaves and a write datagram. Each write is worth
  // two counts, so the same frame ends at four.
  std::array<EcatSlaveController, 2u> pair{};
  pair[0] = EcatSlaveController(11u);
  pair[1] = EcatSlaveController(12u);
  EcatDatagram write_frame{};
  write_frame.command = EcatCommand::bwr;
  write_frame.length = static_cast<u16>(2u);
  write_frame.payload = {0x5Au, 0xA5u};
  for (usize i = 0u; i < pair.size(); ++i) {
    const auto served = pair[i].process(write_frame);
    CHECK(served.has_value());
    CHECK(served.value() == 2u);
  }
  CHECK(write_frame.working_counter == 4u);

  std::array<u8, 2u> first_bytes{};
  std::array<u8, 2u> second_bytes{};
  CHECK(pair[0].read_physical(0u, first_bytes).has_value());
  CHECK(pair[1].read_physical(0u, second_bytes).has_value());
  CHECK(first_bytes[0] == 0x5Au);
  CHECK(first_bytes[1] == 0xA5u);
  CHECK(second_bytes[0] == 0x5Au);
  CHECK(second_bytes[1] == 0xA5u);
}

void test_fmmu_overlap_and_boundary() {
  EcatSlaveController mapper{};
  FmmuConfig first{};
  CHECK(first
            .map(0x2000u, static_cast<u16>(16u), 0x0400u,
                 static_cast<u16>(16u), EcatDirection::read, 0u)
            .has_value());
  CHECK(mapper.configure_fmmu(0u, first).has_value());

  FmmuConfig second{};
  CHECK(second
            .map(0x2008u, static_cast<u16>(16u), 0x0500u,
                 static_cast<u16>(16u), EcatDirection::read, 0u)
            .has_value());
  const auto overlap = mapper.configure_fmmu(1u, second);
  CHECK(!overlap.has_value());
  CHECK(overlap.error() == EthercatError::fmmu_overlap);

  CHECK(first.contains(0x2000u));
  CHECK(first.contains(0x200Fu));
  CHECK(!first.contains(0x2010u));
  CHECK(first.contains_range(0x2000u, static_cast<u16>(16u)));
  CHECK(!first.contains_range(0x2001u, static_cast<u16>(16u)));
  const auto physical = first.physical_of(0x200Fu);
  CHECK(physical.has_value());
  CHECK(physical.value() == 0x040Fu);

  FmmuConfig mismatch{};
  const auto bad_map = mismatch.map(
      0x3000u, static_cast<u16>(8u), 0x0600u, static_cast<u16>(4u),
      EcatDirection::read, 0u);
  CHECK(!bad_map.has_value());
  CHECK(bad_map.error() == EthercatError::fmmu_mismatch);
}

void test_logical_mapping() {
  EcatSlaveController slave{3u};
  bring_operational(slave);
  map_process_data(slave);

  // The frame starts four bytes before the mapped window. Only the four
  // intersecting bytes may move, and they land at the start of process RAM.
  EcatDatagram outputs{};
  outputs.command = EcatCommand::lwr;
  outputs.address = 0x17FCu;
  outputs.length = static_cast<u16>(8u);
  outputs.payload = {0x00u, 0x01u, 0x02u, 0x03u,
                     0x04u, 0x05u, 0x06u, 0x07u};
  const auto written = slave.process(outputs);
  CHECK(written.has_value());
  CHECK(written.value() == 2u);
  CHECK(outputs.working_counter == 2u);

  std::array<u8, 8u> output_image{};
  CHECK(slave.read_physical(0x0200u, output_image).has_value());
  CHECK(output_image[0] == 0x04u);
  CHECK(output_image[1] == 0x05u);
  CHECK(output_image[2] == 0x06u);
  CHECK(output_image[3] == 0x07u);
  CHECK(output_image[4] == 0x00u);

  std::array<u8, 8u> sensor{0x10u, 0x11u, 0x12u, 0x13u,
                            0x14u, 0x15u, 0x16u, 0x17u};
  CHECK(slave.write_physical(0x0280u, sensor).has_value());
  EcatDatagram inputs{};
  inputs.command = EcatCommand::lrd;
  inputs.address = 0x1C00u;
  inputs.length = static_cast<u16>(8u);
  const auto read = slave.process(inputs);
  CHECK(read.has_value());
  CHECK(read.value() == 1u);
  CHECK(inputs.payload[0] == 0x10u);
  CHECK(inputs.payload[7] == 0x17u);

  // A read-write frame is worth three counts and echoes the value it wrote.
  EcatDatagram both{};
  both.command = EcatCommand::lrw;
  both.address = 0x2000u;
  both.length = static_cast<u16>(8u);
  both.payload = {0xA0u, 0xA1u, 0xA2u, 0xA3u,
                  0xA4u, 0xA5u, 0xA6u, 0xA7u};
  const auto exchanged = slave.process(both);
  CHECK(exchanged.has_value());
  CHECK(exchanged.value() == 3u);
  CHECK(both.working_counter == 3u);
  CHECK(both.payload[0] == 0xA0u);
  CHECK(both.payload[7] == 0xA7u);
}

void test_sync_manager_activation() {
  SyncManager manager{};
  manager.start_address = 0x0100u;
  manager.length = static_cast<u16>(16u);
  manager.control = ecat::kSyncControlDirection;
  manager.direction = SyncDirection::master_read;

  const auto rejected = manager.activate();
  CHECK(!rejected.has_value());
  CHECK(rejected.error() == EthercatError::sm_inactive);
  CHECK(!manager.active());

  manager.direction = SyncDirection::master_write;
  CHECK(manager.activate().has_value());
  CHECK(manager.active());
  CHECK((manager.status & ecat::kSyncStatusOperational) != 0u);

  manager.deactivate();
  CHECK(!manager.active());

  SyncManager empty{};
  const auto no_bytes = empty.activate();
  CHECK(!no_bytes.has_value());
  CHECK(no_bytes.error() == EthercatError::sm_inactive);
}

void test_configured_process_gate() {
  EcatSlaveController slave{7u};
  EcatDatagram frame{};
  frame.command = EcatCommand::fprd;
  frame.address = (8u << 16u) | 0x1200u;
  frame.length = static_cast<u16>(2u);

  const auto stranger = slave.process(frame);
  CHECK(stranger.has_value());
  CHECK(stranger.value() == 0u);
  CHECK(frame.working_counter == 0u);

  frame.address = (7u << 16u) | 0x1200u;
  const auto not_ready = slave.process(frame);
  CHECK(!not_ready.has_value());
  CHECK(not_ready.error() == EthercatError::sm_inactive);
}

void test_coe_dictionary() {
  CoeObjectDict dictionary{};
  CHECK(dictionary.add(0x2000u, 0u, static_cast<u16>(2u),
                       CoeAccess::read_write)
            .has_value());

  std::array<u8, 2u> value{0x34u, 0x12u};
  const auto wrote = dictionary.write(0x2000u, 0u, value);
  CHECK(wrote.has_value());
  CHECK(wrote.value() == 2u);

  std::array<u8, 4u> readback{};
  const auto read = dictionary.read(0x2000u, 0u, readback);
  CHECK(read.has_value());
  CHECK(read.value() == 2u);
  CHECK(readback[0] == 0x34u);
  CHECK(readback[1] == 0x12u);

  std::array<u8, 4u> scratch{};
  const auto missing = dictionary.read(0x9999u, 0u, scratch);
  CHECK(!missing.has_value());
  CHECK(missing.error() == EthercatError::coe_index);

  CHECK(dictionary.add(0x2001u, 0u, static_cast<u16>(1u),
                       CoeAccess::read_only)
            .has_value());
  std::array<u8, 1u> one{0x01u};
  const auto denied = dictionary.write(0x2001u, 0u, one);
  CHECK(!denied.has_value());
  CHECK(denied.error() == EthercatError::coe_access);

  CHECK(dictionary.add(0x2100u, 0u, static_cast<u16>(2u),
                       CoeAccess::read_write)
            .has_value());
  CHECK(dictionary.add(0x2100u, 1u, static_cast<u16>(2u),
                       CoeAccess::read_write)
            .has_value());
  std::array<u8, 2u> low{0xAAu, 0xBBu};
  std::array<u8, 2u> high{0xCCu, 0xDDu};
  CHECK(dictionary.provision(0x2100u, 0u, low).has_value());
  CHECK(dictionary.provision(0x2100u, 1u, high).has_value());

  std::array<u8, 4u> complete{};
  const auto complete_read = dictionary.read(0x2100u, 0u, complete, true);
  CHECK(complete_read.has_value());
  CHECK(complete_read.value() == 4u);
  CHECK(complete[0] == 0xAAu);
  CHECK(complete[1] == 0xBBu);
  CHECK(complete[2] == 0xCCu);
  CHECK(complete[3] == 0xDDu);

  std::array<u8, 4u> replacement{0x01u, 0x02u, 0x03u, 0x04u};
  const auto complete_write =
      dictionary.write(0x2100u, 0u, replacement, true);
  CHECK(complete_write.has_value());
  CHECK(complete_write.value() == 4u);

  std::array<u8, 4u> reread{};
  CHECK(dictionary.read(0x2100u, 0u, reread, true).has_value());
  CHECK(reread[0] == 0x01u);
  CHECK(reread[3] == 0x04u);

  CHECK(dictionary.add(0x2200u, 0u, static_cast<u16>(8u),
                       CoeAccess::read_write)
            .has_value());
  std::array<u8, 8u> large{};
  const auto not_expedited = dictionary.read(0x2200u, 0u, large);
  CHECK(!not_expedited.has_value());
  CHECK(not_expedited.error() == EthercatError::coe_access);
}

void test_distributed_clock() {
  EcatDistributedClock clock{};
  clock.reference_ns = 1'000'000u;
  clock.local_ns = 1'001'000u;
  clock.propagation_ns = 400u;
  clock.cycle_time_ns = 1'000'000u;

  const auto drift = clock.drift_ppm();
  CHECK(drift.has_value());
  CHECK(drift.value() == 600);
  const auto correction = clock.correction_ppm();
  CHECK(correction.has_value());
  CHECK(correction.value() == -600);

  clock.local_ns = 1'003'000u;
  const auto runaway = clock.drift_ppm();
  CHECK(!runaway.has_value());
  CHECK(runaway.error() == EthercatError::dc_drift);

  EcatDistributedClock no_cycle{};
  no_cycle.cycle_time_ns = 0u;
  const auto undefined = no_cycle.drift_ppm();
  CHECK(!undefined.has_value());
  CHECK(undefined.error() == EthercatError::dc_drift);
}

void test_mapping_readback() {
  EcatSlaveController slave{21u};
  FmmuConfig actual{};
  CHECK(actual
            .map(0x4000u, static_cast<u16>(4u), 0x0800u,
                 static_cast<u16>(4u), EcatDirection::write, 2u)
            .has_value());
  CHECK(slave.configure_fmmu(0u, actual).has_value());

  FmmuConfig expected = actual;
  CHECK(slave.verify_mapping(0u, expected).has_value());

  expected.physical_start = 0x0804u;
  const auto wrong_window = slave.verify_mapping(0u, expected);
  CHECK(!wrong_window.has_value());
  CHECK(wrong_window.error() == EthercatError::fmmu_mismatch);
}

void test_state_machine() {
  EcatSlaveController slave{};
  CHECK(slave.state() == EcatSlaveState::init);

  // Configuration without active mailbox sync managers must not advance.
  const auto early = slave.advance(EcatSlaveEvent::configure);
  CHECK(!early.has_value());
  CHECK(early.error() == EthercatError::sm_inactive);

  bring_operational(slave);
  CHECK(slave.state() == EcatSlaveState::operational);

  CHECK(slave.advance(EcatSlaveEvent::stop).has_value());
  CHECK(slave.state() == EcatSlaveState::pre_operational);
  CHECK(slave.advance(EcatSlaveEvent::fault).has_value());
  CHECK(slave.state() == EcatSlaveState::fault);
  CHECK(slave.advance(EcatSlaveEvent::reset).has_value());
  CHECK(slave.state() == EcatSlaveState::init);
}

}  // namespace

int main() {
  test_datagram_round_trip();
  test_frame_length();
  test_broadcast_working_counter();
  test_fmmu_overlap_and_boundary();
  test_logical_mapping();
  test_sync_manager_activation();
  test_configured_process_gate();
  test_coe_dictionary();
  test_distributed_clock();
  test_mapping_readback();
  test_state_machine();
  return embedded::test::finish("test_ch29");
}