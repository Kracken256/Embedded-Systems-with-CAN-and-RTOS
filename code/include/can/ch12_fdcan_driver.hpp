#pragma once
// ---------------------------------------------------------------------------
//  CAN FD / M_CAN controller: configuration, message RAM, acceptance filter,
//  and a host-testable driver model.
//
//  The chapter's invariant is that the CRC contract of an FD frame and the
//  data-phase timing that carries it cannot disagree. The header enforces the
//  contract at three layers:
//
//    - FdcanConfig::validate() refuses a nominal or data timing whose integer
//      arithmetic does not close on the configured kernel clock. A data-phase
//      prescaler copied from the nominal phase fails here, not on the bus.
//    - MessageRam::validate() refuses a partition whose sections overlap or
//      exceed the instance. The start registers hold word addresses; the byte
//      offset is the register value shifted left by two.
//    - FdcanDriver::transmit() refuses a frame whose format bits and data
//      length disagree (a classic-format element cannot carry an FD length,
//      an FD frame cannot be remote), and the CRC helpers return the 17/21-bit
//      contract that the payload length selects.
//
//  The code is header-only, freestanding C++20. All storage is fixed at
//  compile time, and the driver never allocates, throws, or dispatches
//  virtually. Every fallible operation returns embedded::Expected.
//
//  MISRA C++:2023 intent: every narrowing conversion is explicit; scoped
//  enumerations have fixed underlying types; no object is left uninitialized;
//  ring arithmetic stays inside the arrays; named constants replace semantic
//  magic numbers; no parameter is unused.
// ---------------------------------------------------------------------------

#include <array>

#include "can/bit_timing.hpp"
#include "can/frame.hpp"
#include "can/id.hpp"
#include "embedded/expected.hpp"
#include "embedded/types.hpp"

namespace embedded::can {

// ---------------------------------------------------------------------------
//  ISO 11898-1:2015 CRC contract for CAN FD frames.
//
//  A data field of up to 16 bytes is protected by a 17-bit CRC sequence; a
//  longer field by a 21-bit sequence. The CRC field adds a 4-bit stuff count,
//  one CRC delimiter, and the fixed stuff bits: the field starts with a fixed
//  stuff bit and another follows every fourth bit of the stuff count plus CRC
//  sequence, so the count is 1 + floor((4 + crc)/4), six or seven.
// ---------------------------------------------------------------------------

// The CRC sequence length selected by the number of payload bytes.
[[nodiscard]] constexpr u8 crc_bits_for_payload(u8 data_bytes) noexcept {
  return (static_cast<u32>(data_bytes) <= 16u) ? static_cast<u8>(17u)
                                               : static_cast<u8>(21u);
}

// The number of fixed stuff bits in the CRC field.
[[nodiscard]] constexpr u8 fixed_stuff_bits_for_payload(u8 data_bytes) noexcept {
  const u32 crc = static_cast<u32>(crc_bits_for_payload(data_bytes));
  return static_cast<u8>(1u + ((4u + crc) / 4u));
}

// The whole CRC field: stuff count, sequence, delimiter, fixed stuff bits.
[[nodiscard]] constexpr u8 crc_field_bits_for_payload(u8 data_bytes) noexcept {
  return static_cast<u8>(4u + static_cast<u32>(crc_bits_for_payload(data_bytes)) +
                         1u +
                         static_cast<u32>(fixed_stuff_bits_for_payload(data_bytes)));
}

// The 4-bit stuff count field: the number of dynamic stuff bits modulo eight,
// Gray coded, followed by an even parity bit. The even parity is what makes
// the field self-checking: a single flipped bit violates it.
[[nodiscard]] constexpr u8 stuff_count_field(u32 stuff_bits) noexcept {
  const u32 count = stuff_bits % 8u;
  const u32 gray = count ^ (count >> 1u);
  const u32 ones = ((gray >> 2u) & 1u) + ((gray >> 1u) & 1u) + (gray & 1u);
  return static_cast<u8>((gray << 1u) | (ones & 1u));
}

// ---------------------------------------------------------------------------
//  Tx buffer element words, RM0440 §44.3.9: T0 = ESI[31], XTD[30], RTR[29],
//  ID[28:0]; T1 = MM[31:24], EFC[23], FDF[21], BRS[20], DLC[19:16].
//
//  A standard identifier is written to ID[28:18], so the element is
//  homogeneous across the two formats. The DLC field is the four-bit code
//  point, not the payload size: an FD frame with 64 bytes carries code 15.
// ---------------------------------------------------------------------------
[[nodiscard]] constexpr std::array<u32, 2> tx_element_words(
    const Frame& frame, u8 marker) noexcept {
  const u32 id_bits = frame.id.is_extended()
                          ? frame.id.raw()
                          : static_cast<u32>(frame.id.raw() << 18);
  const u32 t0 = (static_cast<u32>(frame.esi) << 31) |
                 (static_cast<u32>(frame.id.is_extended()) << 30) |
                 (static_cast<u32>(frame.rtr) << 29) | id_bits;
  const u32 t1 = (static_cast<u32>(marker) << 24) | (1u << 23) |
                 (static_cast<u32>(frame.fd) << 21) |
                 (static_cast<u32>(frame.brs) << 20) |
                 (static_cast<u32>(dlc_code(frame.dlc)) << 16);
  return std::array<u32, 2>{t0, t1};
}

// ---------------------------------------------------------------------------
//  FdcanConfig — the functional timing of one M_CAN instance plus its mode
//  flags. The nominal timing governs the arbitration phase; the data timing
//  governs everything after a recessive BRS bit.
// ---------------------------------------------------------------------------

enum class FdcanConfigError : u8 {
  invalid_nominal_timing = 0,
  invalid_data_timing = 1,
  clock_mismatch = 2,
  brs_without_fd_enable = 3,
  data_rate_below_nominal = 4,
  brs_data_rate_not_faster = 5,
  brs_not_enabled = 6,
  tdc_offset_out_of_range = 7,
};

struct FdcanConfig {
  BitTiming nominal{};
  BitTiming data{};
  bool fd_enabled{false};   // CCCR.FDOE
  bool brs_enabled{false};  // CCCR.BRSE, requires fd_enabled
  bool tdc_enabled{true};   // DBTP.TDC
  u8 tdco{0};               // TDCR.TDCO, in mtq
  u8 tdcf{0};               // TDCR.TDCF, in mtq

