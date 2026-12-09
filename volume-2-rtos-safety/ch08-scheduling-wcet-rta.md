## Scheduling, WCET, RTA

::: {.chaptermeta}
Chapter 8 of 17 · Volume II · Time O(N²·I) analysis, O(N³·I) Audsley · Space O(N) state
:::

On 4 July 1997 the Pathfinder lander began resetting itself within minutes of
touching down on Mars. The highest-priority science task, ASI/MET, shared a
mutex with the low-priority broadcast scheduler. A medium-priority
communications task preempted the scheduler while it held the mutex, so the
science task waited behind work that never touched its resource. The watchdog
concluded that the lander was hung and reset it. The processor had idle time
throughout the episode. The failure was not a shortage of cycles; it was a
schedule in which a low-priority task could block a high-priority one for an
unbounded interval.

The same shape appeared in a press-brake retrofit. A 1 kHz control loop, a
500 Hz telemetry task, and a 250 Hz logger shared an SPI flash. The logger held
the bus for 1.7 ms inside a 3 ms execution, the telemetry deadline was 2 ms, and
the utilisation of the three tasks was 95 %. The utilisation table passed, the
response-time table without a blocking term passed, and the machine shipped.
In the field the telemetry task missed its deadline by 100 µs, and the press
ram travelled 20 µm past the interlock point before the stroke was inhibited.
The three mistakes in that table — a mean instead of a maximum, an absent
blocking term, and no ceiling on the mutex — are the subject of this chapter.

::: {.designcard title="Core invariant"}
A task set is schedulable only when, for every task \(i\), the least fixed
point of \(R_i = C_i + B_i + \sum_{j \in hp(i)} \lceil R_i/T_j \rceil C_j\)
satisfies \(R_i \le D_i\), where \(C_i\) is a measured maximum and \(B_i\) is a
bound over the critical sections of lower-priority tasks. Utilisation is a
necessary filter, never the proof.
:::

### Learning Objectives

By the end of this chapter the reader can:

1. Compute the worst-case response time of every task in a fixed-priority set
   by fixed-point iteration, decide each verdict, and state which task fails
   first when the set is unschedulable.
2. Derive the Liu–Layland utilisation bound \(n(2^{1/n}-1)\), explain why
   \(U\) above the bound proves nothing, and use the exact test where the bound
   is inconclusive.
3. Measure worst-case execution time with the Cortex-M DWT cycle counter,
   including the enable sequence, the 32-bit wrap, the interrupt-masked
   measurement, and the first-use floating-point overhead.
4. Bound blocking under basic priority inheritance and under the immediate
   priority ceiling, including the chained-blocking case, and explain why the
   ceiling turns a sum into a maximum.
5. Implement static-capacity response-time analysis, a maximum-only WCET
   profiler, and a compile-time-ceiling mutex in freestanding C++20, and assign
   priorities with Audsley's algorithm when deadlines are shorter than periods.

### The Problem

#### Problem — the inversion that the utilisation table cannot see

Pathfinder's arithmetic was sound and irrelevant. The utilisation of its task
set was far below one, the processor spent most of its time idle, and every
task had a deadline measured in milliseconds. The miss came from the *order* of
execution, not the *amount* of it. A low-priority task held a mutex, a
medium-priority task preempted it, and the high-priority task waited for the
sum of both. No scalar utilisation number contains that sum.

The press cell makes the same mechanism quantitative. Its three tasks are:

| Task | \(C_i\) | \(T_i\) | \(D_i\) | \(B_i\) | Function |
|:--|--:|--:|--:|--:|:--|
| `control` | 100 µs | 1,000 µs | 1,000 µs | 0 | current loop, highest priority |
| `telemetry` | 200 µs | 2,000 µs | 2,000 µs | see below | ram position to the safety PLC |
| `logger` | 3,000 µs | 4,000 µs | 4,000 µs | 0 | flash log, includes a 1.7 ms SPI write |

The utilisation is \(0.1 + 0.1 + 0.75 = 0.95\). The Liu–Layland bound for three
tasks is \(3(2^{1/3}-1) = 0.7798\), so the bound is silent: it can prove a set
schedulable below 0.7798 and can prove nothing above it. The exact recurrence
without blocking gives responses of 100 µs, 300 µs, and 3,800 µs, all within
their deadlines. The logger has 200 µs of slack. The team read the passing
column and stopped.

In the field the logger's flash write ran while telemetry was released. The
mutex had no ceiling and no inheritance, so the logger continued at its own
priority. The telemetry task waited 1.7 ms for the bus and then needed 200 µs
of its own plus 200 µs of interference from two control releases, for a first
iterate of 2.1 ms (357,000 cycles) against a 2 ms deadline; the analysis reports
that first iterate as the witness, and the true response is larger still. The
safety PLC received the ram position one control period late. Nothing in the
code was wrong in isolation: the flash write was correct, the mutex was correct,
and the utilisation table was correct. The analysis was wrong because it
modelled a schedule as a ratio.

