## Kernel Context Switch

::: {.chaptermeta}
Chapter 7 of 37 · Volume II · test_ch07
:::

The traction inverter runs a 20 kHz current loop, a 1 kHz speed loop, and a CAN service task on an STM32G474. The firmware was ported from a Cortex-M3 board, where a context switch meant saving eight core registers and writing one stack pointer. On the Cortex-M4F the current loop executes single-precision Park and Clarke transforms, and the first time the speed loop preempts it the inverter stops with a HardFault whose stacked program counter decodes to the floating-point value 1.0. The port saved the frame the M3 way. The hardware had saved a different frame, because the task had used the FPU. Nothing in the C++ source said so; the truth was in `EXC_RETURN`, and the kernel had overwritten it with a constant.

::: {.patterncard title="Core invariant"}
A context switch is a change of the stack pointer plus the saved register set; the kernel's job is to make that change atomic with respect to scheduling and interrupts.
:::

### Learning Objectives

By the end of this chapter the reader can:

1. Decode `EXC_RETURN`, `CONTROL`, `ICSR`, and `FPCCR`, and derive the exact stack frame the Cortex-M4F hardware creates for a basic, extended, or full FP context.
2. Separate the hardware frame from the software frame, compute each frame length in words and bytes, and prove that the saved stack pointer and every frame size preserve 8-byte alignment.
3. Implement a PendSV-based switch in freestanding C++20 with static storage, a per-task `EXC_RETURN`, a bitmap ready-list, and a critical section that defers the switch to its outermost exit.
4. Start the first task from SVC, set `CONTROL.SPSEL`, and explain why the first frame must carry the Thumb bit in both `PC` and `xPSR`.
5. Measure the switch in cycles with `DWT->CYCCNT`, compare basic, extended, and full frames, and compute the CPU overhead and the maximum sustainable switch rate.
6. Detect stack exhaustion with a base canary, a paint high-water mark, and an MPU guard, and explain what each mechanism can and cannot see.

### The Problem

#### Problem — the traction inverter that returned through a floating-point register

The controller is an STM32G474RE: Cortex-M4F at 170 MHz, 128 KiB flash, 96 KiB SRAM, driving a three-phase inverter with field-oriented control. Three tasks share the CPU:

| Task | Period | Worst-case execution | Priority | FP context used | Declared frame |
| :--- | :----- | :------------------- | :------- | :-------------- | :------------- |
| `Current` | 50 µs | 18 µs | 1 (most urgent) | S0-S31 and FPSCR | basic, 16 words |
| `Speed` | 1 ms | 40 µs | 3 | S0-S15 and FPSCR | basic, 16 words |
| `Comms` | event, 500 kbit/s | 120 µs | 5 | none | basic, 16 words |

The firmware began on an STM32F103, a Cortex-M3 without an FPU. Its PendSV handler pushes R4-R11, stores the PSP in the TCB, selects the next task, pops R4-R11, and returns with `0xFFFF_FFFD`, thread mode on PSP with a basic frame. On the M3 that is always true: no task can create an FP frame. The port kept the handler and the 16-word TCB frame.

The current loop is first to use single precision: its Park transform keeps a rotating angle in S16-S31 and filter states in S0-S15. `CONTROL.FPCA` becomes 1 on the first FP instruction, so the next entry stacks 18 extra words (S0-S15, FPSCR, reserved) below the eight-word basic frame and loads `LR` with `0xFFFF_FFED`. PendSV pushes R4-R11 below that; the saved PSP points at a 34-word frame.

The kernel stores the PSP, ignores the value in `LR`, and restores the task with `0xFFFF_FFFD`. On the return the hardware pops a basic frame from the bottom of the stack, where the FP area begins. The stacked `PC` it loads is not the task's return address; it is the bit pattern of `S6`, which happens to be `0x3F80_0000`, the representation of 1.0. The core branches there, faults on the instruction fetch, and escalates to HardFault. The dump shows `LR = 0xFFFF_FFFD`, `CONTROL = 0x0000_0006`, `FPCCR = 0x8000_0000`, and a stacked frame whose first word is a plausible float:

| Evidence | Value | Meaning |
| :------- | :---- | :------ |
| `LR` at fault | `0xFFFF_FFFD` | the kernel returned with a hardcoded basic frame |
| `CONTROL` | `0x0000_0006` | `SPSEL = 1`, `FPCA = 1`: the task had used the FPU |
| `FPCCR` | `0x8000_0000` | `ASPEN = 1`, `LSPEN = 0`: automatic stacking, no lazy save |
| Faulting `PC` | `0x3F80_0000` | `S6` popped as the return address |
| Saved PSP | 72 bytes above the true frame | the TCB still described a 16-word frame |

The same missing contract has a second, quieter failure. Suppose the port is repaired just enough to return with the saved `EXC_RETURN`. The crash disappears because the hardware now pops the extended frame correctly. The frame is still 34 words, but the PendSV prologue saves only R4-R11. S16-S31 belong to no task's memory image. The speed loop's FP code overwrites them; when the current loop resumes, its Park transform continues with the speed loop's values. The d-axis estimate acquires a bias, the integrator winds up, and the torque angle trips the overcurrent protection. Bench commissioning never sees it because the bench runs one task at a time, and the fault is load-dependent rather than periodic.

Both failures are one defect: the kernel treats the saved frame as a compile-time record instead of a value derived from the live context. Frame length, software block, `EXC_RETURN`, and stack alignment are one contract, and the hardware tells the truth in bit 4 and `CONTROL.FPCA`.

