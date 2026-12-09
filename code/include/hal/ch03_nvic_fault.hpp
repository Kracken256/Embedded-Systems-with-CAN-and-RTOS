#pragma once
// ---------------------------------------------------------------------------
//  Chapter 3 — ARMv7-M exceptions, NVIC priority grouping, entry latency,
//  exception-frame decoding, fault classification, and BASEPRI guards.
//
//  Nvic is a compile-time register map: addresses, field masks, and shifts.
//  It never dereferences an address. NvicModel is the host-testable behavioural
//  model of the same registers, with one pending bit and one active bit per
//  interrupt line, exactly as the NVIC implements them. The model is not a
//  queue: two events on one line coalesce into one pending bit.
//
//  ExceptionFrame decodes the 8-word hardware frame (or the 8-word basic frame
//  inside a 26-word FP-extended frame) from the stack pointer a handler sees.
//  The FP area is 18 words: S0-S15, FPSCR, and one reserved word.
//
//  FaultDecoder turns CFSR, HFSR, MMFAR, and BFAR into a small report. It does
//  not print, log, allocate, or return to a corrupt frame.
//
//  IrqGuard is a BASEPRI threshold guard, not a CriticalSection. It masks only
//  priorities numerically greater than or equal to its threshold, so a
//  high-urgency handler can still preempt a low-urgency critical section.
//
//  MISRA C++:2023 intent: no dynamic storage, no exceptions, no RTTI, no
//  C++ bit-fields, explicit narrowing conversions, and no pointer conversion
//  outside hal/register.hpp. The target interrupt-state functions are the
//  documented assembly boundary; the host definitions are a test model.
// ---------------------------------------------------------------------------

#include <array>

#include "embedded/types.hpp"

namespace embedded::hal {

// The NVIC has no "no exception" encoding. This sentinel is outside the
// architectural exception-number range, so it cannot alias a real IRQ.
inline constexpr u32 kNoException = 0xFFFF'FFFFu;

// ---------------------------------------------------------------------------
//  PriorityGroup — the eight AIRCR.PRIGROUP encodings.
//
//  ARMv7-M defines the priority field as eight bits with a programmable binary
//  point. The reference STM32G4 implements only the upper four bits, so some
//  PRIGROUP settings collapse to the same effective partition. The methods
//  below return the effective partition on a four-bit implementation:
//
//      group_bits() + sub_bits() == 4
//      preemption_levels() == 2^group_bits()
//
//  A lower numeric group priority is more urgent. Subpriority never grants
//  preemption; it only orders exceptions that are pending at the same instant
//  and share a group priority.
// ---------------------------------------------------------------------------
enum class PriorityGroup : u8 {
  prigroup0 = 0,
  prigroup1 = 1,
  prigroup2 = 2,
  prigroup3 = 3,
  prigroup4 = 4,
  prigroup5 = 5,
  prigroup6 = 6,
  prigroup7 = 7,
};

// A scoped enumeration cannot carry member functions, so the three queries are
// free functions over the encoding. They are constexpr and available in a
// static_assert, which is where the partition is checked.
[[nodiscard]] constexpr u8 group_bits(PriorityGroup group) noexcept {
  const u8 architectural = static_cast<u8>(7u - static_cast<u8>(group));
  return architectural > 4u ? u8{4} : architectural;
}

[[nodiscard]] constexpr u8 sub_bits(PriorityGroup group) noexcept {
  return static_cast<u8>(4u - group_bits(group));
}

[[nodiscard]] constexpr u8 preemption_levels(PriorityGroup group) noexcept {
  return static_cast<u8>(u32{1} << group_bits(group));
}

// Extract the group-priority number from the 8-bit architectural priority
// field, as it is written to NVIC->IP[n]. Only bits [7:4] are implemented on
// the reference part; the function is defined for the full field so that a
// part with more implemented bits can use the same header.
[[nodiscard]] constexpr u8 preemption_priority(u8 raw_priority,
                                               PriorityGroup group) noexcept {
  const u8 bits = group_bits(group);
  if (bits == 0u) {
    return 0u;
  }
  const u8 shift = static_cast<u8>(8u - bits);
  const u8 field_mask = static_cast<u8>((u32{1} << bits) - 1u);
  return static_cast<u8>((raw_priority >> shift) & field_mask);
}

// Extract the subpriority number from the same field. The subpriority occupies
// the low bits of the implemented nibble, so the shift is always four.
[[nodiscard]] constexpr u8 subpriority(u8 raw_priority,
                                       PriorityGroup group) noexcept {
  const u8 bits = sub_bits(group);
  if (bits == 0u) {
    return 0u;
  }
  const u8 field_mask = static_cast<u8>((u32{1} << bits) - 1u);
  return static_cast<u8>((raw_priority >> 4u) & field_mask);
}

// ---------------------------------------------------------------------------
//  Nvic — compile-time register map.
//
//  The addresses are constants, not pointers. A chapter that needs to touch
//  the real controller passes them to hal::Register or to a target adapter;
//  the host tests use NvicModel only.
// ---------------------------------------------------------------------------
class Nvic {
 public:
  static constexpr std::uintptr_t kBase = 0xE000'E100u;
  static constexpr std::uintptr_t kScbBase = 0xE000'ED00u;