The mechanism is priority inversion, and it has three ingredients: a
lower-priority task that holds a resource, a higher-priority task that needs it,
and a third task whose priority lies between them and which does not need the
resource at all. The third task is what makes the inversion unbounded. Basic
priority inheritance removes it by lending the holder the waiter's priority;
the priority ceiling removes it by making the holder run at a priority that the
third task cannot preempt. Both change \(B_i\), and neither changes \(U\).

### The Solution

The invariant is one inequality per task. To evaluate it, the analysis needs
three inputs that the utilisation ratio discards: a maximum execution time, a
bound on blocking, and the priority order. The solution has four parts.

First, solve the recurrence by fixed-point iteration from
\(R_i^{(0)} = C_i + B_i\), stopping when the value repeats, when it crosses the
deadline, or when a stated iteration budget is exhausted. A repeat is the least
fixed point and a pass; a crossing is a proved miss; an exhausted budget is
`inconclusive` and is treated as not schedulable. The analysis reports the
first task that fails and the number of evaluations it used, so a failure is a
witness rather than a Boolean.

Second, put a static ceiling on every mutex. The ceiling is the most urgent
base priority among the tasks that may lock it. A task that locks the mutex
runs at the ceiling until it unlocks, so no task that could be blocked by it
can preempt it. A task more urgent than the ceiling is not a declared user and
is rejected by `lock`, which turns a miscomputed ceiling into an error at the
first call rather than a deadline miss in the field.

Third, obtain \(C_i\) as a maximum. The DWT cycle counter measures the task
with interrupts masked, the sample campaign covers the branches and the
worst-case flash and floating-point state, and the profiler keeps every sample
and reports the largest. There is no mean accessor, because a mean cannot bound
a deadline. Static analysis supplies the loop bounds that measurement cannot
prove.

Fourth, choose the priority order deliberately. Rate-monotonic order is
optimal when every deadline equals its period. When deadlines are shorter,
Audsley's algorithm assigns priorities from the lowest level upward and finds a
schedulable order whenever one exists under the test. The header implements
both orders over the same task array.

The analysis is offline or boot-time work. It does not run in the control loop,
it does not allocate, and its result is a value that the supervisor of Chapter
10 can log as evidence.

### Theoretical Foundations & Hardware Architecture

#### The critical instant

A task's worst-case response occurs when it is released at the same instant as
every higher-priority task, and every one of those tasks is released again as
early as its period allows. This is the critical instant theorem. Releasing the
higher-priority tasks earlier can only add interference inside the window;
releasing them later removes a job from the window. The theorem is why the
recurrence counts \(\lceil R_i/T_j \rceil\) jobs of task \(j\) and not
\(R_i/T_j\) jobs: the ceiling counts the release at the start of the window
plus every release strictly inside it. The theorem assumes independent tasks,
fixed priorities, and no self-suspension. A task that suspends itself mid-job
can have a larger response than the recurrence predicts, and such a task needs
a suspension-aware analysis that this chapter does not claim.

#### Why utilisation cannot see blocking

Utilisation answers a capacity question: is the total work smaller than the
available time? It cannot answer an ordering question: is the work available
when the deadline needs it? A set with \(U = 0.95\) can pass or fail depending
on the order, and a set with \(U = 0.4\) can fail if a low-priority critical
section is long enough. The Liu–Layland bound is the best statement that can be
made from \(U\) alone under rate-monotonic order and \(D_i = T_i\). It is
sufficient, not necessary: a set above the bound may still pass the exact test,
as the press set does. The exact test is the only one that produces a verdict
per task.

#### Priority inheritance and the ceiling

Under basic priority inheritance, a task that blocks a more urgent waiter runs
at the waiter's priority until it releases the mutex. The medium-priority task
can no longer preempt it, so the inversion is bounded by the critical section.
The bound is a sum: a task can be blocked once by each lower-priority task that
shares a mutex with it, so \(B_i\) is at most the sum of the longest critical
sections of those tasks. The sum is why inheritance alone is weak in a system
with many shared resources.

Under the immediate priority ceiling, the holder runs at the mutex's ceiling
from the moment it locks, whether or not anyone is waiting. The ceiling is at
least as urgent as every declared user, so no declared user can preempt the
holder, and the medium-priority task cannot stretch the section. A task is
blocked by at most one critical section per mutex, so the bound is a maximum
over the lower-priority users rather than a sum over all lower-priority tasks.
The static ceiling is computed offline from the task set, which means it can be
audited without running the system.

