### Chapter 7 — Kernel Context Switch

#### Exercise 1 — Frame length, addresses, and EXC_RETURN

`CONTROL = 0x0000_0006` is binary `110`: `nPRIV = 0`, `SPSEL = 1`, and
`FPCA = 1`. `FPCCR = 0x8000_0000` has `ASPEN = 1` and `LSPEN = 0`. The task
uses S0-S31, so both the hardware FP area and the callee-saved software block
are present. The frame is

$$
W = 8 + 8 + 18 + 16 = 50\ \text{words},
\qquad
S = 4W = 200\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W\) | frame length from the saved PSP to the frame top | word |
| \(S\) | frame length in bytes | byte |
| \(8\) | R4-R11 software block | word |
| \(8\) | R0-R3, R12, LR, PC, xPSR hardware block | word |
| \(18\) | S0-S15, FPSCR, reserved | word |
| \(16\) | S16-S31 callee-saved block | word |

The layout from the saved PSP upward follows the push order:

| Index | Contents | Address from PSP \(0x2000\_1F80\) |
| ----: | :------- | :-------------------------------- |
| 0-7 | R4-R11 | \(0x1F80\) to \(0x1F9C\) |
| 8-23 | S16-S31 | \(0x1FA0\) to \(0x1FBC\) |
| 24-39 | S0-S15 | \(0x1FE0\) to \(0x201C\) |
| 40 | FPSCR | \(0x2020\) |
| 41 | reserved | \(0x2024\) |
| 42-49 | R0, R1, R2, R3, R12, LR, PC, xPSR | \(0x2028\) to \(0x2044\) |

R0 is at index 42:

$$
a_{R0} = 0x2000\_1F80 + 4 \cdot 42 = 0x2000\_2028.
$$

The stacked PC is at index 48:

$$
a_{PC} = 0x2000\_1F80 + 4 \cdot 48 = 0x2000\_2040.
$$

With a full FP context, bit 4 of `EXC_RETURN` is zero, and the encoding is
thread mode on PSP:

$$
\text{EXC\_RETURN} = \mathtt{0xFFFFFFE1} \mid (0 \ll 4) \mid (1 \ll 3) \mid (1 \ll 2)
= \mathtt{0xFFFFFFED}.
$$

| Symbol | Meaning | Bit |
| :----- | :------ | :-- |
| `0xFFFFFFE1` | all-ones marker with bit 0 set | pattern |
| \(b = 0\) | extended frame | bit 4 |
| \(m = 1\) | thread mode | bit 3 |
| \(s = 1\) | PSP | bit 2 |

On the return the software prologue first pops the 24-word software block:
R4-R11 and S16-S31. The PSP it hands to the hardware is

$$
PSP_{\text{hw}} = 0x2000\_1F80 + 4 \cdot 24 = 0x2000\_1FE0,
$$

which is the first word of the hardware FP area. The hardware then pops 26
words, so the final PSP is \(0x2000\_1FE0 + 104 = 0x2000\_2048\), the top of
the frame.

For the second task, `CONTROL = 0x0000_0002` has `SPSEL = 1` and `FPCA = 0`.
`FPCCR.ASPEN` only permits automatic stacking; it does not create an FP frame
by itself. The frame is basic, \(W = 16\) words and \(S = 64\) bytes. R0 is at
index 8, address \(0x2000\_1FA0\). PC is at index 14, address
\(0x2000\_1FB8\). The encoding is `0xFFFFFFFD`. The software pops eight words,
leaving PSP at \(0x2000\_1FA0\) for the hardware, and the final PSP is
\(0x2000\_1FC0\). The identical `FPCCR` is irrelevant because the task never
set `CONTROL.FPCA`.

#### Exercise 2 — Switching overhead and the 2 percent budget

The switching cost per task is its switch rate multiplied by its frame cost:

| Task | Rate \(f\) (Hz) | Frame | \(C\) (cycle) | \(fC\) (cycle/s) |
| :--- | --------------: | :---- | ------------: | ---------------: |
| `Current` | 20,000 | full | 130 | 2,600,000 |
| `Speed` | 1,000 | extended | 96 | 96,000 |
| `Comms` | 2,000 | basic | 60 | 120,000 |
| Total | | | | 2,816,000 |

The CPU fraction is