  static constexpr std::uintptr_t kIserBase = kBase;             // 0xE000E100
  static constexpr std::uintptr_t kIcerBase = kBase + 0x080u;    // 0xE000E180
  static constexpr std::uintptr_t kIsprBase = kBase + 0x100u;    // 0xE000E200
  static constexpr std::uintptr_t kIcprBase = kBase + 0x180u;    // 0xE000E280
  static constexpr std::uintptr_t kIabrBase = kBase + 0x200u;    // 0xE000E300
  static constexpr std::uintptr_t kIprBase = kBase + 0x300u;     // 0xE000E400
  static constexpr std::uintptr_t kStir = 0xE000'EF00u;

  static constexpr std::uintptr_t kIcsr = kScbBase + 0x04u;      // 0xE000ED04
  static constexpr std::uintptr_t kVtor = kScbBase + 0x08u;      // 0xE000ED08
  static constexpr std::uintptr_t kAircr = kScbBase + 0x0Cu;     // 0xE000ED0C
  static constexpr std::uintptr_t kShpr1 = kScbBase + 0x18u;     // 0xE000ED18
  static constexpr std::uintptr_t kShpr2 = kScbBase + 0x1Cu;     // 0xE000ED1C
  static constexpr std::uintptr_t kShpr3 = kScbBase + 0x20u;     // 0xE000ED20
  static constexpr std::uintptr_t kShcsr = kScbBase + 0x24u;     // 0xE000ED24
  static constexpr std::uintptr_t kCfsr = kScbBase + 0x28u;      // 0xE000ED28
  static constexpr std::uintptr_t kHfsr = kScbBase + 0x2Cu;      // 0xE000ED2C
  static constexpr std::uintptr_t kMmfar = kScbBase + 0x34u;     // 0xE000ED34
  static constexpr std::uintptr_t kBfar = kScbBase + 0x38u;      // 0xE000ED38
  static constexpr std::uintptr_t kFpccr = 0xE000'EF34u;
  static constexpr std::uintptr_t kFpcar = 0xE000'EF38u;

  static constexpr u32 kVtorMask = 0xFFFF'FF80u;

  static constexpr u32 kShcsrMemfaultena = 1u << 16u;
  static constexpr u32 kShcsrBusfaultena = 1u << 17u;
  static constexpr u32 kShcsrUsgfaultena = 1u << 18u;

  static constexpr u32 kMaxIrqs = 240u;
  static constexpr u32 kWords = 8u;

  static constexpr u32 kAircrKey = 0x05FA'0000u;
  static constexpr u32 kAircrPrigroupMask = 0x0000'0700u;
  static constexpr u8 kAircrPrigroupShift = 8u;
  static constexpr u32 kAircrSysresetreq = 1u << 2u;
  static constexpr u32 kAircrVectclractive = 1u << 1u;
  static constexpr u32 kAircrVectreset = 1u << 0u;

  static constexpr u32 kIcsrVectactiveMask = 0x0000'01FFu;
  static constexpr u32 kIcsrVectpendingMask = 0x001F'F000u;
  static constexpr u8 kIcsrVectpendingShift = 12u;
  static constexpr u32 kIcsrRetToBase = 1u << 11u;
  static constexpr u32 kIcsrIsrPending = 1u << 22u;
  static constexpr u32 kIcsrPendSvSet = 1u << 26u;
  static constexpr u32 kIcsrPendStSet = 1u << 25u;