Chained blocking is the case in which the high-priority task waits for a
lower-priority task that is itself waiting for a third task. With inheritance,
the chain contributes both critical sections to \(B_i\). With the full ceiling
protocol, a task may lock a resource only when its priority is more urgent than
the ceilings of all resources currently held by other tasks; that admission
rule prevents the chain, so \(B_i\) collapses to one section. The header
implements the single-mutex boost, which bounds one mutex; a multi-resource
system needs the admission rule on top, and Chapter 9's `PriorityMutex` supplies
the inheritance side of the same mechanism.

#### The DWT cycle counter on Cortex-M4F

The Data Watchpoint and Trace unit contains a free-running 32-bit counter that
increments once per core clock. It is gated twice: `DEMCR.TRCENA` (bit 24)
enables the debug and trace block, and `DWT_CTRL.CYCCNTENA` (bit 0) starts the
counter. Writing the second bit without the first produces a counter that never
moves. A debug probe can also lock the DWT through the lock access register, in
which case the enable writes are ignored. The bring-up check is not to read
back the enable bit but to read `CYCCNT` twice and confirm that the value
changed.

At 170 MHz the counter wraps every \(2^{32}/170\times10^6 = 25.26\) s, so a
single wrap inside a measurement is harmless when the elapsed interval is
computed by unsigned subtraction. Two wraps are ambiguous, and the harness must
keep every measured interval below 25.26 s. The counter runs during exception
handlers and during the FPU's lazy stacking, which is exactly why the
measurement masks interrupts: a sample that includes an ISR is a response-time
sample, not an execution-time sample, and inserting it as \(C_i\) would count
the interference twice.

#### WCET: measurement plus static bounds

Worst-case execution time is a property of the task and its worst-case inputs,
not of the average run. Measurement with the DWT is the practical route on a
microcontroller: mask interrupts, read the counter before and after the task
body, store the difference, repeat under a coverage-driven input campaign, and
keep the maximum. The campaign must include the first floating-point
instruction after a context switch, because lazy stacking charges its cost to
the first FP user; it must include the slowest flash wait-state and ART
configuration; and it must include the branch that the bench never takes. A
measurement campaign can miss an input, so it is paired with static analysis of
loop bounds and call depth. The two together are an argument; either alone is a
guess. The average is not an argument at all: it is a statistic of the observed
sample, and the deadline needs a bound on the unobserved worst case.

#### Priority assignment: rate-monotonic and Audsley

Rate-monotonic assignment gives the shorter period the more urgent priority.
When \(D_i = T_i\) it is optimal among fixed-priority assignments: if any
assignment meets all deadlines, rate-monotonic does. When deadlines are shorter
than periods, the optimality disappears. A task with a short deadline and a
long period can need the highest priority even though rate-monotonic would put
it last. Audsley's algorithm handles that case. Assign priorities from the
lowest level upward; at each level, test each unassigned task as if it were the
lowest of the remaining tasks, with all other unassigned tasks above it. If a
candidate meets its deadline, fix it at that level and continue. If no
candidate meets its deadline, no fixed-priority assignment can schedule the set
under this test. The method requires the test to be independent of the order
among the higher-priority tasks, which the response-time test with a fixed
\(B_i\) is.

### Mathematical Derivation

#### 1. The response-time recurrence and its fixed point

The response time of task \(i\) is its own execution plus the blocking it can
suffer plus the interference from every higher-priority task released inside
the window. Writing the window length as the unknown \(R_i\), the equation is

$$
R_i = C_i + B_i + \sum_{j \in hp(i)} \left\lceil \frac{R_i}{T_j} \right\rceil C_j .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R_i\) | worst-case response time of task \(i\) | cycles |
| \(C_i\) | worst-case execution time of task \(i\) | cycles |
| \(B_i\) | worst-case blocking time of task \(i\) | cycles |
| \(hp(i)\) | tasks with priority more urgent than \(i\) | set |
| \(T_j\) | release period of task \(j\) | cycles |
| \(C_j\) | worst-case execution time of task \(j\) | cycles |
| \(\lceil \cdot \rceil\) | ceiling to the next integer | 1 |

The recurrence is homogeneous: any consistent time unit works. The examples
below use cycles because the DWT produces cycles and the header's field names
carry that unit; a value measured in microseconds is converted to cycles before
it is passed in.

The right-hand side is monotone in \(R_i\). Starting from
\(R_i^{(0)} = C_i + B_i\), the sequence

$$
R_i^{(k+1)} = C_i + B_i + \sum_{j \in hp(i)} \left\lceil \frac{R_i^{(k)}}{T_j} \right\rceil C_j
$$

is non-decreasing and bounded above by any solution of the equation, so it
converges to the least fixed point. If an iterate exceeds \(D_i\), monotonicity
carries the exceedance to every fixed point, and the miss is proved without
running the system. If an iterate repeats, the repeat is the fixed point. The
iteration is therefore a decision procedure for \(R_i \le D_i\), provided it is
allowed to run to the fixed point.