  [[nodiscard]] constexpr Expected<void, FdcanConfigError> validate()
      const noexcept {
    if (!nominal.valid()) {
      return unexpected(FdcanConfigError::invalid_nominal_timing);
    }
    if (brs_enabled && !fd_enabled) {
      return unexpected(FdcanConfigError::brs_without_fd_enable);
    }
    if (tdco > 127u || tdcf > 127u) {
      return unexpected(FdcanConfigError::tdc_offset_out_of_range);
    }
    if (fd_enabled || brs_enabled) {
      if (!data.valid()) {
        return unexpected(FdcanConfigError::invalid_data_timing);
      }
      if (data.clock_hz != nominal.clock_hz) {
        return unexpected(FdcanConfigError::clock_mismatch);
      }
      if (data.bit_rate_hz < nominal.bit_rate_hz) {
        return unexpected(FdcanConfigError::data_rate_below_nominal);
      }
      if (brs_enabled && data.bit_rate_hz == nominal.bit_rate_hz) {
        return unexpected(FdcanConfigError::brs_data_rate_not_faster);
      }
    }
    return Expected<void, FdcanConfigError>{};
  }

  // NBTP encoding: NSJW[31:25], NBRP[24:16], NTSEG1[15:8], NTSEG2[6:0].
  [[nodiscard]] constexpr u32 nbtp() const noexcept {
    return (static_cast<u32>(nominal.sjw - 1u) << 25) |
           (static_cast<u32>(nominal.prescaler - 1u) << 16) |
           (static_cast<u32>(nominal.tseg1 - 1u) << 8) |
           static_cast<u32>(nominal.tseg2 - 1u);
  }

  // DBTP encoding: TDC[23], DBRP[20:16], DTSEG1[12:8], DTSEG2[7:4],
  // DSJW[3:0]. The data prescaler is a separate field: reusing the nominal
  // prescaler here is the classic divide-by-N/4 error the chapter dissects.
  [[nodiscard]] constexpr u32 dbtp() const noexcept {
    const u32 tdc = tdc_enabled ? (1u << 23) : 0u;
    return tdc | (static_cast<u32>(data.prescaler - 1u) << 16) |
           (static_cast<u32>(data.tseg1 - 1u) << 8) |
           (static_cast<u32>(data.tseg2 - 1u) << 4) |
           static_cast<u32>(data.sjw - 1u);
  }

  // TDCR encoding: TDCO[14:8], TDCF[6:0].
  [[nodiscard]] constexpr u32 tdcr() const noexcept {
    return (static_cast<u32>(tdco) << 8) | static_cast<u32>(tdcf);
  }