$$
U_{\text{switch}} = \frac{\sum_i f_i C_i}{f_{\text{cpu}}}
= \frac{2{,}816{,}000}{170 \times 10^6}
= 0.0165647.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(f_i\) | switch rate of task \(i\) | Hz |
| \(C_i\) | frame cost of task \(i\) | cycle |
| \(f_{\text{cpu}}\) | core clock, \(170 \times 10^6\) | Hz |
| \(U_{\text{switch}}\) | fraction of CPU spent switching | dimensionless |

That is 1.656 percent. Over a 365.25-day year of \(31{,}557{,}600\) seconds,
the switch consumes

$$
T_{\text{year}} = U_{\text{switch}} \cdot 31{,}557{,}600
= 522{,}742\ \text{s} = 145.2\ \text{hours}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{year}}\) | CPU time spent switching in one year | s |
| \(31{,}557{,}600\) | seconds in 365.25 days | s |

If every switch were full-frame, the 2 percent budget would allow

$$
f_{s,\max} = \frac{0.02 \cdot 170 \times 10^6}{130}
= 26{,}153.8\ \text{Hz}.
$$

The presented mix is cheaper per switch, so the whole mix can scale by

$$
k = \frac{0.02 \cdot 170 \times 10^6}{2{,}816{,}000} = 1.2074.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(f_{s,\max}\) | maximum all-full switch rate | Hz |
| \(k\) | scale factor on every rate in the mix | dimensionless |

The scaled rates are 24,147.7 Hz for `Current`, 1,207.4 Hz for `Speed`, and
2,414.8 Hz for `Comms`.

Adding 12 cycles of flash wait state and 14 cycles of validation adds 26
cycles to every switch:

| Task | \(C + 26\) (cycle) | \(f(C+26)\) (cycle/s) |
| :--- | -----------------: | --------------------: |
| `Current` | 156 | 3,120,000 |
| `Speed` | 122 | 122,000 |
| `Comms` | 86 | 172,000 |
| Total | | 3,414,000 |

The new fraction is

$$
U_{\text{switch}}' = \frac{3{,}414{,}000}{170 \times 10^6}
= 0.0200824,
$$

which is 2.0082 percent, slightly over the budget. The annual cost rises to
176.0 hours. The 0.35 percent of headroom that the zero-wait-state model
reported is consumed by 26 cycles per switch. The design must either accept a
2.01 percent budget, lower the current-loop switch rate, or reduce the
validation path. The all-full rate under the corrected cost is

$$
f_{s,\max}' = \frac{0.02 \cdot 170 \times 10^6}{156}
= 21{,}794.9\ \text{Hz}.
$$

#### Exercise 3 — Stack depth, margin, and the paint probability

The stack holds 256 words. The high-water scan returns \(H = 142\), meaning
indices 0 to 141 still hold the paint and indices 142 to 255 were touched. With
the guard at indices 1 to 4 and the canary at index 0:

$$
\text{used} = 256 - 142 = 114\ \text{words} = 456\ \text{bytes},
$$

$$
\text{free} = 142\ \text{words} = 568\ \text{bytes},
$$

$$
\text{margin} = H - G = 142 - 4 = 138\ \text{words} = 552\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(H\) | lowest index still holding the paint | word |
| \(G\) | highest guard-band index, 4 | word |
| \(\text{used}\) | words between \(H\) and the stack top | word |
| \(\text{margin}\) | words between the guard and the deepest use | word |

The first overflow indication is \(H \le 4\): the deepest write reached the
guard band. \(H = 0\) means the canary itself was overwritten. The margin is
positive here by 138 words, so the task has 552 bytes of unused stack.

A 4-byte overflow below the frame touches index 205, the word immediately
below the 50-word full frame at indices 206 to 255. The scan then returns
\(H = 205\), not 142. The canary at index 0 is untouched, so it cannot see this
event; the MPU guard below index 0 faults only when the pointer reaches the
base. Between the frame and the base, the paint scan is the only detector, and
it reports after the run rather than at the faulting store. For production,
place an MPU no-access region at a configured waterline, keep the canary as a
cheap backstop, and treat the high-water result as diagnostic evidence.

A random 32-bit write equals the paint with probability \(2^{-32}\). Over
\(n\) painted words and \(r\) runs the expected number of false untouched words
is