  static constexpr u32 kStirIntidMask = 0x0000'01FFu;

  // NVIC->IP[n] is a byte; STM32G4 implements the upper four bits.
  static constexpr u32 kIprImplementedMask = 0x0000'00F0u;

  [[nodiscard]] static constexpr std::uintptr_t iser(u32 irq) noexcept {
    return kIserBase + 4u * (irq / 32u);
  }

  [[nodiscard]] static constexpr std::uintptr_t icer(u32 irq) noexcept {
    return kIcerBase + 4u * (irq / 32u);
  }

  [[nodiscard]] static constexpr std::uintptr_t ispr(u32 irq) noexcept {
    return kIsprBase + 4u * (irq / 32u);
  }

  [[nodiscard]] static constexpr std::uintptr_t icpr(u32 irq) noexcept {
    return kIcprBase + 4u * (irq / 32u);
  }

  [[nodiscard]] static constexpr std::uintptr_t iabr(u32 irq) noexcept {
    return kIabrBase + 4u * (irq / 32u);
  }

  [[nodiscard]] static constexpr std::uintptr_t ipr(u32 irq) noexcept {
    return kIprBase + static_cast<std::uintptr_t>(irq);
  }

  [[nodiscard]] static constexpr u32 line_bit(u32 irq) noexcept {
    return u32{1} << (irq % 32u);
  }
};

// ---------------------------------------------------------------------------
//  NvicModel — one pending bit, one active bit, and one 8-bit priority byte
//  per interrupt line. The model reproduces the selection rule that matters
//  for latency:
//
//    1. disabled or inactive? no.
//    2. pending at a group priority numerically greater than or equal to the
//       current execution priority? no — same group never preempts.
//    3. among the rest: lowest group priority; then lowest subpriority; then
//       lowest IRQ number.
//
//  A pending bit is not a counter. Calling set_pending() twice has the same
//  effect as calling it once, which is the root cause of the press-brake
//  starvation in the chapter.
// ---------------------------------------------------------------------------
class NvicModel {
 public:
  static constexpr u32 kMaxIrqs = Nvic::kMaxIrqs;
  static constexpr u32 kWords = Nvic::kWords;

  constexpr NvicModel() noexcept = default;

  void reset() noexcept {
    enable_.fill(0u);
    pending_.fill(0u);
    active_.fill(0u);
    priority_.fill(0u);
    group_ = PriorityGroup::prigroup0;
  }

  void enable(u32 irq) noexcept { set_bit(enable_, irq); }
  void disable(u32 irq) noexcept { clear_bit(enable_, irq); }
  [[nodiscard]] bool enabled(u32 irq) const noexcept { return test_bit(enable_, irq); }

  void set_pending(u32 irq) noexcept { set_bit(pending_, irq); }
  void clear_pending(u32 irq) noexcept { clear_bit(pending_, irq); }
  [[nodiscard]] bool pending(u32 irq) const noexcept { return test_bit(pending_, irq); }

  [[nodiscard]] bool active(u32 irq) const noexcept { return test_bit(active_, irq); }

  void set_priority(u32 irq, u8 raw_priority) noexcept {
    if (irq >= kMaxIrqs) {
      return;
    }
    // Only the upper four bits are implemented on the reference part. Storing
    // the masked byte makes the model agree with a readback of NVIC->IP[n].
    priority_[static_cast<usize>(irq)] =
        static_cast<u8>(raw_priority & Nvic::kIprImplementedMask);
  }

  [[nodiscard]] u8 priority(u32 irq) const noexcept {
    return irq < kMaxIrqs ? priority_[static_cast<usize>(irq)] : u8{0};
  }

  void set_group(PriorityGroup group) noexcept { group_ = group; }
  [[nodiscard]] PriorityGroup group() const noexcept { return group_; }

  [[nodiscard]] u8 group_priority(u32 irq) const noexcept {
    return preemption_priority(priority(irq), group_);
  }

  [[nodiscard]] u8 sub_priority(u32 irq) const noexcept {
    return subpriority(priority(irq), group_);
  }