  // ISO 11898-1:2015 frame duration for an FD frame, dynamic stuffing
  // excluded, rounded down to whole nanoseconds per phase. `brs` selects the
  // fast data phase. With BRS, the nominal phase covers SOF through BRS
  // (17 bits for an 11-bit identifier, 36 for a 29-bit identifier) and the
  // footer covers the ACK field, the ACK delimiter, and EOF (9 bits); the
  // data phase covers ESI, the DLC, the payload, and the whole CRC field.
  // Without BRS, the whole frame runs at the nominal rate.
  [[nodiscard]] constexpr Expected<u32, FdcanConfigError> frame_duration_ns(
      Dlc dlc, bool brs, bool extended) const noexcept {
    const auto status = validate();
    if (!status.has_value()) {
      return unexpected(status.error());
    }
    if (brs && !brs_enabled) {
      return unexpected(FdcanConfigError::brs_not_enabled);
    }
    const u32 payload = static_cast<u32>(payload_size(dlc));
    const u32 crc_field = static_cast<u32>(crc_field_bits_for_payload(
        static_cast<u8>(payload)));
    const u64 data_bits = 5ull + 8ull * static_cast<u64>(payload) +
                          static_cast<u64>(crc_field);
    constexpr u64 kNanosecondsPerSecond = 1'000'000'000ull;
    u64 total_ns = 0ull;
    if (brs) {
      const u64 nominal_bits = extended ? 45ull : 26ull;
      total_ns = nominal_bits * kNanosecondsPerSecond /
                     static_cast<u64>(nominal.bit_rate_hz) +
                 data_bits * kNanosecondsPerSecond /
                     static_cast<u64>(data.bit_rate_hz);
    } else {
      const u64 header_bits = extended ? 50ull : 31ull;
      const u64 total_bits = header_bits + 8ull * static_cast<u64>(payload) +
                             static_cast<u64>(crc_field);
      total_ns = total_bits * kNanosecondsPerSecond /
                 static_cast<u64>(nominal.bit_rate_hz);
    }
    return static_cast<u32>(total_ns);
  }
};

// ---------------------------------------------------------------------------
//  MessageRam — the partition of one M_CAN message RAM instance.
//
//  Six sections appear in this order: standard filter list, extended filter
//  list, Rx FIFO 0, Rx FIFO 1, Tx event FIFO, Tx buffers. Element footprints
//  are fixed by the IP: a standard filter element is one 32-bit word, an
//  extended filter element two words, an Rx or Tx element eighteen words, and
//  a Tx event two words. The STM32G4 instance is 848 bytes (212 words) at
//  0x4000_A400 with the reset partition locked in Appendix B.
//
//  The start registers of the generic M_CAN hold word addresses; the CPU byte
//  offset is the register value shifted left by two. On the STM32G4 the
//  partition is fixed by hardware, so this header models the general mapping
//  and the driver validates the fixed layout against it.
// ---------------------------------------------------------------------------

enum class MessageRamError : u8 {
  misaligned_start = 0,
  section_overlap = 1,
  out_of_capacity = 2,
};

class MessageRam {
 public:
  static constexpr u32 kWordBytes = 4;
  static constexpr u32 kSizeBytes = 848;  // one STM32G4 FDCAN instance
  static constexpr usize kSectionCount = 6;

  static constexpr u32 kStdFilterWords = 1;
  static constexpr u32 kExtFilterWords = 2;
  static constexpr u32 kRxElementWords = 18;
  static constexpr u32 kTxElementWords = 18;
  static constexpr u32 kTxEventWords = 2;

  enum class Section : u8 {
    std_filters = 0,
    ext_filters = 1,
    rx_fifo0 = 2,
    rx_fifo1 = 3,
    tx_events = 4,
    tx_buffers = 5,
  };

  // Element counts of a partition. The defaults are the STM32G4 reset values:
  // 28 standard filters, 8 extended filters, 3 + 3 Rx elements, 3 Tx events,
  // 3 Tx buffers.
  struct Counts {
    u32 std_filters{28};
    u32 ext_filters{8};
    u32 rx_fifo0{3};
    u32 rx_fifo1{3};
    u32 tx_events{3};
    u32 tx_buffers{3};
  };

  // Byte offsets of the six section starts. The defaults are the STM32G4
  // reset partition: 0x000, 0x070, 0x0B0, 0x188, 0x260, 0x278, ending at
  // 0x350.
  struct Layout {
    u32 std_filter_start{0x000u};
    u32 ext_filter_start{0x070u};
    u32 rx0_start{0x0B0u};
    u32 rx1_start{0x188u};
    u32 tx_event_start{0x260u};
    u32 tx_buffer_start{0x278u};
    u32 size_bytes{kSizeBytes};
  };

  [[nodiscard]] static constexpr Layout stm32g4_default() noexcept {
    return Layout{};
  }

  [[nodiscard]] static constexpr Section section_of(usize index) noexcept {
    return static_cast<Section>(static_cast<u8>(index));
  }

