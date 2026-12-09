// ---------------------------------------------------------------------------
//  test_ch16.cpp — executable form of the Chapter 16 invariants.
//
//  The chapter claims five things that a reader can break:
//    1. The object dictionary is a sorted, bounded table; every access is
//       validated and a write cannot silently truncate to the object's bit
//       length.
//    2. The NMT state machine is a total function over 4 states x 5 commands,
//       and the heartbeat producer/consumer agree on the timeout window with
//       wrap-safe u32 arithmetic.
//    3. A PDO mapping is rejected unless it is configured in pre-operational
//       state, every entry exists with the declared length and access, and the
//       payload fits 64 bits; the pre-defined connection set assigns COB-IDs.
//    4. PDO bit packing is little-endian and bit-contiguous across object
//       boundaries, and the inhibit time gates consecutive transmissions.
//    5. SDO expedited and segmented transfers agree on lengths, toggles, and
//       CiA 301 abort codes, and a client abort leaves no state behind.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <span>

#include "proto/ch16_canopen_stack.hpp"
#include "test_support.hpp"

namespace {

using embedded::u8;
using embedded::u16;
using embedded::u32;
using embedded::u64;
using embedded::usize;
using embedded::Expected;
using embedded::unexpected;
using embedded::can::Dlc;
using embedded::can::Frame;
using embedded::can::Id;
using embedded::proto::canopen::HeartbeatStatus;
using embedded::proto::canopen::NmtCommand;
using embedded::proto::canopen::NmtController;
using embedded::proto::canopen::NmtError;
using embedded::proto::canopen::NmtState;
using embedded::proto::canopen::ObjectDictionary;
using embedded::proto::canopen::OdAccess;
using embedded::proto::canopen::OdEntry;
using embedded::proto::canopen::OdError;
using embedded::proto::canopen::PdoConfig;
using embedded::proto::canopen::PdoDirection;
using embedded::proto::canopen::PdoError;
using embedded::proto::canopen::PdoMapping;
using embedded::proto::canopen::PdoMappingEntry;
using embedded::proto::canopen::PdoServer;
using embedded::proto::canopen::SdoError;
using embedded::proto::canopen::SdoResponse;
using embedded::proto::canopen::SdoServer;

// --- small assertion helpers ----------------------------------------------

template <typename T, typename E>
[[nodiscard]] bool failed_with(const Expected<T, E>& result, E error) {
  return !result.has_value() && result.error() == error;
}

template <typename T, typename E>
[[nodiscard]] bool succeeded(const Expected<T, E>& result) {
  return result.has_value();
}

// --- object dictionary contents -------------------------------------------

const std::array<u8, 4> kDeviceType{0x92u, 0x01u, 0x02u, 0x00u};
const std::array<u8, 1> kErrorRegister{0x00u};
const std::array<u8, 2> kHeartbeatPeriod{0xE8u, 0x03u};
const std::array<u8, 1> kIdentityCount{3u};
const std::array<u8, 4> kVendorId{0x23u, 0x01u, 0x00u, 0x00u};
const std::array<u8, 4> kProductCode{0x78u, 0x56u, 0x04u, 0x00u};
const std::array<u8, 4> kRevision{0x01u, 0x00u, 0x00u, 0x00u};
const std::array<u8, 2> kAppU16A{0x00u, 0x00u};
const std::array<u8, 2> kAppU16B{0x00u, 0x00u};
const std::array<u8, 2> kAppWriteOnly{0x00u, 0x00u};
const std::array<u8, 2> kAppReadOnly{0xFFu, 0x00u};
const std::array<u8, 4> kAppU32A{0u, 0u, 0u, 0u};
const std::array<u8, 4> kAppU32B{0u, 0u, 0u, 0u};
const std::array<u8, 1> kNibble{0u};
const std::array<u8, 2> kTwelveBits{0u, 0u};
const std::array<u8, 8> kBigU64{0x08u, 0x07u, 0x06u, 0x05u,
                                0x04u, 0x03u, 0x02u, 0x01u};

const std::array<OdEntry, 16> kDescriptors{{
    {0x1000u, 0x00u, 32u, OdAccess::read_only, kDeviceType.data()},
    {0x1001u, 0x00u, 8u, OdAccess::read_only, kErrorRegister.data()},
    {0x1017u, 0x00u, 16u, OdAccess::read_write, kHeartbeatPeriod.data()},
    {0x1018u, 0x00u, 8u, OdAccess::constant, kIdentityCount.data()},
    {0x1018u, 0x01u, 32u, OdAccess::constant, kVendorId.data()},
    {0x1018u, 0x02u, 32u, OdAccess::constant, kProductCode.data()},
    {0x1018u, 0x03u, 32u, OdAccess::constant, kRevision.data()},
    {0x2100u, 0x01u, 16u, OdAccess::read_write, kAppU16A.data()},
    {0x2100u, 0x02u, 16u, OdAccess::read_write, kAppU16B.data()},
    {0x2101u, 0x01u, 16u, OdAccess::write_only, kAppWriteOnly.data()},
    {0x2101u, 0x02u, 16u, OdAccess::read_only, kAppReadOnly.data()},
    {0x2102u, 0x01u, 32u, OdAccess::read_write, kAppU32A.data()},
    {0x2102u, 0x02u, 32u, OdAccess::read_write, kAppU32B.data()},
    {0x2103u, 0x01u, 4u, OdAccess::read_write, kNibble.data()},
    {0x2103u, 0x02u, 12u, OdAccess::read_write, kTwelveBits.data()},
    {0x2104u, 0x00u, 64u, OdAccess::read_write, kBigU64.data()},
}};

[[nodiscard]] ObjectDictionary make_dictionary() {
  const auto built = ObjectDictionary::build(kDescriptors);
  CHECK(built.has_value());
  return built.value_or(ObjectDictionary{});
}

[[nodiscard]] PdoMapping mapping_of(std::span<const PdoMappingEntry> entries) {
  PdoMapping result{};
  usize count = entries.size();
  if (count > static_cast<usize>(PdoMapping::kMaxEntries)) {
    count = static_cast<usize>(PdoMapping::kMaxEntries);
  }
  for (usize i = 0u; i < count; ++i) {
    result.entries[i] = entries[i];
  }
  result.count = static_cast<u8>(count);
  return result;
}

// --- frame helpers used by the SDO checks ---------------------------------

[[nodiscard]] Frame sdo_request(u8 command) {
  Frame frame{};
  frame.id = Id::standard(0x641u);
  frame.dlc = Dlc::d8;
  frame.data[0] = static_cast<std::byte>(command);
  return frame;
}

void put_index(Frame& frame, u16 index, u8 sub) {
  frame.data[1] = static_cast<std::byte>(static_cast<u8>(index & 0xFFu));
  frame.data[2] = static_cast<std::byte>(static_cast<u8>(index >> 8u));
  frame.data[3] = static_cast<std::byte>(sub);
}

void put_frame_u32(Frame& frame, usize offset, u32 value) {
  for (usize i = 0u; i < 4u; ++i) {
    frame.data[offset + i] = static_cast<std::byte>(
        static_cast<u8>((value >> (8u * static_cast<u32>(i))) & 0xFFu));
  }
}

[[nodiscard]] u32 frame_u32(const Frame& frame, usize offset) {
  u32 value = 0u;
  for (usize i = 0u; i < 4u; ++i) {
    value |= static_cast<u32>(static_cast<u8>(frame.data[offset + i]))
             << (8u * static_cast<u32>(i));
  }
  return value;
}

// --- 1. object dictionary --------------------------------------------------

void check_dictionary() {
  auto dict = make_dictionary();
  CHECK(dict.size() == 16u);

  const auto device = dict.read(0x1000u, 0x00u);
  CHECK(device.has_value());
  CHECK(device.value_or(0u) == 0x00020192u);

  const auto heartbeat = dict.read(0x1017u, 0x00u);
  CHECK(heartbeat.has_value());
  CHECK(heartbeat.value_or(0u) == 1000u);

  CHECK(dict.contains(0x1018u, 0x03u));
  CHECK(!dict.contains(0x1018u, 0x04u));
  CHECK(!dict.contains(0x1019u, 0x00u));

  // Unknown objects and wrong sub-indices are the same error.
  CHECK(failed_with(dict.read(0x9999u, 0x00u), OdError::unknown_object));
  CHECK(failed_with(dict.read(0x1000u, 0x01u), OdError::unknown_object));

  // Access is enforced in both directions.
  CHECK(failed_with(dict.read(0x2101u, 0x01u), OdError::read_not_allowed));
  CHECK(failed_with(dict.write(0x1000u, 0x00u, 1u), OdError::write_not_allowed));
  CHECK(failed_with(dict.write(0x1018u, 0x01u, 0x42u),
                    OdError::write_not_allowed));
  CHECK(succeeded(dict.write(0x2101u, 0x01u, 0x55u)));

  // A write must fit the declared bit length, not just the storage type.
  CHECK(failed_with(dict.write(0x2103u, 0x01u, 0x10u),
                    OdError::value_out_of_range));
  CHECK(failed_with(dict.write(0x2103u, 0x02u, 0x1000u),
                    OdError::value_out_of_range));
  CHECK(succeeded(dict.write(0x2103u, 0x01u, 0x0Au)));
  CHECK(succeeded(dict.write(0x2103u, 0x02u, 0x0FFFu)));
  CHECK(dict.read(0x2103u, 0x01u).value_or(0u) == 0x0Au);
  CHECK(dict.read(0x2103u, 0x02u).value_or(0u) == 0x0FFFu);

  // The table must be sorted strictly by (index, sub-index).
  const std::array<OdEntry, 2> unordered{{
      {0x2000u, 0x00u, 8u, OdAccess::read_write, kErrorRegister.data()},
      {0x1000u, 0x00u, 8u, OdAccess::read_write, kErrorRegister.data()},
  }};
  CHECK(failed_with(ObjectDictionary::build(unordered),
                    OdError::unordered_entries));

  const std::array<OdEntry, 2> duplicate{{
      {0x1000u, 0x00u, 8u, OdAccess::read_write, kErrorRegister.data()},
      {0x1000u, 0x00u, 8u, OdAccess::read_write, kErrorRegister.data()},
  }};
  CHECK(failed_with(ObjectDictionary::build(duplicate),
                    OdError::unordered_entries));

  const std::array<OdEntry, 1> invalid{{
      {0x1234u, 0x00u, 0u, OdAccess::read_write, kErrorRegister.data()},
  }};
  CHECK(failed_with(ObjectDictionary::build(invalid),
                    OdError::invalid_descriptor));

  std::array<OdEntry, 65> overflow{};
  CHECK(failed_with(ObjectDictionary::build(overflow),
                    OdError::too_many_objects));
}

// --- 2. NMT state machine and heartbeat ------------------------------------

void check_nmt() {
  CHECK(succeeded(NmtController::decode(0x01u)));
  CHECK(NmtController::decode(0x01u).value_or(NmtCommand::stop_remote_node) ==
        NmtCommand::start_remote_node);
  CHECK(NmtController::decode(0x82u).value_or(NmtCommand::stop_remote_node) ==
        NmtCommand::reset_communication);
  CHECK(failed_with(NmtController::decode(0x7Fu), NmtError::illegal_command));

  // Totality: 4 states x 5 commands = 20 defined outcomes.
  const std::array<NmtState, 4> states{NmtState::initialising,
                                       NmtState::pre_operational,
                                       NmtState::operational,
                                       NmtState::stopped};
  const std::array<NmtCommand, 5> commands{
      NmtCommand::start_remote_node, NmtCommand::stop_remote_node,
      NmtCommand::enter_pre_operational, NmtCommand::reset_node,
      NmtCommand::reset_communication};
  u32 pairs = 0u;
  for (const NmtState state : states) {
    for (const NmtCommand command : commands) {
      const NmtState next = NmtController::transition(state, command);
      CHECK(static_cast<u8>(next) <= static_cast<u8>(NmtState::stopped));
      ++pairs;
    }
  }
  CHECK(pairs == 20u);

  CHECK(NmtController::transition(NmtState::stopped,
                                  NmtCommand::start_remote_node) ==
        NmtState::operational);
  CHECK(NmtController::transition(NmtState::operational,
                                  NmtCommand::stop_remote_node) ==
        NmtState::stopped);
  CHECK(NmtController::transition(NmtState::operational,
                                  NmtCommand::enter_pre_operational) ==
        NmtState::pre_operational);
  CHECK(NmtController::transition(NmtState::operational,
                                  NmtCommand::reset_node) ==
        NmtState::pre_operational);
  CHECK(NmtController::transition(NmtState::initialising,
                                  NmtCommand::start_remote_node) ==
        NmtState::initialising);

  NmtController node{0x41u};
  CHECK(node.state() == NmtState::initialising);
  CHECK(failed_with(node.apply(NmtCommand::start_remote_node, 0x42u),
                    NmtError::not_addressed));
  CHECK(failed_with(node.apply(NmtCommand::start_remote_node, 0x41u),
                    NmtError::not_ready));

  node.finish_initialisation();
  CHECK(node.state() == NmtState::pre_operational);
  CHECK(node.boot_up_pending());
  CHECK(node.heartbeat_due());
  const Frame boot = node.take_heartbeat();
  CHECK(boot.id == Id::standard(0x741u));
  CHECK(boot.dlc == Dlc::d1);
  CHECK(static_cast<u8>(boot.data[0]) == 0x00u);
  CHECK(!node.boot_up_pending());

  CHECK(succeeded(node.apply(NmtCommand::start_remote_node, 0x00u)));
  CHECK(node.state() == NmtState::operational);
  CHECK(node.heartbeat_byte() == 0x05u);
  CHECK(succeeded(node.apply(NmtCommand::enter_pre_operational, 0x41u)));
  CHECK(node.heartbeat_byte() == 0x7Fu);
  CHECK(succeeded(node.apply(NmtCommand::stop_remote_node, 0x41u)));
  CHECK(node.heartbeat_byte() == 0x04u);

  // Producer: the period is a strict deadline.
  CHECK(succeeded(node.configure_heartbeat(20u)));
  node.advance(19u);
  CHECK(!node.heartbeat_due());
  node.advance(1u);
  CHECK(node.heartbeat_due());
  const Frame beat = node.take_heartbeat();
  CHECK(static_cast<u8>(beat.data[0]) == 0x04u);  // stopped
  CHECK(!node.heartbeat_due());
  node.advance(20u);
  CHECK(node.heartbeat_due());

  // A communication reset lands in pre-operational and reloads 0x1017.
  CHECK(succeeded(node.apply(NmtCommand::reset_communication, 0x41u)));
  CHECK(node.state() == NmtState::pre_operational);
  CHECK(node.boot_up_pending());
  CHECK(!node.heartbeat_enabled());

  // The NMT frame path shares decode() and apply().
  Frame nmt_frame{};
  nmt_frame.id = Id::standard(0x000u);
  nmt_frame.dlc = Dlc::d2;
  nmt_frame.data[0] = static_cast<std::byte>(0x01u);
  nmt_frame.data[1] = static_cast<std::byte>(0x41u);
  CHECK(succeeded(node.apply_frame(nmt_frame)));
  CHECK(node.state() == NmtState::operational);

  // Consumer: unknown, alive, timed out at period * factor = 60 ms.
  NmtController monitor{0x10u};
  CHECK(succeeded(monitor.watch(0x41u, 20u, 3u)));
  CHECK(monitor.poll(0x41u, 100u).value_or(HeartbeatStatus::timed_out) ==
        HeartbeatStatus::unknown);
  CHECK(succeeded(monitor.observe(0x41u, NmtState::operational, 100u)));
  CHECK(monitor.poll(0x41u, 159u).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::alive);
  CHECK(monitor.poll(0x41u, 160u).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::alive);  // exactly at the window
  CHECK(monitor.poll(0x41u, 161u).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::timed_out);

  // Wrap-safe: 0xFFFFFFF0 -> 0x0020 is an elapsed time of 48 ms.
  CHECK(succeeded(monitor.observe(0x41u, NmtState::operational, 0xFFFFFFF0u)));
  CHECK(monitor.poll(0x41u, 0x20u).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::alive);
  CHECK(monitor.poll(0x41u, 0x2Du).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::timed_out);

  CHECK(failed_with(monitor.poll(0x42u, 0u), NmtError::not_watched));
  CHECK(failed_with(monitor.observe(0x42u, NmtState::operational, 0u),
                    NmtError::not_watched));
  CHECK(failed_with(monitor.watch(0x50u, 0u, 3u),
                    NmtError::invalid_configuration));

  // The watch table is bounded; re-watching a node reuses its slot.
  CHECK(succeeded(monitor.watch(0x43u, 100u, 2u)));
  CHECK(succeeded(monitor.watch(0x44u, 100u, 2u)));
  CHECK(succeeded(monitor.watch(0x45u, 100u, 2u)));
  CHECK(failed_with(monitor.watch(0x46u, 100u, 2u), NmtError::no_free_slot));
  CHECK(succeeded(monitor.watch(0x43u, 50u, 4u)));

  Frame heartbeat_frame{};
  heartbeat_frame.id = Id::standard(0x741u);
  heartbeat_frame.dlc = Dlc::d1;
  heartbeat_frame.data[0] = static_cast<std::byte>(0x05u);
  CHECK(succeeded(monitor.observe_frame(heartbeat_frame, 500u)));
  CHECK(monitor.poll(0x41u, 500u).value_or(HeartbeatStatus::unknown) ==
        HeartbeatStatus::alive);
  heartbeat_frame.data[0] = static_cast<std::byte>(0x03u);
  CHECK(failed_with(monitor.observe_frame(heartbeat_frame, 500u),
                    NmtError::illegal_command));
}

// --- 3. PDO validation, connection set, packing, inhibit -------------------

const std::array<PdoMappingEntry, 1> kOneU16{{
    {0x2100u, 0x01u, 16u},
}};
const std::array<PdoMappingEntry, 3> kFastTelemetry{{
    {0x2103u, 0x01u, 4u},
    {0x2103u, 0x02u, 12u},
    {0x2100u, 0x01u, 16u},
}};

void check_pdo() {
  auto dict = make_dictionary();
  PdoServer pdos{dict, 0x41u};

  // Pre-defined connection set.
  CHECK(PdoServer::default_cob_id(PdoDirection::transmit, 0u, 0x41u) == 0x1C1u);
  CHECK(PdoServer::default_cob_id(PdoDirection::transmit, 3u, 0x41u) == 0x4C1u);
  CHECK(PdoServer::default_cob_id(PdoDirection::receive, 0u, 0x41u) == 0x241u);
  CHECK(PdoServer::default_cob_id(PdoDirection::receive, 3u, 0x41u) == 0x541u);

  // Synchronous transmission types divide the SYNC counter.
  CHECK(PdoServer::sync_due(1u, 1u));
  CHECK(!PdoServer::sync_due(1u, 0u));
  CHECK(PdoServer::sync_due(4u, 4u));
  CHECK(!PdoServer::sync_due(4u, 3u));
  CHECK(PdoServer::sync_due(0u, 7u));
  CHECK(PdoServer::sync_due(240u, 240u));
  CHECK(!PdoServer::sync_due(240u, 239u));
  CHECK(!PdoServer::sync_due(254u, 8u));
  CHECK(!PdoServer::sync_due(255u, 8u));

  // Configuration is refused outside pre-operational.
  PdoConfig config{};
  config.mapping = mapping_of(kOneU16);
  CHECK(failed_with(
      pdos.configure(PdoDirection::transmit, 0u, config,
                     NmtState::operational),
      PdoError::wrong_state));
  CHECK(failed_with(
      pdos.configure(PdoDirection::transmit, 4u, config,
                     NmtState::pre_operational),
      PdoError::invalid_number));
  CHECK(failed_with(
      pdos.configure(PdoDirection::transmit, 0u, config,
                     NmtState::stopped),
      PdoError::wrong_state));

  // Every mapping entry is checked against the dictionary.
  const std::array<PdoMappingEntry, 1> missing{{
      {0x9999u, 0x00u, 8u},
  }};
  config.mapping = mapping_of(missing);
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::unknown_object));

  const std::array<PdoMappingEntry, 1> wrong_length{{
      {0x2100u, 0x01u, 8u},
  }};
  config.mapping = mapping_of(wrong_length);
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::length_mismatch));

  const std::array<PdoMappingEntry, 1> write_only{{
      {0x2101u, 0x01u, 16u},
  }};
  config.mapping = mapping_of(write_only);
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::object_not_readable));

  const std::array<PdoMappingEntry, 1> read_only{{
      {0x1000u, 0x00u, 32u},
  }};
  config.mapping = mapping_of(read_only);
  CHECK(failed_with(pdos.configure(PdoDirection::receive, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::object_not_writable));

  // 3 x 32 bits does not fit an 8-byte PDO.
  const std::array<PdoMappingEntry, 3> too_wide{{
      {0x2102u, 0x01u, 32u},
      {0x2102u, 0x02u, 32u},
      {0x1000u, 0x00u, 32u},
  }};
  config.mapping = mapping_of(too_wide);
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 1u, config,
                                   NmtState::pre_operational),
                    PdoError::payload_exceeds_8_bytes));

  // The same object may not appear twice.
  const std::array<PdoMappingEntry, 2> repeated{{
      {0x2102u, 0x01u, 32u},
      {0x2102u, 0x01u, 32u},
  }};
  config.mapping = mapping_of(repeated);
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::duplicate_entry));

  // Empty mapping and reserved transmission types are refused.
  config.mapping = PdoMapping{};
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::invalid_mapping));
  config.mapping = mapping_of(kOneU16);
  config.transmission_type = 241u;
  CHECK(failed_with(pdos.configure(PdoDirection::transmit, 0u, config,
                                   NmtState::pre_operational),
                    PdoError::invalid_transmission_type));
  config.transmission_type = 255u;

  // TPDO 1: 4 + 12 + 16 = 32 bits, packed little-endian, bit-contiguous.
  config.mapping = mapping_of(kFastTelemetry);
  config.cob_id = 0u;
  CHECK(succeeded(pdos.configure(PdoDirection::transmit, 0u, config,
                                 NmtState::pre_operational)));
  CHECK(pdos.configured(PdoDirection::transmit, 0u));
  const auto stored = pdos.configuration(PdoDirection::transmit, 0u);
  CHECK(stored.has_value());
  CHECK(stored.value_or(PdoConfig{}).cob_id == 0x1C1u);

  CHECK(failed_with(pdos.transmit(0u, NmtState::pre_operational),
                    PdoError::not_operational));
  CHECK(succeeded(dict.write(0x2103u, 0x01u, 0x0Au)));
  CHECK(succeeded(dict.write(0x2103u, 0x02u, 0xBCDu)));
  CHECK(succeeded(dict.write(0x2100u, 0x01u, 0x1234u)));
  const auto sent = pdos.transmit(0u, NmtState::operational);
  CHECK(sent.has_value());
  const Frame fast_frame = sent.value_or(Frame{});
  CHECK(fast_frame.id == Id::standard(0x1C1u));
  CHECK(fast_frame.dlc == Dlc::d4);
  CHECK(static_cast<u8>(fast_frame.data[0]) == 0xDAu);
  CHECK(static_cast<u8>(fast_frame.data[1]) == 0xBCu);
  CHECK(static_cast<u8>(fast_frame.data[2]) == 0x34u);
  CHECK(static_cast<u8>(fast_frame.data[3]) == 0x12u);

  // TPDO 2: the inhibit time gates consecutive transmissions.
  config.mapping = mapping_of(kOneU16);
  config.inhibit_ms = 50u;
  CHECK(succeeded(pdos.configure(PdoDirection::transmit, 1u, config,
                                 NmtState::pre_operational)));
  const auto first = pdos.transmit(1u, NmtState::operational);
  CHECK(first.has_value());
  CHECK(first.value_or(Frame{}).id == Id::standard(0x2C1u));
  CHECK(failed_with(pdos.transmit(1u, NmtState::operational),
                    PdoError::inhibit_active));
  pdos.tick(49u);
  CHECK(failed_with(pdos.transmit(1u, NmtState::operational),
                    PdoError::inhibit_active));
  pdos.tick(1u);
  CHECK(succeeded(pdos.transmit(1u, NmtState::operational)));

  // A disabled PDO is not transmitted, and an unconfigured one is refused.
  config.inhibit_ms = 0u;
  config.enabled = false;
  CHECK(succeeded(pdos.configure(PdoDirection::transmit, 2u, config,
                                 NmtState::pre_operational)));
  CHECK(failed_with(pdos.transmit(2u, NmtState::operational),
                    PdoError::disabled));
  CHECK(failed_with(pdos.transmit(3u, NmtState::operational),
                    PdoError::not_configured));
  CHECK(failed_with(pdos.configuration(PdoDirection::transmit, 3u),
                    PdoError::not_configured));
  config.enabled = true;

  // RPDO 1: two 16-bit objects from one frame.
  const std::array<PdoMappingEntry, 2> rx_mapping{{
      {0x2100u, 0x01u, 16u},
      {0x2100u, 0x02u, 16u},
  }};
  config.mapping = mapping_of(rx_mapping);
  config.cob_id = 0u;
  CHECK(succeeded(pdos.configure(PdoDirection::receive, 0u, config,
                                 NmtState::pre_operational)));

  Frame rx_frame{};
  rx_frame.id = Id::standard(0x241u);
  rx_frame.dlc = Dlc::d4;
  rx_frame.data[0] = static_cast<std::byte>(0x34u);
  rx_frame.data[1] = static_cast<std::byte>(0x12u);
  rx_frame.data[2] = static_cast<std::byte>(0x78u);
  rx_frame.data[3] = static_cast<std::byte>(0x56u);
  CHECK(failed_with(pdos.receive(rx_frame, NmtState::pre_operational),
                    PdoError::not_operational));
  CHECK(succeeded(pdos.receive(rx_frame, NmtState::operational)));
  CHECK(dict.read(0x2100u, 0x01u).value_or(0u) == 0x1234u);
  CHECK(dict.read(0x2100u, 0x02u).value_or(0u) == 0x5678u);

  // The DLC must match the mapped payload exactly.
  rx_frame.dlc = Dlc::d2;
  CHECK(failed_with(pdos.receive(rx_frame, NmtState::operational),
                    PdoError::frame_length_mismatch));
  rx_frame.dlc = Dlc::d4;

  // A frame whose COB-ID belongs to no RPDO is ignored.
  Frame stray{};
  stray.id = Id::standard(0x300u);
  stray.dlc = Dlc::d4;
  CHECK(failed_with(pdos.receive(stray, NmtState::operational),
                    PdoError::unknown_cob_id));

  // Disabling an RPDO stops the write path.
  config.enabled = false;
  CHECK(succeeded(pdos.configure(PdoDirection::receive, 0u, config,
                                 NmtState::pre_operational)));
  CHECK(failed_with(pdos.receive(rx_frame, NmtState::operational),
                    PdoError::disabled));
}

