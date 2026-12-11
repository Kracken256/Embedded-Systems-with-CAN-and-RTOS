// Host-side test for Chapter 30. The test is the executable form of the
// invariant: an RT frame is accepted only when its Frame ID and layout agree
// with the Application Relation, the packed schedule fits the cycle, the DCP
// record is well formed, and the MRP client recovers inside 200 ms.

#include <array>

#include "embedded/types.hpp"
#include "eth/ch30_profinet.hpp"
#include "test_support.hpp"

namespace {

using embedded::u8;
using embedded::u16;
using embedded::usize;
using namespace embedded::proto::profinet;

constexpr u16 kTestFrameId = 0x8001u;
constexpr u16 kTestIoLength = 32u;
constexpr u8 kTestSubmodules = 2u;

// Fill a frame with the shape the chapter uses: 32 IO bytes, two submodules,
// both provider and consumer status good.
ProfinetRtFrame make_frame() {
  ProfinetRtFrame frame{};
  frame.frame_id = kTestFrameId;
  frame.cycle_counter = 0x1234u;
  frame.data_status =
      ProfinetRtFrame::kDataStatusValid | ProfinetRtFrame::kDataStatusProviderRun;
  frame.transfer_status = 0u;
  frame.io_length = kTestIoLength;
  frame.submodule_count = kTestSubmodules;
  for (usize index = 0; index < static_cast<usize>(kTestIoLength); ++index) {
    frame.io_data[index] = static_cast<u8>(index * 3u);
  }
  frame.iops[0] = ProfinetRtFrame::kIopsGood;
  frame.iops[1] = ProfinetRtFrame::kIopsGood;
  frame.iocs[0] = ProfinetRtFrame::kIocGood;
  frame.iocs[1] = ProfinetRtFrame::kIocGood;
  return frame;
}

}  // namespace