### The Solution

The solution is to make the saved frame a function of the context, not a constant of the port.

**Record `EXC_RETURN` per task.** The hardware places the return encoding in `LR` on entry; PendSV saves it beside the PSP and restores it into `LR` before branching. The encoding carries the frame type (bit 4), thread mode (bit 3), and PSP (bit 2). A constant is correct only for a kernel with one kind of task.

**Choose the FP policy explicitly.** A basic frame for tasks that never touch the FPU. An extended frame for tasks using S0-S15; the hardware stacks those 18 words when `FPCCR.ASPEN = 1`. A full frame for tasks using S16-S31; PendSV saves the 16 callee-saved registers in software. Lazy stacking does not shrink the frame: with `FPCCR.LSPEN = 1` the hardware reserves the 18-word area and sets `LSPACT`, deferring the writes, not the allocation. A switch that leaves `LSPACT` set while another task runs loses the deferred state, so such a kernel must force the save before changing tasks. The reference uses automatic stacking plus a full software frame.

**Separate the software block from the hardware frame.** The saved PSP points at the first word the software pushed. On restore the prologue pops its block, leaving PSP at the hardware frame, then executes `BX LR`. Pushing the callee-saved FP block first and R4-R11 second places R4 at the lowest address, so the hardware frame begins exactly `W_sw` words above the saved pointer.

**Make the switch atomic.** PendSV has the lowest configurable priority, `SHPR3[23:16] = 0xFF`, so it runs after every other exception and cannot preempt a handler. A critical section raises `BASEPRI` to the PendSV priority, masking PendSV and everything numerically below it while urgent interrupts stay free. `yield()` sets `ICSR.PENDSVSET`; inside a critical section the request stays pending, and the outermost `exit_critical()` either services it or leaves the current task running. The list update, PSP write, and insert happen in that window; the final exchange is the exception return, one hardware operation.

**Validate before mutating.** A frame is legal only if its length matches `EXC_RETURN` bit 4, its marker bits are set, it returns to thread mode on PSP, `PC` has bit 0 set, `xPSR` has the T bit set, and the pointer is 8-byte aligned. The canary must be intact and the live kind must equal the TCB's declared kind. If a check fails the switch is refused, the running task stays current, and the fault is reported; a corrupted frame never overwrites a good one.

::: {.insight title="EXC_RETURN is part of the context"}
The port's bug was not a missing push instruction but a missing field. A task's context is its stack pointer, register set, and the encoding that tells the hardware how to pop them. Once `EXC_RETURN` is stored per task, the frame length follows from bit 4 and the FP policy becomes a visible design choice.
:::

### Theoretical Foundations & Hardware Architecture

#### Exception entry: what the hardware saves

On ARMv7-M exception entry the hardware stacks eight words below the current SP, MSP in handler mode and PSP in thread mode: R0-R3, R12, LR, PC, xPSR. The stacked PC is the return address; xPSR carries the Thumb bit, flags, and exception number.

If `CONTROL.FPCA = 1` and automatic stacking is enabled, the hardware adds S0-S15, FPSCR, and a reserved word: 18 words below the basic frame, 26 in total, with `EXC_RETURN` bit 4 clear. Lazy stacking reserves the same area and sets `FPCCR.LSPACT` but defers the writes until an FP instruction executes in the handler or the exception returns. It saves write bandwidth, not stack space, and adds a state bit the switch must resolve.

Entry checks stack alignment. AAPCS requires 8-byte alignment at a public interface, and the architecture enforces it at exception boundaries: an unaligned SP is aligned down, `CCR.STKALIGN` is set, and a padding word is inserted that the return removes. An odd-aligned PSP therefore yields a silently realigned frame or a fault.

#### MSP and PSP: two stacks, two modes

Handler mode always uses MSP; thread mode uses MSP or PSP according to `CONTROL.SPSEL`. The kernel runs handlers on MSP and every task on its own PSP, so a task overflow cannot reach the kernel stack, whose depth is independent of task count. The first task is entered by writing PSP, setting `SPSEL = 1`, and returning with a thread-mode `EXC_RETURN`.

`CONTROL` is a special register: bit 0 `nPRIV`, bit 1 `SPSEL`, bit 2 `FPCA`. The kernel writes `SPSEL` in handler mode; the FPU sets `FPCA` on the task's first FP instruction. The observed value decides whether the next entry stacks an FP frame.

#### EXC_RETURN is a value, not a constant

`EXC_RETURN` sets bits 31:5 to ones, bit 4 to the frame type, bit 3 to thread, bit 2 to PSP, bit 1 to zero, bit 0 to one. The six encodings:

| Value | Frame | Mode | Stack | Use |
| :---- | :---- | :--- | :---- | :-- |
| `0xFFFF_FFF1` | basic | handler | MSP | return to a handler frame |
| `0xFFFF_FFF9` | basic | thread | MSP | thread on the main stack |
| `0xFFFF_FFFD` | basic | thread | PSP | a task without FP context |
| `0xFFFF_FFE1` | extended | handler | MSP | handler with FP context |
| `0xFFFF_FFE9` | extended | thread | MSP | thread with FP context |
| `0xFFFF_FFED` | extended | thread | PSP | a task with FP context |

The encoding can be generated rather than tabulated:

