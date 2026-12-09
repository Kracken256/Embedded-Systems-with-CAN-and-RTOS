#pragma once
// ---------------------------------------------------------------------------
//  Chapter 7 — the Cortex-M4F context switch.
//
//  ContextFrame is a typed view over the words a task's stack pointer
//  addresses while the task is not running. A basic frame is 16 words: R4-R11
//  pushed by the switch routine plus the eight words the exception hardware
//  stacks. An extended frame adds S0-S15, FPSCR, and the reserved word to the
//  18-word FP area. A full FP frame adds the callee-saved S16-S31.
//
//  MiniTcb is the kernel record: the saved stack pointer, the frame kind, the
//  EXC_RETURN value that must accompany the frame, and the list links the
//  ready queues use. SchedulerLists is a bitmap plus one doubly linked list per
//  priority; insert, remove, and best are O(1).
//
//  MiniKernel models the parts of the switch a host can observe: the first-task
//  restore from SVC, the PendSV request, the deferred switch inside a critical
//  section, the saved frame, CONTROL.SPSEL, and EXC_RETURN. The target prologue
//  is assembly; the invariant it must satisfy is the C++ type below.
//
//  MISRA C++:2023 intent: static storage only, no exceptions, no RTTI, no
//  virtual dispatch, explicit narrowing conversions, fixed underlying types
//  for every enumeration, and no pointer-to-integer conversion. All arithmetic
//  is on indices into a caller-owned stack array; the stack base is required to
//  be 8-byte aligned, which an even word index preserves.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "embedded/types.hpp"
#include "rtos/scheduler.hpp"

namespace embedded::rtos {

// ---------------------------------------------------------------------------
//  FrameKind — the three shapes a saved context can have.
//
//  basic     16 words  R4-R11, R0-R3, R12, LR, PC, xPSR
//  extended  34 words  basic plus S0-S15, FPSCR, and one reserved word
//  full_fpu  50 words  extended plus the callee-saved S16-S31
//
//  From the saved stack pointer upward the model layout is always:
//    R4-R11 | [S16-S31] | [S0-S15, FPSCR, reserved] | R0-R3, R12, LR, PC, xPSR
// ---------------------------------------------------------------------------
enum class FrameKind : u8 {
  basic = 0u,
  extended = 1u,
  full_fpu = 2u,
};

[[nodiscard]] constexpr usize frame_words(FrameKind kind) noexcept {
  switch (kind) {
    case FrameKind::basic:
      return 16u;
    case FrameKind::extended:
      return 34u;
    case FrameKind::full_fpu:
      return 50u;
  }
  return 16u;
}

[[nodiscard]] constexpr bool has_hardware_fpu(FrameKind kind) noexcept {
  return kind != FrameKind::basic;
}

[[nodiscard]] constexpr bool has_callee_fpu(FrameKind kind) noexcept {
  return kind == FrameKind::full_fpu;
}

// ---------------------------------------------------------------------------
//  ContextFrame — a non-owning view over the saved words.
//
//  The span begins at the task's saved stack pointer and its length selects
//  the shape, so a 34-word span can never be mistaken for a 50-word one. The
//  EXC_RETURN value carries the rest of the contract: bit 4 clear means the
//  hardware FP area is present, bit 3 set means a return to thread mode, bit 2
//  set means PSP. valid() is the executable form of that contract.
// ---------------------------------------------------------------------------
struct ContextFrame {
  static constexpr usize kSoftwareWords = 8u;    // R4-R11
  static constexpr usize kHardwareWords = 8u;    // R0-R3, R12, LR, PC, xPSR
  static constexpr usize kFpuWords = 18u;        // S0-S15, FPSCR, reserved
  static constexpr usize kCalleeFpuWords = 16u;  // S16-S31
  static constexpr usize kBasicWords = kSoftwareWords + kHardwareWords;
  static constexpr usize kExtendedWords = kBasicWords + kFpuWords;
  static constexpr usize kFullFpuWords = kExtendedWords + kCalleeFpuWords;
  static constexpr usize kMaxWords = kFullFpuWords;