$$
E_{\text{false}} = n r \, 2^{-32}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(E_{\text{false}}\) | expected words made equal to the paint | word |
| \(n\) | painted words per scan, 200 | word |
| \(r\) | runs, 10,000 | run |
| \(2^{-32}\) | probability a random word equals the paint | dimensionless |

For the measured configuration:

$$
E_{\text{false}} = 200 \cdot 10{,}000 \cdot 2^{-32}
= 4.66 \times 10^{-4}.
$$

The probability of at least one false word is
\(1 - e^{-E} \approx 4.66 \times 10^{-4}\). That is small per test campaign and
far too large for a safety argument: the canary is a detector, not a proof.

#### Exercise 4 — Blocking and unblocking a task

The extension adds one flag to `MiniTcb` and two operations to `MiniKernel`.
The flag distinguishes a task that is waiting from one that is merely ready:

```cpp
struct MiniTcb {
  // existing fields
  bool blocked{false};
};
```

`block_current()` has five preconditions: the kernel has started, `current_` is
a valid task, that task is not already blocked, its frame is consistent and its
canary is intact, and at least one other task is ready. The last condition is
the idle guarantee: a blocked task cannot be the only runnable context. The
operation marks the task blocked, leaves it out of the ready lists, raises
`switch_pending_`, and services the request unless a critical section is
active:

```cpp
[[nodiscard]] SwitchResult block_current() noexcept {
  if (!started_ || current_ == kInvalidTask || critical_depth_ != 0u) {
    if (!started_ || current_ == kInvalidTask) {
      return SwitchResult::rejected;
    }
  }
  MiniTcb& from = tasks_[static_cast<usize>(current_)];
  if (from.blocked || !from.consistent() || !from.canary_ok()) {
    return SwitchResult::rejected;
  }
  if (lists_.best() == kInvalidTask) {
    return SwitchResult::rejected;  // no idle context to run
  }
  from.blocked = true;
  switch_pending_ = true;
  if (critical_depth_ != 0u) {
    return SwitchResult::deferred;
  }
  const SwitchResult result =
      service_pendsv() == PendSvOutcome::refused ? SwitchResult::rejected
                                                  : SwitchResult::serviced;
  if (result == SwitchResult::rejected) {
    from.blocked = false;  // the task is still running
  }
  return result;
}
```

The first `if` is clumsy as written; the cleaner form is a single guard:

```cpp
if (!started_ || current_ == kInvalidTask) {
  return SwitchResult::rejected;
}
```

`service_pendsv()` needs two changes. The outgoing task must not be reinserted
when it is blocked, and selection must switch even to a less urgent idle task:

```cpp
const TaskId candidate = lists_.best();
TaskId next = current_;
if (candidate != kInvalidTask) {
  const Priority candidate_priority = lists_.priority_of(candidate);
  if (from.blocked || candidate_priority <= from.priority) {
    next = candidate;
  }
}
if (from.blocked && next == current_) {
  return PendSvOutcome::refused;
}
```

After the save, the state and list update become

```cpp
from.state = from.blocked ? TaskState::blocked : TaskState::ready;
if (!from.blocked) {
  if (!lists_.insert(current_, from.priority)) {
    return PendSvOutcome::refused;
  }
}
```

`unblock(TaskId id)` requires a started kernel, a valid task, the blocked flag
set, state `blocked`, a consistent frame, and an intact canary. It clears the
flag, marks the task ready, inserts it at the tail of its priority list, and
pends a switch if the task is more urgent than the running one:

```cpp
[[nodiscard]] bool unblock(TaskId id) noexcept {
  if (!started_) {
    return false;
  }
  MiniTcb* tcb = task(id);
  if (tcb == nullptr || !tcb->blocked ||
      tcb->state != TaskState::blocked ||
      !tcb->consistent() || !tcb->canary_ok()) {
    return false;
  }
  tcb->blocked = false;
  tcb->state = TaskState::ready;
  if (!lists_.insert(id, tcb->priority)) {
    tcb->blocked = true;
    tcb->state = TaskState::blocked;
    return false;
  }
  if (current_ != kInvalidTask &&
      tcb->priority < tasks_[static_cast<usize>(current_)].priority) {
    switch_pending_ = true;
    if (critical_depth_ == 0u) {
      (void)service_pendsv();
    }
  }
  return true;
}
```

