#pragma once
// ---------------------------------------------------------------------------
//  DMA memory ordering: descriptors, channel ownership, double buffering, and
//  the barriers that make a handoff between a DMA engine and the CPU visible.
//
//  The chapter's invariant is stated four times in code:
//
//    DmaDescriptor   validates a transfer before a channel is armed;
//    DmaChannel      moves one transfer through idle/armed/complete/error;
//    DoubleBuffer    transfers ownership of a half buffer, one publish at a
//                    time, so a consumer never reads a half being written;
//    OrderingBarrier makes the publication order explicit and testable.
//
//  On the target the barrier is an ARMv7-M data memory barrier; on the host it
//  is a counted hook so a unit test can observe the order. The header does not
//  dereference a real DMA register: the register shadow is plain memory.
//
//  MISRA C++:2023 intent: no dynamic storage, no exceptions, no RTTI, explicit
//  conversions, no virtual dispatch, and no reliance on volatile for ordering.
//  MISRA deviation: host_address() converts a pointer to an integer so that the
//  register shadow can carry CPAR/CMAR. The conversion is confined to that one
//  function and is the host twin of the target adapter's address conversion.
// ---------------------------------------------------------------------------

#include <array>
#include <cstdint>
#include <span>
#include <type_traits>

#include "embedded/expected.hpp"
#include "embedded/types.hpp"
#include "hal/sync.hpp"

namespace embedded::hal {

// ---------------------------------------------------------------------------
//  DMA vocabulary
// ---------------------------------------------------------------------------
enum class DmaDirection : u8 {
  peripheral_to_memory = 0,
  memory_to_peripheral = 1,
  memory_to_memory = 2,
};

enum class DmaState : u8 {
  idle,
  armed,
  complete,
  error,
};

enum class DmaError : u8 {
  none = 0,
  invalid_descriptor,
  busy,
  double_arm,
  not_armed,
  invalid_state,
};

enum class DmaRegister : u8 {
  ccr = 0,
  cndtr = 1,
  cpar = 2,
  cmar = 3,
};

// DMA_CCR bits used by the model. The encodings follow the STM32G4 reference
// manual: EN, DIR, CIRC, PINC, MINC, PSIZE, MSIZE, PRIO, MEM2MEM.
inline constexpr u32 kDmaCcrEn = 1u << 0;
inline constexpr u32 kDmaCcrDir = 1u << 4;
inline constexpr u32 kDmaCcrCirc = 1u << 5;
inline constexpr u32 kDmaCcrPinc = 1u << 6;
inline constexpr u32 kDmaCcrMinc = 1u << 7;
inline constexpr u32 kDmaCcrPsizeShift = 8u;
inline constexpr u32 kDmaCcrMsizeShift = 10u;
inline constexpr u32 kDmaCcrMem2Mem = 1u << 14;
inline constexpr u32 kDmaSize32 = 2u;
inline constexpr u32 kDmaTransferBytes = 4u;

// ---------------------------------------------------------------------------
//  DmaDescriptor
//
//  A transfer is described once, validated once, and then armed. source is the
//  peripheral or memory address that feeds the transfer; destination is the
//  address that receives it. length is a byte count and must be a multiple of
//  the 32-bit transfer size. A circular transfer reloads its counter on
//  completion instead of leaving the channel disabled.
// ---------------------------------------------------------------------------
struct DmaDescriptor {
  const volatile void* source;
  volatile void* destination;
  u32 length;
  DmaDirection direction;
  bool circular;

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (source == nullptr || destination == nullptr) {
      return false;
    }
    if (length == 0u || (length % kDmaTransferBytes) != 0u) {
      return false;
    }
    if (static_cast<u8>(direction) >
        static_cast<u8>(DmaDirection::memory_to_memory)) {
      return false;
    }
    return true;
  }
};