int main() {
  // ---- Link arithmetic -----------------------------------------------------
  CHECK(profinet_octet_time_ns(10u) == 800u);
  CHECK(profinet_octet_time_ns(100u) == 80u);
  CHECK(profinet_octet_time_ns(1000u) == 8u);
  CHECK(profinet_octet_time_ns(2'500u) == 0u);  // unsupported rate

  // ---- RT round trip -------------------------------------------------------
  ProfinetRtFrame tx = make_frame();
  CHECK(tx.valid());
  CHECK(tx.encoded_size() == 44u);  // 8 fixed + 32 IO + 2 x 2 status

  std::array<u8, 64> buffer{};
  const auto encoded = tx.encode(std::span<u8>(buffer));
  CHECK(encoded.has_value());
  CHECK(encoded.value() == 44u);
  CHECK(buffer[0] == 0x88u);
  CHECK(buffer[1] == 0x92u);
  CHECK(buffer[2] == 0x80u);
  CHECK(buffer[3] == 0x01u);

  const ProfinetRtLayout layout{kTestIoLength, kTestSubmodules};
  CHECK(layout.pdu_size() == 44u);

  const auto rx = ProfinetRtFrame::decode(
      std::span<const u8>(buffer.data(), encoded.value()), layout);
  CHECK(rx.has_value());
  CHECK(rx.value().frame_id == kTestFrameId);
  CHECK(rx.value().cycle_counter == 0x1234u);
  CHECK(rx.value().io_length == kTestIoLength);
  CHECK(rx.value().submodule_count == kTestSubmodules);
  CHECK(rx.value().io_data[31] == static_cast<u8>(31u * 3u));
  CHECK(rx.value().iops[1] == ProfinetRtFrame::kIopsGood);
  CHECK(rx.value().iocs[1] == ProfinetRtFrame::kIocGood);
  CHECK(rx.value().iops_good(0u));
  CHECK(rx.value().iocs_good(1u));
  CHECK(!rx.value().iops_good(2u));  // beyond the declared submodule count

  // ---- Bad Frame ID and bad envelope --------------------------------------
  ProfinetRtFrame bad_id = tx;
  bad_id.frame_id = 0x1234u;  // outside every cyclic range
  const auto bad_id_result = bad_id.encode(std::span<u8>(buffer));
  CHECK(!bad_id_result.has_value());
  CHECK(bad_id_result.error() == ProfinetError::bad_frame_id);

  std::array<u8, 44> wrong_ethertype{};
  for (usize index = 0; index < wrong_ethertype.size(); ++index) {
    wrong_ethertype[index] = buffer[index];
  }
  wrong_ethertype[0] = 0x08u;
  wrong_ethertype[1] = 0x00u;
  const auto wrong_ethertype_result = ProfinetRtFrame::decode(
      std::span<const u8>(wrong_ethertype), layout);
  CHECK(!wrong_ethertype_result.has_value());
  CHECK(wrong_ethertype_result.error() == ProfinetError::bad_ethertype);

  std::array<u8, 8> tiny{};
  ProfinetRtFrame short_frame{};
  short_frame.frame_id = kTestFrameId;
  short_frame.io_length = 4u;
  const auto tiny_result = short_frame.encode(std::span<u8>(tiny));
  CHECK(!tiny_result.has_value());
  CHECK(tiny_result.error() == ProfinetError::bad_length);

  ProfinetRtFrame bad_provider = tx;
  bad_provider.iops[1] = 0u;
  CHECK(bad_provider.valid());        // the structure is still legal
  CHECK(!bad_provider.iops_good(1u));  // but submodule 1 data is unusable
  CHECK(bad_provider.iops_good(0u));   // the other submodule is unaffected

  // ---- Frame time and minimum cycle at 100 Mbit/s -------------------------
  CHECK(tx.l2_size() == 64u);
  CHECK(profinet_slot_octets(32u, 2u) == 84u);
  CHECK(tx.wire_time_ns(100u) == 5'760u);  // 72 octets x 80 ns
  CHECK(tx.slot_time_ns(100u) == 6'720u);  // plus 12-octet IFG
  CHECK(tx.slot_time_ns(1000u) == 672u);   // 8 ns per octet

  // A short PDU is padded to the 64-byte Ethernet minimum.
  ProfinetRtFrame small_pdu{};
  small_pdu.frame_id = kTestFrameId;
  small_pdu.io_length = 4u;
  small_pdu.submodule_count = 1u;
  CHECK(small_pdu.l2_size() == 64u);
  CHECK(small_pdu.slot_time_ns(100u) == 6'720u);

  FramePacking<1> single{};
  CHECK(single.add(kTestIoLength, kTestSubmodules).has_value());
  const auto at_minimum = single.pack(6'720u, 100u);
  CHECK(at_minimum.has_value());
  CHECK(at_minimum.value().required_time_ns == 6'720u);
  const auto below_minimum = single.pack(6'719u, 100u);
  CHECK(!below_minimum.has_value());
  CHECK(below_minimum.error() == ProfinetError::bandwidth_exceeded);

  // ---- Packing factor, bandwidth saving, and overflow ---------------------
  FramePacking<10> table{};
  for (usize index = 0; index < 10u; ++index) {
    CHECK(table.add(kTestIoLength, kTestSubmodules).has_value());
  }
  CHECK(table.size() == 10u);
  const auto packed = table.pack(100'000u, 100u);
  CHECK(packed.has_value());
  CHECK(packed.value().device_count == 10u);
  CHECK(packed.value().frame_count == 2u);
  CHECK(packed.value().packing_factor == 8u);
  CHECK(packed.value().total_io_bytes == 320u);
  CHECK(packed.value().required_time_ns == 36'480u);
  CHECK(packed.value().saving_permille == 457u);
  CHECK(packed.value().fits(36'480u));
  CHECK(!packed.value().fits(36'479u));

  const auto bandwidth = table.bandwidth_check(100'000u, 100u);
  CHECK(bandwidth.has_value());
  CHECK(bandwidth.value() == 36'480u);
  const auto no_bandwidth = table.bandwidth_check(30'000u, 100u);
  CHECK(!no_bandwidth.has_value());
  CHECK(no_bandwidth.error() == ProfinetError::bandwidth_exceeded);

  // ---- Unpacking a frame recovers the devices the packer put there --------
  const auto first_slice = table.unpack(0u);
  CHECK(first_slice.has_value());
  CHECK(first_slice.value().frame_index == 0u);
  CHECK(first_slice.value().first_device == 0u);
  CHECK(first_slice.value().device_count == 8u);
  CHECK(first_slice.value().io_bytes == 256u);
  CHECK(first_slice.value().submodule_count == 16u);
  const auto second_slice = table.unpack(1u);
  CHECK(second_slice.has_value());
  CHECK(second_slice.value().first_device == 8u);
  CHECK(second_slice.value().device_count == 2u);
  CHECK(second_slice.value().io_bytes == 64u);
  const auto missing_slice = table.unpack(2u);
  CHECK(!missing_slice.has_value());
  CHECK(missing_slice.error() == ProfinetError::bad_length);

  FramePacking<2> empty_table{};
  const auto empty_slice = empty_table.unpack(0u);
  CHECK(!empty_slice.has_value());
  CHECK(empty_slice.error() == ProfinetError::bad_length);

  FramePacking<2> small_table{};
  CHECK(small_table.add(kTestIoLength, kTestSubmodules).has_value());
  CHECK(small_table.add(kTestIoLength, kTestSubmodules).has_value());
  const auto overflow = small_table.add(kTestIoLength, kTestSubmodules);
  CHECK(!overflow.has_value());
  CHECK(overflow.error() == ProfinetError::packing_overflow);

  FramePacking<2> oversized{};
  const auto oversized_result =
      oversized.add(static_cast<u16>(kProfinetMaxIoBytes + 1u), 1u);
  CHECK(!oversized_result.has_value());
  CHECK(oversized_result.error() == ProfinetError::packing_overflow);

  // ---- Frame index replay: 200, 150, 106, 56 -> frames 0, 1, 1, 2 --------
  FramePacking<4> order{};
  CHECK(order.add(200u, 1u).has_value());
  CHECK(order.add(150u, 1u).has_value());
  CHECK(order.add(106u, 1u).has_value());
  CHECK(order.add(56u, 1u).has_value());
  const auto packed_order = order.pack(100'000u, 100u);
  CHECK(packed_order.has_value());
  CHECK(packed_order.value().frame_count == 3u);
  const auto frame0 = order.frame_of(0u);
  const auto frame1 = order.frame_of(1u);
  const auto frame2 = order.frame_of(2u);
  const auto frame3 = order.frame_of(3u);
  CHECK(frame0.has_value());
  CHECK(frame0.value() == 0u);
  CHECK(frame1.has_value());
  CHECK(frame1.value() == 1u);
  CHECK(frame2.has_value());
  CHECK(frame2.value() == 1u);
  CHECK(frame3.has_value());
  CHECK(frame3.value() == 2u);
  const auto frame4 = order.frame_of(4u);
  CHECK(!frame4.has_value());
  CHECK(frame4.error() == ProfinetError::bad_length);
  const auto order_slice = order.unpack(1u);
  CHECK(order_slice.has_value());
  CHECK(order_slice.value().first_device == 1u);
  CHECK(order_slice.value().device_count == 2u);
  CHECK(order_slice.value().io_bytes == 256u);

  // ---- IRT green phase: boundary and a second cycle time ------------------
  const ProfinetCycle cycle{31'250u, 10'000u, 1'250u};
  const auto green = cycle.green_ns();
  CHECK(green.has_value());
  CHECK(green.value() == 20'000u);
  CHECK(cycle.green_frames(6'720u).value() == 2u);

  const ProfinetCycle exact{31'250u, 10'000u, 7'810u};
  CHECK(exact.green_ns().value() == 13'440u);  // exactly two slots
  CHECK(exact.green_frames(6'720u).value() == 2u);
  CHECK(exact.admit(6'720u, 2u).has_value());

  const ProfinetCycle one_ns_short{31'250u, 10'000u, 7'811u};
  CHECK(one_ns_short.green_ns().value() == 13'439u);
  CHECK(one_ns_short.green_frames(6'720u).value() == 1u);
  const auto rejected = one_ns_short.admit(6'720u, 2u);
  CHECK(!rejected.has_value());
  CHECK(rejected.error() == ProfinetError::bandwidth_exceeded);

  const ProfinetCycle slow{62'500u, 20'000u, 2'500u};
  CHECK(slow.green_ns().value() == 40'000u);
  CHECK(slow.green_frames(6'720u).value() == 5u);

  const ProfinetCycle no_red{31'250u, 0u, 1'250u};
  CHECK(!no_red.green_ns().has_value());
  CHECK(no_red.green_ns().error() == ProfinetError::bad_cycle);

  // ---- DCP identify and set round trip ------------------------------------
  const auto name = DcpRecord::name_record("io-device-17", 12u);
  CHECK(name.has_value());
  CHECK(name.value().option == kDcpOptionDeviceProperties);
  CHECK(name.value().suboption == kDcpSuboptionNameOfStation);
  CHECK(name.value().length == 12u);

  DcpFrame identify{};
  identify.service = static_cast<u8>(DcpService::identify);
  identify.service_type = static_cast<u8>(DcpServiceType::request);
  identify.transaction_id = 0x0000A001u;
  CHECK(identify.add(name.value()).has_value());

  std::array<u8, kDcpMaxFrameBytes + 16u> dcp_buffer{};
  const auto dcp_size = identify.encode(std::span<u8>(dcp_buffer));
  CHECK(dcp_size.has_value());
  CHECK(dcp_size.value() == 30u);  // 10 header + 16 block + 4 End
  CHECK(dcp_buffer[0] == 0x88u);
  CHECK(dcp_buffer[1] == 0x92u);
  CHECK(dcp_buffer[2] == 0xFEu);
  CHECK(dcp_buffer[3] == 0xFEu);
  CHECK(dcp_buffer[4] == 0x05u);  // Identify service code

  const auto decoded_identify = DcpFrame::decode(
      std::span<const u8>(dcp_buffer.data(), dcp_size.value()));
  CHECK(decoded_identify.has_value());
  CHECK(decoded_identify.value().service ==
        static_cast<u8>(DcpService::identify));
  CHECK(decoded_identify.value().transaction_id == 0x0000A001u);
  const auto decoded_name = decoded_identify.value().station_name();
  CHECK(decoded_name.has_value());
  CHECK(decoded_name.value().size() == 12u);
  CHECK(decoded_name.value().data()[0] == static_cast<u8>('i'));
  CHECK(decoded_name.value().data()[11] == static_cast<u8>('7'));

  DcpFrame set = identify;
  set.service = static_cast<u8>(DcpService::set);
  const auto set_size = set.encode(std::span<u8>(dcp_buffer));
  CHECK(set_size.has_value());
  const auto decoded_set = DcpFrame::decode(
      std::span<const u8>(dcp_buffer.data(), set_size.value()));
  CHECK(decoded_set.has_value());
  CHECK(decoded_set.value().service == static_cast<u8>(DcpService::set));
  CHECK(decoded_set.value().station_name().has_value());

  // ---- Malformed DCP inputs ----------------------------------------------
  const std::array<u8, 4> broken_block{0x02u, 0x02u, 0x00u, 0x01u};
  const auto bad_block = DcpRecord::decode(std::span<const u8>(broken_block));
  CHECK(!bad_block.has_value());
  CHECK(bad_block.error() == ProfinetError::dcp_block);

  const auto bad_name = DcpRecord::name_record("IO-Device", 9u);
  CHECK(!bad_name.has_value());
  CHECK(bad_name.error() == ProfinetError::dcp_name);

  const auto all = DcpRecord::identify_all();
  CHECK(all.option == kDcpOptionAll);
  CHECK(all.suboption == kDcpSuboptionAll);
  CHECK(all.encoded_size() == 4u);

  std::array<u8, 8> all_buffer{};
  const auto all_size = all.encode(std::span<u8>(all_buffer));
  CHECK(all_size.has_value());
  CHECK(all_size.value() == 4u);
  CHECK(all_buffer[2] == 0x00u);  // selector block length is zero
  CHECK(all_buffer[3] == 0x00u);
  const auto all_decoded = DcpRecord::decode(
      std::span<const u8>(all_buffer.data(), all_size.value()));
  CHECK(all_decoded.has_value());
  CHECK(all_decoded.value().is_selector_all());

  const std::array<u8, 13> truncated_frame{};
  const auto bad_frame =
      DcpFrame::decode(std::span<const u8>(truncated_frame));
  CHECK(!bad_frame.has_value());
  CHECK(bad_frame.error() == ProfinetError::bad_length);

  // ---- Maximum station name and the DCP frame ceiling ---------------------
  std::array<char, kDcpMaxNameBytes> long_name{};
  usize name_offset = 0u;
  for (usize label = 0; label < 4u; ++label) {
    const usize label_length = (label < 3u) ? 63u : 48u;
    for (usize index = 0; index < label_length; ++index) {
      long_name[name_offset] = 'a';
      ++name_offset;
    }
    if (label < 3u) {
      long_name[name_offset] = '.';
      ++name_offset;
    }
  }
  CHECK(name_offset == kDcpMaxNameBytes);
  const auto max_record =
      DcpRecord::name_record(long_name.data(), name_offset);
  CHECK(max_record.has_value());
  CHECK(max_record.value().encoded_size() == 244u);

  DcpFrame max_frame{};
  max_frame.service = static_cast<u8>(DcpService::set);
  max_frame.service_type = static_cast<u8>(DcpServiceType::request);
  CHECK(max_frame.add(max_record.value()).has_value());
  CHECK(max_frame.encoded_size() == 258u);  // 10 + 244 + 4
  CHECK(max_frame.encoded_size() <= kDcpMaxFrameBytes);

  // ---- MRP failover: exactly at the budget, then 1 ms past ---------------
  const MrpConfig budget_config{180'000u, 200u, 10'000u, 50u};
  MrpClient ring{budget_config};
  CHECK(ring.failover_us() == 200'000u);
  CHECK(ring.config_valid());
  CHECK(ring.verify_ring().has_value());
  CHECK(ring.on_link_loss().has_value());
  CHECK(ring.state() == MrpState::open);
  CHECK(ring.close_ring().has_value());
  CHECK(ring.state() == MrpState::test);
  CHECK(ring.on_test_frame(1'000u).has_value());
  CHECK(ring.state() == MrpState::closed);

  const MrpConfig late_config{181'000u, 200u, 10'000u, 50u};
  MrpClient late{late_config};
  CHECK(late.failover_us() == 201'000u);
  const auto late_loss = late.on_link_loss();
  CHECK(!late_loss.has_value());
  CHECK(late_loss.error() == ProfinetError::mrp_timeout);
  CHECK(late.state() == MrpState::fault);

  // ---- The AR gate compares recovery with the application cycle -----------
  const MrpConfig irt_config{100'000u, 5u, 10'000u, 40u};
  MrpClient irt_ring{irt_config};
  CHECK(irt_ring.failover_us() == 110'200u);
  const auto mrp_gate = admit_redundancy(irt_ring, 1'000u, false);
  CHECK(!mrp_gate.has_value());
  CHECK(mrp_gate.error() == ProfinetError::mrp_timeout);
  CHECK(admit_redundancy(irt_ring, 1'000u, true).has_value());
  CHECK(admit_redundancy(ring, 200'000u, false).has_value());
  CHECK(!admit_redundancy(ring, 199'999u, false).has_value());
  const auto zero_cycle = admit_redundancy(irt_ring, 0u, true);
  CHECK(!zero_cycle.has_value());
  CHECK(zero_cycle.error() == ProfinetError::bad_cycle);

  const MrpConfig short_interval{5'000u, 200u, 10'000u, 10u};
  MrpClient unconfigured{short_interval};
  CHECK(!unconfigured.config_valid());
  const auto bad_ring = unconfigured.verify_ring();
  CHECK(!bad_ring.has_value());
  CHECK(bad_ring.error() == ProfinetError::bad_cycle);
  const auto bad_gate = admit_redundancy(unconfigured, 1'000u, true);
  CHECK(!bad_gate.has_value());
  CHECK(bad_gate.error() == ProfinetError::bad_cycle);

  return embedded::test::finish("test_ch30");
}