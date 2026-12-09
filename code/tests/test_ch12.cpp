#include "can/ch12_fdcan_driver.hpp"

#include "test_support.hpp"

namespace {

using embedded::can::AcceptanceFilter;
using embedded::can::BitTiming;
using embedded::can::crc_bits_for_payload;
using embedded::can::crc_field_bits_for_payload;
using embedded::can::Dlc;
using embedded::can::ExtFilterElement;
using embedded::can::ExtFilterType;
using embedded::can::FdcanConfig;
using embedded::can::FdcanConfigError;
using embedded::can::FdcanDriver;
using embedded::can::FilterAction;
using embedded::can::FilterDecision;
using embedded::can::FilterError;
using embedded::can::FilterType;
using embedded::can::fixed_stuff_bits_for_payload;
using embedded::can::Frame;
using embedded::can::Id;
using embedded::can::is_fd_size;
using embedded::can::MessageRam;
using embedded::can::MessageRamError;
using embedded::can::payload_size;
using embedded::can::RxError;
using embedded::can::StdFilterElement;
using embedded::can::stuff_count_field;
using embedded::can::tx_element_words;
using embedded::can::TxError;
using embedded::u16;
using embedded::u32;
using embedded::usize;

// The nominal phase: 500 kbit/s from a 160 MHz kernel clock, 16-bit
// prescaler, 20 quanta of 100 ns, 75 percent sample point, SJW = 4.
constexpr BitTiming kNominal{160'000'000u, 500'000u, static_cast<u16>(16u),
                             static_cast<u16>(14u), static_cast<u16>(5u),
                             static_cast<u16>(4u)};

// The data phase: 2 Mbit/s from the same clock, 4-bit prescaler. The whole
// point of the chapter: this prescaler is a separate field, not a copy of
// the nominal one.
constexpr BitTiming kData{160'000'000u, 2'000'000u, static_cast<u16>(4u),
                          static_cast<u16>(14u), static_cast<u16>(5u),
                          static_cast<u16>(4u)};

// The classic error: the data-phase prescaler copied from the nominal phase.
// 160 MHz / (16 * 20) = 500 kbit/s, not 2 Mbit/s.
constexpr BitTiming kDataBadPrescaler{160'000'000u, 2'000'000u,
                                      static_cast<u16>(16u),
                                      static_cast<u16>(14u),
                                      static_cast<u16>(5u),
                                      static_cast<u16>(4u)};

}  // namespace