  // EXC_RETURN encodings. Bits 31:5 are all ones, bit 4 selects the basic
  // frame, bit 3 selects thread mode, bit 2 selects PSP, and bit 0 is one.
  static constexpr u32 kExcReturnHandlerMspBasic = 0xFFFF'FFF1u;
  static constexpr u32 kExcReturnThreadMspBasic = 0xFFFF'FFF9u;
  static constexpr u32 kExcReturnThreadPspBasic = 0xFFFF'FFFD;
  static constexpr u32 kExcReturnHandlerMspExtended = 0xFFFF'FFE1u;
  static constexpr u32 kExcReturnThreadMspExtended = 0xFFFF'FFE9u;
  static constexpr u32 kExcReturnThreadPspExtended = 0xFFFF'FFEDu;
  static constexpr u32 kExcReturnThreadBit = 1u << 3u;
  static constexpr u32 kExcReturnPspBit = 1u << 2u;
  static constexpr u32 kExcReturnFpuBit = 1u << 4u;
  static constexpr u32 kExcReturnMarkerMask = 0xFFFF'FFE0u;
  static constexpr u32 kExcReturnMarker = 0xFFFF'FFE0u;

  static constexpr u32 kXpsrThumb = 1u << 24u;
  static constexpr u32 kThumbBit = 1u;

  static constexpr usize kR4 = 0u;
  static constexpr usize kR5 = 1u;
  static constexpr usize kR6 = 2u;
  static constexpr usize kR7 = 3u;
  static constexpr usize kR8 = 4u;
  static constexpr usize kR9 = 5u;
  static constexpr usize kR10 = 6u;
  static constexpr usize kR11 = 7u;

  // Offsets inside the model layout. The FP base is 8 for an extended frame
  // (S0 follows R11 directly) and 24 for a full frame (S16-S31 sit between).
  struct Layout {
    usize fpu_base;
    usize fpscr;
    usize reserved;
    usize hw_base;
  };

  [[nodiscard]] static constexpr Layout layout_for(FrameKind kind) noexcept {
    switch (kind) {
      case FrameKind::basic:
        return Layout{0u, 0u, 0u, kSoftwareWords};
      case FrameKind::extended:
        return Layout{kSoftwareWords, kSoftwareWords + 16u,
                      kSoftwareWords + 17u, kSoftwareWords + kFpuWords};
      case FrameKind::full_fpu:
        return Layout{kSoftwareWords + kCalleeFpuWords,
                      kSoftwareWords + kCalleeFpuWords + 16u,
                      kSoftwareWords + kCalleeFpuWords + 17u,
                      kSoftwareWords + kCalleeFpuWords + kFpuWords};
    }
    return Layout{0u, 0u, 0u, kSoftwareWords};
  }

  [[nodiscard]] static constexpr u32 exc_return_for(FrameKind kind, bool thread,
                                                    bool psp) noexcept {
    u32 value = has_hardware_fpu(kind) ? kExcReturnHandlerMspExtended
                                       : kExcReturnHandlerMspBasic;
    if (thread) {
      value |= kExcReturnThreadBit;
    }
    if (psp) {
      value |= kExcReturnPspBit;
    }
    return value;
  }

  constexpr ContextFrame() noexcept = default;

  constexpr ContextFrame(std::span<u32> words, u32 exc_return) noexcept
      : words_(words), exc_return_(exc_return) {}

  [[nodiscard]] constexpr std::span<u32> words() const noexcept {
    return words_;
  }
  [[nodiscard]] constexpr u32 exc_return() const noexcept {
    return exc_return_;
  }

  [[nodiscard]] constexpr bool has_fpu_frame() const noexcept {
    return (exc_return_ & kExcReturnFpuBit) == 0u;
  }

  [[nodiscard]] constexpr bool thread_mode() const noexcept {
    return (exc_return_ & kExcReturnThreadBit) != 0u;
  }

  [[nodiscard]] constexpr bool uses_psp() const noexcept {
    return (exc_return_ & kExcReturnPspBit) != 0u;
  }