The implementation stops at the first iterate that exceeds \(D_i\) and reports
that value. It is a witness that no fixed point can fit inside the deadline, not
the exact response time, which may be larger; the miss verdict is the claim, and
the reported number is a lower bound on the true response. A reviewer who needs
the exact response of a missing task runs the recurrence past the deadline until
it repeats or the iteration cap is reached.

The press set evaluates as follows, in cycles at 170 MHz (1 µs = 170 cycles):

| Task | \(C_i\) | \(T_i = D_i\) | \(R_i^{(0)}\) | \(R_i^{(1)}\) | \(R_i^{(2)}\) | \(R_i^{(3)}\) | Verdict |
|:--|--:|--:|--:|--:|--:|--:|:--|
| `control` | 17,000 | 170,000 | 17,000 | — | — | — | met |
| `telemetry` | 34,000 | 340,000 | 34,000 | 51,000 | 51,000 | — | met |
| `logger` | 510,000 | 680,000 | 510,000 | 629,000 | 646,000 | 646,000 | met |

The logger's third evaluation repeats the second, so the fixed point is 646,000
cycles = 3,800 µs, leaving 200 µs of slack. The table is the proof that the set
is schedulable with \(B = 0\). It is not the proof that the system is safe,
because the blocking column is still empty.

#### 2. The blocking threshold of the telemetry task

With \(B\) added to telemetry, the least fixed point satisfies

$$
R = C + B + k\,C_{hp}, \qquad k = \left\lceil \frac{R}{T_{hp}} \right\rceil ,
$$

where \(C = 34{,}000\), \(T_{hp} = 170{,}000\), \(C_{hp} = 17{,}000\), and
\(D = 340{,}000\), all in cycles. Because \(R \le D = 2T_{hp}\), the ceiling
\(k\) can only be 1 or 2. The two cases are solved separately, and the least
fixed point is the smaller of the two consistent solutions.

| Least-fixed-point regime | \(k\) | Fixed point \(R\) | Regime condition | Feasible |
|:--|--:|:--|:--|:--|
| \(R \le T_{hp}\) | 1 | \(51{,}000 + B\) | \(B \le 119{,}000\) | yes |
| \(T_{hp} < R \le 2T_{hp}\) | 2 | \(68{,}000 + B\) | \(119{,}000 < B \le 272{,}000\) | yes, up to 272,000 |
| — | \(\ge 3\) | \(> 340{,}000\) | \(B > 272{,}000\) | no |

The largest feasible value lies in the middle regime: the largest tolerable
blocking is 272,000 cycles = 1.6 ms. The logger's 1.7 ms critical section
exceeds it by 17,000 cycles = 100 µs, and that excess is the entire field
failure. The threshold is not a safety margin chosen by a reviewer; it is the
largest \(B\) for which the least fixed point still satisfies \(R \le D\).

#### 3. The Liu–Layland bound

For \(n\) tasks with \(D_i = T_i\) and rate-monotonic order, the sufficient
condition is

$$
U \le n\left(2^{1/n}-1\right).
$$

The two-task case shows where the expression comes from. At the boundary
\(R_2 = T_2\), let \(y = T_2/T_1 \in (1,2)\) and \(x = C_1/T_1\). The least
fixed point lies in the region where task 1 releases twice, so
\(T_2 = C_2 + 2C_1\), which gives \(C_2 = T_1(y-2x)\). For the iterate to reach
that region, \(C_1 + C_2 \ge T_1\), hence \(x \le y-1\). The utilisation is

$$
U = x + \frac{C_2}{T_2} = x + \frac{y-2x}{y} = 1 - x\left(\frac{2}{y}-1\right).
$$

For \(y < 2\) the coefficient of \(x\) is positive, so \(U\) is smallest at the
largest admissible \(x = y-1\):

$$
U(y) = 1 - (y-1)\left(\frac{2}{y}-1\right) = y - 2 + \frac{2}{y}.
$$

Differentiating and setting the derivative to zero gives
\(1 - 2/y^2 = 0\), so \(y = \sqrt{2}\) and

$$
U_{\min} = \sqrt{2} - 2 + \frac{2}{\sqrt{2}} = 2\left(\sqrt{2}-1\right) = 0.8284.
$$

The same constrained minimisation in \(n\) dimensions, with each successive
period ratio equal to \(2^{1/n}\), yields the closed form \(n(2^{1/n}-1)\).
The bound decreases with \(n\) and tends to the natural logarithm of two:

$$
\lim_{n\to\infty} n\left(2^{1/n}-1\right)
= \lim_{n\to\infty} n\left(e^{(\ln 2)/n}-1\right) = \ln 2 = 0.6931.
$$