// --- 4. SDO expedited and segmented transfers ------------------------------

void check_sdo() {
  auto dict = make_dictionary();
  SdoServer server{dict, 0x41u};

  CHECK(SdoServer::rx_cob_id(0x41u) == 0x641u);
  CHECK(SdoServer::tx_cob_id(0x41u) == 0x5C1u);
  CHECK(SdoServer::frames_for(4u) == 2u);
  CHECK(SdoServer::frames_for(8u) == 6u);
  CHECK(SdoServer::frames_for(64u) == 22u);

  // A frame on the wrong COB-ID is not an SDO request.
  Frame foreign{};
  foreign.id = Id::standard(0x642u);
  foreign.dlc = Dlc::d8;
  CHECK(failed_with(server.serve(foreign), SdoError::wrong_cob_id));

  // Expedited upload of a 16-bit object: n = 2 unused bytes.
  Frame up16 = sdo_request(0x40u);
  put_index(up16, 0x1017u, 0x00u);
  const auto up16_result = server.serve(up16);
  CHECK(up16_result.has_value());
  const SdoResponse up16_response = up16_result.value_or(SdoResponse{});
  CHECK(up16_response.send);
  CHECK(up16_response.frame.id == Id::standard(0x5C1u));
  CHECK(up16_response.frame.dlc == Dlc::d8);
  CHECK(static_cast<u8>(up16_response.frame.data[0]) == 0x4Bu);
  CHECK(static_cast<u8>(up16_response.frame.data[4]) == 0xE8u);
  CHECK(static_cast<u8>(up16_response.frame.data[5]) == 0x03u);

  // Expedited upload of a 32-bit object: n = 0.
  Frame up32 = sdo_request(0x40u);
  put_index(up32, 0x1000u, 0x00u);
  const auto up32_result = server.serve(up32);
  CHECK(up32_result.has_value());
  const SdoResponse up32_response = up32_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(up32_response.frame.data[0]) == 0x43u);
  CHECK(static_cast<u8>(up32_response.frame.data[4]) == 0x92u);
  CHECK(static_cast<u8>(up32_response.frame.data[7]) == 0x00u);

  // Reading a write-only object aborts with 0x06010001.
  Frame up_wo = sdo_request(0x40u);
  put_index(up_wo, 0x2101u, 0x01u);
  const auto up_wo_result = server.serve(up_wo);
  CHECK(up_wo_result.has_value());
  const SdoResponse up_wo_response = up_wo_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(up_wo_response.frame.data[0]) == 0x80u);
  CHECK(frame_u32(up_wo_response.frame, 4u) == 0x06010001u);

  // Reading a missing object aborts with 0x06020000.
  Frame up_missing = sdo_request(0x40u);
  put_index(up_missing, 0x9999u, 0x00u);
  const auto up_missing_result = server.serve(up_missing);
  CHECK(up_missing_result.has_value());
  CHECK(frame_u32(up_missing_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06020000u);

  // Segmented upload of the 64-bit object 0x0102030405060708.
  Frame seg_init = sdo_request(0x40u);
  put_index(seg_init, 0x2104u, 0x00u);
  const auto seg_init_result = server.serve(seg_init);
  CHECK(seg_init_result.has_value());
  const SdoResponse seg_init_response = seg_init_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(seg_init_response.frame.data[0]) == 0x41u);
  CHECK(frame_u32(seg_init_response.frame, 4u) == 8u);

  Frame seg1 = sdo_request(0x60u);  // ccs = 3, toggle 0
  const auto seg1_result = server.serve(seg1);
  CHECK(seg1_result.has_value());
  const SdoResponse seg1_response = seg1_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(seg1_response.frame.data[0]) == 0x00u);
  CHECK(static_cast<u8>(seg1_response.frame.data[1]) == 0x08u);
  CHECK(static_cast<u8>(seg1_response.frame.data[7]) == 0x02u);

  Frame seg2 = sdo_request(0x70u);  // ccs = 3, toggle 1
  const auto seg2_result = server.serve(seg2);
  CHECK(seg2_result.has_value());
  const SdoResponse seg2_response = seg2_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(seg2_response.frame.data[0]) == 0x1Du);
  CHECK(static_cast<u8>(seg2_response.frame.data[1]) == 0x01u);

  // A wrong toggle aborts the transfer with 0x05030000.
  CHECK(succeeded(server.serve(seg_init)));
  Frame bad_toggle = sdo_request(0x70u);
  const auto bad_toggle_result = server.serve(bad_toggle);
  CHECK(bad_toggle_result.has_value());
  const SdoResponse bad_toggle_response =
      bad_toggle_result.value_or(SdoResponse{});
  CHECK(static_cast<u8>(bad_toggle_response.frame.data[0]) == 0x80u);
  CHECK(frame_u32(bad_toggle_response.frame, 4u) == 0x05030000u);

  // An unknown command specifier aborts with 0x05040001.
  Frame bad_command = sdo_request(0xA0u);  // ccs = 5
  put_index(bad_command, 0x1000u, 0x00u);
  const auto bad_command_result = server.serve(bad_command);
  CHECK(bad_command_result.has_value());
  CHECK(frame_u32(bad_command_result.value_or(SdoResponse{}).frame, 4u) ==
        0x05040001u);

  // Expedited download of a 16-bit object: 0x2B, acknowledgement 0x60.
  Frame down16 = sdo_request(0x2Bu);
  put_index(down16, 0x2100u, 0x01u);
  down16.data[4] = static_cast<std::byte>(0x34u);
  down16.data[5] = static_cast<std::byte>(0x12u);
  const auto down16_result = server.serve(down16);
  CHECK(down16_result.has_value());
  CHECK(static_cast<u8>(down16_result.value_or(SdoResponse{}).frame.data[0]) ==
        0x60u);
  CHECK(dict.read(0x2100u, 0x01u).value_or(0u) == 0x1234u);

  // Data length must match the object: too wide and too narrow.
  Frame too_wide = sdo_request(0x23u);  // n = 0, four data bytes
  put_index(too_wide, 0x1017u, 0x00u);
  const auto too_wide_result = server.serve(too_wide);
  CHECK(too_wide_result.has_value());
  CHECK(frame_u32(too_wide_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06070012u);

  Frame too_narrow = sdo_request(0x2Fu);  // n = 3, one data byte
  put_index(too_narrow, 0x1017u, 0x00u);
  const auto too_narrow_result = server.serve(too_narrow);
  CHECK(too_narrow_result.has_value());
  CHECK(frame_u32(too_narrow_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06070013u);

  // Writing a read-only object aborts with 0x06010002.
  Frame down_ro = sdo_request(0x2Fu);
  put_index(down_ro, 0x1001u, 0x00u);
  const auto down_ro_result = server.serve(down_ro);
  CHECK(down_ro_result.has_value());
  CHECK(frame_u32(down_ro_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06010002u);

  // Writing a missing object aborts with 0x06020000.
  Frame down_missing = sdo_request(0x2Fu);
  put_index(down_missing, 0x9999u, 0x00u);
  const auto down_missing_result = server.serve(down_missing);
  CHECK(down_missing_result.has_value());
  CHECK(frame_u32(down_missing_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06020000u);

  // A value outside the declared 4-bit range aborts with 0x06090030.
  Frame out_of_range = sdo_request(0x2Fu);
  put_index(out_of_range, 0x2103u, 0x01u);
  out_of_range.data[4] = static_cast<std::byte>(0x1Fu);
  const auto out_of_range_result = server.serve(out_of_range);
  CHECK(out_of_range_result.has_value());
  CHECK(frame_u32(out_of_range_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06090030u);

  // Segmented download of eight bytes into 0x2104:0.
  Frame down_init = sdo_request(0x21u);  // ccs = 1, e = 0, s = 1
  put_index(down_init, 0x2104u, 0x00u);
  put_frame_u32(down_init, 4u, 8u);
  const auto down_init_result = server.serve(down_init);
  CHECK(down_init_result.has_value());
  CHECK(static_cast<u8>(down_init_result.value_or(SdoResponse{}).frame.data[0]) ==
        0x60u);

  Frame download1 = sdo_request(0x00u);  // ccs = 0, toggle 0, n = 0, c = 0
  download1.data[1] = static_cast<std::byte>(0x11u);
  download1.data[2] = static_cast<std::byte>(0x22u);
  download1.data[3] = static_cast<std::byte>(0x33u);
  download1.data[4] = static_cast<std::byte>(0x44u);
  download1.data[5] = static_cast<std::byte>(0x55u);
  download1.data[6] = static_cast<std::byte>(0x66u);
  download1.data[7] = static_cast<std::byte>(0x77u);
  const auto download1_result = server.serve(download1);
  CHECK(download1_result.has_value());
  CHECK(static_cast<u8>(download1_result.value_or(SdoResponse{}).frame.data[0]) ==
        0x20u);

  Frame download2 = sdo_request(0x1Du);  // toggle 1, n = 6, c = 1
  download2.data[1] = static_cast<std::byte>(0x88u);
  const auto download2_result = server.serve(download2);
  CHECK(download2_result.has_value());
  CHECK(static_cast<u8>(download2_result.value_or(SdoResponse{}).frame.data[0]) ==
        0x30u);
  CHECK(dict.read(0x2104u, 0x00u).value_or(0u) == 0x8877665544332211u);

  // The non-last segment must leave n at zero.
  CHECK(succeeded(server.serve(down_init)));
  Frame bad_unused = sdo_request(0x02u);  // c = 0 but n = 1
  const auto bad_unused_result = server.serve(bad_unused);
  CHECK(bad_unused_result.has_value());
  CHECK(frame_u32(bad_unused_result.value_or(SdoResponse{}).frame, 4u) ==
        0x05040001u);

  // A client abort (ccs = 4) resets the transfer and answers nothing.
  Frame client_abort = sdo_request(0x80u);
  put_index(client_abort, 0x2104u, 0x00u);
  put_frame_u32(client_abort, 4u, 0x05030000u);
  const auto client_abort_result = server.serve(client_abort);
  CHECK(client_abort_result.has_value());
  CHECK(!client_abort_result.value_or(SdoResponse{}).send);

  // With no transfer in progress a segment request is a specifier error.
  Frame orphan = sdo_request(0x60u);
  const auto orphan_result = server.serve(orphan);
  CHECK(orphan_result.has_value());
  CHECK(frame_u32(orphan_result.value_or(SdoResponse{}).frame, 4u) ==
        0x05040001u);

  // A segmented download whose last segment stops short is a length error.
  CHECK(succeeded(server.serve(down_init)));
  Frame premature_last = sdo_request(0x0Du);  // toggle 0, n = 6, c = 1
  premature_last.data[1] = static_cast<std::byte>(0xBBu);
  const auto premature_result = server.serve(premature_last);
  CHECK(premature_result.has_value());
  CHECK(frame_u32(premature_result.value_or(SdoResponse{}).frame, 4u) ==
        0x06070013u);
}

}  // namespace

int main() {
  check_dictionary();
  check_nmt();
  check_pdo();
  check_sdo();
  return embedded::test::finish("test_ch16");
}
