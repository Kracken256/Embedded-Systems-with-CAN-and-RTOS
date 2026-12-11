#pragma once
// ---------------------------------------------------------------------------
//  SPI, QSPI, and the full-duplex DMA master.
//
//  The header owns three invariants:
//
//    1. `SpiTiming` derives the round-trip setup and hold margins at the
//       slave and the maximum clock frequency that keeps both positive. All
//       arithmetic is integer picoseconds; there is no floating point.
//    2. `SpiMasterDma<N>` is the full-duplex DMA master: one bit in and one
//       bit out per clock, with a fixed-capacity TX/RX descriptor ring and an
//       explicit ownership bit per descriptor. The state machine is stored,
//       not inferred, and `service()` advances one descriptor pair.
//    3. `QspiMap` describes a memory-mapped XIP window: the instruction,
//       address, dummy, and data phase lengths, and whether a burst of a
//       given size fits the window.
//
//  MISRA C++:2023 intent: explicit-width types, no dynamic storage, no
//  exception, no RTTI, no virtual dispatch, no magic number without a name.
//  Namespaces are locked in SPEC.md section 16.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "serial/serial_types.hpp"

namespace embedded::hal::serial {

// The reason a SPI or QSPI request could not be produced. The enumerators are
// ordered by the stage that rejected the request, not by severity:
// configuration, then the two timing windows, then the DMA ring.
enum class SpiError : u8 {
  none = 0,
  setup_violation = 1,
  hold_violation = 2,
  mode_invalid = 3,
  ring_full = 4,
  alignment = 5,
};

// The arithmetic runs in integer picoseconds because a 80 MHz half period is
// 6250 ps, which no integer-nanosecond type can hold. The reported margins
// are floored to nanoseconds at the API boundary.
inline constexpr u32 kSpiMaxClockHz = 200'000'000u;
inline constexpr u64 kSpiPicosecondsPerSecond = 1'000'000'000'000ull;
inline constexpr u32 kSpiAlignmentBytes = 4u;
inline constexpr u8 kSpiModeMax = 3u;

// ---------------------------------------------------------------------------
//  Round-trip timing.
//
//  A mode-0 transfer samples on the leading rising edge; a mode-3 transfer
//  samples on the trailing rising edge. In both cases the master launches the
//  next bit on the opposite edge, so the steady-state room between a launch
//  and a sample is half a clock period. The setup margin is what remains of
//  that half period after the master output delay, the PCB trace, the slave's
//  setup requirement, the clock jitter, and the temperature derating. The hold
//  margin is the same difference with the slave's hold requirement.
// ---------------------------------------------------------------------------
struct SpiTiming {
  u32 clock_hz{0};
  u8 mode{0};
  u32 slave_setup_ns{0};
  u32 slave_hold_ns{0};
  u32 master_out_ns{0};
  u32 trace_ns{0};
  u32 jitter_ns{0};
  u32 temperature_ns{0};

  [[nodiscard]] constexpr bool mode_valid() const noexcept {
    return mode <= kSpiModeMax;
  }

  // One clock period in picoseconds, floored to the integer grid.
  [[nodiscard]] constexpr u64 period_ps() const noexcept {
    if (clock_hz == 0u) {
      return 0ull;
    }
    return kSpiPicosecondsPerSecond / static_cast<u64>(clock_hz);
  }

  [[nodiscard]] constexpr u64 half_period_ps() const noexcept {
    return period_ps() / 2ull;
  }

  // Clock jitter and temperature derating are shared by both windows: the
  // sample edge can arrive early and the launch edge can move late.
  [[nodiscard]] constexpr u64 derating_ps() const noexcept {
    return (static_cast<u64>(jitter_ns) +
            static_cast<u64>(temperature_ns)) * 1000ull;
  }

  [[nodiscard]] constexpr u64 setup_budget_ps() const noexcept {
    const auto delays = static_cast<u64>(master_out_ns) +
                        static_cast<u64>(trace_ns) +
                        static_cast<u64>(slave_setup_ns);
    return delays * 1000ull + derating_ps();
  }

  [[nodiscard]] constexpr u64 hold_budget_ps() const noexcept {
    const auto delays = static_cast<u64>(master_out_ns) +
                        static_cast<u64>(trace_ns) +
                        static_cast<u64>(slave_hold_ns);
    return delays * 1000ull + derating_ps();
  }

  // The margin is positive when the half period still holds the whole budget.
  // A zero margin is legal: the slave samples exactly at the edge of its
  // window. The next nanosecond is not.
  [[nodiscard]] constexpr Expected<u32, SpiError> setup_margin_ns() const noexcept {
    if (clock_hz == 0u || !mode_valid()) {
      return unexpected(SpiError::mode_invalid);
    }
    const auto budget = setup_budget_ps();
    const auto half = half_period_ps();
    if (half < budget) {
      return unexpected(SpiError::setup_violation);
    }
    return static_cast<u32>((half - budget) / 1000ull);
  }