| \(n\) | \(n(2^{1/n}-1)\) | Reading |
|--:|--:|:--|
| 1 | 1.0000 | one task may use the whole processor |
| 2 | 0.8284 | the two-task boundary derived above |
| 3 | 0.7798 | the press set at 0.95 is above it |
| 4 | 0.7568 | more tasks, less guaranteed capacity |
| 5 | 0.7435 | approaching the limit |
| \(\infty\) | 0.6931 | \(\ln 2\) |

The bound is sufficient only. The press set at \(U = 0.95\) is above the
three-task bound and still passes the exact test; a set below the bound is
guaranteed to pass, and a set above it needs the recurrence of Section 1.

#### 4. The iteration bound and the divergence verdict

If an evaluation does not repeat the previous value, it is strictly larger,
and because every term is an integer number of cycles it is larger by at least
one cycle. The number of evaluations before the deadline is crossed or the
fixed point is reached is therefore bounded by

$$
k_{\max} \le D_i - \left(C_i + B_i\right) + 1 .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(k_{\max}\) | evaluations before a repeat or an exceedance | count |
| \(D_i\) | relative deadline of task \(i\) | cycles |
| \(C_i\) | worst-case execution time of task \(i\) | cycles |
| \(B_i\) | worst-case blocking time of task \(i\) | cycles |

For the telemetry task the bound is 306,001 evaluations, which is far more than
any sane deadline budget allows the analysis to spend. The implementation caps
the iteration at 256 evaluations and at a response of \(2^{32}-1\) cycles. A
task that has not converged by then is reported `inconclusive`, and the report
sets `diverged`; `schedulable` is false. The cap can turn a very long but
convergent analysis into a conservative failure, never into a false pass. A set
with \(U > 1\) has no finite fixed point at all, and the cap is what keeps the
analysis from looping forever on it.

#### 5. Cycle time, wrap, and the nanosecond conversion

The counter is 32 bits wide, so the wall-clock span between two wraps is

$$
t_{\text{wrap}} = \frac{2^{32}}{f},
$$

and an interval measured between a start value \(S\) and an end value \(E\) is

$$
\Delta = \left(E - S\right) \operatorname{mod} 2^{32}.
$$

The conversion to nanoseconds rounds up so that the reported duration never
understates the measured bound:

$$
t_{\text{ns}} = \left\lceil \frac{10^9 N}{f} \right\rceil .
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(f\) | core clock frequency | Hz |
| \(t_{\text{wrap}}\) | time between counter wraps | s |
| \(S, E\) | counter values at the start and end of a sample | cycles |
| \(\Delta\) | elapsed cycles | cycles |
| \(N\) | measured cycle count | cycles |
| \(t_{\text{ns}}\) | measured duration, rounded up | ns |

At \(f = 170\) MHz, \(t_{\text{wrap}} = 25.26\) s and one cycle is 5.882 ns. A
sample of 340 cycles converts to 2,000 ns. The modulo subtraction is exact for
any interval shorter than one wrap, which is more than four orders of magnitude
above a control task's worst case.

### Pattern Recognition

| Cue in the system | What it points at |
|:--|:--|
| The processor is idle and a deadline is still missed | blocking, not capacity; evaluate \(B_i\) |
| Adding an unrelated medium-priority task stretches a response | priority inversion; a ceiling or inheritance is missing |
| \(U = 0.9\) and the Liu–Layland bound is 0.78 | the bound is silent; run the exact recurrence |
| The bench passes, the field fails when logging is enabled | the WCET sample missed the long branch or the blocking term |
| A flash erase in a low-priority task | the longest critical section sets \(B_i\) |
| Deadlines shorter than periods | rate-monotonic is not optimal; use Audsley |
| Periods are not harmonic | exact RTA, not the utilisation bound |
| A task reports a 25 s execution time | the 32-bit counter wrapped twice, or the sample spans a wrap |
| The first sample is zero | `TRCENA` or the debug lock; read `CYCCNT` twice |

The first row is the chapter in one line. The remaining rows are the checks
that turn the cue into the right mechanism before any code is written.

### Structured Diagrams & Register Maps

The critical instant puts every release at \(t = 0\). The timeline below shows
the blocked telemetry case from the test. The logger holds the mutex at
telemetry's release, control releases at 0, 170k, and 340k cycles and preempts
the holder because control is more urgent than the ceiling, and telemetry cannot
start until the 289k-cycle critical section ends. The first recurrence iterate
that crosses the 340k deadline is 357k cycles; it is the witness the analysis
reports, not the exact response time. The bar lengths are schematic, not to
scale; the tick labels are.

```
cycles      0        170k       340k       510k       680k
            |         |          |          |          |
control     [17k]     [17k]      [17k]      [17k]      [17k]
telemetry      [========== blocked 289k ==========][34k]
logger      [================= 510k =================]
            ^                    ^          ^
            release              D          first iterate past D (357k)
```