namespace detail {

// Host twin of the target adapter's pointer-to-address conversion. A real
// target never stores a host pointer in a DMA register shadow; it writes CPAR
// and CMAR through the HAL register layer. The conversion exists so the host
// test can compare the shadow with the descriptor.
[[nodiscard]] inline u32 host_address(const volatile void* pointer) noexcept {
  return static_cast<u32>(reinterpret_cast<std::uintptr_t>(pointer));
}

}  // namespace detail

// ---------------------------------------------------------------------------
//  DmaChannel
//
//  The host model owns a four-word register shadow: CCR, CNDTR, CPAR, CMAR.
//  configure() validates a descriptor before any shadow word is written.
//  arm() sets EN, complete() models the transfer-complete interrupt, error()
//  models a bus error, and abort() returns the channel to idle.
//
//  The transitions are deliberately narrow:
//
//      idle --configure--> idle --arm--> armed --complete--> complete
//                                        |                  |
//                                        +--> error         +--> arm
//
//  A second arm while armed is an error; a completion while idle is an error.
// ---------------------------------------------------------------------------
class DmaChannel {
 public:
  DmaChannel() noexcept = default;

  DmaChannel(const DmaChannel&) = delete;
  DmaChannel& operator=(const DmaChannel&) = delete;
  DmaChannel(DmaChannel&&) = delete;
  DmaChannel& operator=(DmaChannel&&) = delete;

  [[nodiscard]] Expected<void, DmaError> configure(
      const DmaDescriptor& descriptor) noexcept {
    if (state_ != DmaState::idle) {
      return unexpected(DmaError::busy);
    }
    if (!descriptor.valid()) {
      return unexpected(DmaError::invalid_descriptor);
    }

    u32 ccr = (kDmaSize32 << kDmaCcrPsizeShift) |
              (kDmaSize32 << kDmaCcrMsizeShift);
    if (descriptor.direction == DmaDirection::peripheral_to_memory) {
      ccr |= kDmaCcrMinc;
    }
    if (descriptor.direction == DmaDirection::memory_to_peripheral) {
      ccr |= kDmaCcrDir | kDmaCcrMinc;
    }
    if (descriptor.direction == DmaDirection::memory_to_memory) {
      ccr |= kDmaCcrDir | kDmaCcrPinc | kDmaCcrMinc | kDmaCcrMem2Mem;
    }
    if (descriptor.circular) {
      ccr |= kDmaCcrCirc;
    }

    const volatile void* peripheral = descriptor.source;
    const volatile void* memory = descriptor.destination;
    if (descriptor.direction == DmaDirection::memory_to_peripheral) {
      peripheral = descriptor.destination;
      memory = descriptor.source;
    }

    registers_[static_cast<usize>(DmaRegister::ccr)] = ccr;
    registers_[static_cast<usize>(DmaRegister::cndtr)] =
        descriptor.length / kDmaTransferBytes;
    registers_[static_cast<usize>(DmaRegister::cpar)] =
        detail::host_address(peripheral);
    registers_[static_cast<usize>(DmaRegister::cmar)] =
        detail::host_address(memory);
    descriptor_ = descriptor;
    return Expected<void, DmaError>{};
  }

  [[nodiscard]] Expected<void, DmaError> arm() noexcept {
    if (state_ == DmaState::armed) {
      return unexpected(DmaError::double_arm);
    }
    if (state_ == DmaState::error) {
      return unexpected(DmaError::invalid_state);
    }
    if (descriptor_.length == 0u) {
      return unexpected(DmaError::invalid_descriptor);
    }

    registers_[static_cast<usize>(DmaRegister::cndtr)] =
        descriptor_.length / kDmaTransferBytes;
    registers_[static_cast<usize>(DmaRegister::ccr)] |= kDmaCcrEn;
    state_ = DmaState::armed;
    return Expected<void, DmaError>{};
  }