  [[nodiscard]] constexpr Expected<u32, SpiError> hold_margin_ns() const noexcept {
    if (clock_hz == 0u || !mode_valid()) {
      return unexpected(SpiError::mode_invalid);
    }
    const auto budget = hold_budget_ps();
    const auto half = half_period_ps();
    if (half < budget) {
      return unexpected(SpiError::hold_violation);
    }
    return static_cast<u32>((half - budget) / 1000ull);
  }

  // The largest clock at which both margins stay non-negative. The binding
  // window is the larger of the two budgets; the factor two converts the
  // half-period budget back to a full period.
  [[nodiscard]] constexpr Expected<u32, SpiError> max_clock_hz() const noexcept {
    if (!mode_valid()) {
      return unexpected(SpiError::mode_invalid);
    }
    auto budget = setup_budget_ps();
    const auto hold = hold_budget_ps();
    if (hold > budget) {
      budget = hold;
    }
    if (budget == 0ull) {
      return kSpiMaxClockHz;
    }
    const auto hz = kSpiPicosecondsPerSecond / (2ull * budget);
    if (hz == 0ull) {
      return unexpected(SpiError::setup_violation);
    }
    if (hz > static_cast<u64>(kSpiMaxClockHz)) {
      return kSpiMaxClockHz;
    }
    return static_cast<u32>(hz);
  }
};

// ---------------------------------------------------------------------------
//  QSPI memory-mapped window.
//
//  A QSPI flash is addressed by a command that is partly serial and partly
//  four-lane: the instruction shifts on one line, the 24-bit address on four
//  lines (six clocks), the dummy cycles give the flash time to turn the bus
//  around, and the data phase is four bits per clock. Once the command has
//  been accepted, the window is read like memory.
// ---------------------------------------------------------------------------
struct QspiMap {
  u32 window_bytes{0};
  u8 instruction_bytes{1};
  u8 address_bytes{3};
  u8 dummy_cycles{0};
  u8 lanes{4};
  u8 mode{3};

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (mode > kSpiModeMax) {
      return false;
    }
    if (instruction_bytes != 1u && instruction_bytes != 2u) {
      return false;
    }
    if (address_bytes != 3u && address_bytes != 4u) {
      return false;
    }
    if (dummy_cycles > 32u) {
      return false;
    }
    if (lanes != 1u && lanes != 2u && lanes != 4u) {
      return false;
    }
    if (window_bytes == 0u || window_bytes % kSpiAlignmentBytes != 0u) {
      return false;
    }
    return true;
  }

  // Clock cycles spent shifting the command phases.
  [[nodiscard]] constexpr u32 instruction_clocks() const noexcept {
    return static_cast<u32>(instruction_bytes) * 8u;
  }

  [[nodiscard]] constexpr u32 address_clocks() const noexcept {
    const auto bits = static_cast<u32>(address_bytes) * 8u;
    return bits / static_cast<u32>(lanes);
  }

  [[nodiscard]] constexpr u32 dummy_clocks() const noexcept {
    return static_cast<u32>(dummy_cycles);
  }

  [[nodiscard]] constexpr u32 overhead_clocks() const noexcept {
    return instruction_clocks() + address_clocks() + dummy_clocks();
  }

  // The window accepts 32-bit-aligned bursts only. A burst of `bytes` fits
  // when it is a non-zero multiple of four and no larger than the window.
  [[nodiscard]] constexpr bool fits(u32 bytes) const noexcept {
    if (!valid()) {
      return false;
    }
    if (bytes == 0u || bytes % kSpiAlignmentBytes != 0u) {
      return false;
    }
    return bytes <= window_bytes;
  }
};

// ---------------------------------------------------------------------------
//  Full-duplex DMA descriptor.
//
//  A descriptor owns one buffer. `owned_by_dma` is the ownership bit: the
//  producer sets it when the descriptor is handed to the ring, and the ring
//  clears it when the transfer has completed. The payload is never copied
//  between the CPU and the DMA; only the ownership bit moves.
// ---------------------------------------------------------------------------
struct SpiDescriptor {
  u32 address{0};
  u32 length{0};
  bool owned_by_dma{false};
  bool last{false};

  [[nodiscard]] constexpr bool aligned() const noexcept {
    if (length == 0u) {
      return false;
    }
    if (address % kSpiAlignmentBytes != 0u) {
      return false;
    }
    return length % kSpiAlignmentBytes == 0u;
  }
};

// The stored state of the DMA master. `fault` is a terminal state: a service
// call found a TX descriptor without a matching RX descriptor, and the ring
// must be reset by firmware.
enum class SpiDmaState : u8 {
  idle = 0,
  active = 1,
  fault = 2,
};

// Ring capacity from the transfer size and the worst-case service interval.
// The first term is the number of descriptors the transfer needs if the CPU
// never refills; the second is the number the DMA consumes while the CPU is
// away, plus one so the producer always finds a free slot when it wakes.
[[nodiscard]] constexpr u32 spi_dma_ring_capacity(
    u32 transfer_bytes, u32 bytes_per_descriptor,
    u32 service_interval_ns, u32 descriptor_time_ns) noexcept {
  if (transfer_bytes == 0u || bytes_per_descriptor == 0u ||
      descriptor_time_ns == 0u) {
    return 0u;
  }
  const auto descriptors = static_cast<u32>(
      (static_cast<u64>(transfer_bytes) +
       static_cast<u64>(bytes_per_descriptor) - 1ull) /
      static_cast<u64>(bytes_per_descriptor));
  const auto consumed = static_cast<u32>(
      (static_cast<u64>(service_interval_ns) +
       static_cast<u64>(descriptor_time_ns) - 1ull) /
      static_cast<u64>(descriptor_time_ns));
  return descriptors > consumed + 1u ? descriptors : consumed + 1u;
}