  // The execution priority is the most urgent group priority among all active
  // exceptions. Thread mode has no active exception and is modelled as 0xFF,
  // which is numerically greater than every four-bit group priority.
  [[nodiscard]] u8 current_group_priority() const noexcept {
    u8 best = 0xFFu;
    for (u32 irq = 0u; irq < kMaxIrqs; ++irq) {
      if (active(irq)) {
        const u8 candidate = group_priority(irq);
        if (candidate < best) {
          best = candidate;
        }
      }
    }
    return best;
  }

  // Exception entry: the pending bit becomes the active bit.
  void enter(u32 irq) noexcept {
    clear_bit(pending_, irq);
    set_bit(active_, irq);
  }

  // Exception return: the active bit is cleared. A still-pending exception is
  // then visible to highest_pending(), which is the tail-chain condition.
  void complete(u32 irq) noexcept { clear_bit(active_, irq); }

  [[nodiscard]] u32 highest_pending() const noexcept {
    const u8 current = current_group_priority();
    u32 best_irq = kNoException;
    u8 best_group = 0xFFu;
    u8 best_sub = 0xFFu;
    for (u32 irq = 0u; irq < kMaxIrqs; ++irq) {
      if (!enabled(irq) || !pending(irq) || active(irq)) {
        continue;
      }
      const u8 candidate_group = group_priority(irq);
      if (candidate_group >= current) {
        continue;
      }
      const u8 candidate_sub = sub_priority(irq);
      if (candidate_group < best_group ||
          (candidate_group == best_group && candidate_sub < best_sub)) {
        best_irq = irq;
        best_group = candidate_group;
        best_sub = candidate_sub;
      }
    }
    return best_irq;
  }

 private:
  static void set_bit(std::array<u32, kWords>& words, u32 irq) noexcept {
    if (irq >= kMaxIrqs) {
      return;
    }
    words[static_cast<usize>(irq / 32u)] |= Nvic::line_bit(irq);
  }

  static void clear_bit(std::array<u32, kWords>& words, u32 irq) noexcept {
    if (irq >= kMaxIrqs) {
      return;
    }
    words[static_cast<usize>(irq / 32u)] &= ~Nvic::line_bit(irq);
  }

  static bool test_bit(const std::array<u32, kWords>& words, u32 irq) noexcept {
    if (irq >= kMaxIrqs) {
      return false;
    }
    return (words[static_cast<usize>(irq / 32u)] & Nvic::line_bit(irq)) != 0u;
  }

  std::array<u32, kWords> enable_{};
  std::array<u32, kWords> pending_{};
  std::array<u32, kWords> active_{};
  std::array<u8, kMaxIrqs> priority_{};
  PriorityGroup group_{PriorityGroup::prigroup0};
};

// ---------------------------------------------------------------------------
//  ExceptionFrame — the eight basic words at the stack pointer a handler sees.
//
//  EXC_RETURN bit 4 is clear when the hardware created an extended frame, so
//  the basic frame starts 18 words above the handler's SP. The FP area below it
//  is S0-S15, FPSCR, and one reserved word. EXC_RETURN bit 2 selects MSP (0) or
//  PSP (1) as the stack that was used.
// ---------------------------------------------------------------------------
struct ExceptionFrame {
  static constexpr usize kWords = 8u;
  static constexpr usize kFpuWords = 18u;

  std::array<u32, kWords> words{};
  bool used_psp{false};
  bool fpu_extended{false};