  [[nodiscard]] constexpr FrameKind kind() const noexcept {
    if (!has_fpu_frame()) {
      return FrameKind::basic;
    }
    return words_.size() >= kFullFpuWords ? FrameKind::full_fpu
                                          : FrameKind::extended;
  }

  [[nodiscard]] constexpr Layout layout() const noexcept {
    return layout_for(kind());
  }

  [[nodiscard]] constexpr usize hw_base() const noexcept {
    return layout().hw_base;
  }

  [[nodiscard]] constexpr u32 word(usize index) const noexcept {
    return words_[index];
  }

  constexpr void set_word(usize index, u32 value) noexcept {
    words_[index] = value;
  }

  [[nodiscard]] constexpr u32 r4() const noexcept { return word(kR4); }
  [[nodiscard]] constexpr u32 r5() const noexcept { return word(kR5); }
  [[nodiscard]] constexpr u32 r6() const noexcept { return word(kR6); }
  [[nodiscard]] constexpr u32 r7() const noexcept { return word(kR7); }
  [[nodiscard]] constexpr u32 r8() const noexcept { return word(kR8); }
  [[nodiscard]] constexpr u32 r9() const noexcept { return word(kR9); }
  [[nodiscard]] constexpr u32 r10() const noexcept { return word(kR10); }
  [[nodiscard]] constexpr u32 r11() const noexcept { return word(kR11); }

  [[nodiscard]] constexpr u32 r0() const noexcept { return word(hw_base()); }
  [[nodiscard]] constexpr u32 r1() const noexcept {
    return word(hw_base() + 1u);
  }
  [[nodiscard]] constexpr u32 r2() const noexcept {
    return word(hw_base() + 2u);
  }
  [[nodiscard]] constexpr u32 r3() const noexcept {
    return word(hw_base() + 3u);
  }
  [[nodiscard]] constexpr u32 r12() const noexcept {
    return word(hw_base() + 4u);
  }
  [[nodiscard]] constexpr u32 lr() const noexcept {
    return word(hw_base() + 5u);
  }
  [[nodiscard]] constexpr u32 pc() const noexcept {
    return word(hw_base() + 6u);
  }
  [[nodiscard]] constexpr u32 xpsr() const noexcept {
    return word(hw_base() + 7u);
  }

  [[nodiscard]] constexpr u32 s16() const noexcept {
    return has_callee_fpu(kind()) ? word(kSoftwareWords) : 0u;
  }
  [[nodiscard]] constexpr u32 s31() const noexcept {
    return has_callee_fpu(kind()) ? word(kSoftwareWords + 15u) : 0u;
  }
  [[nodiscard]] constexpr u32 s0() const noexcept {
    return has_hardware_fpu(kind()) ? word(layout().fpu_base) : 0u;
  }
  [[nodiscard]] constexpr u32 s15() const noexcept {
    return has_hardware_fpu(kind()) ? word(layout().fpu_base + 15u) : 0u;
  }
  [[nodiscard]] constexpr u32 fpscr() const noexcept {
    return has_hardware_fpu(kind()) ? word(layout().fpscr) : 0u;
  }

  // Layout contract: an all-ones marker, a return to thread mode on PSP, and
  // a frame length that agrees with EXC_RETURN bit 4.
  [[nodiscard]] constexpr bool layout_valid() const noexcept {
    const usize count = words_.size();
    if ((exc_return_ & kExcReturnMarkerMask) != kExcReturnMarker) {
      return false;
    }
    if (!thread_mode() || !uses_psp()) {
      return false;
    }
    if (count == kBasicWords) {
      return (exc_return_ & kExcReturnFpuBit) != 0u;
    }
    if (count == kExtendedWords || count == kFullFpuWords) {
      return (exc_return_ & kExcReturnFpuBit) == 0u;
    }
    return false;
  }

  [[nodiscard]] constexpr bool valid() const noexcept {
    if (!layout_valid()) {
      return false;
    }
    const usize base = hw_base();
    if ((word(base + 6u) & kThumbBit) == 0u) {
      return false;
    }
    return (word(base + 7u) & kXpsrThumb) != 0u;
  }

