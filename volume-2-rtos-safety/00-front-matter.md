# Volume II — RTOS Safety

::: {.partintro title="About Volume II"}
Volume II turns the bare-metal machine of Volume I into a concurrent system
whose timing and failure behaviour are provable. It establishes four contracts:
a bounded context switch that saves and restores one execution context in a
fixed number of cycles; response-time schedulability that proves every task
reaches its deadline; bounded blocking that lets tasks share data without an
unbounded priority inversion; and a safety supervisor that drives the system to
a defined safe state when the software or the plant misbehaves. The volume is
deliberately narrow: one Cortex-M4F, one SysTick, one PendSV switch, one
fixed-priority scheduler, and one rule that every timing number carries its
clock, tick, and measurement method. Volume III carries the result onto CAN.
:::

### From a machine to a kernel

Chapter 6 closed with a superloop: one execution context, one stack, one
instruction stream. `main()` runs a loop, interrupts preempt it, and every
handler returns to the same place. That machine is deterministic because there
is only one program counter to reason about. Add a second task and the guarantee
does not weaken gradually; it disappears. The machine now has two stacks, two
program counters, and one CPU, and nothing in the C++ source says which one runs
next.

Concurrency is not free. The price is paid in four places, and a kernel is the
mechanism that pays it once instead of in every application:

1. **The stack pointer switch.** Two call chains cannot share one stack. Each
   task needs its own stack, and the switch must save the outgoing task's
   `r4`–`r11` and `PSP`, load the incoming task's `PSP`, and return with an
   `EXC_RETURN` value that selects thread mode. The switch is a fixed
   instruction sequence, not a function call.
2. **The scheduler data structure.** The kernel needs one task control block
   per task, one ready list per priority, a delayed list ordered by timeout,
   and a blocked list keyed by the object waited on. The capacities are fixed at
   compile time, because the kernel may not allocate after the scheduler starts.
3. **The tick and time base.** Delay, timeout, and periodic release all need a
   clock. One SysTick interrupt increments a tick count, expires delays, and
   requests a switch when a task becomes ready. Without that time base, a
   "delay" is a busy loop with no bound.
4. **The critical-section discipline.** A ready list, a tick count, and a
   timeout field are shared between the kernel and an interrupt. They may be
   mutated only inside a critical section or from handler mode, and a task may
   never touch them directly. The rule is what makes the other three contracts
   hold under preemption.

These four are the minimum. A library that adds a task abstraction without them
has not added concurrency; it has added a naming convention.

An RTOS is a timing architecture, not a library. A library is called by a task
and inherits the caller's timing; a kernel decides when every task runs, so it
owns the timing of the whole system. Calling a library adds one call path.
Adding a task changes every response time in the system, because the new task's
execution can land inside any other task's window. That is why the kernel's
correctness claim is a schedulability claim, and why this volume derives the
claim rather than listing features.

### The four questions

The volume answers four questions in a fixed order. Each chapter produces
evidence, not only an explanation: a measurement, a bound, an invariant, or a
state machine that a reader can inspect.

| Question | Chapter | Evidence |
|:--|:--|:--|
| How does control move between tasks? | Chapter 7 | Measured switch cycles and a decoded `EXC_RETURN` value |
| Will every task meet its deadline? | Chapter 8 | A response-time table and a WCET measurement |
| Can tasks share data without unbounded blocking? | Chapter 9 | A priority-inheritance blocking bound and a zero-copy pool invariant |
| What happens when the system or the plant misbehaves? | Chapter 10 | A safety state machine, a plausibility vote, and a MISRA deviation record |

The order is not editorial. A switch without a time base cannot be scheduled; a
schedule without a blocking bound is unsound as soon as two tasks share a
resource; and a blocking bound without a supervisor has no response when the
bound is exceeded.

### Scheduling notation