The effects are summarised in one table:

| Item | `block_current()` | `unblock(id)` |
| :--- | :---------------- | :------------ |
| `switch_pending_` | set true; cleared when serviced | set only if more urgent |
| `current_` | unchanged until PendSV selects | unchanged until PendSV selects |
| ready lists | blocked task is absent | inserted at the tail of its priority |
| task state | `running` to `blocked` | `blocked` to `ready` |
| canary | checked before blocking | checked before unblocking |
| frame | saved by the outgoing switch | unchanged |

Both operations touch a fixed number of fields: one list insert or none, one
bitmap lookup, and no loop over tasks. The blocked task's saved frame stays in its stack, so the
context survives any number of switches while it waits.

The host test uses three tasks: `worker` at priority 1, `other` at priority 3,
and `idle` at priority 7. It fails if a blocked task is ever selected, if the
deferral does not hold across a critical section, or if `unblock` inserts twice:

```cpp
void test_blocking() {
  MiniKernel<4> kernel;
  std::array<u32, 64> worker_stack{};
  std::array<u32, 64> other_stack{};
  std::array<u32, 64> idle_stack{};
  const TaskId worker = kernel.add_task(
      {"worker", Priority{1u}, worker_stack, FrameKind::basic,
       0x0800'0101u, 0x0800'0201u});
  const TaskId other = kernel.add_task(
      {"other", Priority{3u}, other_stack, FrameKind::basic,
       0x0800'0301u, 0x0800'0401u});
  const TaskId idle = kernel.add_task(
      {"idle", Priority{7u}, idle_stack, FrameKind::basic,
       0x0800'0501u, 0x0800'0601u});
  CHECK(worker != kInvalidTask);
  CHECK(other != kInvalidTask);
  CHECK(idle != kInvalidTask);
  CHECK(kernel.start());
  CHECK(kernel.current() == worker);

  kernel.enter_critical();
  CHECK(kernel.block_current() == SwitchResult::deferred);
  CHECK(kernel.current() == worker);
  CHECK(kernel.switch_pending());
  kernel.exit_critical();
  CHECK(kernel.current() == other);
  CHECK(kernel.task(worker)->state == TaskState::blocked);
  CHECK(!kernel.lists().contains(worker));

  CHECK(kernel.yield() == SwitchResult::no_switch);
  CHECK(kernel.current() == other);  // the blocked worker was not selected

  CHECK(kernel.unblock(worker));
  CHECK(kernel.current() == worker);
  CHECK(!kernel.unblock(worker));  // already unblocked
  CHECK(!kernel.unblock(kInvalidTask));

  std::array<u32, 64> solo_stack{};
  MiniKernel<2> solo;
  const TaskId only = solo.add_task(
      {"only", Priority{1u}, solo_stack, FrameKind::basic,
       0x0800'0701u, 0x0800'0801u});
  CHECK(solo.start());
  CHECK(solo.block_current() == SwitchResult::rejected);
  CHECK(solo.current() == only);
  CHECK(!solo.task(only)->blocked);
}
```

The `yield()` after the block is the critical assertion: the worker is blocked
and absent from the ready lists, so the switch cannot return to it even though
its priority is the most urgent. The solo case fails the idle guarantee and
leaves the running task current instead of stranding the CPU.

#### Exercise 5 — Reconstructing the field dump

Decode the reported registers first. `CONTROL = 0x0000_0006` is
`nPRIV = 0`, `SPSEL = 1`, `FPCA = 1`. `FPCCR = 0x8000_0000` is `ASPEN = 1`,
`LSPEN = 0`. The current task has used the FPU, and automatic stacking is
enabled, so the hardware entry stacked the 18-word FP area below the basic
frame. The true frame is extended:

$$
W = 8 + 8 + 18 = 34\ \text{words},
\qquad
S = 136\ \text{bytes}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W\) | true frame length from the saved PSP | word |
| \(S\) | true frame length in bytes | byte |
| \(18\) | S0-S15, FPSCR, reserved | word |

The correct encoding is

$$
\text{EXC\_RETURN} = \mathtt{0xFFFFFFE1} \mid (0 \ll 4) \mid (1 \ll 3) \mid (1 \ll 2)
= \mathtt{0xFFFFFFED}.
$$