  [[nodiscard]] Expected<void, DmaError> complete() noexcept {
    if (state_ != DmaState::armed) {
      return unexpected(DmaError::not_armed);
    }

    if (descriptor_.circular) {
      registers_[static_cast<usize>(DmaRegister::cndtr)] =
          descriptor_.length / kDmaTransferBytes;
      state_ = DmaState::armed;
    } else {
      registers_[static_cast<usize>(DmaRegister::ccr)] &= ~kDmaCcrEn;
      registers_[static_cast<usize>(DmaRegister::cndtr)] = 0u;
      state_ = DmaState::complete;
    }
    return Expected<void, DmaError>{};
  }

  [[nodiscard]] Expected<void, DmaError> error() noexcept {
    if (state_ != DmaState::armed) {
      return unexpected(DmaError::not_armed);
    }

    registers_[static_cast<usize>(DmaRegister::ccr)] &= ~kDmaCcrEn;
    state_ = DmaState::error;
    return Expected<void, DmaError>{};
  }

  [[nodiscard]] Expected<void, DmaError> abort() noexcept {
    if (state_ == DmaState::idle) {
      return unexpected(DmaError::not_armed);
    }

    registers_[static_cast<usize>(DmaRegister::ccr)] &= ~kDmaCcrEn;
    registers_[static_cast<usize>(DmaRegister::cndtr)] = 0u;
    state_ = DmaState::idle;
    return Expected<void, DmaError>{};
  }

  [[nodiscard]] constexpr DmaState state() const noexcept { return state_; }
  [[nodiscard]] constexpr bool armed() const noexcept {
    return state_ == DmaState::armed;
  }
  [[nodiscard]] constexpr bool completed() const noexcept {
    return state_ == DmaState::complete;
  }
  [[nodiscard]] constexpr bool failed() const noexcept {
    return state_ == DmaState::error;
  }

  [[nodiscard]] constexpr u32 register_value(DmaRegister index) const noexcept {
    return registers_[static_cast<usize>(index)];
  }

  [[nodiscard]] constexpr const std::array<u32, 4>& registers() const noexcept {
    return registers_;
  }

  [[nodiscard]] constexpr const DmaDescriptor& descriptor() const noexcept {
    return descriptor_;
  }

 private:
  DmaDescriptor descriptor_{};
  std::array<u32, 4> registers_{};
  DmaState state_{DmaState::idle};
};

namespace detail {

#if defined(__arm__)
// The architectural barriers. dmb orders explicit memory accesses, dsb waits
// for completion, and isb refills the pipeline.
inline void dmb_sy() noexcept { __asm volatile("dmb sy" : : : "memory"); }
inline void dsb_sy() noexcept { __asm volatile("dsb sy" : : : "memory"); }
inline void isb_sy() noexcept { __asm volatile("isb" : : : "memory"); }
#else
// Host stand-in: the counters make the order observable without pretending
// that a host compiler models the ARM memory system.
inline u32 g_dmb_calls = 0u;
inline u32 g_dsb_calls = 0u;
inline u32 g_isb_calls = 0u;

inline void dmb_sy() noexcept { ++g_dmb_calls; }
inline void dsb_sy() noexcept { ++g_dsb_calls; }
inline void isb_sy() noexcept { ++g_isb_calls; }
#endif

}  // namespace detail

// ---------------------------------------------------------------------------
//  OrderingBarrier
//
//  release() is the producer side: every prior store to the payload is ordered
//  before the store that publishes the completion flag. acquire() is the
//  consumer side: the load of the flag is ordered before every subsequent load
//  of the payload. full() is the stronger DSB followed by ISB sequence used
//  when the written data is an instruction stream or a register that changes
//  how the pipeline fetches.
//
//  On ARMv7-M each hook executes the architectural instruction; on the host it
//  increments a counter so a test can observe the call order. A null hook is
//  skipped, never dereferenced.
// ---------------------------------------------------------------------------
class OrderingBarrier {
 public:
  using Hook = void (*)() noexcept;

  OrderingBarrier() noexcept
      : dmb_(&detail::dmb_sy),
        dsb_(&detail::dsb_sy),
        isb_(&detail::isb_sy) {}