$$
\text{EXC\_RETURN} = \mathtt{0xFFFFFFE1} \;\mathbin{|}\; (b \ll 4) \;\mathbin{|}\; (m \ll 3) \;\mathbin{|}\; (s \ll 2),
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(b\) | 1 for a basic frame, 0 for an extended frame | bit |
| \(m\) | 1 for thread mode, 0 for handler mode | bit |
| \(s\) | 1 for PSP, 0 for MSP | bit |
| `0xFFFFFFE1` | the all-ones marker with bit 0 set | bit pattern |

A basic task encodes `0xFFFFFFFD`; an FP task clears bit 4 and encodes `0xFFFFFFED`. The kernel stores the value the hardware gave it; the expression is the test's independent check.

#### PendSV, SVC, and the first task

PendSV is exception number 14 and the standard switch hook: asynchronous, lowest priority. `ICSR.PENDSVSET` (bit 28) pends it; `ICSR.PENDSVCLR` (bit 27) clears a request. With `SHPR3[23:16] = 0xFF` it runs after every other configurable exception, and tail-chaining enters it without a full unstack and restack; a switch requested in a higher-priority handler completes at that handler's exit.

SVC is exception 11, synchronous and immediate. The kernel uses it for privileged operations from an unprivileged task and for the first-task start. The SVC handler reads the TCB, writes PSP, sets `CONTROL.SPSEL`, loads `LR` with the task's `EXC_RETURN`, and branches. The first frame needs `PC` bit 0 and xPSR bit 24, or the return raises `INVSTATE`; its `LR` is the exit trampoline, also with bit 0 set.

#### Critical sections on a Cortex-M

`PRIMASK` masks every configurable exception but leaves NMI and HardFault enabled. It is wrong for a kernel that promises urgent interrupts still run: masking everything during a list update adds that time to every interrupt latency. `BASEPRI` masks only exceptions at or numerically below the threshold; with `BASEPRI = 0xFF` the section masks PendSV and lower-priority handlers while the current loop and CAN still preempt. Nesting is a saved `BASEPRI` or a depth counter.

The section protects the ready lists, not the register exchange. Once the lists are consistent and the incoming PSP and `EXC_RETURN` are in place it can end; the return swaps registers atomically. A switch inside the section would run inside a handler whose frame is still on MSP, so the model defers to the outermost exit.

#### The switch routine's obligations

The target prologue has five obligations, in order:

1. Save the outgoing software block at the current PSP: S16-S31 first for a full FP context, then R4-R11; the saved PSP is the value after the last push.
2. Read the hardware's `EXC_RETURN` from `LR` and store it beside the PSP. Never synthesize it from a compile-time policy.
3. Select the next task from the ready bitmap and lists, remove it, and mark it running.
4. Load the incoming PSP, pop its software block in the reverse order, load its `EXC_RETURN` into `LR`, and branch.
5. Leave the hardware frame untouched; the hardware created it and will consume it.

The model implements these obligations; the adapter supplies the assembly prologue and epilogue, and the invariants are the same.

### Mathematical Derivation

#### 1. Frame length from the FP policy

Let \(h\) be 1 when the hardware stacks an FP frame and \(g\) be 1 when the software saves S16-S31. The frame is eight core words, eight hardware words, \(18h\) FP-extension words, and \(16g\) callee-saved words:

$$
W_{\text{frame}} = 8 + 8 + 18h + 16g.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W_{\text{frame}}\) | words from the saved PSP to the top of the frame | word |
| \(h\) | 1 if `EXC_RETURN` bit 4 is clear (extended frame) | bit |
| \(g\) | 1 if the task uses S16-S31 and the prologue saves them | bit |
| \(8\) | R4-R11 software block | word |
| \(8\) | R0-R3, R12, LR, PC, xPSR hardware block | word |

The three configurations are \(W = 16, 34, 50\) words, or 64, 136, and 200 bytes; the full frame pays 136 bytes for preserving S16-S31.

#### 2. Alignment

The saved address is the stack base plus four bytes per word index, so an 8-byte-aligned base stays aligned exactly when the index is even:

$$
\bigl(\text{base} + 4s\bigr) \operatorname{mod} 8 = 0 \quad \Longleftrightarrow \quad s \operatorname{mod} 2 = 0.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\text{base}\) | first word of the task stack, 8-byte aligned | address |
| \(s\) | saved stack pointer as a word index from the base | word |
| \(4\) | bytes per 32-bit word | byte/word |

Every frame length is even in words and a multiple of eight in bytes. An odd subtraction or a 4-byte-aligned stack breaks the contract even though each push succeeds; the model rejects odd `sp_index` values.

#### 3. Switch cost in cycles

The switch is a sequence of hardware and software phases. With \(C_e\) entry, \(C_f\) FP stacking, \(C_s\) software save, \(C_r\) R4-R11 restore, \(C_g\) callee-saved FP save or restore, \(C_q\) selection and bookkeeping, and \(C_x\) return:

$$
C_{\text{switch}} = C_e + C_f h + C_s + C_g g + C_q + C_r + C_g g + C_x.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(C_{\text{switch}}\) | cycles from the exception request to the first instruction of the next task | cycle |
| \(C_e\) | hardware entry, 12 | cycle |
| \(C_f\) | hardware FP stacking, 18 | cycle |
| \(C_s\) | push R4-R11, 9 | cycle |
| \(C_r\) | pop R4-R11, 9 | cycle |
| \(C_g\) | save or restore S16-S31, 17 each | cycle |
| \(C_q\) | bitmap scan, list update, and TCB bookkeeping, 20 | cycle |
| \(C_x\) | exception return, 10 basic or 28 extended | cycle |