  // Bytes occupied by one element of the section.
  [[nodiscard]] static constexpr u32 element_bytes(Section section) noexcept {
    switch (section) {
      case Section::std_filters:
        return kStdFilterWords * kWordBytes;
      case Section::ext_filters:
        return kExtFilterWords * kWordBytes;
      case Section::rx_fifo0:
      case Section::rx_fifo1:
        return kRxElementWords * kWordBytes;
      case Section::tx_events:
        return kTxEventWords * kWordBytes;
      case Section::tx_buffers:
        return kTxElementWords * kWordBytes;
    }
    return 0u;
  }

  // A start register holds a word address; the byte offset is the value
  // shifted left by two. Both directions are exact because every section
  // start is four-byte aligned.
  [[nodiscard]] static constexpr u32 to_word_address(u32 byte_offset) noexcept {
    return byte_offset / kWordBytes;
  }

  [[nodiscard]] static constexpr u32 byte_offset_of_word(
      u32 word_address) noexcept {
    return word_address * kWordBytes;
  }

  // Verify that the six sections fit the instance, are word aligned, and are
  // declared in order without overlap. A section may be empty; the gap
  // between sections is unconstrained.
  [[nodiscard]] static constexpr Expected<void, MessageRamError> validate(
      const Layout& layout, const Counts& counts) noexcept {
    const std::array<u32, kSectionCount> starts{
        layout.std_filter_start, layout.ext_filter_start, layout.rx0_start,
        layout.rx1_start,        layout.tx_event_start,  layout.tx_buffer_start};
    const std::array<u32, kSectionCount> elements{
        counts.std_filters, counts.ext_filters, counts.rx_fifo0,
        counts.rx_fifo1,    counts.tx_events,   counts.tx_buffers};
    u64 previous_end = 0u;
    for (usize i = 0; i < kSectionCount; ++i) {
      const u32 start = starts[i];
      if (start % kWordBytes != 0u) {
        return unexpected(MessageRamError::misaligned_start);
      }
      if (static_cast<u64>(start) < previous_end) {
        return unexpected(MessageRamError::section_overlap);
      }
      const u64 length = static_cast<u64>(elements[i]) *
                         static_cast<u64>(element_bytes(section_of(i)));
      const u64 end = static_cast<u64>(start) + length;
      if (end > static_cast<u64>(layout.size_bytes)) {
        return unexpected(MessageRamError::out_of_capacity);
      }
      previous_end = end;
    }
    return Expected<void, MessageRamError>{};
  }
};

// ---------------------------------------------------------------------------
//  Acceptance filtering.
//
//  Filter types follow SFT: 00 range, 01 dual ID, 10 classic (ID and mask),
//  11 disabled. Extended filters follow EFT: 00 range with XIDAM, 01 dual ID,
//  10 classic, 11 range without XIDAM; an extended element is disabled by
//  EFEC = 000 or 111, not by its type. Actions follow SFEC/EFEC: 001 Rx FIFO
//  0, 010 Rx FIFO 1, 011 reject, 100-110 set priority.
//
//  The scan is deterministic: elements are evaluated in ascending index
//  order and the scan stops at the first matching enabled element. The list
//  order is therefore decisive when two elements overlap; if no element
//  matches, the non-matching policy decides.
// ---------------------------------------------------------------------------

enum class FilterType : u8 {
  range = 0,
  dual_id = 1,
  classic = 2,
  disabled = 3,
};

enum class ExtFilterType : u8 {
  range = 0,          // EFT = 00: range with XIDAM
  dual_id = 1,        // EFT = 01
  classic = 2,        // EFT = 10
  range_no_xidam = 3, // EFT = 11: range without XIDAM
};

enum class FilterAction : u8 {
  disabled = 0,
  fifo0 = 1,
  fifo1 = 2,
  reject = 3,
  priority_only = 4,
  priority_fifo0 = 5,
  priority_fifo1 = 6,
};

enum class FilterDecision : u8 {
  fifo0 = 0,
  fifo1 = 1,
  reject = 2,
};

enum class FilterError : u8 {
  index_out_of_range = 0,
};

// Decode a two-bit SFT field. SFT = 11 disables the standard element.
[[nodiscard]] constexpr FilterType filter_type_from_code(u8 code) noexcept {
  switch (code) {
    case 0u:
      return FilterType::range;
    case 1u:
      return FilterType::dual_id;
    case 2u:
      return FilterType::classic;
    default:
      return FilterType::disabled;
  }
}

// Decode a two-bit EFT field. All four codes are usable types; disabling is
// the task of EFEC = 000/111.
[[nodiscard]] constexpr ExtFilterType ext_filter_type_from_code(
    u8 code) noexcept {
  switch (code) {
    case 0u:
      return ExtFilterType::range;
    case 1u:
      return ExtFilterType::dual_id;
    case 2u:
      return ExtFilterType::classic;
    default:
      return ExtFilterType::range_no_xidam;
  }
}

[[nodiscard]] constexpr FilterAction filter_action_from_code(u8 code) noexcept {
  switch (code) {
    case 1u:
      return FilterAction::fifo0;
    case 2u:
      return FilterAction::fifo1;
    case 3u:
      return FilterAction::reject;
    case 4u:
      return FilterAction::priority_only;
    case 5u:
      return FilterAction::priority_fifo0;
    case 6u:
      return FilterAction::priority_fifo1;
    default:
      return FilterAction::disabled;
  }
}

[[nodiscard]] constexpr bool is_priority(FilterAction action) noexcept {
  return action == FilterAction::priority_only ||
         action == FilterAction::priority_fifo0 ||
         action == FilterAction::priority_fifo1;
}

[[nodiscard]] constexpr FilterDecision decision_of(FilterAction action) noexcept {
  switch (action) {
    case FilterAction::fifo0:
    case FilterAction::priority_fifo0:
      return FilterDecision::fifo0;
    case FilterAction::fifo1:
    case FilterAction::priority_fifo1:
      return FilterDecision::fifo1;
    default:
      return FilterDecision::reject;
  }
}

struct StdFilterElement {
  FilterType type{FilterType::disabled};
  FilterAction action{FilterAction::disabled};
  u16 id1{0};
  u16 id2{0};

