// ---------------------------------------------------------------------------
//  test_ch07.cpp — executable form of the Chapter 7 invariants.
//
//  The chapter claims six things a reader can break:
//    1. A saved frame is legal only if its length, its EXC_RETURN value, its
//       Thumb bits, and its 8-byte stack alignment all agree.
//    2. The first task is restored from SVC with CONTROL.SPSEL set and an
//       EXC_RETURN that returns to thread mode on PSP.
//    3. A switch preserves the callee-saved words of both tasks and moves the
//       saved stack pointer; equal priorities rotate, urgent priorities win.
//    4. A PendSV request made inside a critical section stays pending until the
//       outermost exit and never switches early.
//    5. A live extended FP context with a basic-frame TCB is refused, not
//       truncated; a matching extended frame round-trips S0-S15 and FPSCR.
//    6. A corrupted stack-base canary stops the switch before any write.
//
//  The test never executes target assembly. It exercises the same layout and
//  ordering rules the PendSV prologue must obey.
// ---------------------------------------------------------------------------

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "rtos/ch07_mini_kernel.hpp"
#include "test_support.hpp"

namespace {

using embedded::rtos::ContextFrame;
using embedded::rtos::FrameKind;
using embedded::rtos::MiniKernel;
using embedded::rtos::MiniTcb;
using embedded::rtos::PendSvOutcome;
using embedded::rtos::Priority;
using embedded::rtos::SchedulerLists;
using embedded::rtos::SwitchResult;
using embedded::rtos::TaskId;
using embedded::rtos::TaskSpec;
using embedded::rtos::TaskState;
using embedded::rtos::kInvalidTask;
using embedded::rtos::kNoPriority;
using embedded::rtos::frame_words;
using embedded::rtos::has_callee_fpu;
using embedded::rtos::has_hardware_fpu;
using embedded::rtos::lowest_set_index;
using embedded::rtos::paint_stack;
using embedded::rtos::stack_high_water;

constexpr embedded::u32 kEntry = 0x0000'0101u;
constexpr embedded::u32 kExit = 0x0000'0201u;
constexpr embedded::usize kStackWords = 96u;
using Stack = std::array<embedded::u32, kStackWords>;

[[nodiscard]] TaskSpec spec(const char* name, Priority priority,
                            std::span<embedded::u32> stack,
                            FrameKind kind = FrameKind::basic) {
  return TaskSpec{name, priority, stack, kind, kEntry, kExit};
}

void check_encodings() {
  CHECK(ContextFrame::kExcReturnThreadPspBasic == 0xFFFF'FFFD);
  CHECK(ContextFrame::kExcReturnThreadPspExtended == 0xFFFF'FFED);
  CHECK(ContextFrame::kExcReturnHandlerMspBasic == 0xFFFF'FFF1);
  CHECK(ContextFrame::kExcReturnThreadMspBasic == 0xFFFF'FFF9);

  CHECK(ContextFrame::exc_return_for(FrameKind::basic, true, true) ==
        ContextFrame::kExcReturnThreadPspBasic);
  CHECK(ContextFrame::exc_return_for(FrameKind::extended, true, true) ==
        ContextFrame::kExcReturnThreadPspExtended);
  CHECK(ContextFrame::exc_return_for(FrameKind::full_fpu, true, true) ==
        ContextFrame::kExcReturnThreadPspExtended);
  CHECK(ContextFrame::exc_return_for(FrameKind::basic, true, false) ==
        ContextFrame::kExcReturnThreadMspBasic);
  CHECK(ContextFrame::exc_return_for(FrameKind::basic, false, false) ==
        ContextFrame::kExcReturnHandlerMspBasic);

  CHECK(frame_words(FrameKind::basic) == 16u);
  CHECK(frame_words(FrameKind::extended) == 34u);
  CHECK(frame_words(FrameKind::full_fpu) == 50u);
  CHECK(!has_hardware_fpu(FrameKind::basic));
  CHECK(has_hardware_fpu(FrameKind::extended));
  CHECK(has_callee_fpu(FrameKind::full_fpu));
  CHECK(!has_callee_fpu(FrameKind::extended));
}

void check_offsets_and_initialise() {
  CHECK(ContextFrame::kBasicWords == 16u);
  CHECK(ContextFrame::kExtendedWords == 34u);
  CHECK(ContextFrame::kFullFpuWords == 50u);

  alignas(8) Stack stack{};
  paint_stack(stack);
  const std::span<embedded::u32> all(stack);
  for (embedded::usize index = 80u; index < kStackWords; ++index) {
    stack[index] = 0u;
  }

  ContextFrame basic(all.subspan(80u, 16u),
                     ContextFrame::kExcReturnThreadPspBasic);
  CHECK(basic.kind() == FrameKind::basic);
  CHECK(basic.layout().hw_base == 8u);
  CHECK(basic.layout_valid());
  CHECK(!basic.valid());

  CHECK(basic.initialize(kEntry, kExit));
  CHECK(basic.r0() == 0u);
  CHECK(basic.r4() == 0u);
  CHECK(basic.r12() == 0u);
  CHECK(basic.lr() == kExit);
  CHECK(basic.pc() == kEntry);
  CHECK(basic.xpsr() == ContextFrame::kXpsrThumb);
  CHECK(basic.valid());
  CHECK(basic.s0() == 0u);
  CHECK(basic.s16() == 0u);
  CHECK(stack[0] == embedded::rtos::kStackPaint);

  ContextFrame extended(all.subspan(62u, 34u),
                        ContextFrame::kExcReturnThreadPspExtended);
  CHECK(extended.kind() == FrameKind::extended);
  CHECK(extended.layout().fpu_base == 8u);
  CHECK(extended.layout().fpscr == 24u);
  CHECK(extended.layout().reserved == 25u);
  CHECK(extended.layout().hw_base == 26u);
  CHECK(extended.layout_valid());
  CHECK(extended.initialize(kEntry, kExit));
  CHECK(extended.pc() == kEntry);
  CHECK(extended.s0() == 0u);
  CHECK(extended.fpscr() == 0u);
  extended.set_word(8u, 0x3F80'0000u);
  extended.set_word(23u, 0x4000'0000u);
  extended.set_word(24u, 0x0300'0000u);
  CHECK(extended.s0() == 0x3F80'0000u);
  CHECK(extended.s15() == 0x4000'0000u);
  CHECK(extended.fpscr() == 0x0300'0000u);
  CHECK(extended.s16() == 0u);
  CHECK(extended.valid());

  ContextFrame full(all.subspan(46u, 50u),
                    ContextFrame::kExcReturnThreadPspExtended);
  CHECK(full.kind() == FrameKind::full_fpu);
  CHECK(full.layout().fpu_base == 24u);
  CHECK(full.layout().fpscr == 40u);
  CHECK(full.layout().reserved == 41u);
  CHECK(full.layout().hw_base == 42u);
  CHECK(full.initialize(kEntry, kExit));
  CHECK(full.pc() == kEntry);
  full.set_word(8u, 0xAAAA'0001u);
  full.set_word(23u, 0xBBBB'0002u);
  full.set_word(24u, 0x3F80'0000u);
  full.set_word(39u, 0x4000'0000u);
  full.set_word(40u, 0x0300'0000u);
  CHECK(full.s16() == 0xAAAA'0001u);
  CHECK(full.s31() == 0xBBBB'0002u);
  CHECK(full.s0() == 0x3F80'0000u);
  CHECK(full.s15() == 0x4000'0000u);
  CHECK(full.fpscr() == 0x0300'0000u);
  CHECK(full.valid());
}

void check_mismatches_rejected() {
  alignas(8) Stack stack{};
  const std::span<embedded::u32> all(stack);

  ContextFrame wrong_basic(all.subspan(80u, 16u),
                           ContextFrame::kExcReturnThreadPspExtended);
  CHECK(!wrong_basic.layout_valid());
  CHECK(!wrong_basic.initialize(kEntry, kExit));

  ContextFrame wrong_extended(all.subspan(62u, 34u),
                              ContextFrame::kExcReturnThreadPspBasic);
  CHECK(!wrong_extended.layout_valid());

  ContextFrame wrong_full(all.subspan(46u, 50u),
                          ContextFrame::kExcReturnThreadPspBasic);
  CHECK(!wrong_full.layout_valid());

  ContextFrame wrong_length(all.subspan(80u, 15u),
                            ContextFrame::kExcReturnThreadPspBasic);
  CHECK(!wrong_length.layout_valid());

  ContextFrame handler_frame(all.subspan(80u, 16u),
                             ContextFrame::kExcReturnHandlerMspBasic);
  CHECK(!handler_frame.layout_valid());

  ContextFrame msp_frame(all.subspan(80u, 16u),
                         ContextFrame::kExcReturnThreadMspBasic);
  CHECK(!msp_frame.layout_valid());

  ContextFrame frame(all.subspan(80u, 16u),
                     ContextFrame::kExcReturnThreadPspBasic);
  CHECK(!frame.initialize(0x0000'0100u, kExit));
  CHECK(!frame.initialize(kEntry, 0x0000'0200u));
  CHECK(frame.initialize(kEntry, kExit));
  CHECK(frame.valid());
  frame.set_word(14u, 0x0000'0100u);
  CHECK(!frame.valid());
  frame.set_word(14u, kEntry);
  frame.set_word(15u, 0u);
  CHECK(!frame.valid());
}

void check_tcb_guards() {
  alignas(8) Stack stack{};
  paint_stack(stack);
  const std::span<embedded::u32> all(stack);

  ContextFrame frame(all.subspan(80u, 16u),
                     ContextFrame::kExcReturnThreadPspBasic);
  CHECK(frame.initialize(kEntry, kExit));
  stack[0] = MiniTcb::kCanary;

  MiniTcb tcb{};
  tcb.stack = all;
  tcb.sp_index = 80u;
  tcb.frame_kind = FrameKind::basic;
  tcb.exc_return = ContextFrame::kExcReturnThreadPspBasic;

  CHECK(tcb.frame_fits());
  CHECK(tcb.used_words() == 16u);
  CHECK(tcb.free_words() == 80u);
  CHECK(tcb.frame_word_count() == 16u);
  CHECK(tcb.canary_ok());
  CHECK(tcb.consistent());
  CHECK(tcb.frame().r4() == 0u);

  tcb.fpu_live = true;
  CHECK(!tcb.consistent());
  tcb.fpu_live = false;
  tcb.exc_return = ContextFrame::kExcReturnThreadPspExtended;
  CHECK(!tcb.consistent());
  tcb.exc_return = ContextFrame::kExcReturnThreadPspBasic;

  tcb.sp_index = 79u;
  CHECK(!tcb.frame_fits());
  tcb.sp_index = 0u;
  CHECK(!tcb.frame_fits());
  tcb.sp_index = 90u;
  CHECK(!tcb.frame_fits());
  tcb.sp_index = 96u;
  CHECK(!tcb.frame_fits());
  tcb.sp_index = 80u;
  CHECK(tcb.frame_fits());

  stack[0] = 0xDEAD'BEEFu;
  CHECK(!tcb.canary_ok());

  alignas(8) Stack fresh{};
  paint_stack(fresh);
  CHECK(stack_high_water(fresh) == kStackWords);
  for (embedded::usize index = 60u; index < kStackWords; ++index) {
    fresh[index] = 0x1234'5678u;
  }
  CHECK(stack_high_water(fresh) == 60u);
  paint_stack(fresh, 0x5A5A'5A5Au);
  CHECK(stack_high_water(fresh, 0x5A5A'5A5Au) == kStackWords);
  fresh[95] = 0u;
  CHECK(stack_high_water(fresh, 0x5A5A'5A5Au) == 95u);
}

void check_ready_lists() {
  SchedulerLists<8> lists{};
  CHECK(lists.empty());
  CHECK(lists.best() == kInvalidTask);

  CHECK(lists.insert(0u, 5u));
  CHECK(lists.insert(1u, 2u));
  CHECK(lists.insert(2u, 5u));
  CHECK(lists.size() == 3u);
  CHECK(lists.best() == 1u);
  CHECK(lists.head(5u) == 0u);
  CHECK(lists.head(2u) == 1u);
  CHECK(lists.priority_of(2u) == 5u);
  CHECK(lists.contains(2u));
  CHECK(!lists.contains(3u));
  CHECK(lists.mask() == ((embedded::u32{1} << 5u) | (embedded::u32{1} << 2u)));

  CHECK(!lists.insert(2u, 5u));
  CHECK(!lists.insert(3u, 32u));
  CHECK(!lists.insert(8u, 1u));

  CHECK(lists.remove(1u));
  CHECK(lists.best() == 0u);
  CHECK(lists.priority_of(1u) == kNoPriority);
  CHECK(!lists.remove(1u));
  CHECK(lists.remove(0u));
  CHECK(lists.head(5u) == 2u);
  CHECK(lists.remove(2u));
  CHECK(lists.empty());
  CHECK(lists.mask() == 0u);
  CHECK(!lists.remove(0u));

  CHECK(lowest_set_index(0u) == kNoPriority);
  CHECK(lowest_set_index(1u) == 0u);
  CHECK(lowest_set_index(0x10u) == 4u);
  CHECK(lowest_set_index(0x0001'0000u) == 16u);
  CHECK(lowest_set_index(0x8000'0000u) == 31u);

  SchedulerLists<8> fifo{};
  CHECK(fifo.insert(0u, 3u));
  CHECK(fifo.insert(1u, 3u));
  CHECK(fifo.insert(2u, 3u));
  CHECK(fifo.best() == 0u);
  CHECK(fifo.remove(0u));
  CHECK(fifo.best() == 1u);
  CHECK(fifo.remove(1u));
  CHECK(fifo.best() == 2u);
}

void check_first_task_start() {
  alignas(8) std::array<Stack, 3> stacks{};
  MiniKernel<3> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  const TaskId c = kernel.add_task(spec("C", 1u, stacks[2]));
  CHECK(a == 0u);
  CHECK(b == 1u);
  CHECK(c == 2u);
  CHECK(kernel.task_count() == 3u);
  CHECK(!kernel.started());
  CHECK(kernel.current() == kInvalidTask);
  CHECK(kernel.best_ready() == c);

  CHECK(kernel.start());
  CHECK(kernel.started());
  CHECK(kernel.current() == c);
  CHECK(kernel.task(c)->state == TaskState::running);
  CHECK(kernel.task(a)->state == TaskState::ready);
  CHECK(kernel.best_ready() == a);
  CHECK(kernel.lists().size() == 2u);
  CHECK(kernel.switch_count() == 0u);
  CHECK((kernel.control() & MiniKernel<3>::kControlSpsel) != 0u);
  CHECK(kernel.exc_return() == ContextFrame::kExcReturnThreadPspBasic);
  CHECK(kernel.task(c)->frame().pc() == kEntry);
  CHECK(kernel.task(c)->frame().lr() == kExit);
  CHECK(kernel.psp().size() == 16u);
  CHECK(kernel.psp().data() == stacks[2].data() + 80u);
  CHECK(!kernel.start());
  CHECK(kernel.switch_count() == 0u);
}

void check_round_robin_and_preservation() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);

  kernel.live_frame().set_word(ContextFrame::kR4, 0x1111'1111u);
  kernel.live_frame().set_word(ContextFrame::kR10, 0x1010'1010u);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == b);
  CHECK(kernel.switch_count() == 1u);
  CHECK(kernel.task(a)->frame().r4() == 0x1111'1111u);
  CHECK(kernel.task(a)->frame().r10() == 0x1010'1010u);
  CHECK(kernel.task(a)->state == TaskState::ready);
  CHECK(kernel.psp().data() == stacks[1].data() + 80u);

  kernel.live_frame().set_word(ContextFrame::kR4, 0x2222'2222u);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_count() == 2u);
  CHECK(kernel.task(b)->frame().r4() == 0x2222'2222u);
  CHECK(kernel.live_frame().r4() == 0x1111'1111u);

  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == b);
  CHECK(kernel.switch_count() == 3u);
  CHECK(kernel.live_frame().r4() == 0x2222'2222u);
  CHECK(kernel.task(a)->state == TaskState::ready);
  CHECK(kernel.task(b)->state == TaskState::running);
}

void check_single_task_no_switch() {
  alignas(8) Stack stack{};
  MiniKernel<1> kernel{};
  const TaskId a = kernel.add_task(spec("A", 3u, stack));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_count() == 0u);
  CHECK(!kernel.switch_pending());
  CHECK(kernel.lists().empty());
  CHECK(kernel.task(a)->state == TaskState::running);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.switch_count() == 0u);
}

void check_late_task_preempts() {
  alignas(8) std::array<Stack, 3> stacks{};
  MiniKernel<3> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  CHECK(b == 1u);
  CHECK(kernel.start());
  CHECK(kernel.current() == a);

  const TaskId c = kernel.add_task(spec("C", 1u, stacks[2]));
  CHECK(c == 2u);
  CHECK(kernel.current() == a);
  CHECK(kernel.best_ready() == c);

  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == c);
  CHECK(kernel.switch_count() == 1u);
  CHECK(kernel.best_ready() == b);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == c);
  CHECK(kernel.switch_count() == 1u);
  CHECK(kernel.lists().size() == 2u);
}

void check_critical_section_defers() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);

  kernel.enter_critical();
  CHECK(kernel.critical_depth() == 1u);
  CHECK(kernel.in_critical());
  CHECK(kernel.yield() == SwitchResult::deferred);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_pending());
  CHECK(kernel.switch_count() == 0u);

  kernel.enter_critical();
  CHECK(kernel.critical_depth() == 2u);
  CHECK(kernel.yield() == SwitchResult::deferred);

  kernel.exit_critical();
  CHECK(kernel.critical_depth() == 1u);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_pending());
  CHECK(kernel.switch_count() == 0u);

  kernel.exit_critical();
  CHECK(kernel.critical_depth() == 0u);
  CHECK(!kernel.switch_pending());
  CHECK(kernel.current() == b);
  CHECK(kernel.switch_count() == 1u);

  kernel.exit_critical();
  CHECK(kernel.critical_depth() == 0u);
  CHECK(kernel.current() == b);
}

void check_fpu_hazard_refused() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);
  kernel.live_frame().set_word(ContextFrame::kR4, 0xDEAD'0000u);

  kernel.note_fpu_used();
  CHECK(kernel.live_kind() == FrameKind::extended);
  CHECK(!kernel.task(a)->consistent());
  CHECK(kernel.task(b)->consistent());
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_count() == 0u);
  CHECK(!kernel.switch_pending());
  CHECK(kernel.task(a)->state == TaskState::running);
  CHECK(kernel.task(a)->frame().r4() == 0u);
  CHECK(kernel.live_frame().r4() == 0xDEAD'0000u);
}

void check_extended_frame_round_trip() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId e =
      kernel.add_task(spec("E", 5u, stacks[0], FrameKind::extended));
  const TaskId f =
      kernel.add_task(spec("F", 5u, stacks[1], FrameKind::extended));
  CHECK(kernel.start());
  CHECK(kernel.current() == e);
  CHECK(kernel.live_kind() == FrameKind::extended);
  CHECK(kernel.exc_return() == ContextFrame::kExcReturnThreadPspExtended);
  CHECK(kernel.psp().size() == 34u);
  CHECK(kernel.psp().data() == stacks[0].data() + 62u);

  kernel.note_fpu_used();
  CHECK(kernel.task(e)->consistent());
  kernel.live_frame().set_word(ContextFrame::kR4, 0x4444'0000u);
  kernel.live_frame().set_word(8u, 0x3F80'0000u);
  kernel.live_frame().set_word(23u, 0x4000'0000u);
  kernel.live_frame().set_word(24u, 0x0300'0000u);

  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == f);
  CHECK(kernel.switch_count() == 1u);
  CHECK(kernel.task(e)->frame().s0() == 0x3F80'0000u);
  CHECK(kernel.task(e)->frame().s15() == 0x4000'0000u);
  CHECK(kernel.task(e)->frame().fpscr() == 0x0300'0000u);
  CHECK(kernel.task(e)->frame().r4() == 0x4444'0000u);
  CHECK(kernel.live_frame().s0() == 0u);
  CHECK(kernel.live_frame().r4() == 0u);

  kernel.live_frame().set_word(8u, 0xBF80'0000u);
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == e);
  CHECK(kernel.switch_count() == 2u);
  CHECK(kernel.live_frame().s0() == 0x3F80'0000u);
  CHECK(kernel.live_frame().r4() == 0x4444'0000u);
  CHECK(kernel.task(f)->frame().s0() == 0xBF80'0000u);
}

void check_mixed_frames_switch() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId e =
      kernel.add_task(spec("E", 5u, stacks[1], FrameKind::extended));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);
  CHECK(kernel.exc_return() == ContextFrame::kExcReturnThreadPspBasic);

  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == e);
  CHECK(kernel.live_kind() == FrameKind::extended);
  CHECK(kernel.exc_return() == ContextFrame::kExcReturnThreadPspExtended);
  CHECK(kernel.task(a)->frame().kind() == FrameKind::basic);

  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == a);
  CHECK(kernel.live_kind() == FrameKind::basic);
  CHECK(kernel.exc_return() == ContextFrame::kExcReturnThreadPspBasic);
  CHECK(kernel.task(e)->frame().kind() == FrameKind::extended);
}

void check_canary_blocks_switch() {
  alignas(8) std::array<Stack, 2> stacks{};
  MiniKernel<2> kernel{};
  const TaskId a = kernel.add_task(spec("A", 5u, stacks[0]));
  const TaskId b = kernel.add_task(spec("B", 5u, stacks[1]));
  CHECK(kernel.start());
  CHECK(kernel.current() == a);
  kernel.live_frame().set_word(ContextFrame::kR4, 0x7777'0000u);

  stacks[0][0] = 0xDEAD'BEEFu;
  CHECK(!kernel.task(a)->canary_ok());
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_count() == 0u);
  CHECK(!kernel.switch_pending());
  CHECK(kernel.task(a)->frame().r4() == 0u);
  CHECK(kernel.live_frame().r4() == 0x7777'0000u);

  stacks[0][0] = MiniTcb::kCanary;
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == b);
  CHECK(kernel.switch_count() == 1u);
  CHECK(kernel.task(a)->frame().r4() == 0x7777'0000u);

  stacks[1][0] = 0u;
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == b);
  CHECK(kernel.switch_count() == 1u);

  stacks[1][0] = MiniTcb::kCanary;
  CHECK(kernel.yield() == SwitchResult::serviced);
  CHECK(kernel.current() == a);
  CHECK(kernel.switch_count() == 2u);
  CHECK(kernel.live_frame().r4() == 0x7777'0000u);
}

void check_add_task_rejections() {
  alignas(8) Stack stack{};
  MiniKernel<2> kernel{};
  CHECK(kernel.add_task(spec(nullptr, 5u, stack)) == kInvalidTask);
  CHECK(kernel.add_task(spec("A", 5u, std::span<embedded::u32>{})) ==
        kInvalidTask);
  CHECK(kernel.add_task(spec("A", 32u, stack)) == kInvalidTask);
  CHECK(kernel.add_task(TaskSpec{"A", 5u, stack, FrameKind::basic,
                                 0x0000'0100u, kExit}) == kInvalidTask);
  CHECK(kernel.add_task(TaskSpec{"A", 5u, stack, FrameKind::basic, kEntry,
                                 0x0000'0200u}) == kInvalidTask);
  CHECK(kernel.task_count() == 0u);

  alignas(8) std::array<embedded::u32, 16> too_small{};
  CHECK(kernel.add_task(spec("A", 5u, too_small)) == kInvalidTask);
  alignas(8) std::array<embedded::u32, 17> one_free{};
  CHECK(kernel.add_task(spec("A", 5u, one_free)) == kInvalidTask);

  const TaskId a = kernel.add_task(spec("A", 5u, stack));
  const TaskId b = kernel.add_task(spec("B", 6u, stack));
  CHECK(a == 0u);
  CHECK(b == 1u);
  CHECK(kernel.task_count() == 2u);
  CHECK(kernel.add_task(spec("C", 7u, stack)) == kInvalidTask);
  CHECK(kernel.task_count() == 2u);
}

void check_minimum_full_frame_stack() {
  alignas(8) std::array<embedded::u32, 52> stack{};
  MiniKernel<1> kernel{};
  const TaskId id =
      kernel.add_task(spec("F", 2u, stack, FrameKind::full_fpu));
  CHECK(id == 0u);
  CHECK(kernel.task(id)->sp_index == 2u);
  CHECK(kernel.task(id)->frame_word_count() == 50u);
  CHECK(kernel.task(id)->free_words() == 2u);
  CHECK(kernel.task(id)->used_words() == 50u);
  CHECK(stack[0] == MiniTcb::kCanary);
  CHECK(kernel.task(id)->frame().kind() == FrameKind::full_fpu);
  CHECK(kernel.start());
  CHECK(kernel.live_kind() == FrameKind::full_fpu);
  CHECK(kernel.psp().size() == 50u);
  CHECK(kernel.psp().data() == stack.data() + 2u);
}

void check_unstarted_kernel_refuses() {
  alignas(8) Stack stack{};
  MiniKernel<1> kernel{};
  const TaskId a = kernel.add_task(spec("A", 1u, stack));
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == kInvalidTask);
  CHECK(kernel.service_pendsv() == PendSvOutcome::refused);
  CHECK(!kernel.switch_pending());
  CHECK(kernel.current() == kInvalidTask);
  CHECK(kernel.switch_count() == 0u);
  CHECK(kernel.task(a)->state == TaskState::ready);
}

}  // namespace

int main() {
  check_encodings();
  check_offsets_and_initialise();
  check_mismatches_rejected();
  check_tcb_guards();
  check_ready_lists();
  check_first_task_start();
  check_round_robin_and_preservation();
  check_single_task_no_switch();
  check_late_task_preempts();
  check_critical_section_defers();
  check_fpu_hazard_refused();
  check_extended_frame_round_trip();
  check_mixed_frames_switch();
  check_canary_blocks_switch();
  check_add_task_rejections();
  check_minimum_full_frame_stack();
  check_unstarted_kernel_refuses();
  return embedded::test::finish("test_ch07");
}