The notation is locked in `SPEC.md` §11 and is not redefined here. One symbol,
one quantity. In Volume I, \(R_i\) also named an input resistance; in this
volume the scheduling meaning is the only one in use, and a chapter that needs
the electrical quantity renames it locally.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(T_i\) | release period of task \(i\) | s |
| \(D_i\) | relative deadline of task \(i\) | s |
| \(R_i\) | worst-case response time of task \(i\) | s |
| \(B_i\) | blocking time of task \(i\) | s |
| \(hp(i)\) | set of tasks with priority higher than \(i\) | set |
| \(P_i\) | priority rank of task \(i\) | rank |
| \(U\) | processor utilisation | 1 |

Priorities follow the CMSIS convention: a numerically lower value is more
urgent. The convention is a property of the register encoding, not a preference,
and it is the reason the ready-list search selects the lowest non-empty priority
index.

The first necessary condition is utilisation:

$$
U = \sum_{i=1}^{n} \frac{C_i}{T_i}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(U\) | processor utilisation | 1 |
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(T_i\) | release period of task \(i\) | s |
| \(n\) | number of tasks in the set | count |

A task set with \(U \le 1\) is not necessarily schedulable. The condition says
the processor has enough total capacity, not that the capacity is available when
a task needs it. A low-priority task that holds a mutex can delay a high-priority
task, and a burst of releases can put three instances of one task inside a single
response window. Utilisation is a filter, not a proof.

The proof is the response-time recurrence:

$$
R_i = C_i + B_i + \sum_{j \in hp(i)} \left\lceil \frac{R_i}{T_j} \right\rceil C_j.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_i\) | worst-case response time of task \(i\) | s |
| \(C_i\) | worst-case execution time of task \(i\) | s |
| \(B_i\) | worst-case blocking time of task \(i\) | s |
| \(hp(i)\) | set of tasks with priority higher than \(i\) | set |
| \(T_j\) | release period of task \(j\) | s |
| \(C_j\) | worst-case execution time of task \(j\) | s |
| \(\lceil \cdot \rceil\) | ceiling to the next integer | 1 |

The first term is the task's own execution; the second is the longest time it
can be blocked by a lower-priority task; the sum is the interference from every
higher-priority task. The ceiling appears because a higher-priority task
released at the start of the window can be released again inside it. A task set
is schedulable iff \(R_i \le D_i\) for every task \(i\).

The recurrence is solved by fixed-point iteration. Start with
\(R_i^{(0)} = C_i + B_i\), substitute the current value into the right-hand side,
and stop when the value repeats or exceeds \(D_i\). A repeat is the least fixed
point; an exceedance is a deadline miss, and the iteration has proved it without
running the system. With \(B_i = 0\) and rate-monotonic priorities, the same
recurrence is the classical response-time test; that test is a special case of
this analysis, not a separate theory.

### The reference kernel

The kernel used in this volume is fixed-priority preemptive: one SysTick, one
PendSV switch, one ready list per priority, static task control blocks and
stacks, no heap after the scheduler starts, and no dynamic priority change
except the inheritance protocol used by Chapters 8 and 9.

| Property | Value |
|:--|:--|
| Scheduler | Fixed-priority, preemptive |
| Tick | One SysTick interrupt |
| Switch | One PendSV exception |
| Ready structure | One list per priority, selected by a bitmap |
| Task control block | Static, one per task, fixed capacity |
| Task stack | Static, one per task, 8-byte aligned |
| Heap | None after scheduler start |
| Priority changes | None at run time except priority inheritance |
| Switch cost | Fixed: one ready-list operation |

The processor has two stack pointers. Handler mode always uses `MSP`; thread
mode uses `MSP` when `CONTROL.SPSEL` is zero and `PSP` when it is one. The kernel
runs in handler mode for three reasons: handler mode is always privileged, so
the kernel can touch `SCB`, `NVIC`, and the system control space without
elevating a task; it has a stack of its own, so a task cannot exhaust the
kernel's stack; and thread-mode code cannot preempt it. The switch is a PendSV
exception at the lowest priority, so it runs after every other handler and never
inside one.