  OrderingBarrier(Hook dmb, Hook dsb, Hook isb) noexcept
      : dmb_(dmb), dsb_(dsb), isb_(isb) {}

  void release() noexcept {
    if (dmb_ != nullptr) {
      dmb_();
    }
    ++release_count_;
  }

  void acquire() noexcept {
    if (dmb_ != nullptr) {
      dmb_();
    }
    ++acquire_count_;
  }

  void full() noexcept {
    if (dsb_ != nullptr) {
      dsb_();
    }
    if (isb_ != nullptr) {
      isb_();
    }
    ++full_count_;
  }

  [[nodiscard]] constexpr u32 release_count() const noexcept {
    return release_count_;
  }
  [[nodiscard]] constexpr u32 acquire_count() const noexcept {
    return acquire_count_;
  }
  [[nodiscard]] constexpr u32 full_count() const noexcept { return full_count_; }

 private:
  Hook dmb_;
  Hook dsb_;
  Hook isb_;
  u32 release_count_{0};
  u32 acquire_count_{0};
  u32 full_count_{0};
};

// ---------------------------------------------------------------------------
//  DoubleBuffer<T, N>
//
//  Two halves, one producer, one consumer. The producer writes the half named
//  by write_span(); publish() hands that half to the consumer and flips the
//  write side to the other half. The consumer reads the half named by
//  read_span() and calls swap() when it is done, which releases the older half
//  back to the producer.
//
//  Ownership rules enforced by the type:
//
//    - publish() requires a completed write_span() and refuses while a
//      previously published half is still owned by the consumer;
//    - read_span() returns an empty span until the first publish;
//    - swap() is the consumer's acknowledgement and cannot succeed twice.
//
//  N is the number of T elements per half and must be a power of two. The
//  power-of-two rule is inherited from the address arithmetic used by the
//  ring-buffer sibling; the double buffer itself only needs two fixed halves.
// ---------------------------------------------------------------------------
template <typename T, usize N>
class DoubleBuffer {
  static_assert(N >= 2u, "double buffer needs at least two elements per half");
  static_assert((N & (N - 1u)) == 0u,
                "double buffer half size must be a power of two");
  static_assert(std::is_trivially_copyable_v<T>,
                "double buffer payload must be trivially copyable");

 public:
  DoubleBuffer() noexcept = default;

  DoubleBuffer(const DoubleBuffer&) = delete;
  DoubleBuffer& operator=(const DoubleBuffer&) = delete;

  [[nodiscard]] std::span<T> write_span() noexcept {
    write_ready_ = true;
    return std::span<T>{halves_[write_index_].data(), halves_[write_index_].size()};
  }

  [[nodiscard]] bool publish() noexcept {
    if (!write_ready_ || published_) {
      return false;
    }
    read_index_ = write_index_;
    write_index_ ^= 1u;
    published_ = true;
    write_ready_ = false;
    ++publish_count_;
    return true;
  }

  [[nodiscard]] std::span<const T> read_span() const noexcept {
    if (!published_) {
      return std::span<const T>{};
    }
    return std::span<const T>{halves_[read_index_].data(),
                              halves_[read_index_].size()};
  }

  [[nodiscard]] bool swap() noexcept {
    if (!published_) {
      return false;
    }
    published_ = false;
    ++swap_count_;
    return true;
  }

  [[nodiscard]] constexpr bool published() const noexcept { return published_; }
  [[nodiscard]] constexpr bool write_ready() const noexcept {
    return write_ready_;
  }
  [[nodiscard]] constexpr usize capacity() const noexcept { return N; }
  [[nodiscard]] constexpr u32 publish_count() const noexcept {
    return publish_count_;
  }
  [[nodiscard]] constexpr u32 swap_count() const noexcept { return swap_count_; }

 private:
  std::array<std::array<T, N>, 2> halves_{};
  usize write_index_{0};
  usize read_index_{0};
  bool write_ready_{false};
  bool published_{false};
  u32 publish_count_{0};
  u32 swap_count_{0};
};

}  // namespace embedded::hal