// ---------------------------------------------------------------------------
//  The full-duplex DMA master.
//
//  One clock period transfers one bit on MOSI and one bit on MISO. A TX
//  descriptor and an RX descriptor are therefore consumed as a pair, and the
//  RX ring must be primed with at least as many descriptors as the TX ring
//  before the service machine can advance. The ring capacity is a compile-time
//  parameter; no allocation happens in the interrupt path.
// ---------------------------------------------------------------------------
template <usize N>
class SpiMasterDma {
  static_assert(N >= 2u, "SpiMasterDma<N>: N must hold a descriptor pair");

 public:
  using Descriptor = SpiDescriptor;

  constexpr SpiMasterDma() noexcept = default;

  [[nodiscard]] constexpr Expected<void, SpiError>
  push_tx(Descriptor descriptor) noexcept {
    if (!descriptor.aligned()) {
      return unexpected(SpiError::alignment);
    }
    if (tx_count_ >= N) {
      return unexpected(SpiError::ring_full);
    }
    descriptor.owned_by_dma = true;
    tx_ring_[tx_tail_] = descriptor;
    tx_tail_ = next(tx_tail_);
    ++tx_count_;
    return Expected<void, SpiError>{};
  }

  [[nodiscard]] constexpr Expected<void, SpiError>
  push_rx(Descriptor descriptor) noexcept {
    if (!descriptor.aligned()) {
      return unexpected(SpiError::alignment);
    }
    if (rx_count_ >= N) {
      return unexpected(SpiError::ring_full);
    }
    descriptor.owned_by_dma = true;
    rx_ring_[rx_tail_] = descriptor;
    rx_tail_ = next(rx_tail_);
    ++rx_count_;
    return Expected<void, SpiError>{};
  }

  // Pop the oldest completed RX descriptor. The ring rejects the pop when its
  // published region is empty; that is the same capacity gate as a full ring,
  // seen from the consumer side.
  [[nodiscard]] constexpr Expected<void, SpiError>
  pop_rx(Descriptor& out) noexcept {
    if (rx_completed_ == 0u) {
      return unexpected(SpiError::ring_full);
    }
    out = rx_ring_[rx_head_];
    out.owned_by_dma = false;
    rx_head_ = next(rx_head_);
    --rx_count_;
    --rx_completed_;
    return Expected<void, SpiError>{};
  }

  // Advance one descriptor pair. Returns the number of pairs completed: one
  // for a normal cycle and zero when the TX ring is empty. A TX descriptor
  // without a matching RX descriptor is a fault, not a stall.
  [[nodiscard]] constexpr Expected<u32, SpiError> service() noexcept {
    switch (state_) {
      case SpiDmaState::fault:
        return unexpected(SpiError::ring_full);
      case SpiDmaState::idle:
        if (tx_count_ == 0u) {
          return 0u;
        }
        state_ = SpiDmaState::active;
        return complete_pair();
      case SpiDmaState::active:
        return complete_pair();
    }
    return unexpected(SpiError::ring_full);
  }

  [[nodiscard]] constexpr usize capacity() const noexcept {
    return N;
  }

  [[nodiscard]] constexpr usize tx_level() const noexcept {
    return tx_count_;
  }

  [[nodiscard]] constexpr usize rx_level() const noexcept {
    return rx_count_;
  }

  [[nodiscard]] constexpr SpiDmaState state() const noexcept {
    return state_;
  }

 private:
  [[nodiscard]] static constexpr usize next(usize index) noexcept {
    return (index + 1u) % N;
  }

  [[nodiscard]] constexpr Expected<u32, SpiError> complete_pair() noexcept {
    if (rx_count_ <= rx_completed_) {
      state_ = SpiDmaState::fault;
      return unexpected(SpiError::ring_full);
    }
    tx_ring_[tx_head_].owned_by_dma = false;
    tx_head_ = next(tx_head_);
    --tx_count_;
    const usize index = (rx_head_ + rx_completed_) % N;
    rx_ring_[index].owned_by_dma = false;
    ++rx_completed_;
    if (tx_count_ == 0u) {
      state_ = SpiDmaState::idle;
    }
    return 1u;
  }

  std::array<Descriptor, N> tx_ring_{};
  std::array<Descriptor, N> rx_ring_{};
  usize tx_head_{0};
  usize tx_tail_{0};
  usize tx_count_{0};
  usize rx_head_{0};
  usize rx_tail_{0};
  usize rx_count_{0};
  usize rx_completed_{0};
  SpiDmaState state_{SpiDmaState::idle};
};

}  // namespace embedded::hal::serial