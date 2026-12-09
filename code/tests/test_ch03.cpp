#include <array>

#include "hal/ch03_nvic_fault.hpp"
#include "test_support.hpp"

namespace {

using namespace embedded;
using namespace embedded::hal;

// The effective partition is a four-bit implementation: group bits plus
// subpriority bits must equal four on every PRIGROUP encoding.
static_assert(group_bits(PriorityGroup::prigroup0) == 4u);
static_assert(group_bits(PriorityGroup::prigroup3) == 4u);
static_assert(group_bits(PriorityGroup::prigroup4) == 3u);
static_assert(group_bits(PriorityGroup::prigroup5) == 2u);
static_assert(group_bits(PriorityGroup::prigroup6) == 1u);
static_assert(group_bits(PriorityGroup::prigroup7) == 0u);

static_assert(sub_bits(PriorityGroup::prigroup0) == 0u);
static_assert(sub_bits(PriorityGroup::prigroup4) == 1u);
static_assert(sub_bits(PriorityGroup::prigroup7) == 4u);

static_assert(preemption_levels(PriorityGroup::prigroup0) == 16u);
static_assert(preemption_levels(PriorityGroup::prigroup4) == 8u);
static_assert(preemption_levels(PriorityGroup::prigroup5) == 4u);
static_assert(preemption_levels(PriorityGroup::prigroup6) == 2u);
static_assert(preemption_levels(PriorityGroup::prigroup7) == 1u);

// The register map is a compile-time fact, not a target read.
static_assert(Nvic::kIcsr == 0xE000'ED04u);
static_assert(Nvic::kVtor == 0xE000'ED08u);
static_assert(Nvic::kAircr == 0xE000'ED0Cu);
static_assert(Nvic::kCfsr == 0xE000'ED28u);
static_assert(Nvic::iser(35u) == 0xE000'E104u);
static_assert(Nvic::iabr(35u) == 0xE000'E304u);
static_assert(Nvic::ipr(5u) == 0xE000'E405u);
static_assert((Nvic::kVtorMask & 0x7Fu) == 0u);

void check_grouping_encodings() noexcept {
  const PriorityGroup groups[8] = {
      PriorityGroup::prigroup0, PriorityGroup::prigroup1,
      PriorityGroup::prigroup2, PriorityGroup::prigroup3,
      PriorityGroup::prigroup4, PriorityGroup::prigroup5,
      PriorityGroup::prigroup6, PriorityGroup::prigroup7};

  for (const PriorityGroup group : groups) {
    CHECK(static_cast<u32>(group_bits(group)) +
              static_cast<u32>(sub_bits(group)) ==
          4u);
    CHECK(static_cast<u32>(preemption_levels(group)) ==
          (u32{1} << group_bits(group)));
  }

  // PRIGROUP 0..3 all collapse to four group bits because the split falls in
  // the unimplemented lower bits of the reference part.
  CHECK(group_bits(PriorityGroup::prigroup0) ==
        group_bits(PriorityGroup::prigroup3));
  CHECK(subpriority(0x50u, PriorityGroup::prigroup0) == 0u);
  CHECK(preemption_priority(0x50u, PriorityGroup::prigroup0) == 5u);
  CHECK(subpriority(0x50u, PriorityGroup::prigroup4) == 1u);
  CHECK(preemption_priority(0x50u, PriorityGroup::prigroup4) == 2u);
  CHECK(subpriority(0x50u, PriorityGroup::prigroup5) == 1u);
  CHECK(preemption_priority(0x50u, PriorityGroup::prigroup5) == 1u);
  CHECK(subpriority(0x50u, PriorityGroup::prigroup6) == 5u);
  CHECK(preemption_priority(0x50u, PriorityGroup::prigroup6) == 0u);
  CHECK(subpriority(0x50u, PriorityGroup::prigroup7) == 5u);
  CHECK(preemption_priority(0x50u, PriorityGroup::prigroup7) == 0u);

  CHECK(preemption_priority(0x60u, PriorityGroup::prigroup4) == 3u);
  CHECK(subpriority(0x60u, PriorityGroup::prigroup4) == 0u);
  CHECK(preemption_priority(0xA0u, PriorityGroup::prigroup4) == 5u);
  CHECK(preemption_priority(0xA0u, PriorityGroup::prigroup5) == 2u);
}

void check_selection() noexcept {
  NvicModel model{};
  model.set_group(PriorityGroup::prigroup4);

  // Equal group, different subpriority: the lower subpriority wins.
  model.enable(10u);
  model.enable(12u);
  model.set_priority(10u, 0x50u);  // group 2, sub 1
  model.set_priority(12u, 0x40u);  // group 2, sub 0
  model.set_pending(10u);
  model.set_pending(12u);
  CHECK(model.group_priority(10u) == 2u);
  CHECK(model.sub_priority(10u) == 1u);
  CHECK(model.group_priority(12u) == 2u);
  CHECK(model.sub_priority(12u) == 0u);
  CHECK(model.highest_pending() == 12u);

  // Lower group priority wins regardless of subpriority.
  model.set_priority(12u, 0x60u);  // group 3
  CHECK(model.highest_pending() == 10u);

  // Equal group and equal subpriority: the lower IRQ number wins.
  model.set_priority(12u, 0x50u);
  CHECK(model.highest_pending() == 10u);

  // A disabled pending line is not selected.
  model.disable(10u);
  CHECK(model.highest_pending() == 12u);
  model.enable(10u);

  // A cleared pending line is not selected.
  model.clear_pending(12u);
  CHECK(model.highest_pending() == 10u);
  model.set_pending(12u);

  // The priority byte is read back with the unimplemented low nibble cleared.
  model.set_priority(14u, 0x5Fu);
  CHECK(model.priority(14u) == 0x50u);

  // A pending bit is not a counter: two events on one line coalesce.
  model.enable(14u);
  model.set_pending(14u);
  model.set_pending(14u);
  CHECK(model.pending(14u));
  CHECK(model.highest_pending() == 10u);  // 14 is group 2, sub 1, later tie-break
  model.clear_pending(14u);
  model.disable(14u);

  // Same-group pending does not preempt an active exception, even with a
  // lower subpriority. This is the latency rule that the chapter fixes.
  model.enter(10u);
  CHECK(!model.pending(10u));
  CHECK(model.active(10u));
  CHECK(model.highest_pending() == kNoException);
  model.complete(10u);
  CHECK(!model.active(10u));
  CHECK(model.highest_pending() == 12u);

  // A more urgent group does preempt the active exception.
  model.enter(10u);
  model.set_priority(12u, 0x20u);  // group 1, sub 0
  CHECK(model.highest_pending() == 12u);
  model.enter(12u);
  CHECK(model.active(12u));
  CHECK(!model.pending(12u));
  CHECK(model.current_group_priority() == 1u);
  model.complete(12u);
  CHECK(model.current_group_priority() == 2u);
  model.complete(10u);
  CHECK(model.current_group_priority() == 0xFFu);
  CHECK(model.highest_pending() == kNoException);

  // Tail chain and late arrival share one pending bit per line. Line 20 is
  // active; line 22 is pending in the same group, so it waits. A more urgent
  // line 24 arrives late, preempts 20, and after it returns, 20 completes and
  // 22 is tail-chained.
  model.enable(20u);
  model.enable(22u);
  model.set_priority(20u, 0x80u);  // group 4, sub 0
  model.set_priority(22u, 0x80u);
  model.set_pending(20u);
  model.set_pending(22u);
  CHECK(model.highest_pending() == 20u);
  model.enter(20u);
  CHECK(model.highest_pending() == kNoException);

  model.set_priority(24u, 0x40u);  // group 2, sub 0
  model.enable(24u);
  model.set_pending(24u);
  CHECK(model.highest_pending() == 24u);
  model.enter(24u);
  CHECK(model.current_group_priority() == 2u);
  model.complete(24u);
  CHECK(model.highest_pending() == kNoException);

  model.complete(20u);
  CHECK(model.highest_pending() == 22u);
  model.enter(22u);
  model.complete(22u);
  CHECK(model.highest_pending() == kNoException);
}

void check_exception_frames() noexcept {
  std::array<u32, 26> stack{};
  for (usize index = 0u; index < stack.size(); ++index) {
    stack[index] = static_cast<u32>(0x1000'0000u + index);
  }
  stack[7] = 0x0100'0000u;
  stack[25] = 0x0100'0000u;

  // Handler mode, MSP, standard 8-word frame.
  const auto standard = frame_from_stack(stack.data(), 0xFFFF'FFF1u);
  CHECK(!standard.used_psp);
  CHECK(!standard.fpu_extended);
  CHECK(standard.r0() == stack[0]);
  CHECK(standard.lr() == stack[5]);
  CHECK(standard.pc() == stack[6]);
  CHECK(standard.xpsr() == stack[7]);
  CHECK(standard.thumb_bit_set());

  // Thread mode, PSP, standard frame. EXC_RETURN bit 2 selects PSP.
  const auto psp = frame_from_stack(stack.data(), 0xFFFF'FFFDu);
  CHECK(psp.used_psp);
  CHECK(!psp.fpu_extended);
  CHECK(psp.pc() == stack[6]);

  // Thread mode, MSP, FP-extended frame. The basic frame starts 18 words
  // above the handler's SP; the FP area holds S0-S15, FPSCR, and padding.
  const auto extended = frame_from_stack(stack.data(), 0xFFFF'FFE9u);
  CHECK(!extended.used_psp);
  CHECK(extended.fpu_extended);
  CHECK(extended.r0() == stack[18]);
  CHECK(extended.lr() == stack[23]);
  CHECK(extended.pc() == stack[24]);
  CHECK(extended.xpsr() == stack[25]);
  CHECK(extended.thumb_bit_set());

  // Thread mode, PSP, FP-extended frame.
  const auto extended_psp = frame_from_stack(stack.data(), 0xFFFF'FFEDu);
  CHECK(extended_psp.used_psp);
  CHECK(extended_psp.fpu_extended);
  CHECK(extended_psp.pc() == stack[24]);
}

void check_fault_decoder() noexcept {
  const auto clean = FaultDecoder::decode(0u, 0u, 0u, 0u);
  CHECK(clean.kind == FaultKind::none);
  CHECK(!clean.stacking_error);
  CHECK(!clean.memmanage);
  CHECK(!clean.hardfault);

  // Stacking error on exception entry: MMFSR.MSTKERR.
  const auto stacking = FaultDecoder::decode(FaultDecoder::kMstkerr, 0u, 0u, 0u);
  CHECK(stacking.stacking_error);
  CHECK(stacking.memmanage);
  CHECK(stacking.kind == FaultKind::stacking);

  // Precise bus fault with a valid BFAR.
  const auto precise = FaultDecoder::decode(
      FaultDecoder::kPreciserr | FaultDecoder::kBfarvalid, 0u, 0u, 0x2000'1FFCu);
  CHECK(precise.precise_bus);
  CHECK(precise.bfar_valid);
  CHECK(precise.fault_address == 0x2000'1FFCu);
  CHECK(precise.kind == FaultKind::bus_precise);

  // Imprecise bus fault.
  const auto imprecise =
      FaultDecoder::decode(FaultDecoder::kImpreciserr, 0u, 0u, 0u);
  CHECK(imprecise.imprecise_bus);
  CHECK(!imprecise.precise_bus);
  CHECK(imprecise.kind == FaultKind::bus_imprecise);

  // Undefined instruction.
  const auto undefined =
      FaultDecoder::decode(FaultDecoder::kUndefinstr, 0u, 0u, 0u);
  CHECK(undefined.undefined_instruction);
  CHECK(undefined.kind == FaultKind::usage_undefined_instruction);

  // Invalid state: the stacked Thumb bit was zero.
  const auto invalid = FaultDecoder::decode(FaultDecoder::kInvstate, 0u, 0u, 0u);
  CHECK(invalid.invalid_state);
  CHECK(invalid.kind == FaultKind::usage_invalid_state);

  // MemManage fault with a valid MMFAR.
  const auto memmanage = FaultDecoder::decode(
      FaultDecoder::kDaccviol | FaultDecoder::kMmarvalid, 0u, 0x2000'0100u, 0u);
  CHECK(memmanage.memmanage);
  CHECK(memmanage.mmfar_valid);
  CHECK(memmanage.fault_address == 0x2000'0100u);
  CHECK(memmanage.kind == FaultKind::memmanage);

  // A forced HardFault with no CFSR classification.
  const auto forced = FaultDecoder::decode(0u, FaultDecoder::kForced, 0u, 0u);
  CHECK(forced.hardfault);
  CHECK(forced.kind == FaultKind::hardfault);

  // A forced HardFault records the underlying cause when one exists.
  const auto escalated = FaultDecoder::decode(
      FaultDecoder::kUndefinstr, FaultDecoder::kForced, 0u, 0u);
  CHECK(escalated.hardfault);
  CHECK(escalated.undefined_instruction);
  CHECK(escalated.kind == FaultKind::usage_undefined_instruction);

  // A vector-table read fault is a HardFault.
  const auto vecttbl =
      FaultDecoder::decode(0u, FaultDecoder::kVecttbl, 0u, 0u);
  CHECK(vecttbl.hardfault);
  CHECK(vecttbl.kind == FaultKind::hardfault);
}

void check_irq_guard() noexcept {
#if !defined(__arm__) && !defined(__ARM_ARCH)
  ch03_detail::set_host_irq_state(0u, 0u);
  {
    IrqGuard outer{0x40u};
    CHECK(IrqGuard::current_basepri() == 0x40u);
    CHECK(outer.threshold() == 0x40u);
    CHECK(outer.masks(0x50u));
    CHECK(outer.masks(0x40u));
    CHECK(!outer.masks(0x30u));
    {
      IrqGuard inner{0x20u};
      CHECK(IrqGuard::current_basepri() == 0x20u);
      CHECK(inner.threshold() == 0x20u);
      CHECK(inner.masks(0x30u));
      CHECK(!inner.masks(0x10u));
    }
    CHECK(IrqGuard::current_basepri() == 0x40u);
  }
  CHECK(IrqGuard::current_basepri() == 0u);
  CHECK(IrqGuard::current_primask() == 0u);

  // BASEPRI zero disables the threshold, so even priority zero is not masked.
  {
    IrqGuard none{0u};
    CHECK(!none.masks(0x00u));
    CHECK(!none.masks(0xF0u));
  }
  CHECK(IrqGuard::current_basepri() == 0u);

  // A guard nested inside a fully masked section keeps PRIMASK set.
  ch03_detail::set_host_irq_state(1u, 0u);
  {
    IrqGuard guard{0x30u};
    CHECK(IrqGuard::current_primask() == 1u);
    CHECK(IrqGuard::current_basepri() == 0x30u);
    CHECK(guard.masks(0x10u));
  }
  CHECK(IrqGuard::current_primask() == 1u);
  CHECK(IrqGuard::current_basepri() == 0u);
  ch03_detail::set_host_irq_state(0u, 0u);
#endif
}

}  // namespace

int main() {
  check_grouping_encodings();
  check_selection();
  check_exception_frames();
  check_fault_decoder();
  check_irq_guard();
  return embedded::test::finish("test_ch03");
}