  [[nodiscard]] constexpr u32 r0() const noexcept { return words[0]; }
  [[nodiscard]] constexpr u32 lr() const noexcept { return words[5]; }
  [[nodiscard]] constexpr u32 pc() const noexcept { return words[6]; }
  [[nodiscard]] constexpr u32 xpsr() const noexcept { return words[7]; }
  [[nodiscard]] constexpr bool thumb_bit_set() const noexcept {
    return (words[7] & (u32{1} << 24u)) != 0u;
  }
};

[[nodiscard]] constexpr ExceptionFrame frame_from_stack(
    const u32* stack, u32 exc_return) noexcept {
  ExceptionFrame frame{};
  frame.used_psp = (exc_return & (u32{1} << 2u)) != 0u;
  frame.fpu_extended = (exc_return & (u32{1} << 4u)) == 0u;
  const u32* basic = frame.fpu_extended ? stack + ExceptionFrame::kFpuWords
                                        : stack;
  for (usize index = 0u; index < ExceptionFrame::kWords; ++index) {
    frame.words[index] = basic[index];
  }
  return frame;
}

// ---------------------------------------------------------------------------
//  FaultDecoder — CFSR/HFSR/MMFAR/BFAR to a fault report.
// ---------------------------------------------------------------------------
enum class FaultKind : u8 {
  none = 0,
  memmanage,
  bus_precise,
  bus_imprecise,
  usage_undefined_instruction,
  usage_invalid_state,
  stacking,
  hardfault,
};

struct FaultReport {
  FaultKind kind{FaultKind::none};
  bool stacking_error{false};
  bool imprecise_bus{false};
  bool precise_bus{false};
  bool undefined_instruction{false};
  bool invalid_state{false};
  bool memmanage{false};
  bool hardfault{false};
  bool mmfar_valid{false};
  bool bfar_valid{false};
  u32 fault_address{0u};
};

struct FaultDecoder {
  // MMFSR, CFSR[7:0]
  static constexpr u32 kIaccviol = 1u << 0u;
  static constexpr u32 kDaccviol = 1u << 1u;
  static constexpr u32 kMunstkerr = 1u << 3u;
  static constexpr u32 kMstkerr = 1u << 4u;
  static constexpr u32 kMlsperr = 1u << 5u;
  static constexpr u32 kMmarvalid = 1u << 7u;
  static constexpr u32 kMmfsrFaultMask =
      kIaccviol | kDaccviol | kMunstkerr | kMstkerr | kMlsperr;

  // BFSR, CFSR[15:8]
  static constexpr u32 kIbuserr = 1u << 8u;
  static constexpr u32 kPreciserr = 1u << 9u;
  static constexpr u32 kImpreciserr = 1u << 10u;
  static constexpr u32 kUnstkerr = 1u << 11u;
  static constexpr u32 kStkerr = 1u << 12u;
  static constexpr u32 kLsperr = 1u << 13u;
  static constexpr u32 kBfarvalid = 1u << 15u;
  static constexpr u32 kBfsrFaultMask = kIbuserr | kPreciserr | kImpreciserr |
                                       kUnstkerr | kStkerr | kLsperr;

  // UFSR, CFSR[31:16]
  static constexpr u32 kUndefinstr = 1u << 16u;
  static constexpr u32 kInvstate = 1u << 17u;
  static constexpr u32 kInvpc = 1u << 18u;
  static constexpr u32 kNocp = 1u << 19u;
  static constexpr u32 kStkof = 1u << 20u;
  static constexpr u32 kUnaligned = 1u << 24u;
  static constexpr u32 kDivbyzero = 1u << 25u;

  // HFSR
  static constexpr u32 kVecttbl = 1u << 1u;
  static constexpr u32 kForced = 1u << 30u;
  static constexpr u32 kDebugevt = 1u << 31u;