For the three configurations the model gives \(C = 60\), 96, and 130 cycles. At \(f_{\text{cpu}} = 170\ \text{MHz}\) the switch times are:

$$
t_{\text{switch}} = \frac{C_{\text{switch}}}{f_{\text{cpu}}},
\qquad
t_{60} = 352.9\ \text{ns},\quad
t_{96} = 564.7\ \text{ns},\quad
t_{130} = 764.7\ \text{ns}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{switch}}\) | wall-clock switch time | s |
| \(f_{\text{cpu}}\) | core clock, 170 MHz | Hz |
| \(C_{\text{switch}}\) | cycle count from the previous equation | cycle |

The cycle counts are zero-wait-state values; flash wait states, DMA contention, and validation add cycles, and Lab 2 measures the difference.

#### 4. Overhead and the maximum switch rate

If the kernel switches \(f_s\) times per second, the CPU fraction spent switching is:

$$
U_{\text{switch}} = f_s \, t_{\text{switch}} = \frac{f_s C_{\text{switch}}}{f_{\text{cpu}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U_{\text{switch}}\) | CPU fraction spent in the switch | dimensionless |
| \(f_s\) | switch frequency | Hz |
| \(t_{\text{switch}}\) | switch time | s |

At 1 kHz the full frame costs 0.0765 percent; at 20 kHz, 1.529 percent. The basic frame costs 0.706 percent at 20 kHz, so the FP save adds 0.823 percent: an unsaved context costs a failed inverter, not a fraction of a percent. For a budget \(U_{\max}\), the highest rate is:

$$
f_{s,\max} = \frac{U_{\max} f_{\text{cpu}}}{C_{\text{switch}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(f_{s,\max}\) | maximum switch rate for the budget | Hz |
| \(U_{\max}\) | CPU fraction allocated to switching | dimensionless |

With \(U_{\max} = 0.02\) and the full frame, \(f_{s,\max} = 26{,}154\) switches per second. A 50 µs current-loop switch, 20,000 per second, leaves 23 percent unused.

#### 5. Stack depth, guard band, and canary margin

A task stack must hold its frame, worst-case call chain, and guard band:

$$
S_{\text{stack}} = S_{\text{frame}} + S_{\text{chain}} + S_{\text{guard}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(S_{\text{stack}}\) | bytes reserved for the task stack | byte |
| \(S_{\text{frame}}\) | 4 times the frame length in words, 64, 136, or 200 | byte |
| \(S_{\text{chain}}\) | worst-case call chain below the frame | byte |
| \(S_{\text{guard}}\) | unpainted or MPU-protected margin | byte |

For a full-frame task with a 384-byte call chain and a 64-byte guard, \(S = 200 + 384 + 64 = 648\) bytes. Six such tasks need 3,888 bytes, under five percent of the G474's 96 KiB. The old 16-word frame left 64 bytes; the 136-byte extended frame did not fit.

The paint high-water mark gives actual depth. With the stack painted with a 32-bit pattern and the frame occupying the top \(W\) words, the index \(H\) of the first untouched word satisfies:

$$
\text{used} = S - H, \qquad \text{margin} = H - G,
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(H\) | index of the lowest word still holding the paint | word |
| \(S\) | stack capacity in words | word |
| \(G\) | highest index of the guard band, 3 in the reference | word |
| \(\text{margin}\) | words of unused stack between the guard and the deepest use | word |

A margin of zero or less means the guard was reached. The check errs safely: pushes move downward, so the painted/overwritten boundary is the deepest pointer reached. The base canary catches a pointer that crossed the whole region, the scan catches it earlier, and an MPU guard faults instead of overwriting.

A write can defeat the canary by storing the pattern. A random 32-bit write does so with probability \(2^{-32}\); over \(n\) words and \(r\) runs the expected false "untouched" words are:

$$
E_{\text{false}} = n r \, 2^{-32}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(E_{\text{false}}\) | expected words that a write made equal to the paint | word |
| \(n\) | painted words per scan | word |
| \(r\) | number of runs | run |

For 64 painted words and 10,000 runs, \(E = 1.5 \times 10^{-4}\): the paint is a detector, not a proof. The MPU guard is the proof.

#### 6. Critical-section contribution to blocking

A critical section that masks PendSV delays every switch. If the longest section is \(C_{\text{crit}}\) cycles, the blocking term added to the highest-priority response time is:

$$
B_{\text{switch}} = \frac{C_{\text{crit}}}{f_{\text{cpu}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(B_{\text{switch}}\) | worst-case switch delay from a critical section | s |
| \(C_{\text{crit}}\) | longest critical section in cycles | cycle |

A 20-cycle list update at 170 MHz is 117.6 ns. The number belongs in the response-time analysis of Chapter 8; a critical section that grows with task count turns a constant-time switch into a linear one.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :------------------------ | :------------------- | :----------------------- |
| HardFault immediately after a task first uses floating point | `LR`/`EXC_RETURN` restored as a constant; frame length disagrees with bit 4 | Mixed basic and extended tasks; assert the restored encoding per task |
| Silent FP drift after a switch | S16-S31 not saved; callee-saved FP registers shared between tasks | Full-frame round trip of S0-S15, S16-S31, and FPSCR |
| Fault address looks like a float bit pattern | The hardware popped an FP word as `PC`; the stack pointer was 72 bytes off | Decode the stacked frame; compare PSP with the TCB frame length |
| Switch works until a critical section is added | PendSV pended but serviced inside the section | `yield()` returns deferred; count unchanged until the outermost exit |
| Occasional corrupted task state at high interrupt load | PendSV priority above another handler, or a switch called from an ISR | Read `SHPR3`; assert PendSV is the lowest priority |
| Task faults only after deep recursion | Stack sized from the frame alone; no guard | Paint, high-water scan, and MPU guard fault record |
| `UsageFault` with `INVSTATE` on the first task | `PC` bit 0 or xPSR bit 24 clear in the initial frame | Initialize and validate every first frame before `start()` |
| Switch cost grows with the number of tasks | Linear scan of the ready set instead of a bitmap | Measure `best()`; assert the five-step bitmap scan |

### Structured Diagrams & Register Maps

The switch is a relay between two thread contexts through one handler context. The hardware owns the outer frame; the kernel owns the inner one.

```
Task A (PSP)            Handler (MSP)                         Task B (PSP)
    |                        |                                    |
    |  interrupt             |                                    |
    +--- hardware entry ---->|  push R0-R3,R12,LR,PC,xPSR         |
    |                        |  push S0-S15,FPSCR,rsvd  (if FPCA) |
    |                        |  LR = EXC_RETURN                   |
    |                        |  ICSR.PENDSVSET = 1                |
    |                        |  other handlers, tail-chain        |
    |                        |  PendSV:                           |
    |                        |    push S16-S31, R4-R11            |
    |                        |    TCB[A].sp  = PSP                |
    |                        |    TCB[A].exc = LR                 |
    |                        |    select B from bitmap            |
    |                        |    PSP = TCB[B].sp                 |
    |                        |    pop R4-R11, S16-S31             |
    |                        |    LR = TCB[B].exc                 |
    |<--- exception return --+--- BX LR -------------------------->|
    |                        |    pop hardware frame              |
    |                        |    SP = SP + frame_words           |
```

The memory layout follows from the push order. The saved PSP addresses R4; the hardware frame sits above the software block, and the three shapes differ only in optional blocks.

```
low address                                                    high address
+--------+-------+-----------+------------------+---------------------------+
| canary | guard | R4-R11    | [S16-S31]        | [S0-S15,FPSCR,rsvd] | R0-R3,R12,LR,PC,xPSR |
+--------+-------+-----------+------------------+---------------------------+
   ^base    ^G     ^saved PSP                                          ^initial SP
```

| Frame | R4-R11 | S16-S31 | S0-S15 | FPSCR, reserved | R0-R3, R12, LR, PC, xPSR | Words |
| :---- | :----- | :------ | :----- | :-------------- | :----------------------- | :---- |
| basic | 0-7 | absent | absent | absent | 8-15 | 16 |
| extended | 0-7 | absent | 8-23 | 24-25 | 26-33 | 34 |
| full | 0-7 | 8-23 | 24-39 | 40-41 | 42-49 | 50 |

The state machine has one deferred transition. A yield inside a critical section moves the request to pending; the outermost exit either switches or leaves the current task running.

```mermaid
stateDiagram-v2
    [*] --> Unstarted
    Unstarted --> Running: SVC restores the first frame
    Running --> Running: PendSV switches to another task
    Running --> Running: PendSV finds no better task
    Running --> Pending: yield inside a critical section
    Pending --> Running: exit_critical services PendSV
    Running --> Refused: frame mismatch or canary failure
    Refused --> Running: repair the TCB
```

`EXC_RETURN` is decoded, not guessed:

| Bits | Field | Meaning |
| :--- | :---- | :------ |
| 31:5 | marker | all ones |
| 4 | `FType` | 1 = basic frame, 0 = extended frame |
| 3 | `Mode` | 1 = return to thread mode, 0 = handler mode |
| 2 | `SPSel` | 1 = PSP, 0 = MSP |
| 1 | reserved | 0 |
| 0 | valid | 1 |

`CONTROL`, `ICSR`, `FPCCR`, `SHPR3`, and `CCR` complete the map:

| Address | Register | Field | Bits | Access | Meaning |
| :------ | :------- | :---- | :--- | :----- | :------ |
| special | `CONTROL` | `nPRIV` | 0 | RW | 1 = unprivileged thread |
| special | `CONTROL` | `SPSEL` | 1 | RW | 1 = thread uses PSP |
| special | `CONTROL` | `FPCA` | 2 | RO | 1 = FP context active |
| `0xE000_ED04` | `ICSR` | `PENDSVSET` | 28 | RW | Pend PendSV |
| `0xE000_ED04` | `ICSR` | `PENDSVCLR` | 27 | RW | Clear a pending PendSV |
| `0xE000_ED04` | `ICSR` | `VECTACTIVE` | 8:0 | RO | Active exception number |
| `0xE000_ED20` | `SHPR3` | `PRI_14` | 23:16 | RW | PendSV priority, `0xFF` = lowest |
| `0xE000_ED14` | `CCR` | `STKALIGN` | 9 | RW | 1 = 8-byte exception alignment |
| `0xE000_EF34` | `FPCCR` | `LSPACT` | 0 | RO | Lazy save pending |
| `0xE000_EF34` | `FPCCR` | `LSPEN` | 30 | RW | 1 = lazy stacking enabled |
| `0xE000_EF34` | `FPCCR` | `ASPEN` | 31 | RW | 1 = automatic stacking enabled |

The switch depends on `FPCCR.ASPEN = 1` and `FPCCR.LSPEN = 0` for the deterministic policy, or `LSPEN = 1` only if the handler resolves `LSPACT` before it changes tasks.

### Implementation — Verified C++20

The header `code/include/rtos/ch07_mini_kernel.hpp` contains the switch contract as four types. The excerpts below show the frame validity contract, the ready-list links, and the deferred switch path. `ContextFrame` derives `kind()` from the span length and `EXC_RETURN` bit 4, never from a compile-time constant; `SchedulerLists<Capacity>` is a 32-bit mask plus one doubly linked list per priority; `MiniKernel<Capacity>` implements the SVC restore, PendSV request, deferred switch, canary check, and live-kind check.

`valid()` requires the architectural marker, a thread-mode return on PSP, a frame length that agrees with `EXC_RETURN` bit 4, and the Thumb bits in both the stacked PC and xPSR. `initialize()` refuses an entry or exit address whose bit 0 is clear.

```cpp
@@EXCERPT:code/include/rtos/ch07_mini_kernel.hpp:253:301@@
```

`insert()` and `remove()` are pointer-free index updates into a fixed array; `best()` scans the ready mask in a fixed five steps. No operation walks the ready set.

```cpp
@@EXCERPT:code/include/rtos/ch07_mini_kernel.hpp:488:543@@
```

`service_pendsv()` selects and validates before it mutates. If the outgoing TCB is inconsistent, the live frame is wider than the TCB promises, or the target TCB is invalid, nothing is written and the running task stays current.

```cpp
@@EXCERPT:code/include/rtos/ch07_mini_kernel.hpp:685:736@@
```

The test excerpt is the mixed-frame refusal: a live extended frame cannot be saved into a basic TCB, so the switch is rejected without changing the stack or the current task.

```cpp
@@EXCERPT:code/tests/test_ch07.cpp:543:554@@
```

The normative command:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch07.cpp \
    -o /tmp/test_ch07
/tmp/test_ch07
```

Output:

```text
test_ch07: ok
```

The host build uses 64-bit pointers and `usize`; the Cortex-M column is the same layout with 32-bit ones, which is why the kernel object shrinks by 76 bytes but the `live_words_[50]` array does not.

| Object | Host (64-bit) | Cortex-M4 | Contents |
| :----- | :------------ | :-------- | :------- |
| `ContextFrame` | 24 B | 12 B | span (pointer and length) plus `EXC_RETURN` |
| `MiniTcb` | 48 B | 28 B | name, stack span, PSP index, priority, state, kind, encoding, counters |
| `TaskSpec` | 48 B | 28 B | the same fields without the counters and links |
| `SchedulerLists<8>` | 112 B | 104 B | 32 heads, 32 tails, eight links, eight priorities, mask, count |
| `MiniKernel<3>` | 480 B | 404 B | three TCBs, one list set, 50 live words, control counters |
| `MiniKernel<8>` | 744 B | 564 B | eight TCBs, one list set, the same live words |

The flash cost is the kernel methods plus the switch prologue. The methods are small and non-recursive; the hot path has no division, no heap, and no loop over tasks. The 50-word `live_words_` array is the host stand-in for the register file, not a target allocation.

`start()` validates every frame once, so it touches at most `Capacity` frames, a template constant. `add_task`, `yield`, `service_pendsv`, `enter_critical`, and `exit_critical` touch a fixed number of words; `SchedulerLists::best()` is a fixed five-step bitmap search. Storage is `Capacity` list nodes plus the largest stack frame, both fixed by the template, so the kernel does not allocate and its sizes do not change at run time.

::: {.budget title="Switch budget at 170 MHz"}
The model's full-frame path is 130 cycles, 764.7 ns. At the 20 kHz current-loop rate it consumes 1.529 percent of the CPU; the basic path would consume 0.706 percent, so the full FP save costs 0.823 percent. The 2 percent budget allows 26,154 switches per second. The ready-list operation is a mask read, a five-step shift, and two index updates.
:::

MISRA C++:2023 rationale:

- the header uses only `<array>`, `<cstddef>`, `<cstdint>`, and `<span>`; no exception, RTTI, virtual dispatch, or dynamic allocation appears;
- every narrowing conversion is an explicit `static_cast`, and `FrameKind`, `TaskState`, `SwitchResult`, and `PendSvOutcome` are scoped enumerations with fixed `u8` underlying types;
- stack addresses are word indices into a caller-owned `std::span`; there is no pointer arithmetic beyond the span bounds and no `reinterpret_cast`;
- semantic constants are named: `kExcReturnThreadPspBasic`, `kControlSpsel`, `kStackPaint`, `kCanary`, `kPriorityLevels`, `kNoPriority`;
- fallible operations return a value and are marked `[[nodiscard]]`; a refused switch leaves the running task current instead of setting a hidden error flag;
- the list arrays are fixed-capacity `std::array` objects; every index is checked against `Capacity` or `kPriorityLevels` before use.

::: {.note title="The header is the contract, the prologue is the implementation"}
The header models the frame layout, `EXC_RETURN` policy, and list ordering on the host; it does not execute `VSTMDB`, write `SHPR3`, or set `CONTROL.SPSEL`. The adapter must implement the push order, save `LR` before the first `BL`, and give PendSV the lowest priority. The test proves the contract; the adapter proves the register writes.
:::

::: {.checkpoint title="Checkpoint"}
If a task can be restored without its own `EXC_RETURN`, the frame is not the context. If a switch can occur inside a critical section, the ready-list update is not atomic. If the canary lives inside the saved frame, the overflow check cannot see the overflow. If `best()` scans the task array, the switch is not constant time.
:::

### Lab 1 — Guided: Trace PendSV on Cortex-M

**Goal.** Trace one switch from request to the next task's first instruction, reconciling every stack pointer and encoding with the model.

1. Build the three-task table: `Current` priority 1 full frame, `Speed` priority 3 extended, `Comms` priority 5 basic. Compute each frame length and initial PSP from a 1 KiB stack.
2. Start the kernel; confirm `Current` is selected, `CONTROL.SPSEL = 1`, and the first `EXC_RETURN` matches the declared frame.
3. Break at PendSV entry and record `PSP`, `MSP`, `LR`, `CONTROL`, `FPCCR`, `ICSR`. Decode the frame at `PSP`: software block, then hardware words.
4. Step the prologue; record the new `PSP`, TCB fields, and ready mask. Compare with `ContextFrame::kind()` and `MiniTcb::frame_fits()`.
5. Switch from `Speed` with `yield()`, dump each saved frame, and verify R4-R11, S16-S31, S0-S15, FPSCR, `PC`, `xPSR` against the layout table.
6. Repeat with `CONTROL.FPCA` clear and explain why the same code yields a 16-word frame.

**Deliverable.** A trace table per step: task, `PSP`, `LR`, `CONTROL`, `FPCCR`, frame kind, next task. A paragraph naming the first field that would disagree under a constant `EXC_RETURN`.

### Lab 2 — Independent: Measure switch cost

**Goal.** Replace the cycle table with measurements and show where the model is wrong.

1. Enable `DWT->CYCCNT` (`DWT_CTRL.CYCCNTENA = 1`) and confirm it counts at core clock; a GPIO toggle adds its own latency.
2. Measure basic, extended, and full-frame pairs on one board. Record the counter before `yield()`, at the next task's first instruction, and after 10,000 switches; report minimum, mean, maximum.
3. Compare each measurement with the model. Attribute the difference to flash wait states, validation, the PendSV vector branch, and a connected debugger.
4. Measure the longest critical section and compute \(B_{\text{switch}}\); add it to the 20 kHz task's response budget.
5. Compute overhead at 1 kHz and 20 kHz and the maximum rate for a 2 percent budget; compare with prediction.
6. Repeat the full-frame measurement with lazy stacking. Show the frame size is unchanged and `FPCCR.LSPACT` must be resolved before the switch.

**Deliverable.** A table of measured and predicted cycles for the three kinds, the difference, overhead, and maximum rate. One sentence naming the measurement that invalidates the zero-wait-state assumption.

### Lab 3 — Challenge: Add a stack overflow check

**Goal.** Detect stack exhaustion before it corrupts a TCB and distinguish the three mechanisms.

1. Paint every task stack with `0xA5A5_A5A5` before frame initialization. Keep the base canary at index 0 and a four-word guard at indices 1 to 4.
2. After a run, scan from the base for the first non-paint word. Compute used bytes and margin for all three tasks; record the deepest.
3. Check the canary at every switch and refuse a corrupt one. Show the refusal leaves the running task current and reports the failing task.
4. Overflow a task with a recursive function. Record which fires first: high-water scan, canary at the next switch, or MPU guard at the faulting store. Record the fault address and task.
5. Add a no-access MPU guard below the canary and a `MemManage` handler that records task and address. Explain why only the guard stops the write before corruption.
6. Compute the paint's false-negative probability for the measured stack and decide whether the canary is production or diagnostic only.

**Deliverable.** A per-task table of painted words, used words, margin, and first detector. A short argument for the production configuration.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Returning with a hardcoded basic EXC_RETURN"}
**Root cause.** The port stores the PSP but not the `EXC_RETURN` from `LR`, so every restore uses the pre-FPU encoding. **Symptom.** A HardFault right after a task first uses the FPU, with a float-like stacked `PC`; after a partial fix, a silent drift in callee-saved registers. **Fix.** Save `EXC_RETURN` in the TCB beside the PSP, derive the frame length from bit 4, and test a mixed basic and extended task set. If the task uses S16-S31, save the 16-word callee-saved block as well.
:::

::: {.pitfall title="Pitfall 2 — Switching context inside an interrupt above PendSV"}
**Root cause.** The switch is called from a normal ISR, or PendSV gets a middle priority and preempts a handler. **Symptom.** A switch occurs while a higher-priority handler's frame is on MSP, or two switches nest and the PSP no longer points at a complete frame; the fault is rare and load-dependent. **Fix.** PendSV must have the lowest configurable priority, `SHPR3[23:16] = 0xFF`. Only PendSV switches. A ready-list update raises `BASEPRI` to the PendSV priority; the final register exchange is the exception return, which the hardware performs atomically.
:::

::: {.pitfall title="Pitfall 3 — An odd frame size or a 4-byte-aligned stack"}
**Root cause.** The frame is sized in words without checking bytes, or the stack follows a 4-byte object. **Symptom.** A `UsageFault` on exception entry or return, or a silent realignment that leaves the task's locals at the wrong offsets; float arguments passed through the stack are corrupted. **Fix.** Place every stack at an 8-byte boundary, keep every frame length a multiple of eight bytes, reject an odd saved word index, and assert `CCR.STKALIGN` behaviour in the test.
:::

::: {.pitfall title="Pitfall 4 — A canary inside the saved frame"}
**Root cause.** The paint or canary sits at the top of the stack, inside the frame initialization's area. **Symptom.** The check passes after an overflow because the overflow wrote over the frame, not over the canary; or it fails immediately on a healthy task because the frame initialization overwrote the canary. **Fix.** Put the canary at index 0 and the guard above it, keep the frame at the top of the stack, paint only the free region, and check the canary at every switch. Add a high-water scan and an MPU guard for the cases the canary cannot see.
:::

### Chapter Summary

A context switch changes the stack pointer and the saved register set. The Cortex-M4F makes that set a function of the live context: eight core words always, eighteen FP words when `CONTROL.FPCA = 1`, and sixteen more when the task owns S16-S31. The hardware encodes the shape in `EXC_RETURN` bit 4 and expects the same value back. A constant, or a frame sized from an older board, pops the wrong words.

The reference makes the contract explicit. `ContextFrame` derives the kind from the span and encoding, `MiniTcb` stores the encoding beside the PSP, and `service_pendsv` refuses a switch when the live kind disagrees with the TCB. `SchedulerLists` keeps 32 priorities in a bitmap and a list per level: five shifts and two index updates. The critical section is a depth counter in the model and a `BASEPRI` threshold on the target; the switch is deferred to the outermost exit. SVC restores the first task with `PC` bit 0, xPSR bit 24, and an aligned PSP.

The arithmetic is the design. The frames are 16, 34, and 50 words: 64, 136, and 200 bytes. The switch is 60, 96, and 130 cycles: 352.9, 564.7, and 764.7 ns at 170 MHz. The full frame costs 1.529 percent at 20 kHz and allows 26,154 switches per second under a 2 percent budget. A 648-byte stack holds a 200-byte frame, a 384-byte chain, and a 64-byte guard. A 20-cycle section adds 117.6 ns of blocking. These numbers say when the switch is cheap; the layout says when it is correct.

### Exercises

#### Exercise 1

A task runs on PSP with `CONTROL = 0x0000_0006`, `FPCCR = 0x8000_0000`, saved PSP `0x2000_1F80`, and uses S0-S31. An exception preempts it, and PendSV saves the context. Compute the frame length in words and bytes, the address of R0, the address of the stacked PC, the `EXC_RETURN` PendSV must store, and the PSP used on return. Repeat for `CONTROL = 0x0000_0002`, the same `FPCCR` and PSP. Explain why the second frame is 16 words though `FPCCR` is identical.

#### Exercise 2

At 170 MHz, a switch takes 60 cycles for a basic frame, 96 extended, and 130 full. The current loop runs at 20 kHz, the speed loop at 1 kHz, and the CAN task at an average 2 kHz; each switches once per period or event. Compute the annual switching time, the CPU percentage, and the maximum rate for a 2 percent budget. Then add 12 cycles of flash wait state and 14 of validation and recompute.

#### Exercise 3

A task stack is 1 KiB and the full frame 200 bytes. After a run the paint scan returns \(H = 142\) words from 256, with the guard at indices 1 to 4. Compute used bytes, free bytes, the margin in words and bytes, and the first overflow index. Then place a canary, guard band, and MPU region, and compute the probability that a random 32-bit write defeats the paint over 10,000 runs with 200 painted words. State which mechanism detects a 4-byte overflow below the frame before index 0.

#### Exercise 4

Extend `MiniKernel` with `block_current()` and `unblock(TaskId)`. `block_current()` removes the running task from the running state and forces a PendSV; the task must not be selected again until `unblock` inserts it at the tail of its priority list. State the preconditions, the effect on `switch_pending_`, `current_`, the lists, and the canary, write the C++20 functions and a host test that fails if a blocked task is selected or if the switch is serviced inside a critical section. Keep the operation allocation-free and bounded by a fixed number of list updates.

#### Exercise 5

A field unit reports a HardFault with `LR = 0xFFFF_FFFD`, `CONTROL = 0x0000_0006`, `FPCCR = 0x8000_0000`, `PSP = 0x2000_1F60`, and a stacked word at `PSP + 56` equal to `0x3F80_0000`. The TCB records a 16-word frame and a saved PSP of `0x2000_1F60`. Identify the mismatch, compute the correct frame length and the correct `EXC_RETURN`, the address the hardware actually reads as `PC`, and the two code changes that prevent the fault and the silent S16-S31 drift. Then write the `ContextFrame` test that reproduces the mismatch and proves the refusal path.

### Connections

This chapter opens Volume II. Chapter 6 built the cooperative loop and the progress contract a preemptive kernel must preserve; the watchdog's liveness verdict now depends on the scheduler running every task. Chapter 8 inserts the switch cost and the blocking term into the response-time recurrence \(R_i \le D_i\). Chapter 9 builds synchronization on top of this switch, and Chapter 10 accounts for the stack, canary, and MISRA evidence.

Appendix A holds the NVIC registers, exception numbers, and `EXC_RETURN` encodings. Appendix B covers the FDCAN peripheral the `Comms` task uses. Appendix C contains the worked solutions, including the blocked-task extension and the field-dump reconstruction. Chapter 3 supplies the exception-entry latency and the fault decoder; both chapters share the eight-word basic frame.