| Execution state | Mode | Active stack | Privilege |
|:--|:--|:--|:--|
| Reset | Thread | `MSP` | Privileged |
| Kernel or interrupt | Handler | `MSP` | Privileged |
| Privileged task | Thread | `PSP` | Privileged |
| Unprivileged task | Thread | `PSP` | Unprivileged |

The `EXC_RETURN` value selects the return: `0xFFFFFFFD` returns to thread mode
with `PSP`, `0xFFFFFFF9` returns to thread mode with `MSP`, and `0xFFFFFFF1`
returns to handler mode with `MSP`. A kernel that returns with the wrong value
does not corrupt the current stack; it restores the wrong stack and the failure
appears in the next task, which is why Chapter 7 decodes the value instead of
trusting the debugger's mode display.

A task is dormant while its control block is initialized but not started, ready
when it sits on a ready list, running when it is selected, blocked when it waits
for an event with a timeout, suspended when it is removed from scheduling by
request, and dormant again when it terminates and its control block returns to
the static pool. The diagram labels every edge with `event / action`.

```text
  [dormant] -- start --> [ready] -- dispatch --> [running]
                             ^                       |
                             |                       | block / save PSP, PendSV
                             |                       v
                             +------ unblock ----- [blocked]

  [running]   -- suspend / remove from ready list --> [suspended]
  [suspended] -- resume / insert by priority ------> [ready]
  [any state] -- terminate / release TCB ----------> [dormant]
```

One ready list per priority is the mechanism that keeps the switch fixed-cost. A
32-bit bitmap marks the non-empty lists, a single bit scan finds the lowest set
bit, and the selected list yields its head task. No list is searched, no task is
compared, and the cost does not grow with the number of tasks. The price is paid
at configuration time: every used priority owns a list, and the number of lists
is a compile-time constant.

### Memory protection and stack budget

The MPU has eight regions on the reference part. A task stack gets a region and
a guard band; the kernel's code and read-only data get a region; the peripheral
space gets device attributes. The linker script says where objects live; the MPU
says who may read, write, or execute them. The two mechanisms are complementary,
and neither replaces the other.

The guard band is a no-access region at the low end of a stack. It must be at
least 32 bytes, the MPU minimum, and power-of-two aligned. Because the stack
grows downward, the guard sits immediately below the stack budget, so the first
write past the budget faults instead of continuing into the next object. The
fault is a `MemManage` exception with a recorded address, and the safety
supervisor can name the task that overflowed.

Stack painting is the measurement that makes the budget falsifiable. Before a
task first runs, the kernel writes a canary pattern to every free word of its
stack. After the task has run, the deepest overwritten canary marks the
high-water line: the usage is the distance from the initial stack pointer to
that line, and the margin is the budget minus the usage. A budget without a
high-water measurement is a hope, not a bound.

There is a difference between a stack overflow that faults and one that silently
corrupts. With a guard band, the overflow is an exception at the offending
instruction, the fault address is in the status register, and the response is
defined. Without a guard band, the stack grows into the neighbouring `.bss` and
changes a variable that belongs to another task. No exception is raised, the
corrupted value may be read hours later, and the trace points at the reader
rather than the writer. The guard band converts a latent data corruption into a
contained fault, which is the whole point of memory protection.

The budget is the sum of five terms:

$$
S_i = S_{\text{frame}} + S_{\text{call}} + S_{\text{isr}} + S_{\text{fpu}} + S_{\text{guard}}.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S_i\) | stack budget of task \(i\) | byte |
| \(S_{\text{frame}}\) | exception frame on the task stack | byte |
| \(S_{\text{call}}\) | worst-case call chain below the frame | byte |
| \(S_{\text{isr}}\) | nested interrupt stack cost | byte |
| \(S_{\text{fpu}}\) | floating-point extension frame | byte |
| \(S_{\text{guard}}\) | guard band below the budget | byte |

Every term is rounded up to an 8-byte multiple before the sum, because the
AAPCS requires 8-byte alignment at every public interface and exception entry
preserves it. The rounding is not cosmetic: a 4-byte residue in one term can
push the next term across an alignment boundary, and the sum of the rounded
terms is the only value the hardware will actually reserve.