  [[nodiscard]] static FaultReport decode(u32 cfsr, u32 hfsr, u32 mmfar,
                                          u32 bfar) noexcept {
    FaultReport report{};
    const u32 mmfsr = cfsr & 0x0000'00FFu;
    const u32 bfsr = cfsr & 0x0000'FF00u;
    const u32 ufsr = cfsr & 0xFFFF'0000u;

    report.memmanage = (mmfsr & kMmfsrFaultMask) != 0u;
    report.stacking_error =
        ((mmfsr & (kMunstkerr | kMstkerr | kMlsperr)) != 0u) ||
        ((bfsr & (kUnstkerr | kStkerr | kLsperr)) != 0u);
    report.precise_bus = (bfsr & kPreciserr) != 0u;
    report.imprecise_bus = (bfsr & kImpreciserr) != 0u;
    report.undefined_instruction = (ufsr & kUndefinstr) != 0u;
    report.invalid_state = (ufsr & kInvstate) != 0u;
    report.mmfar_valid = (mmfsr & kMmarvalid) != 0u;
    report.bfar_valid = (bfsr & kBfarvalid) != 0u;
    report.hardfault = (hfsr & (kVecttbl | kForced | kDebugevt)) != 0u;

    if (report.bfar_valid) {
      report.fault_address = bfar;
    } else if (report.mmfar_valid) {
      report.fault_address = mmfar;
    }

    if (report.stacking_error) {
      report.kind = FaultKind::stacking;
    } else if (report.undefined_instruction) {
      report.kind = FaultKind::usage_undefined_instruction;
    } else if (report.invalid_state) {
      report.kind = FaultKind::usage_invalid_state;
    } else if (report.precise_bus) {
      report.kind = FaultKind::bus_precise;
    } else if (report.imprecise_bus) {
      report.kind = FaultKind::bus_imprecise;
    } else if (report.memmanage) {
      report.kind = FaultKind::memmanage;
    } else if (report.hardfault) {
      report.kind = FaultKind::hardfault;
    } else {
      report.kind = FaultKind::none;
    }
    return report;
  }
};

// ---------------------------------------------------------------------------
//  IrqGuard — a BASEPRI threshold with RAII restore.
//
//  The constructor saves PRIMASK and BASEPRI and writes the requested
//  threshold. The destructor restores both. It does not change PRIMASK, so a
//  guard nested inside a CriticalSection keeps interrupts fully masked.
//
//  ARM compares priority values numerically: a threshold of 0x20 masks
//  priorities 0x20 and less urgent, but not 0x10. A threshold of zero disables
//  BASEPRI masking. Priority zero cannot be masked by BASEPRI.
// ---------------------------------------------------------------------------
namespace ch03_detail {

struct IrqState {
  u32 primask;
  u32 basepri;
};

#if defined(__arm__) || defined(__ARM_ARCH)

[[nodiscard]] inline IrqState read_irq_state() noexcept {
  IrqState state{0u, 0u};
  __asm volatile("mrs %0, primask" : "=r"(state.primask) : : "memory");
  __asm volatile("mrs %0, basepri" : "=r"(state.basepri) : : "memory");
  return state;
}

inline void write_basepri(u32 value) noexcept {
  __asm volatile("msr basepri, %0" : : "r"(value) : "memory");
}

inline void write_primask(u32 value) noexcept {
  __asm volatile("msr primask, %0" : : "r"(value) : "memory");
}

#else

// Host model: two words that stand in for the architectural registers. The
// state is test scaffolding, not a claim that the host has an NVIC.
inline IrqState g_host_irq_state{0u, 0u};

[[nodiscard]] inline IrqState read_irq_state() noexcept {
  return g_host_irq_state;
}

inline void write_basepri(u32 value) noexcept { g_host_irq_state.basepri = value; }

inline void write_primask(u32 value) noexcept { g_host_irq_state.primask = value; }

inline void set_host_irq_state(u32 primask, u32 basepri) noexcept {
  g_host_irq_state = IrqState{primask, basepri};
}

#endif

}  // namespace ch03_detail

class IrqGuard {
 public:
  explicit IrqGuard(u32 basepri) noexcept
      : saved_(ch03_detail::read_irq_state()), threshold_(basepri) {
    ch03_detail::write_basepri(basepri);
  }

  ~IrqGuard() noexcept {
    ch03_detail::write_basepri(saved_.basepri);
    ch03_detail::write_primask(saved_.primask);
  }

  IrqGuard(const IrqGuard&) = delete;
  IrqGuard& operator=(const IrqGuard&) = delete;
  IrqGuard(IrqGuard&&) = delete;
  IrqGuard& operator=(IrqGuard&&) = delete;

  [[nodiscard]] u32 threshold() const noexcept { return threshold_; }

  [[nodiscard]] static u32 current_basepri() noexcept {
    return ch03_detail::read_irq_state().basepri;
  }

  [[nodiscard]] static u32 current_primask() noexcept {
    return ch03_detail::read_irq_state().primask;
  }

  [[nodiscard]] bool masks(u8 raw_priority) const noexcept {
    const ch03_detail::IrqState state = ch03_detail::read_irq_state();
    if (state.primask != 0u) {
      return true;
    }
    if (state.basepri == 0u) {
      return false;
    }
    return static_cast<u32>(raw_priority) >= state.basepri;
  }

 private:
  ch03_detail::IrqState saved_;
  u32 threshold_;
};

}  // namespace embedded::hal