int main() {
  // -------------------------------------------------------------------------
  //  Config validation: the nominal phase, the data phase, and their mode
  //  flags.
  // -------------------------------------------------------------------------
  FdcanConfig config{};
  config.nominal = kNominal;
  config.data = kData;
  config.fd_enabled = true;
  config.brs_enabled = true;
  CHECK(config.validate().has_value());
  CHECK(config.nbtp() == 0x060F0D04u);
  CHECK(config.dbtp() == 0x00830D43u);
  CHECK(config.tdcr() == 0u);

  // A classic-only configuration needs only the nominal timing.
  FdcanConfig classic_config{};
  classic_config.nominal = kNominal;
  CHECK(classic_config.validate().has_value());

  // Invariant 1: a data-phase prescaler copied from the nominal phase does
  // not close on the configured clock. The configuration is rejected here,
  // not on the bus.
  {
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.data = kDataBadPrescaler;
    bad.fd_enabled = true;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::invalid_data_timing);
    }
  }

  // The data phase must run on the same clock as the nominal phase.
  {
    constexpr BitTiming kDataSlowClock{80'000'000u, 2'000'000u,
                                       static_cast<u16>(2u),
                                       static_cast<u16>(14u),
                                       static_cast<u16>(5u),
                                       static_cast<u16>(4u)};
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.data = kDataSlowClock;
    bad.fd_enabled = true;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::clock_mismatch);
    }
  }

  // The data phase must not be slower than the nominal phase.
  {
    constexpr BitTiming kDataSlowRate{160'000'000u, 250'000u,
                                      static_cast<u16>(32u),
                                      static_cast<u16>(14u),
                                      static_cast<u16>(5u),
                                      static_cast<u16>(4u)};
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.data = kDataSlowRate;
    bad.fd_enabled = true;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::data_rate_below_nominal);
    }
  }

  // BRS requires the FD format, and it must actually switch the bit rate.
  {
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.brs_enabled = true;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::brs_without_fd_enable);
    }
  }
  {
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.data = kNominal;
    bad.fd_enabled = true;
    bad.brs_enabled = true;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::brs_data_rate_not_faster);
    }
  }

  // The TDC offset is a 7-bit field.
  {
    FdcanConfig bad{};
    bad.nominal = kNominal;
    bad.tdco = 128u;
    const auto status = bad.validate();
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::tdc_offset_out_of_range);
    }
  }

  // -------------------------------------------------------------------------
  //  Message RAM: the fixed STM32G4 partition, the word-address mapping, and
  //  the arithmetic that rejects an overlapping or over-capacity layout.
  // -------------------------------------------------------------------------
  constexpr auto kLayout = MessageRam::stm32g4_default();
  CHECK(kLayout.size_bytes == 848u);
  CHECK(kLayout.std_filter_start == 0x000u);
  CHECK(kLayout.ext_filter_start == 0x070u);
  CHECK(kLayout.rx0_start == 0x0B0u);
  CHECK(kLayout.rx1_start == 0x188u);
  CHECK(kLayout.tx_event_start == 0x260u);
  CHECK(kLayout.tx_buffer_start == 0x278u);

  // A start register holds a word address: the byte offset is the value
  // shifted left by two.
  CHECK(MessageRam::to_word_address(0x0B0u) == 0x2Cu);
  CHECK(MessageRam::to_word_address(0x188u) == 0x62u);
  CHECK(MessageRam::to_word_address(0x278u) == 0x9Eu);
  CHECK(MessageRam::byte_offset_of_word(0x9Eu) == 0x278u);

  CHECK(MessageRam::element_bytes(MessageRam::Section::std_filters) == 4u);
  CHECK(MessageRam::element_bytes(MessageRam::Section::ext_filters) == 8u);
  CHECK(MessageRam::element_bytes(MessageRam::Section::rx_fifo0) == 72u);
  CHECK(MessageRam::element_bytes(MessageRam::Section::rx_fifo1) == 72u);
  CHECK(MessageRam::element_bytes(MessageRam::Section::tx_events) == 8u);
  CHECK(MessageRam::element_bytes(MessageRam::Section::tx_buffers) == 72u);

  CHECK(MessageRam::validate(kLayout, FdcanDriver::kCounts).has_value());

  // Invariant 2: two sections that overlap are rejected. Rx FIFO 1 cannot
  // start where Rx FIFO 0 already stands.
  {
    MessageRam::Layout overlap = kLayout;
    overlap.rx1_start = 0x0B0u;
    const auto status = MessageRam::validate(overlap, FdcanDriver::kCounts);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == MessageRamError::section_overlap);
    }
  }

  // A section that does not start on a word boundary is rejected.
  {
    MessageRam::Layout misaligned = kLayout;
    misaligned.rx0_start = 0x0B2u;
    const auto status = MessageRam::validate(misaligned,
                                             FdcanDriver::kCounts);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == MessageRamError::misaligned_start);
    }
  }

  // A Tx buffer section that does not fit the instance is rejected.
  {
    MessageRam::Layout overflow = kLayout;
    overflow.tx_buffer_start = 0x2F0u;
    const auto status = MessageRam::validate(overflow, FdcanDriver::kCounts);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == MessageRamError::out_of_capacity);
    }
  }

  // -------------------------------------------------------------------------
  //  Transmit validation: the CRC contract made executable. An FD length is
  //  legal only in the FD format, an FD frame is never remote, and BRS
  //  requires the FD mode and the per-instance switch enable.
  // -------------------------------------------------------------------------
  {
    FdcanDriver driver{};
    Frame frame{};
    frame.id = Id::standard(0x123u);
    frame.dlc = Dlc::d8;
    const auto status = driver.transmit(frame);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == TxError::not_configured);
    }
  }

  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());

    Frame classic{};
    classic.id = Id::standard(0x123u);
    classic.dlc = Dlc::d8;
    CHECK(driver.transmit(classic).has_value());

    // Invariant 3: a classic-format frame claiming an FD length is rejected.
    // Only the FD format has a CRC sequence that covers more than eight
    // bytes.
    Frame classic_fd{};
    classic_fd.id = Id::standard(0x123u);
    classic_fd.dlc = Dlc::d12;
    const auto bad_length = driver.transmit(classic_fd);
    CHECK(!bad_length.has_value());
    if (!bad_length.has_value()) {
      CHECK(bad_length.error() == TxError::fd_length_in_classic_frame);
    }

    // The same error for 64 bytes.
    Frame classic_d64{};
    classic_d64.id = Id::standard(0x123u);
    classic_d64.dlc = Dlc::d64;
    const auto bad_d64 = driver.transmit(classic_d64);
    CHECK(!bad_d64.has_value());
    if (!bad_d64.has_value()) {
      CHECK(bad_d64.error() == TxError::fd_length_in_classic_frame);
    }

    // An FD frame has no remote variant.
    Frame fd_remote{};
    fd_remote.id = Id::standard(0x123u);
    fd_remote.dlc = Dlc::d16;
    fd_remote.fd = true;
    fd_remote.rtr = true;
    const auto remote = driver.transmit(fd_remote);
    CHECK(!remote.has_value());
    if (!remote.has_value()) {
      CHECK(remote.error() == TxError::fd_remote_frame);
    }

    // A well-formed FD frame is accepted.
    Frame fd{};
    fd.id = Id::standard(0x111u);
    fd.dlc = Dlc::d16;
    fd.fd = true;
    fd.brs = true;
    CHECK(driver.transmit(fd).has_value());
  }

  // An FD frame on a classic-only instance is rejected.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(classic_config).has_value());
    Frame frame{};
    frame.id = Id::standard(0x123u);
    frame.dlc = Dlc::d8;
    frame.fd = true;
    const auto status = driver.transmit(frame);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == TxError::fd_not_enabled);
    }
  }

  // A frame that asks for BRS on an instance with the switch disabled is
  // rejected.
  {
    FdcanConfig fd_only = config;
    fd_only.brs_enabled = false;
    CHECK(fd_only.validate().has_value());
    FdcanDriver driver{};
    CHECK(driver.configure(fd_only).has_value());
    Frame frame{};
    frame.id = Id::standard(0x123u);
    frame.dlc = Dlc::d16;
    frame.fd = true;
    frame.brs = true;
    const auto status = driver.transmit(frame);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == TxError::brs_not_enabled);
    }
  }

  // An invalid identifier never enters a buffer.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());
    Frame frame{};
    frame.dlc = Dlc::d8;
    const auto status = driver.transmit(frame);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == TxError::invalid_identifier);
    }
  }

  // -------------------------------------------------------------------------
  //  Transmit arbitration: numerically lowest identifier first, insertion
  //  order on ties, one Tx event per transferred frame.
  // -------------------------------------------------------------------------
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());

    Frame f300{};
    f300.id = Id::standard(0x300u);
    f300.dlc = Dlc::d8;
    Frame f100{};
    f100.id = Id::standard(0x100u);
    f100.dlc = Dlc::d8;
    Frame f200{};
    f200.id = Id::standard(0x200u);
    f200.dlc = Dlc::d8;

    CHECK(driver.transmit(f300).has_value());
    CHECK(driver.transmit(f100).has_value());
    CHECK(driver.transmit(f200).has_value());
    CHECK(driver.pending_tx() == 3u);

    const auto first = driver.next_transmit();
    CHECK(first.has_value());
    if (first.has_value()) {
      CHECK(first.value().id == Id::standard(0x100u));
    }
    const auto second = driver.next_transmit();
    CHECK(second.has_value());
    if (second.has_value()) {
      CHECK(second.value().id == Id::standard(0x200u));
    }
    const auto third = driver.next_transmit();
    CHECK(third.has_value());
    if (third.has_value()) {
      CHECK(third.value().id == Id::standard(0x300u));
    }
    CHECK(driver.pending_tx() == 0u);
    CHECK(!driver.next_transmit().has_value());

    // Three transfers, three Tx events, oldest first.
    CHECK(driver.pending_tx_events() == 3u);
    const auto event = driver.pop_tx_event();
    CHECK(event.has_value());
    if (event.has_value()) {
      CHECK(event.value().id == Id::standard(0x100u));
    }
    CHECK(driver.pending_tx_events() == 2u);
    CHECK(driver.pop_tx_event().has_value());
    CHECK(driver.pop_tx_event().has_value());
    CHECK(driver.pending_tx_events() == 0u);
    const auto empty = driver.pop_tx_event();
    CHECK(!empty.has_value());
    if (!empty.has_value()) {
      CHECK(empty.error() == TxError::queue_empty);
    }
  }

  // Equal identifiers keep insertion order.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());

    Frame a{};
    a.id = Id::standard(0x200u);
    a.dlc = Dlc::d8;
    Frame b{};
    b.id = Id::standard(0x100u);
    b.dlc = Dlc::d8;
    Frame c{};
    c.id = Id::standard(0x200u);
    c.dlc = Dlc::d16;
    c.fd = true;

    CHECK(driver.transmit(a).has_value());
    CHECK(driver.transmit(b).has_value());
    CHECK(driver.transmit(c).has_value());

    const auto first = driver.next_transmit();
    CHECK(first.has_value());
    if (first.has_value()) {
      CHECK(first.value().id == Id::standard(0x100u));
    }
    const auto second = driver.next_transmit();
    CHECK(second.has_value());
    if (second.has_value()) {
      CHECK(second.value().id == Id::standard(0x200u));
      CHECK(second.value().dlc == Dlc::d8);
    }
    const auto third = driver.next_transmit();
    CHECK(third.has_value());
    if (third.has_value()) {
      CHECK(third.value().id == Id::standard(0x200u));
      CHECK(third.value().dlc == Dlc::d16);
    }
  }

  // A full Tx buffer reports the overflow instead of dropping the frame.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());
    Frame frame{};
    frame.id = Id::standard(0x123u);
    frame.dlc = Dlc::d8;
    CHECK(driver.transmit(frame).has_value());
    CHECK(driver.transmit(frame).has_value());
    CHECK(driver.transmit(frame).has_value());
    const auto full = driver.transmit(frame);
    CHECK(!full.has_value());
    if (!full.has_value()) {
      CHECK(full.error() == TxError::queue_full);
    }
  }

  // -------------------------------------------------------------------------
  //  Acceptance filtering and the Rx paths: a standard element never matches
  //  an extended frame, an extended element never matches a standard frame,
  //  and the first matching element decides.
  // -------------------------------------------------------------------------
  {
    AcceptanceFilter filter{};
    filter.set_non_matching(FilterDecision::reject);
    CHECK(filter.set_std(0u, StdFilterElement::range(
                               static_cast<u16>(0x100u),
                               static_cast<u16>(0x1FFu),
                               FilterAction::fifo0)).has_value());
    CHECK(filter.set_std(1u, StdFilterElement::classic(
                               static_cast<u16>(0x400u),
                               static_cast<u16>(0x7FFu),
                               FilterAction::fifo1)).has_value());
    CHECK(filter.set_ext(0u, ExtFilterElement::classic(
                               0x1ABCDEu, 0x1FFFFFFFu,
                               FilterAction::fifo1)).has_value());

    const auto std_match = filter.match(Id::standard(0x150u));
    CHECK(std_match.matched);
    CHECK(std_match.decision == FilterDecision::fifo0);
    CHECK(std_match.index == 0u);

    const auto std_classic = filter.match(Id::standard(0x400u));
    CHECK(std_classic.matched);
    CHECK(std_classic.decision == FilterDecision::fifo1);

    const auto std_miss = filter.match(Id::standard(0x001u));
    CHECK(!std_miss.matched);
    CHECK(std_miss.decision == FilterDecision::reject);

    // Invariant 4: the two lists are separate. The extended element does not
    // match a standard identifier, and the standard list does not match an
    // extended identifier.
    const auto ext_match = filter.match(Id::extended(0x1ABCDEu));
    CHECK(ext_match.matched);
    CHECK(ext_match.decision == FilterDecision::fifo1);
    const auto ext_miss = filter.match(Id::extended(0x1ABCDFu));
    CHECK(!ext_miss.matched);
    CHECK(ext_miss.decision == FilterDecision::reject);
  }

  // The scan stops at the first matching element: index 0 wins over the
  // wider index 1.
  {
    AcceptanceFilter filter{};
    CHECK(filter.set_std(0u, StdFilterElement::range(
                               static_cast<u16>(0x100u),
                               static_cast<u16>(0x1FFu),
                               FilterAction::fifo0)).has_value());
    CHECK(filter.set_std(1u, StdFilterElement::range(
                               static_cast<u16>(0x180u),
                               static_cast<u16>(0x1FFu),
                               FilterAction::fifo1)).has_value());
    const auto match = filter.match(Id::standard(0x190u));
    CHECK(match.matched);
    CHECK(match.index == 0u);
    CHECK(match.decision == FilterDecision::fifo0);
  }

  // Out-of-range indices are rejected.
  {
    AcceptanceFilter filter{};
    const auto std_status = filter.set_std(
        28u, StdFilterElement::range(static_cast<u16>(0x100u),
                                     static_cast<u16>(0x1FFu),
                                     FilterAction::fifo0));
    CHECK(!std_status.has_value());
    if (!std_status.has_value()) {
      CHECK(std_status.error() == FilterError::index_out_of_range);
    }
    const auto ext_status = filter.set_ext(
        8u, ExtFilterElement::range_no_xidam(0x100u, 0x1FFu,
                                             FilterAction::fifo0));
    CHECK(!ext_status.has_value());
    if (!ext_status.has_value()) {
      CHECK(ext_status.error() == FilterError::index_out_of_range);
    }
  }

  // Push and pop through the two Rx FIFOs.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());
    CHECK(driver.set_std_filter(0u, StdFilterElement::range(
                                        static_cast<u16>(0x100u),
                                        static_cast<u16>(0x1FFu),
                                        FilterAction::fifo0)).has_value());
    CHECK(driver.set_std_filter(1u, StdFilterElement::classic(
                                        static_cast<u16>(0x400u),
                                        static_cast<u16>(0x7FFu),
                                        FilterAction::fifo1)).has_value());
    driver.set_non_matching_policy(FilterDecision::reject);

    Frame p{};
    p.id = Id::standard(0x150u);
    p.dlc = Dlc::d8;
    const auto pushed = driver.push_rx(p);
    CHECK(pushed.has_value());
    if (pushed.has_value()) {
      CHECK(pushed.value() == FilterDecision::fifo0);
    }
    CHECK(driver.pending_rx0() == 1u);
    CHECK(driver.pending_rx1() == 0u);

    const auto popped = driver.pop_rx0();
    CHECK(popped.has_value());
    if (popped.has_value()) {
      CHECK(popped.value().id == Id::standard(0x150u));
    }
    CHECK(driver.pending_rx0() == 0u);
    const auto empty = driver.pop_rx0();
    CHECK(!empty.has_value());
    if (!empty.has_value()) {
      CHECK(empty.error() == RxError::fifo_empty);
    }

    Frame q{};
    q.id = Id::standard(0x400u);
    q.dlc = Dlc::d8;
    const auto pushed1 = driver.push_rx(q);
    CHECK(pushed1.has_value());
    if (pushed1.has_value()) {
      CHECK(pushed1.value() == FilterDecision::fifo1);
    }
    CHECK(driver.pending_rx1() == 1u);

    // A rejected frame is not stored anywhere.
    Frame r{};
    r.id = Id::standard(0x500u);
    r.dlc = Dlc::d8;
    const auto rejected = driver.push_rx(r);
    CHECK(rejected.has_value());
    if (rejected.has_value()) {
      CHECK(rejected.value() == FilterDecision::reject);
    }
    CHECK(driver.pending_rx0() == 0u);
    CHECK(driver.pending_rx1() == 1u);
  }

  // A full Rx FIFO reports the overflow.
  {
    FdcanDriver driver{};
    CHECK(driver.configure(config).has_value());
    CHECK(driver.set_std_filter(0u, StdFilterElement::range(
                                        static_cast<u16>(0x100u),
                                        static_cast<u16>(0x1FFu),
                                        FilterAction::fifo0)).has_value());
    Frame frame{};
    frame.id = Id::standard(0x150u);
    frame.dlc = Dlc::d8;
    CHECK(driver.push_rx(frame).has_value());
    CHECK(driver.push_rx(frame).has_value());
    CHECK(driver.push_rx(frame).has_value());
    const auto full = driver.push_rx(frame);
    CHECK(!full.has_value());
    if (!full.has_value()) {
      CHECK(full.error() == RxError::fifo_full);
    }
  }

  // -------------------------------------------------------------------------
  //  CRC contract: the sequence length is selected by the payload length, and
  //  the CRC field adds a stuff count, a delimiter, and the fixed stuff bits.
  // -------------------------------------------------------------------------
  CHECK(crc_bits_for_payload(0u) == 17u);
  CHECK(crc_bits_for_payload(8u) == 17u);
  CHECK(crc_bits_for_payload(16u) == 17u);
  CHECK(crc_bits_for_payload(20u) == 21u);
  CHECK(crc_bits_for_payload(64u) == 21u);

  CHECK(fixed_stuff_bits_for_payload(8u) == 6u);
  CHECK(fixed_stuff_bits_for_payload(64u) == 7u);

  CHECK(crc_field_bits_for_payload(8u) == 28u);
  CHECK(crc_field_bits_for_payload(16u) == 28u);
  CHECK(crc_field_bits_for_payload(64u) == 33u);

  // The stuff count field is Gray coded with an even parity bit: a single
  // flipped bit breaks the code.
  CHECK(stuff_count_field(0u) == 0x0u);
  CHECK(stuff_count_field(1u) == 0x3u);
  CHECK(stuff_count_field(2u) == 0x6u);
  CHECK(stuff_count_field(3u) == 0x5u);
  CHECK(stuff_count_field(4u) == 0xCu);
  CHECK(stuff_count_field(7u) == 0x9u);
  CHECK(stuff_count_field(8u) == 0x0u);

  CHECK(payload_size(Dlc::d8) == 8u);
  CHECK(payload_size(Dlc::d12) == 12u);
  CHECK(payload_size(Dlc::d64) == 64u);
  CHECK(!is_fd_size(Dlc::d8));
  CHECK(is_fd_size(Dlc::d12));
  CHECK(is_fd_size(Dlc::d64));

  // -------------------------------------------------------------------------
  //  Frame duration: arbitration phase at the nominal rate, data phase at the
  //  fast rate. 64 data bytes, CRC 21, field 33.
  // -------------------------------------------------------------------------
  {
    const auto d64_brs = config.frame_duration_ns(Dlc::d64, true, false);
    CHECK(d64_brs.has_value());
    if (d64_brs.has_value()) {
      CHECK(d64_brs.value() == 327'000u);
    }
    const auto d64 = config.frame_duration_ns(Dlc::d64, false, false);
    CHECK(d64.has_value());
    if (d64.has_value()) {
      CHECK(d64.value() == 1'152'000u);
    }
    const auto d16_brs = config.frame_duration_ns(Dlc::d16, true, false);
    CHECK(d16_brs.has_value());
    if (d16_brs.has_value()) {
      CHECK(d16_brs.value() == 132'500u);
    }
    const auto d16 = config.frame_duration_ns(Dlc::d16, false, false);
    CHECK(d16.has_value());
    if (d16.has_value()) {
      CHECK(d16.value() == 374'000u);
    }
    const auto d8_brs = config.frame_duration_ns(Dlc::d8, true, false);
    CHECK(d8_brs.has_value());
    if (d8_brs.has_value()) {
      CHECK(d8_brs.value() == 100'500u);
    }
    const auto d8 = config.frame_duration_ns(Dlc::d8, false, false);
    CHECK(d8.has_value());
    if (d8.has_value()) {
      CHECK(d8.value() == 246'000u);
    }

    // A 29-bit identifier adds 19 nominal-rate bits: the header is 36 bits
    // instead of 17, and 50 instead of 31 without BRS.
    const auto ext64_brs = config.frame_duration_ns(Dlc::d64, true, true);
    CHECK(ext64_brs.has_value());
    if (ext64_brs.has_value()) {
      CHECK(ext64_brs.value() == 365'000u);
    }
    const auto ext64 = config.frame_duration_ns(Dlc::d64, false, true);
    CHECK(ext64.has_value());
    if (ext64.has_value()) {
      CHECK(ext64.value() == 1'190'000u);
    }

    // A frame cannot ask for a data phase the instance has not enabled.
    FdcanConfig no_brs = config;
    no_brs.brs_enabled = false;
    const auto status = no_brs.frame_duration_ns(Dlc::d64, true, false);
    CHECK(!status.has_value());
    if (!status.has_value()) {
      CHECK(status.error() == FdcanConfigError::brs_not_enabled);
    }
  }

  // -------------------------------------------------------------------------
  //  Register-level encoders: the Tx buffer element words and the filter
  //  element words.
  // -------------------------------------------------------------------------
  {
    Frame frame{};
    frame.id = Id::standard(0x123u);
    frame.dlc = Dlc::d8;
    const auto words = tx_element_words(frame, 0xAAu);
    CHECK(words[0] == 0x048C'0000u);
    CHECK(words[1] == 0xAA88'0000u);
  }
  {
    Frame frame{};
    frame.id = Id::extended(0x1ABCDEu);
    frame.dlc = Dlc::d64;
    frame.fd = true;
    frame.brs = true;
    const auto words = tx_element_words(frame, 0xAAu);
    CHECK(words[0] == 0x401A'BCDEu);
    CHECK(words[1] == 0xAABF'0000u);
  }

  {
    constexpr auto std_range = StdFilterElement::range(
        static_cast<u16>(0x100u), static_cast<u16>(0x1FFu),
        FilterAction::fifo0);
    CHECK(std_range.encode() == 0x0900'01FFu);
    CHECK(std_range.matches(0x100u));
    CHECK(std_range.matches(0x1FFu));
    CHECK(!std_range.matches(0x200u));

    constexpr auto std_dual = StdFilterElement::dual(
        static_cast<u16>(0x123u), static_cast<u16>(0x456u),
        FilterAction::reject);
    CHECK(std_dual.matches(0x123u));
    CHECK(std_dual.matches(0x456u));
    CHECK(!std_dual.matches(0x124u));

    constexpr auto std_classic = StdFilterElement::classic(
        static_cast<u16>(0x120u), static_cast<u16>(0x7F0u),
        FilterAction::fifo1);
    CHECK(std_classic.matches(0x123u));
    CHECK(!std_classic.matches(0x133u));
  }

  {
    constexpr auto ext_classic = ExtFilterElement::classic(
        0x1ABCDEu, 0x1FFFFFFFu, FilterAction::fifo0);
    CHECK(ext_classic.f0() == 0x201A'BCDEu);
    CHECK(ext_classic.f1() == 0x9FFF'FFFFu);
    CHECK(ext_classic.matches(0x1ABCDEu, 0x1FFFFFFFu));
    CHECK(!ext_classic.matches(0x1ABCDFu, 0x1FFFFFFFu));

    // XIDAM is applied to range filters only. A range with XIDAM sees the
    // masked ID; a range without XIDAM sees the raw ID.
    constexpr auto ext_range = ExtFilterElement::range(
        0x100u, 0x1FFu, FilterAction::fifo0);
    CHECK(!ext_range.matches(0x1ABu, 0x0F0u));
    CHECK(ext_range.matches(0x1ABu, 0x1F0u));
    constexpr auto ext_range_no_xidam = ExtFilterElement::range_no_xidam(
        0x100u, 0x1FFu, FilterAction::fifo0);
    CHECK(ext_range_no_xidam.matches(0x1ABu, 0x0F0u));

    // EFT = 11 is a usable type; EFEC = 000 disables the element.
    CHECK(ext_range_no_xidam.enabled());
    constexpr auto ext_disabled = ExtFilterElement::range_no_xidam(
        0x100u, 0x1FFu, FilterAction::disabled);
    CHECK(!ext_disabled.enabled());
  }

  return embedded::test::finish("test_ch12");
}