  [[nodiscard]] constexpr bool enabled() const noexcept {
    return type != FilterType::disabled && action != FilterAction::disabled;
  }

  // S0 word: SFT[31:30], SFEC[29:27], SFID1[26:16], SFID2[10:0]. The
  // identifier fields are independent of the type; the type field carries
  // the meaning of SFID2 (upper bound, second ID, or mask).
  [[nodiscard]] constexpr u32 encode() const noexcept {
    return (static_cast<u32>(type) << 30) |
           (static_cast<u32>(action) << 27) |
           (static_cast<u32>(id1) << 16) | static_cast<u32>(id2);
  }

  [[nodiscard]] constexpr bool matches(u32 raw) const noexcept {
    const u32 first = static_cast<u32>(id1);
    const u32 second = static_cast<u32>(id2);
    switch (type) {
      case FilterType::range:
        return raw >= first && raw <= second;
      case FilterType::dual_id:
        return raw == first || raw == second;
      case FilterType::classic:
        return (raw & second) == (first & second);
      case FilterType::disabled:
        return false;
    }
    return false;
  }

  [[nodiscard]] static constexpr StdFilterElement range(
      u16 first, u16 second, FilterAction action) noexcept {
    return StdFilterElement{FilterType::range, action, first, second};
  }

  [[nodiscard]] static constexpr StdFilterElement dual(u16 first, u16 second,
                                                       FilterAction action) noexcept {
    return StdFilterElement{FilterType::dual_id, action, first, second};
  }

  [[nodiscard]] static constexpr StdFilterElement classic(
      u16 id, u16 mask, FilterAction action) noexcept {
    return StdFilterElement{FilterType::classic, action, id, mask};
  }
};

struct ExtFilterElement {
  ExtFilterType type{ExtFilterType::range_no_xidam};
  FilterAction action{FilterAction::disabled};
  u32 id1{0};
  u32 id2{0};

  // An extended element is disabled by its action field only: EFT = 11 is a
  // usable type (range without XIDAM), not the disabled code.
  [[nodiscard]] constexpr bool enabled() const noexcept {
    return action != FilterAction::disabled;
  }