  // Zero the frame, install the entry point and the exit trampoline, and set
  // the architectural Thumb state. Both addresses must already have bit 0 set.
  [[nodiscard]] constexpr bool initialize(u32 entry, u32 exit_address) noexcept {
    if (!layout_valid()) {
      return false;
    }
    if ((entry & kThumbBit) == 0u || (exit_address & kThumbBit) == 0u) {
      return false;
    }
    const usize count = words_.size();
    for (usize index = 0u; index < count; ++index) {
      words_[index] = 0u;
    }
    const usize base = hw_base();
    set_word(base + 5u, exit_address);
    set_word(base + 6u, entry);
    set_word(base + 7u, kXpsrThumb);
    return valid();
  }

  constexpr void fill(u32 pattern) noexcept {
    const usize count = words_.size();
    for (usize index = 0u; index < count; ++index) {
      words_[index] = pattern ^ static_cast<u32>(index);
    }
  }

 private:
  std::span<u32> words_{};
  u32 exc_return_{kExcReturnThreadPspBasic};
};

// ---------------------------------------------------------------------------
//  Stack paint helpers — the high-water mark is the lowest word still holding
//  the paint pattern; every word above it was touched by the task.
// ---------------------------------------------------------------------------
inline constexpr u32 kStackPaint = 0xA5A5'A5A5u;

constexpr void paint_stack(std::span<u32> stack,
                           u32 pattern = kStackPaint) noexcept {
  for (usize index = 0u; index < stack.size(); ++index) {
    stack[index] = pattern;
  }
}

[[nodiscard]] constexpr usize stack_high_water(std::span<u32> stack,
                                               u32 pattern = kStackPaint) noexcept {
  usize index = 0u;
  while (index < stack.size() && stack[index] == pattern) {
    ++index;
  }
  return index;
}

// ---------------------------------------------------------------------------
//  MiniTcb — the saved context and the ready-list links.
//
//  sp_index is an index into the caller's stack array, never a pointer: the
//  model refuses odd indices, so the saved SP keeps the 8-byte alignment the
//  AAPCS requires. stack[0] is the base guard; a frame must leave that word
//  and at least one word of headroom untouched.
// ---------------------------------------------------------------------------
struct MiniTcb {
  static constexpr u32 kCanary = 0xC0DE'CAFEu;

  const char* name{nullptr};
  std::span<u32> stack{};
  usize sp_index{0u};
  Priority priority{0u};
  TaskState state{TaskState::dormant};
  FrameKind frame_kind{FrameKind::basic};
  u32 exc_return{ContextFrame::kExcReturnThreadPspBasic};
  u32 switches{0u};
  bool fpu_live{false};

  [[nodiscard]] constexpr usize frame_word_count() const noexcept {
    return frame_words(frame_kind);
  }

  [[nodiscard]] constexpr usize used_words() const noexcept {
    return stack.size() >= sp_index ? stack.size() - sp_index : 0u;
  }

  [[nodiscard]] constexpr usize free_words() const noexcept {
    return sp_index < stack.size() ? sp_index : 0u;
  }

  [[nodiscard]] constexpr bool frame_fits() const noexcept {
    if (stack.empty()) {
      return false;
    }
    if ((sp_index & 1u) != 0u) {
      return false;
    }
    if (sp_index > stack.size()) {
      return false;
    }
    if (sp_index == 0u) {
      return false;
    }
    return (stack.size() - sp_index) >= frame_word_count();
  }

  [[nodiscard]] constexpr ContextFrame frame() const noexcept {
    if (!frame_fits()) {
      return ContextFrame{};
    }
    return ContextFrame(stack.subspan(sp_index, frame_word_count()),
                        exc_return);
  }

  [[nodiscard]] constexpr bool canary_ok() const noexcept {
    return !stack.empty() && stack.front() == kCanary;
  }