The TCB records a 16-word basic frame and the same saved PSP. The mismatch is
therefore in `EXC_RETURN` and the frame length, not in the stack pointer. With
`LR = 0xFFFF_FFFD` the hardware is told to pop a basic frame:

| Step | PSP value | What happens |
| :--- | :-------- | :----------- |
| Saved PSP | \(0x2000\_1F60\) | points at R4 |
| After the R4-R11 pop | \(0x2000\_1F80\) | hardware base of the wrong frame |
| Hardware reads PC at \(+24\) | \(0x2000\_1F98\) | index 14 of the true frame |
| True extended PC slot | \(0x2000\_1FE0\) | index 32, after S0-S15 |

| Symbol | Meaning | Address |
| :----- | :------ | :------ |
| \(PSP\) | saved pointer, first word is R4 | \(0x2000\_1F60\) |
| \(PSP_{\text{basic}}\) | base after popping eight software words | \(0x2000\_1F80\) |
| \(a_{PC,\text{wrong}}\) | slot the basic return reads as PC | \(0x2000\_1F98\) |
| \(a_{PC,\text{right}}\) | slot the extended return reads as PC | \(0x2000\_1FE0\) |

In the true extended layout, \(0x2000\_1F98\) is index 14 from the saved PSP:
the FP base is index 8, so index 14 is S6. The dump's value at that address is
`0x3F80_0000`, the representation of 1.0. The basic return loads it into PC,
the core branches to a non-executable address, and the fault escalates to
HardFault. The frame top is \(0x2000\_1F60 + 136 = 0x2000\_1FE8\).

Two code changes remove both failure modes. First, PendSV must save the
hardware's `LR` in the TCB beside the PSP and load it back before `BX LR`;
the kernel must never synthesize the encoding from a compile-time policy.
Second, the frame kind must follow the live context: read bit 4 of the saved
encoding, and when the task also owns S16-S31, save and restore the 16
callee-saved words and upgrade the kind to full. A TCB that promises a basic
frame while `fpu_live` is set must be refused rather than truncated.

The reproduction test builds a legitimate extended task, then asks the model
to describe it as basic and checks the refusal:

```cpp
void test_ex5_mismatch() {
  std::array<u32, 64> stack{};
  embedded::rtos::MiniTcb tcb{};
  tcb.name = "field";
  tcb.stack = stack;
  tcb.priority = Priority{1u};
  tcb.sp_index = 64u - 34u;
  tcb.frame_kind = FrameKind::extended;
  tcb.fpu_live = true;
  tcb.exc_return = ContextFrame::exc_return_for(
      FrameKind::extended, true, true);
  ContextFrame frame = tcb.frame();
  CHECK(frame.initialize(0x0800'0101u, 0x0800'0201u));
  CHECK(tcb.consistent());
  CHECK(tcb.exc_return == 0xFFFF'FFEDu);
  CHECK(tcb.frame_word_count() == 34u);
  CHECK(frame.layout().hw_base == 26u);
  CHECK(frame.pc() == stack[64u - 34u + 32u]);

  stack[64u - 34u + 14u] = 0x3F80'0000u;
  tcb.exc_return = ContextFrame::kExcReturnThreadPspBasic;
  CHECK(!tcb.consistent());  // the encoding and the length disagree

  tcb.exc_return = ContextFrame::exc_return_for(
      FrameKind::extended, true, true);
  CHECK(tcb.consistent());
  tcb.frame_kind = FrameKind::basic;
  CHECK(!tcb.consistent());  // FPU-live task cannot be a basic frame

  MiniKernel<2> kernel;
  std::array<u32, 64> task_stack{};
  const TaskId task = kernel.add_task(
      {"field", Priority{1u}, task_stack, FrameKind::basic,
       0x0800'0101u, 0x0800'0201u});
  CHECK(task != kInvalidTask);
  CHECK(kernel.start());
  kernel.note_fpu_used();
  CHECK(kernel.yield() == SwitchResult::rejected);
  CHECK(kernel.current() == task);
  CHECK(kernel.switch_count() == 0u);
}
```

The decisive checks are that the mismatched TCB is inconsistent, that `yield()`
returns `rejected`, that the current task does not change, and that
`switch_count()` stays at zero. A kernel that returned with the basic encoding
would increment the switch counter and resume at `0x3F80_0000`; the test fails
in exactly that case.