The recurrence converges in a small number of evaluations because the response
grows in jumps, not one cycle at a time. The table records the two nontrivial
tasks; a dash means the task had already converged.

| Evaluation \(k\) | `telemetry` \(R^{(k)}\) | `logger` \(R^{(k)}\) |
|--:|--:|--:|
| 0 | 34,000 | 510,000 |
| 1 | 51,000 | 629,000 |
| 2 | 51,000 (repeat) | 646,000 |
| 3 | — | 646,000 (repeat) |

The mutex has three observable states and one rejected transition. The rejected
transition is the ceiling check, and it is the difference between a protocol
that is audited offline and one that is discovered at run time.

```
FREE --lock(P >= C)--> HELD(owner, effective = C)
HELD --lock(P >= C)--> HELD + waiter (blocked)
HELD --lock(P <  C)--> error: ceiling_violation
HELD --unlock--------> FREE, or hand off to the most urgent waiter
```

The DWT registers are the hardware half of the WCET argument. `TRCENA` gates
the block, `CYCCNTENA` starts the counter, and the lock register is the reason a
bring-up check reads the counter rather than the enable bit.

| Address | Register | Bits | Field | Reset | Access | Use |
|:--|:--|:--|:--|:--|:--|:--|
| `0xE000_EDFC` | `DEMCR` | `[24]` | `TRCENA` | 0 | R/W | gates the DWT and ITM |
| `0xE000_1000` | `DWT_CTRL` | `[0]` | `CYCCNTENA` | 0 | R/W | starts the cycle counter |
| `0xE000_1000` | `DWT_CTRL` | `[31:28]` | `NUMCOMP` | — | RO | comparators minus one |
| `0xE000_1004` | `DWT_CYCCNT` | `[31:0]` | `CYCCNT` | 0 | R/W | free-running cycle count |
| `0xE000_1FB0` | `DWT_LAR` | `[31:0]` | `LOCK` | 0 | WO | probe lock; key `0xC5ACCE55` |

The lock register is implementation-defined on the smallest Cortex-M0+ parts;
on the M4F it is present and a debug probe can use it to freeze the DWT. A
self-hosted monitor that writes `CYCCNTENA` and sees no counting should read
`DWT_LAR` before concluding that the clock is stopped.

### Implementation — Verified C++20

The header defines the four reserved types and nothing that the rest of the
book already owns. `RtaTask` carries the four cycle counts and a name pointer;
`RtaAnalysis<Capacity>` stores the tasks in priority order and returns a report
by value; `WcetProfiler<MaxSamples>` stores every accepted sample and exposes
the maximum; `PriorityCeilingMutex<Ceiling>` makes the ceiling part of the type,
so a run-time value cannot silently replace it, and `lock` rejects a caller
whose base priority is more urgent than the declared ceiling. Every fallible
operation returns `Expected<T, E>`. The analysis, the profiler, and the mutex
allocate nothing, throw nothing, and use no virtual dispatch. The DWT register
aliases are local to this header and go through `hal/register.hpp`, so the
register addresses stay in one layer.

```cpp
@@INCLUDE:code/include/rtos/ch08_rta_profiler.hpp@@
```

The host test is the executable form of the invariant. It contains a set that
passes utilisation and the exact test with \(B = 0\) and fails once \(B\) is
added, the exact boundary at which the verdict flips, a rate-monotonic set, an
Audsley set that rate-monotonic order misses, a divergent set that must report
`inconclusive` rather than a pass, and a profiler that must report the maximum
rather than the mean. Two further cases drive the priority-ceiling mutex: one
observes the ceiling violation, the recursive-lock rejection, and the ownership
handoff; the other fills the four-entry wait queue and shows that a fifth
waiter is refused rather than allowed to overwrite a recorded one.

```cpp
@@INCLUDE:code/tests/test_ch08.cpp@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch08.cpp -o /tmp/test_ch08
/tmp/test_ch08
```

The observed result is:

```text
test_ch08: ok
```

The state footprint follows from the fixed arrays. The sizes below are the
Cortex-M AAPCS layout with 32-bit pointers; the host build uses 8-byte pointers
and reports 24 B for `RtaTask` and 200 B for `RtaAnalysis<8>`.

| Object | Cortex-M size | Contents |
|:--|--:|:--|
| `RtaTask` | 20 B | name pointer, \(C_i\), \(T_i\), \(D_i\), \(B_i\) |
| `RtaAnalysis<8>` | 164 B | 8 tasks and the count |
| `RtaAnalysis<8>::Report` | 128 B | two flags, first-failure index and count, utilisation, 8 result rows |
| `WcetProfiler<16>` | 76 B | 16 samples, count, maximum, minimum |
| `WcetSummary` | 16 B | maximum, minimum, sample count, full flag |
| `PriorityCeilingMutex<C>` | 12 B | 4 waiters of 2 B, owner, base, effective, count |
| `CeilingUnlockReport` | 3 B | next owner, restored priority, inherited priority |