  // The stored frame, the EXC_RETURN value, and the FPU flag must agree. A
  // task that used the FPU cannot be described by a 16-word basic frame.
  [[nodiscard]] constexpr bool consistent() const noexcept {
    if (fpu_live && frame_kind == FrameKind::basic) {
      return false;
    }
    if (exc_return != ContextFrame::exc_return_for(frame_kind, true, true)) {
      return false;
    }
    return frame().valid();
  }
};

// ---------------------------------------------------------------------------
//  TaskSpec — the input to MiniKernel::add_task.
// ---------------------------------------------------------------------------
struct TaskSpec {
  const char* name{nullptr};
  Priority priority{0u};
  std::span<u32> stack{};
  FrameKind frame_kind{FrameKind::basic};
  u32 entry{0u};
  u32 exit_address{0u};
};

inline constexpr u8 kNoPriority = 0xFFu;

// Lowest set bit of a 32-bit mask. Five conditional shifts replace a table or
// a count-trailing-zeros instruction, so the function stays constexpr and has
// no architecture dependency. A zero mask yields kNoPriority.
[[nodiscard]] constexpr u8 lowest_set_index(u32 bits) noexcept {
  if (bits == 0u) {
    return kNoPriority;
  }
  u8 index = 0u;
  u32 value = bits;
  if ((value & 0x0000'FFFFu) == 0u) {
    value >>= 16u;
    index = static_cast<u8>(index + 16u);
  }
  if ((value & 0x0000'00FFu) == 0u) {
    value >>= 8u;
    index = static_cast<u8>(index + 8u);
  }
  if ((value & 0x0000'000Fu) == 0u) {
    value >>= 4u;
    index = static_cast<u8>(index + 4u);
  }
  if ((value & 0x0000'0003u) == 0u) {
    value >>= 2u;
    index = static_cast<u8>(index + 2u);
  }
  if ((value & 0x0000'0001u) == 0u) {
    index = static_cast<u8>(index + 1u);
  }
  return index;
}

// ---------------------------------------------------------------------------
//  SchedulerLists — 32 priority levels, one doubly linked ready list each.
//
//  The bitmap names the highest-priority non-empty list; its head is the task
//  that runs next at that priority. insert, remove, best, and contains are all
//  O(1) in the number of tasks; the bitmap search is a fixed five-step
//  sequence, not a loop over the ready set.
// ---------------------------------------------------------------------------
template <usize Capacity>
class SchedulerLists {
 public:
  static_assert(Capacity > 0u, "a scheduler list needs at least one slot");
  static_assert(Capacity < static_cast<usize>(kInvalidTask),
                "task capacity must leave room for kInvalidTask");

  static constexpr usize kPriorityLevels = 32u;
  static constexpr TaskId kNone = kInvalidTask;

  SchedulerLists() noexcept {
    for (usize index = 0u; index < kPriorityLevels; ++index) {
      head_[index] = kNone;
      tail_[index] = kNone;
    }
    for (usize index = 0u; index < Capacity; ++index) {
      next_[index] = kNone;
      prev_[index] = kNone;
    }
  }

  SchedulerLists(const SchedulerLists&) = delete;
  SchedulerLists& operator=(const SchedulerLists&) = delete;

  [[nodiscard]] bool insert(TaskId id, Priority priority) noexcept {
    const usize index = static_cast<usize>(id);
    if (index >= Capacity || priority >= kPriorityLevels || present_[index]) {
      return false;
    }
    present_[index] = true;
    priority_[index] = priority;
    next_[index] = kNone;
    prev_[index] = tail_[priority];
    const TaskId tail = tail_[priority];
    if (tail == kNone) {
      head_[priority] = id;
    } else {
      next_[static_cast<usize>(tail)] = id;
    }
    tail_[priority] = id;
    mask_ |= (u32{1} << priority);
    ++count_;
    return true;
  }

  [[nodiscard]] bool remove(TaskId id) noexcept {
    const usize index = static_cast<usize>(id);
    if (index >= Capacity || !present_[index]) {
      return false;
    }
    const Priority priority = priority_[index];
    const TaskId previous = prev_[index];
    const TaskId following = next_[index];
    if (previous == kNone) {
      head_[priority] = following;
    } else {
      next_[static_cast<usize>(previous)] = following;
    }
    if (following == kNone) {
      tail_[priority] = previous;
    } else {
      prev_[static_cast<usize>(following)] = previous;
    }
    present_[index] = false;
    next_[index] = kNone;
    prev_[index] = kNone;
    if (head_[priority] == kNone) {
      mask_ &= ~(u32{1} << priority);
    }
    --count_;
    return true;
  }

  [[nodiscard]] TaskId best() const noexcept {
    const u8 priority = lowest_set_index(mask_);
    if (priority == kNoPriority) {
      return kNone;
    }
    return head_[priority];
  }

  [[nodiscard]] TaskId head(Priority priority) const noexcept {
    return priority < kPriorityLevels ? head_[priority] : kNone;
  }

  [[nodiscard]] bool contains(TaskId id) const noexcept {
    const usize index = static_cast<usize>(id);
    return index < Capacity && present_[index];
  }

  [[nodiscard]] Priority priority_of(TaskId id) const noexcept {
    if (!contains(id)) {
      return kNoPriority;
    }
    return priority_[static_cast<usize>(id)];
  }

  [[nodiscard]] usize size() const noexcept { return count_; }
  [[nodiscard]] bool empty() const noexcept { return count_ == 0u; }
  [[nodiscard]] u32 mask() const noexcept { return mask_; }

 private:
  std::array<TaskId, kPriorityLevels> head_{};
  std::array<TaskId, kPriorityLevels> tail_{};
  std::array<TaskId, Capacity> next_{};
  std::array<TaskId, Capacity> prev_{};
  std::array<Priority, Capacity> priority_{};
  std::array<bool, Capacity> present_{};
  u32 mask_{0u};
  usize count_{0u};
};

enum class SwitchResult : u8 {
  serviced = 0u,
  deferred = 1u,
  rejected = 2u,
};

enum class PendSvOutcome : u8 {
  switched = 0u,
  no_switch = 1u,
  refused = 2u,
};

// ---------------------------------------------------------------------------
//  MiniKernel — the switch path as a state machine.
//
//  start() is the SVC restore: it validates every frame, selects the most
//  urgent ready task, installs its context, sets CONTROL.SPSEL, and leaves
//  thread mode with the task's EXC_RETURN. yield() pends PendSV; if a critical
//  section is active the request stays pending until the outermost exit.
// ---------------------------------------------------------------------------
template <usize Capacity>
class MiniKernel {
 public:
  static_assert(Capacity > 0u, "a kernel needs at least one task slot");
  static_assert(Capacity < static_cast<usize>(kInvalidTask),
                "task capacity must leave room for kInvalidTask");

  static constexpr usize kPriorityLevels =
      SchedulerLists<Capacity>::kPriorityLevels;
  static constexpr u32 kControlNpriv = 1u << 0u;
  static constexpr u32 kControlSpsel = 1u << 1u;
  static constexpr u32 kControlFpca = 1u << 2u;

  MiniKernel() noexcept = default;

  MiniKernel(const MiniKernel&) = delete;
  MiniKernel& operator=(const MiniKernel&) = delete;

  [[nodiscard]] TaskId add_task(const TaskSpec& spec) noexcept {
    if (count_ >= Capacity || spec.name == nullptr || spec.stack.empty() ||
        spec.priority >= kPriorityLevels ||
        (spec.entry & ContextFrame::kThumbBit) == 0u ||
        (spec.exit_address & ContextFrame::kThumbBit) == 0u) {
      return kInvalidTask;
    }
    const usize words = frame_words(spec.frame_kind);
    if (spec.stack.size() <= words) {
      return kInvalidTask;
    }
    usize sp = spec.stack.size() - words;
    if ((sp & 1u) != 0u) {
      --sp;
    }
    if (sp == 0u || (sp + words) > spec.stack.size()) {
      return kInvalidTask;
    }
    MiniTcb tcb{};
    tcb.name = spec.name;
    tcb.stack = spec.stack;
    tcb.sp_index = sp;
    tcb.priority = spec.priority;
    tcb.state = TaskState::ready;
    tcb.frame_kind = spec.frame_kind;
    tcb.exc_return = ContextFrame::exc_return_for(spec.frame_kind, true, true);
    tcb.fpu_live = spec.frame_kind != FrameKind::basic;
    ContextFrame frame = tcb.frame();
    if (!frame.initialize(spec.entry, spec.exit_address)) {
      return kInvalidTask;
    }
    const auto id = static_cast<TaskId>(count_);
    if (!lists_.insert(id, spec.priority)) {
      return kInvalidTask;
    }
    tcb.stack.front() = MiniTcb::kCanary;
    tasks_[count_] = tcb;
    ++count_;
    return id;
  }

  [[nodiscard]] bool start() noexcept {
    if (started_ || count_ == 0u) {
      return false;
    }
    for (usize index = 0u; index < count_; ++index) {
      if (!tasks_[index].consistent() || !tasks_[index].canary_ok()) {
        return false;
      }
    }
    const TaskId next = lists_.best();
    if (next == kInvalidTask || !load_task(next)) {
      return false;
    }
    started_ = true;
    control_ |= kControlSpsel;
    return true;
  }

  [[nodiscard]] SwitchResult yield() noexcept {
    if (!started_ || current_ == kInvalidTask) {
      return SwitchResult::rejected;
    }
    switch_pending_ = true;
    if (critical_depth_ != 0u) {
      return SwitchResult::deferred;
    }
    return service_pendsv() == PendSvOutcome::refused ? SwitchResult::rejected
                                                      : SwitchResult::serviced;
  }

  // Selecting before mutating is what makes the switch atomic in the model:
  // if the outgoing TCB is inconsistent, or the live frame is wider than the
  // TCB promises, nothing is written and the running task stays current.
  [[nodiscard]] PendSvOutcome service_pendsv() noexcept {
    if (!started_ || !switch_pending_ || critical_depth_ != 0u ||
        current_ == kInvalidTask) {
      return PendSvOutcome::refused;
    }
    switch_pending_ = false;
    MiniTcb& from = tasks_[static_cast<usize>(current_)];
    if (!from.consistent() || !from.canary_ok()) {
      return PendSvOutcome::refused;
    }
    // The running context is extended but its TCB promises a basic frame.
    // Saving now would drop S0-S15, so the switch is refused, not corrupted.
    if (live_kind_ != from.frame_kind) {
      return PendSvOutcome::refused;
    }
    const TaskId candidate = lists_.best();
    TaskId next = current_;
    if (candidate != kInvalidTask) {
      const Priority candidate_priority = lists_.priority_of(candidate);
      if (candidate_priority <= from.priority) {
        next = candidate;
      }
    }
    if (next != current_) {
      const MiniTcb& to = tasks_[static_cast<usize>(next)];
      if (!to.consistent() || !to.canary_ok()) {
        return PendSvOutcome::refused;
      }
    }
    if (!save_live(from)) {
      return PendSvOutcome::refused;
    }
    from.state = TaskState::ready;
    if (!lists_.insert(current_, from.priority)) {
      return PendSvOutcome::refused;
    }
    if (next == current_) {
      (void)lists_.remove(current_);
      from.state = TaskState::running;
      return PendSvOutcome::no_switch;
    }
    if (!load_task(next)) {
      (void)lists_.remove(current_);
      from.state = TaskState::running;
      return PendSvOutcome::refused;
    }
    ++switch_count_;
    return PendSvOutcome::switched;
  }

  // Model the hardware setting CONTROL.FPCA when the running task executes its
  // first FP instruction. On the target this is FPCCR.ASPEN/LSPEN territory;
  // the model records the fact that a basic frame is no longer sufficient.
  void note_fpu_used() noexcept {
    if (current_ == kInvalidTask) {
      return;
    }
    if (live_kind_ == FrameKind::basic) {
      live_kind_ = FrameKind::extended;
    }
    tasks_[static_cast<usize>(current_)].fpu_live = true;
  }

  void enter_critical() noexcept { ++critical_depth_; }

  void exit_critical() noexcept {
    if (critical_depth_ == 0u) {
      return;
    }
    --critical_depth_;
    if (critical_depth_ == 0u && switch_pending_) {
      (void)service_pendsv();
    }
  }

  [[nodiscard]] bool in_critical() const noexcept {
    return critical_depth_ != 0u;
  }

  [[nodiscard]] TaskId current() const noexcept { return current_; }
  [[nodiscard]] bool started() const noexcept { return started_; }
  [[nodiscard]] u32 switch_count() const noexcept { return switch_count_; }
  [[nodiscard]] u32 critical_depth() const noexcept { return critical_depth_; }
  [[nodiscard]] bool switch_pending() const noexcept { return switch_pending_; }
  [[nodiscard]] u32 control() const noexcept { return control_; }
  [[nodiscard]] u32 exc_return() const noexcept { return exc_return_; }
  [[nodiscard]] usize task_count() const noexcept { return count_; }
  [[nodiscard]] FrameKind live_kind() const noexcept { return live_kind_; }

  [[nodiscard]] TaskId best_ready() const noexcept { return lists_.best(); }

  [[nodiscard]] const SchedulerLists<Capacity>& lists() const noexcept {
    return lists_;
  }

  [[nodiscard]] const MiniTcb* task(TaskId id) const noexcept {
    const usize index = static_cast<usize>(id);
    return index < count_ ? &tasks_[index] : nullptr;
  }

  [[nodiscard]] MiniTcb* task(TaskId id) noexcept {
    const usize index = static_cast<usize>(id);
    return index < count_ ? &tasks_[index] : nullptr;
  }

  [[nodiscard]] ContextFrame live_frame() noexcept {
    return ContextFrame(
        std::span<u32>(live_words_.data(), frame_words(live_kind_)),
        live_exc_return_);
  }

  [[nodiscard]] std::span<u32> psp() const noexcept {
    if (current_ == kInvalidTask) {
      return {};
    }
    const MiniTcb& tcb = tasks_[static_cast<usize>(current_)];
    if (!tcb.frame_fits()) {
      return {};
    }
    return tcb.stack.subspan(tcb.sp_index, tcb.frame_word_count());
  }

 private:
  // No-fail copy from the live register file into the outgoing TCB. The size
  // was validated by the caller.
  [[nodiscard]] bool save_live(const MiniTcb& tcb) noexcept {
    ContextFrame destination = tcb.frame();
    if (destination.words().size() != frame_words(live_kind_)) {
      return false;
    }
    std::span<u32> words = destination.words();
    const usize count = words.size();
    for (usize index = 0u; index < count; ++index) {
      words[index] = live_words_[index];
    }
    return true;
  }

  [[nodiscard]] bool load_task(TaskId id) noexcept {
    MiniTcb* tcb = task(id);
    if (tcb == nullptr || !tcb->consistent() || !lists_.contains(id)) {
      return false;
    }
    if (!lists_.remove(id)) {
      return false;
    }
    const ContextFrame source = tcb->frame();
    const usize count = source.words().size();
    for (usize index = 0u; index < count; ++index) {
      live_words_[index] = source.words()[index];
    }
    live_kind_ = tcb->frame_kind;
    live_exc_return_ = tcb->exc_return;
    exc_return_ = tcb->exc_return;
    tcb->state = TaskState::running;
    current_ = id;
    ++tcb->switches;
    return true;
  }

  std::array<MiniTcb, Capacity> tasks_{};
  SchedulerLists<Capacity> lists_{};
  std::array<u32, ContextFrame::kMaxWords> live_words_{};
  FrameKind live_kind_{FrameKind::basic};
  u32 live_exc_return_{ContextFrame::kExcReturnThreadPspBasic};
  TaskId current_{kInvalidTask};
  usize count_{0u};
  u32 switch_count_{0u};
  u32 critical_depth_{0u};
  u32 control_{0u};
  u32 exc_return_{ContextFrame::kExcReturnHandlerMspBasic};
  bool switch_pending_{false};
  bool started_{false};
};

}  // namespace embedded::rtos