A 1 kHz control task on the 170 MHz reference part, with SysTick reloaded for a
1 kHz tick and no prescaler, has the following budget. The clock is 170 MHz, the
tick is 1 ms, and the rounding rule is 8 bytes per term.

| Term | Value | Words |
|:--|:--|:--|
| \(S_{\text{frame}}\) | 32 B | 8 |
| \(S_{\text{call}}\) | 256 B | 64 |
| \(S_{\text{isr}}\) | 32 B | 8 |
| \(S_{\text{fpu}}\) | 72 B | 18 |
| \(S_{\text{guard}}\) | 32 B | 8 |
| \(S_i\) | 424 B | 106 |

The sum is 424 bytes, or 106 words. Eight such tasks reserve 3,392 bytes, which
is 2.6 percent of the 128 KiB SRAM. If the painted stack shows a high-water mark
of 310 bytes, the task has used 310 of its 424 bytes and the remaining 114 bytes
are margin; that margin is evidence from the target, not an estimate from the
source. The 1 kHz figure is the tick rate, not a deadline guarantee. The task
meets a 1 ms deadline only if its response-time recurrence says so.

### Safety and evidence

The volume uses the vocabulary of IEC 61508 and ISO 26262 sparingly and in its
standard meaning. A safety function is the function the equipment must perform
to achieve or maintain a safe state. A safe state is an operating mode in which
the risk is acceptable. Diagnostic coverage is the fraction of dangerous
failures that a diagnostic test detects, claimed per safety function and per
failure mode, not for a product in general. Systematic capability is the
confidence that systematic failures are avoided, expressed in IEC 61508 as a
capability level and supported by process, language subset, and review.
Freedom from interference is the ISO 26262 property that one element cannot
disturb another's timing, memory, or data; the MPU regions, the fixed-priority
schedule, and the bounded blocking term are this volume's mechanisms for it.

| Term | Meaning in this volume |
|:--|:--|
| Safety function | The function that must hold to keep the plant in a safe state |
| Safe state | An operating mode with acceptable risk, entered by a defined transition |
| Diagnostic coverage | The fraction of enumerated dangerous failures that a test detects |
| Systematic capability | Confidence that systematic faults are avoided, supported by process and language subset |
| Freedom from interference | The property that an element cannot disturb another's memory, timing, or data |

The safety case is an engineering artifact, not a narrative. It has claims,
arguments, and evidence, and each part has a different job. A claim states what
is asserted about the system. An argument explains why the evidence supports the
claim. Evidence is a test result, a measurement, an analysis, or a documented
deviation. The three are kept separate because a weak argument cannot be repaired
by adding evidence, and a strong argument without evidence is an opinion.

| Element | Content in this volume |
|:--|:--|
| Claim | Every task meets its deadline, and a detected fault reaches a defined safe state |
| Argument | Response-time analysis over measured WCET, a bounded blocking term, and a supervisor whose state machine is total |
| Evidence | Host tests, DWT cycle counts, a response-time table, painted-stack high-water marks, and a MISRA deviation record |

MISRA C++:2023 conformance is a means, not the claim. The rules restrict the
language so that static analysis is tractable and the compiler cannot introduce
a hidden runtime: explicit conversions, no implicit narrowing, no pointer
arithmetic beyond an array bound, no dynamic allocation in the interrupt path.
Those properties make the timing argument possible; they do not prove a safety
function. A conformance score is not a certificate, and this volume makes no
certification promise. A certificate belongs to a product, a specified safety
function, and an accredited assessor. The book supplies the engineering
artifacts such an assessment would examine, and it states the limits of each one.

### How to read this volume

Every chapter follows the Volume I rhythm: a named problem, a design card that
states the invariant, the theory that makes the invariant plausible, a
derivation with a variable and unit table, a cue-to-mechanism table, a diagram,
compiled C++20, three labs, pitfalls, a summary, exactly five exercises, and
connections.