  // F0 word: EFEC[31:29], EFID1[28:0].
  [[nodiscard]] constexpr u32 f0() const noexcept {
    return (static_cast<u32>(action) << 29) | (id1 & 0x1FFF'FFFFu);
  }

  // F1 word: EFT[31:30], EFID2[28:0].
  [[nodiscard]] constexpr u32 f1() const noexcept {
    return (static_cast<u32>(type) << 30) | (id2 & 0x1FFF'FFFFu);
  }

  [[nodiscard]] constexpr bool matches(u32 raw, u32 xidam) const noexcept {
    switch (type) {
      case ExtFilterType::range: {
        const u32 masked = raw & (xidam & 0x1FFF'FFFFu);
        return masked >= id1 && masked <= id2;
      }
      case ExtFilterType::range_no_xidam:
        return raw >= id1 && raw <= id2;
      case ExtFilterType::dual_id:
        return raw == id1 || raw == id2;
      case ExtFilterType::classic:
        return (raw & id2) == (id1 & id2);
    }
    return false;
  }

  [[nodiscard]] static constexpr ExtFilterElement range(
      u32 first, u32 second, FilterAction action) noexcept {
    return ExtFilterElement{ExtFilterType::range, action, first, second};
  }

  [[nodiscard]] static constexpr ExtFilterElement range_no_xidam(
      u32 first, u32 second, FilterAction action) noexcept {
    return ExtFilterElement{ExtFilterType::range_no_xidam, action, first,
                            second};
  }

  [[nodiscard]] static constexpr ExtFilterElement dual(u32 first, u32 second,
                                                       FilterAction action) noexcept {
    return ExtFilterElement{ExtFilterType::dual_id, action, first, second};
  }

  [[nodiscard]] static constexpr ExtFilterElement classic(
      u32 id, u32 mask, FilterAction action) noexcept {
    return ExtFilterElement{ExtFilterType::classic, action, id, mask};
  }
};

class AcceptanceFilter {
 public:
  static constexpr usize kStdCapacity = 28;
  static constexpr usize kExtCapacity = 8;

  struct Match {
    bool matched{false};
    u8 index{0};
    FilterDecision decision{FilterDecision::reject};
  };

  [[nodiscard]] constexpr Expected<void, FilterError> set_std(
      usize index, const StdFilterElement& element) noexcept {
    if (index >= kStdCapacity) {
      return unexpected(FilterError::index_out_of_range);
    }
    std_[index] = element;
    return Expected<void, FilterError>{};
  }

  [[nodiscard]] constexpr Expected<void, FilterError> set_ext(
      usize index, const ExtFilterElement& element) noexcept {
    if (index >= kExtCapacity) {
      return unexpected(FilterError::index_out_of_range);
    }
    ext_[index] = element;
    return Expected<void, FilterError>{};
  }

  constexpr void set_xidam(u32 mask) noexcept { xidam_ = mask & 0x1FFF'FFFFu; }

  constexpr void set_non_matching(FilterDecision decision) noexcept {
    non_matching_ = decision;
  }

  [[nodiscard]] constexpr Match match(const Id& id) const noexcept {
    if (!id.valid()) {
      return Match{false, 0u, non_matching_};
    }
    if (id.is_extended()) {
      for (usize i = 0; i < kExtCapacity; ++i) {
        const ExtFilterElement& element = ext_[i];
        if (!element.enabled() || !element.matches(id.raw(), xidam_)) {
          continue;
        }
        // The scan stops at the first matching enabled element; the filter
        // list order is decisive when two elements overlap.
        return Match{true, static_cast<u8>(i), decision_of(element.action)};
      }
    } else {
      for (usize i = 0; i < kStdCapacity; ++i) {
        const StdFilterElement& element = std_[i];
        if (!element.enabled() || !element.matches(id.raw())) {
          continue;
        }
        return Match{true, static_cast<u8>(i), decision_of(element.action)};
      }
    }
    return Match{false, 0u, non_matching_};
  }

 private:
  std::array<StdFilterElement, kStdCapacity> std_{};
  std::array<ExtFilterElement, kExtCapacity> ext_{};
  u32 xidam_{0x1FFF'FFFFu};
  FilterDecision non_matching_{FilterDecision::reject};
};

// ---------------------------------------------------------------------------
//  FdcanDriver — the host-testable model of one M_CAN instance over its
//  register-backed message RAM.
//
//  The model covers the parts of the acceptance and transmit paths a host
//  test can observe: configuration validation, filter installation, enqueue
//  into the three Tx buffers, arbitration (numerically lowest identifier
//  first, insertion order on ties), Tx event confirmation, and the two Rx
//  FIFOs. It deliberately omits the bus itself; `push_rx` is the bus.
// ---------------------------------------------------------------------------

enum class TxError : u8 {
  not_configured = 0,
  invalid_identifier = 1,
  fd_remote_frame = 2,
  fd_length_in_classic_frame = 3,
  fd_not_enabled = 4,
  brs_not_enabled = 5,
  queue_full = 6,
  queue_empty = 7,
};

enum class RxError : u8 {
  fifo_empty = 0,
  fifo_full = 1,
};

struct TxEvent {
  Id id{};
  Dlc dlc{Dlc::d0};
  bool fd{false};
  bool brs{false};
  bool esi{false};
};

class FdcanDriver {
 public:
  static constexpr usize kTxBufferCapacity = 3;
  static constexpr usize kTxEventCapacity = 3;
  static constexpr usize kRxFifo0Capacity = 3;
  static constexpr usize kRxFifo1Capacity = 3;

  static constexpr MessageRam::Counts kCounts{28u, 8u, 3u, 3u, 3u, 3u};

  static_assert(kCounts.std_filters ==
                    static_cast<u32>(AcceptanceFilter::kStdCapacity),
                "standard filter partition and filter list must agree");
  static_assert(kCounts.ext_filters ==
                    static_cast<u32>(AcceptanceFilter::kExtCapacity),
                "extended filter partition and filter list must agree");
  static_assert(kCounts.rx_fifo0 == static_cast<u32>(kRxFifo0Capacity),
                "Rx FIFO 0 partition and FIFO must agree");
  static_assert(kCounts.rx_fifo1 == static_cast<u32>(kRxFifo1Capacity),
                "Rx FIFO 1 partition and FIFO must agree");
  static_assert(kCounts.tx_buffers == static_cast<u32>(kTxBufferCapacity),
                "Tx buffer partition and queue must agree");
  static_assert(kCounts.tx_events == static_cast<u32>(kTxEventCapacity),
                "Tx event partition and FIFO must agree");

  // Model of the init sequence: a configuration that does not validate is
  // rejected and the driver stays unconfigured.
  [[nodiscard]] constexpr Expected<void, FdcanConfigError> configure(
      const FdcanConfig& config) noexcept {
    const auto status = config.validate();
    if (!status.has_value()) {
      return status;
    }
    config_ = config;
    configured_ = true;
    return Expected<void, FdcanConfigError>{};
  }

  // Validate and install a message-RAM partition against the fixed counts of
  // this instance.
  [[nodiscard]] constexpr Expected<void, MessageRamError> set_layout(
      const MessageRam::Layout& layout) noexcept {
    const auto status = MessageRam::validate(layout, kCounts);
    if (!status.has_value()) {
      return status;
    }
    layout_ = layout;
    return Expected<void, MessageRamError>{};
  }

  [[nodiscard]] constexpr Expected<void, FilterError> set_std_filter(
      usize index, const StdFilterElement& element) noexcept {
    return filter_.set_std(index, element);
  }

  [[nodiscard]] constexpr Expected<void, FilterError> set_ext_filter(
      usize index, const ExtFilterElement& element) noexcept {
    return filter_.set_ext(index, element);
  }

  constexpr void set_xidam(u32 mask) noexcept { filter_.set_xidam(mask); }

  constexpr void set_non_matching_policy(FilterDecision decision) noexcept {
    filter_.set_non_matching(decision);
  }

  [[nodiscard]] constexpr const FdcanConfig& config() const noexcept {
    return config_;
  }

  [[nodiscard]] constexpr const MessageRam::Layout& layout() const noexcept {
    return layout_;
  }

  // Enqueue one frame into the first free Tx buffer. The format checks are
  // the CRC contract made executable: an FD length requires the FD format,
  // because only the FD format has a CRC sequence that covers more than
  // eight bytes; an FD frame is never a remote frame; BRS requires both the
  // FD enable and the per-instance switch enable.
  [[nodiscard]] constexpr Expected<void, TxError> transmit(
      const Frame& frame) noexcept {
    if (!configured_) {
      return unexpected(TxError::not_configured);
    }
    if (!frame.id.valid()) {
      return unexpected(TxError::invalid_identifier);
    }
    if (frame.fd && frame.rtr) {
      return unexpected(TxError::fd_remote_frame);
    }
    if (!frame.fd && is_fd_size(frame.dlc)) {
      return unexpected(TxError::fd_length_in_classic_frame);
    }
    if (frame.fd && !config_.fd_enabled) {
      return unexpected(TxError::fd_not_enabled);
    }
    if (frame.brs && !config_.brs_enabled) {
      return unexpected(TxError::brs_not_enabled);
    }
    if (tx_count_ >= kTxBufferCapacity) {
      return unexpected(TxError::queue_full);
    }
    tx_[tx_count_] = TxSlot{frame, tx_sequence_};
    ++tx_sequence_;
    ++tx_count_;
    return Expected<void, TxError>{};
  }

  [[nodiscard]] constexpr usize pending_tx() const noexcept { return tx_count_; }

  // Model of the transmit arbiter: the pending frame with the numerically
  // lowest identifier is transferred first; equal identifiers keep insertion
  // order. A transfer appends one Tx event.
  [[nodiscard]] constexpr Expected<Frame, TxError> next_transmit() noexcept {
    if (tx_count_ == 0u) {
      return unexpected(TxError::queue_empty);
    }
    usize winner = 0;
    for (usize i = 1; i < tx_count_; ++i) {
      const u32 candidate_id = tx_[i].frame.id.raw();
      const u32 winner_id = tx_[winner].frame.id.raw();
      if (candidate_id < winner_id ||
          (candidate_id == winner_id &&
           tx_[i].sequence < tx_[winner].sequence)) {
        winner = i;
      }
    }
    const Frame frame = tx_[winner].frame;
    // Close the hole so that the remaining pending order is preserved.
    for (usize hole = winner; hole + 1u < tx_count_; ++hole) {
      tx_[hole] = tx_[hole + 1u];
    }
    --tx_count_;
    record_tx_event(frame);
    return frame;
  }

  [[nodiscard]] constexpr usize pending_tx_events() const noexcept {
    return tx_events_count_;
  }

  // Pop the oldest Tx event. The event FIFO outlives the buffer slot it
  // reports, exactly like the hardware FIFO.
  [[nodiscard]] constexpr Expected<TxEvent, TxError> pop_tx_event() noexcept {
    if (tx_events_count_ == 0u) {
      return unexpected(TxError::queue_empty);
    }
    const TxEvent event = tx_events_[tx_events_head_];
    tx_events_head_ = (tx_events_head_ + 1u) % kTxEventCapacity;
    --tx_events_count_;
    return event;
  }

  // Model of the Rx path: the frame passes acceptance filtering and lands in
  // the FIFO the filter selected, or is rejected. A full FIFO reports
  // overflow instead of silently dropping the frame.
  [[nodiscard]] constexpr Expected<FilterDecision, RxError> push_rx(
      const Frame& frame) noexcept {
    const FilterDecision decision = filter_.match(frame.id).decision;
    switch (decision) {
      case FilterDecision::fifo0:
        if (rx0_count_ >= kRxFifo0Capacity) {
          return unexpected(RxError::fifo_full);
        }
        rx0_[slot_of(rx0_head_, rx0_count_, kRxFifo0Capacity)] = frame;
        ++rx0_count_;
        return decision;
      case FilterDecision::fifo1:
        if (rx1_count_ >= kRxFifo1Capacity) {
          return unexpected(RxError::fifo_full);
        }
        rx1_[slot_of(rx1_head_, rx1_count_, kRxFifo1Capacity)] = frame;
        ++rx1_count_;
        return decision;
      case FilterDecision::reject:
        return decision;
    }
    return decision;
  }

  [[nodiscard]] constexpr usize pending_rx0() const noexcept { return rx0_count_; }
  [[nodiscard]] constexpr usize pending_rx1() const noexcept { return rx1_count_; }

  [[nodiscard]] constexpr Expected<Frame, RxError> pop_rx0() noexcept {
    return pop(rx0_, rx0_head_, rx0_count_);
  }

  [[nodiscard]] constexpr Expected<Frame, RxError> pop_rx1() noexcept {
    return pop(rx1_, rx1_head_, rx1_count_);
  }

 private:
  struct TxSlot {
    Frame frame{};
    u32 sequence{0};
  };

  [[nodiscard]] static constexpr usize slot_of(usize head, usize offset,
                                               usize capacity) noexcept {
    return (head + offset) % capacity;
  }

  constexpr void record_tx_event(const Frame& frame) noexcept {
    if (tx_events_count_ == kTxEventCapacity) {
      // The event FIFO never blocks the protocol engine: the oldest entry is
      // overwritten by the newest.
      tx_events_head_ = (tx_events_head_ + 1u) % kTxEventCapacity;
      --tx_events_count_;
    }
    tx_events_[(tx_events_head_ + tx_events_count_) % kTxEventCapacity] =
        TxEvent{frame.id, frame.dlc, frame.fd, frame.brs, frame.esi};
    ++tx_events_count_;
  }

  template <usize Capacity>
  [[nodiscard]] static constexpr Expected<Frame, RxError> pop(
      std::array<Frame, Capacity>& fifo, usize& head, usize& count) noexcept {
    if (count == 0u) {
      return unexpected(RxError::fifo_empty);
    }
    const Frame frame = fifo[head];
    head = (head + 1u) % Capacity;
    --count;
    return frame;
  }

  FdcanConfig config_{};
  bool configured_{false};
  MessageRam::Layout layout_{};
  AcceptanceFilter filter_{};
  std::array<TxSlot, kTxBufferCapacity> tx_{};
  u32 tx_sequence_{0};
  usize tx_count_{0};
  std::array<TxEvent, kTxEventCapacity> tx_events_{};
  usize tx_events_head_{0};
  usize tx_events_count_{0};
  std::array<Frame, kRxFifo0Capacity> rx0_{};
  usize rx0_head_{0};
  usize rx0_count_{0};
  std::array<Frame, kRxFifo1Capacity> rx1_{};
  usize rx1_head_{0};
  usize rx1_count_{0};
};

}  // namespace embedded::can