A probe translation unit that instantiates all four types and calls every public
operation measures 2,540 B of `.text` and 300 B of `.bss` in the `-Os` host
build used for this book (GCC 13.3, 64-bit pointers); the three state objects
themselves total 292 B. The state sizes above are fixed by the ARM ABI; the
Cortex-M text size must be read from `arm-none-eabi-size` on the target build.

| Operation | Time | Bound |
|:--|:--|:--|
| `add_task` | \(O(1)\) | four validations and one copy |
| `assign_rate_monotonic` | \(O(N^2)\) | insertion sort over at most 64 tasks |
| `analyse` | \(O(N^2 I)\) | \(N\) tasks, \(I \le 256\) evaluations, \(N\) higher tasks |
| `assign_audsley` | \(O(N^3 I)\) | \(N\) levels, \(N\) candidates, one recurrence each |
| `WcetProfiler::add_sample` | \(O(1)\) | one slot and two comparisons |
| `PriorityCeilingMutex::lock` | \(O(W)\) | \(W = 4\) waiters, a compile-time bound |

The analysis is boot-time work, so the cubic Audsley cost at \(N = 64\) is
67 million bounded operations, not a control-loop budget. The control loop uses
the mutex, whose scan is bounded by four.

MISRA C++:2023 rationale for the header:

- every conversion between `u32`, `u64`, and `usize` is an explicit
  `static_cast`, and the recurrence saturates before the cast back to `u32`;
- no pointer arithmetic is performed beyond the bound of a `std::array`;
- the task array and the waiter array have compile-time capacities, and every
  index is validated before use;
- the iteration limit, the response cap, the ceiling sentinel, and the DWT bit
  masks are named constants, not literals with semantic meaning;
- every object is initialized at its declaration, and every fallible function
  returns `Expected` rather than a sentinel that overlaps the domain;
- the DWT access is confined to `hal/register.hpp`, and no chapter casts an
  integer to a pointer.

### Lab 1 — Guided: Reproduce the press table by hand

Write the three tasks of the running example into a table with columns for
\(C_i\), \(T_i\), \(D_i\), and \(B_i\). Evaluate the recurrence for `telemetry`
and `logger` by hand until the value repeats, then compile the header and the
test and confirm the same response times and iteration counts. Now set
\(B = 272{,}000\) cycles (1,600 µs at 170 MHz) on telemetry and re-evaluate:
the fixed point is exactly the deadline at 340,000 cycles. Set
\(B = 272{,}001\) cycles and show that the first evaluation already exceeds it.
Explain why the verdict flips between two adjacent integer values and why the
boundary is a property of the recurrence, not of the clock.

### Lab 2 — Independent: Add a fourth task and re-assign priorities

Add a `comms` task with \(C = 400\) µs, \(T = D = 5\) ms, and \(B = 0\). Compute
the new utilisation and the Liu–Layland bound for four tasks. Run
rate-monotonic order and the exact test; then run Audsley's assignment and
compare the verdicts. If the two orders differ, identify the task whose
deadline forces the change. Finally, give `comms` a 500 µs critical section on
the same mutex and recompute \(B\) for every user under the ceiling protocol,
stating which task's bound changes and why the non-users' bounds do not.

### Lab 3 — Challenge: Stress the deadline in the field configuration

Configure the logger's flash write at 1.7 ms and run the set at 170 MHz with the
DWT enabled. Measure the telemetry response with a GPIO marker and with
`CYCCNT`, and compare both with the analysis. Then change the flash write to
1.6 ms and show that the measured response returns inside the deadline. Inject
an interrupt at the worst phase and repeat: the measured response must grow by
the ISR cost, while \(C_i\) must not, because the measurement masks interrupts.
Document the residual risk: input coverage, flash wait states, the first
floating-point instruction after a switch, and the debug lock.

### Common Pitfalls

::: {.pitfall title="Average execution time used as WCET"}
The bench trace averages 1.1 ms for the logger, the table uses 1.1 ms, and the
analysis passes. Root cause: a mean is a statistic of the observed samples, and
the deadline needs a bound on the unobserved worst case. The long flash write
is rare, so it barely moves the mean and completely determines the response.
Fix: measure with the DWT under a coverage-driven campaign, keep the maximum,
pair it with static loop bounds, and never give the profiler a mean accessor.
:::

::: {.pitfall title="Utilisation treated as a proof"}
The set passes the utilisation table, so the team concludes that it is
schedulable and skips the recurrence. Root cause: \(U \le 1\) is necessary, and
the Liu–Layland bound is sufficient only below \(n(2^{1/n}-1)\); above the bound
the number says nothing. Fix: run the exact test, report the first failing task,
and put the utilisation column next to the response column so the difference is
visible in the review.
:::