The three labs are the same ladder as Volume I. **Lab 1 — Guided** reproduces a
trace or measurement and asks for observed values, not expected ones. **Lab 2 —
Independent** removes one scaffold, changes one assumption, and requires a new
test that fails when the invariant breaks. **Lab 3 — Challenge** adds a fault at
the least convenient point, a different clock, or a second writer, with a budget
and evidence. An unmeasured challenge is a story, not an exercise.

Every timing claim in this volume names three things: the clock, the tick, and
the measurement method. A switch cost is quoted at 170 MHz with a 1 kHz tick and
a DWT `CYCCNT` count, or it is not quoted. The rule exists because a cycle count
without a clock is not a time, a deadline without a tick is not a schedule, and a
measurement without a method is not evidence.

Chapters 7 through 10 assume the Chapter 3 exception model, including priority
grouping, tail-chaining, and the `EXC_RETURN` encoding; the Chapter 4 ownership
rules, which say who may write a buffer and when; and the Chapter 6 watchdog
contract, including the progress bitmap, the fault log, and the safe-state entry.
A reader who skipped those chapters should read their summaries before Chapter 7.
No prior RTOS experience is assumed, but the machine contract is not repeated.

::: {.checkpoint title="Before you start"}
You need a Cortex-M4F board (the STM32G474RE is the reference), a debug probe
with DWT access, and a host compiler. The host tests need only `g++` and `make`.
The labs measure on the target; the tests prove the logic on the host. Both are
required, and neither substitutes for the other.
:::

### Verification

The volume makes a falsifiable claim: the code compiles, the invariant is
tested, and every timing number has a measurement behind it. The commands below
are normative. A chapter is not finished until the build and the checks pass.

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch07.cpp -o /tmp/test_ch07
/tmp/test_ch07

make verify-code
make check-links
```

Each chapter substitutes its number for `ch07`. The first command compiles one
test with the full warning set; the second runs it. `make verify-code` configures
`code/` with CMake, compiles every host test with the same set, and runs CTest.
`make check-links` scans the Markdown for unresolved relative links. The flags
are contract: `-Wconversion` and `-Wsign-conversion` catch the narrowing that
turns a 16-bit tick compare into a silent wrap, and `-Werror` makes the catch a
build failure rather than a log line.

A host test can prove the logic of the switch, the arithmetic of the
response-time test, the ownership rule of a zero-copy queue, and the state
transitions of the supervisor. It cannot prove cycle counts, interrupt latency,
or stack depth on the target; the labs measure those with DWT `CYCCNT` and a
painted stack. The host test is evidence for the logic, and the measurement is
evidence for the budget.

### Connections

Volume II stands on Chapters 1 through 6. Chapter 1's linker map is the memory
the kernel partitions into stacks, control blocks, and buffers. Chapter 2's
zero-overhead C++ is the implementation style: no hidden allocation, no virtual
dispatch in the switch path, no exception table. Chapter 3's exception model is
the switch mechanism itself, from the priority grouping that selects PendSV to
the `EXC_RETURN` value that resumes a task. Chapter 4's DMA ownership rules are
the model for zero-copy transfer, where ownership moves instead of bytes.
Chapter 5's timer model is the tick, and Chapter 6's watchdog, progress bitmap,
and fault log are the supervisor's last line of defence.

Volume III carries the kernel onto CAN. Chapter 11 uses this volume's timer
model to derive bit timing from the core clock. Chapter 12 applies the Chapter 4
DMA rules to the M_CAN message RAM and the FDCAN driver. Chapter 13 applies the
gatekeeper pattern to bus-off recovery and transmit arbitration. Chapter 14
turns the same fixed buffer into an encoding contract, where bit position,
length, endianness, scale, and offset agree across every producer and consumer.
Chapters 15 through 17 extend the queue and pool contracts to SAE J1939, CANopen
CiA 301, and the ISO-TP bootloader, where a fixed-capacity buffer and an
unambiguous owner are the difference between a retransmission and a corrupted
image.
Appendix A holds the Cortex-M register map, Appendix B the STM32 FDCAN message
RAM, and Appendix C the worked solutions to every exercise in this volume.