::: {.pitfall title="Blocking term set to zero because the mutex is fast"}
The critical section is 20 µs on average, so \(B_i\) is entered as zero. Root
cause: blocking is bounded by the longest section of every lower-priority user,
not by the typical one, and under inheritance it is a sum over those users. A
single 1.7 ms flash write dominates every average. Fix: compute the ceiling
offline, measure the longest section of each user, and insert the maximum (or
the sum, for inheritance) into \(B_i\); a mutex with no declared ceiling is not
a bounded resource.
:::

::: {.pitfall title="Cycle counter enabled but not counting"}
The harness writes `CYCCNTENA`, reads zero for every sample, and the profiler
rejects the zeros as invalid. Root cause: the DWT is gated by `DEMCR.TRCENA`,
and a debug probe can lock it; the enable bit reads back as written even when
the counter is frozen. Fix: set `TRCENA` first, read `CYCCNT` twice and confirm
that it advances, and treat a zero sample as a measurement error rather than a
very fast task.
:::

### Chapter Summary

Schedulability is a per-task inequality, not a system-wide ratio. The least
fixed point of the response-time recurrence decides each task; the blocking
term carries the effect of lower-priority critical sections; the execution term
must be a measured maximum; and the priority order is a design choice that
rate-monotonic order solves only when deadlines equal periods. The press set at
95 % utilisation passes the exact test with 200 µs of slack and fails with a
1.7 ms critical section by 100 µs, which is exactly the gap between a table
that contains \(B_i\) and one that does not.

The implementation keeps the argument executable: `RtaAnalysis` reports the
first failure and the iteration count, `WcetProfiler` reports the maximum and
refuses to report a mean, and `PriorityCeilingMutex` makes the ceiling part of
the type. The limits are part of the claim: constrained deadlines only, no
self-suspension, one mutex per ceiling bound, and a measurement campaign whose
coverage is an argument rather than a proof.

### Exercises

#### Exercise 1 — The four-task table

A set has tasks with \((C, T, D, B)\) in microseconds: \(A = (100, 1000, 1000,
0)\), \(B = (200, 2000, 2000, 0)\), \(C = (300, 4000, 4000, 0)\), and
\(D = (100, 5000, 1500, 0)\). Compute the utilisation, the Liu–Layland bound
for four tasks, the rate-monotonic response times, and the verdicts. Then find
the largest blocking term on task \(B\) that still meets its deadline, using the
piecewise method of Section 2.

#### Exercise 2 — The counter that lies

A harness enables the DWT, measures a 1 ms task, and records a maximum of
4,294,967,000 cycles. Explain the two mechanisms that can produce that number,
derive the wrap time at 170 MHz, and state the largest interval that can be
measured unambiguously. Then write the bring-up sequence that distinguishes a
disabled DWT from a locked one.

#### Exercise 3 — Two blocking bounds, one API

Design a compile-time table of critical sections that computes \(B_i\) under
basic priority inheritance and under the immediate ceiling protocol, returning
both bounds as a pair. State the type of the table, the validation that the
ceiling is consistent with every declared user, and why the two bounds differ
by a sum versus a maximum. Sketch the function signatures; the bodies are not
required.

#### Exercise 4 — The field failure in the table

A task set is reported as schedulable on the bench and misses in the field.
The evidence is: a mean WCET column, a blocking column of zeros, a
rate-monotonic order, and a logger whose flash write is 1.7 ms. Identify the
three modelling errors, state which one changes the verdict on its own, and
give the order in which the errors must be fixed so that the intermediate
tables remain meaningful.

#### Exercise 5 — The chain

Three tasks \(H\), \(L_1\), and \(L_2\) share two mutexes. \(H\) waits on a
mutex held by \(L_1\), and \(L_1\) waits on a mutex held by \(L_2\). The
critical sections are 40 µs for \(L_1\) and 30 µs for \(L_2\). Derive the
blocking term for \(H\) under inheritance and under the full ceiling protocol,
show the admission rule that removes one term, and compute the difference in
\(H\)'s response when \(C_H = 100\) µs, \(T_H = D_H = 1\) ms, and the other
terms are zero.

### Connections

Chapter 7 derived the context switch and the critical-section cost that the
blocking term consumes; the switch is the event that makes a wait measurable.
Chapter 9 supplies the `PriorityMutex` and the zero-copy pools that the ceiling
protocol protects, and its inheritance chain is the run-time half of the bound
derived here. Chapter 10 turns the response-time verdict into a safety argument:
the supervisor needs the first-failing task and the WCET evidence to decide
whether the system may enter its safe state. Appendix A holds the DWT register
map used by the profiler, and Appendix C holds the worked solutions to the five
exercises.