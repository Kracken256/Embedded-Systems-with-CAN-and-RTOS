## Bare-Metal Patterns & Watchdogs

::: {.chaptermeta}
Chapter 6 of 37 · Volume I · test_ch06
:::

::: {.patterncard title="Core invariant"}
A watchdog is a liveness contract: refresh it only when every monitored activity has reported progress since the last refresh, and only inside the interval where a refresh is legal.
:::

The line-3 palletizer resets every 1.5 seconds. The log names the independent watchdog; the supply is clean and every output is safe at the reset. The hardware is healthy. The firmware is not: the highest-priority handler waits for a service tool that is not installed, the lowest-priority telemetry task never runs, and the only refresh sits at the end of that task. The watchdog reports the truth about the only activity it can see. The contract is wrong.

A watchdog is a proof obligation, not a current detector. A timer interrupt that refreshes unconditionally proves that the interrupt runs; an idle hook proves that the idle loop runs. Neither proves that the control law, the CAN stack, and the safety monitor advanced. A watchdog that cannot tell those cases apart is a reset generator with a misleading name.

### Learning Objectives

By the end of this chapter the reader can:

1. Compute a cooperative superloop's service interval and prove that a blocking handler makes it unbounded.
2. Encode a hierarchical state machine as a transition table plus a `std::variant`, dispatch it with `std::visit`, and prove one exit and one entry per accepted event.
3. Configure the independent and window watchdogs and derive both deadlines with the LSI tolerance included.
4. Design a progress bitmap that requires historical evidence and current-window advancement, and explain why an empty required mask fails closed.
5. Implement a two-page flash log with CRC, commit word, torn-record recovery, sequence-wrap ordering, and copy-then-erase compaction.
6. Diagnose a reset loop from the reset-cause flags, the progress snapshot, and the wear budget.

### The Problem

#### Problem — the line-3 handshake reset loop

The controller runs on an STM32G474 at 170 MHz. Its bare-metal firmware is a priority-ordered cooperative superloop with four jobs:

| Position | Job | Period | Worst-case execution | Role |
| :------- | :-- | :----- | :------------------- | :--- |
| 1 | `Comms` | event-driven | 120 µs | CAN service and service-tool handshake |
| 2 | `Motion` | 1 ms | 40 µs | trajectory generation and field I/O |
| 3 | `Telemetry` | 10 ms | 300 µs | HMI trend and the only watchdog refresh |
| 4 | `Health` | 100 ms | 80 µs | supply monitor and fault-log housekeeping |

The nominal pass is 620 µs including 20 µs of dispatch overhead per job. `Motion` meets its 1 ms deadline with 38 percent slack, `Telemetry` its 10 ms deadline by a factor of sixteen. The design is comfortable on the bench.

A new revision adds a service-tool handshake to `Comms`. After reset it sends a request and waits for an acknowledge before enabling motion. On the bench the tool answers in 3 ms; on line 3 it is absent. The handler spins in a `while` loop for a flag only the CAN receive path can set, but that path runs later in the same superloop. `Motion`, `Telemetry`, and `Health` never run, and the only refresh sits at the end of `Telemetry`. The independent watchdog expires after 512 ms nominal; boot takes 1.0 s, the retained command is replayed, and the device resets again 1.5 s later.

The reset is not a recovery; it returns the machine to the state that caused it.

The mechanism is priority starvation. In the cooperative loop the loop order is the priority order, so a handler that does not return stalls the system and the service interval of every later job becomes unbounded. A preemptive fixed-priority system fails the same way when the utilization above a task reaches one; a blocking wait is the limiting case. The low-priority task is not lazy and its deadline is not soft; it is never scheduled, and its checkpoint is the watchdog's only evidence. The watchdog measures the scheduler's service of the least-served task, not the liveness of the monitored work.

The reset loop follows from the persistence of the cause: the tool is absent, the retained command persists, the firmware is unchanged. Each boot recreates the stall and the watchdog expires.

The device is healthy: the supply is within specification, the clock runs, no memory is corrupted. The defect is architectural: a missing tool becomes an infinite wait, the wait becomes a false liveness verdict; the refresh placement and the missing completion bound are the bugs.

### The Solution

Refreshing more often, shortening the timeout, or disabling the watchdog during startup hides the false verdict. The fix is to make the verdict true and the evidence durable.

**Bound every handler.** The handshake becomes a `Sending`, `Waiting`, `Failed` state machine. Each dispatch performs one bounded step: transmit a request, test a flag, declare a timeout, then return. `Failed` drives the outputs safe and reports a code; it does not spin. The service interval is the sum of the worst-case steps, and `Telemetry` gets its turn.

**Separate progress from refresh.** Each monitored activity marks a bit at its completion point. The refresh authority is the timer interrupt or a dedicated health monitor, never the low-priority task. The monitor calls one function with two inputs: progress verdict and elapsed time.

**Make the window explicit.** The IWDG supplies a hard deadline from an independent clock; the WWDG supplies a legal band, where a refresh before the band opens is as illegal as one after it closes. The early bound catches a loop that refreshes without doing work; the late bound catches a loop that works but misses the deadline. The IWDG asks whether the software stopped; the WWDG asks whether the refresh schedule is evidence of work.

**Preserve the evidence.** A two-page flash log records the reset-cause flags, progress snapshot, and sequence number. Each record carries a magic word, a CRC, and a commit word written last; recovery ignores a torn record. Compaction copies the retained records before erasing the source. A brown-out supervisor and bulk capacitance hold the rail above BOR through a page erase. The next boot sees the reset cause and which progress bits were missing.

The invariant is stronger than "the CPU is alive": an accepted refresh means every required activity reported progress since the previous refresh, inside the legal window. A stalled activity withholds refresh, so the reset is correct. A blocking handler trips the overrun detector before the watchdog. An absent tool drives `Comms` to `Failed`, the machine waits in a diagnosed safe state, and the line stops resetting every 1.5 s.

The required mask is a hazard-analysis decision: `Motion`, `Comms`, and `Health` are required because a stall in any prevents the safe state; `Telemetry` is diagnostic, so it gets a deadline-miss counter, not a gating bit. Fix a starved required task rather than removing it from the mask.

### Theoretical Foundations & Hardware Architecture

#### The superloop is a scheduler with a proof obligation

An event-driven superloop is a scheduler without preemption: interrupts enqueue events, and the main loop pops one, dispatches it, and returns. Run to completion means the handler's state is consistent on return, not that it may run forever.

The deadline inequality is the proof obligation: one pass must fit inside the smallest deadline. A blocking call makes the sum unbounded, so no inequality can be proved; a WCET measurement and the analysis of Chapter 8 supply the numbers. The pattern trades preemption for one stack, no context switch, and an auditable order.

#### Hierarchy without a vtable

A flat machine enumerates the cross product of subsystem states; hierarchy factors shared behaviour into a parent. `Recovering` is a substate of `Faulted`, so an unhandled event is offered to the parent and `reset` is written once. Nine transition rows and four parent entries keep the scan constant.

The active state is a `std::variant`; `std::visit` compiles to a discriminator switch, not a virtual call. Four `static_assert`s lock the alternative order to `StateId`; a fifth state is a compile error until `make_state()` handles it. Dispatch runs exit, change, entry; construction is one entry, an accepted event one exit plus one entry, an unknown event ignored.

#### The independent watchdog: a clock and a one-way door

The independent watchdog is clocked by the low-speed internal oscillator, not the main clock. If the PLL stops, the CPU stalls, or the clock tree is misconfigured, the LSI keeps counting and the device still resets. The LSI is nominally 32 kHz, specified from 29.5 to 34 kHz; that tolerance moves the deadline by tens of milliseconds.

The counter is 12 bits and the prescaler divides the LSI by \(4 \cdot 2^{PR}\), \(PR\) from 0 to 6. The key register is a one-way door: `0x5555` unlocks the prescaler, reload, and window; `0xAAAA` reloads; `0xCCCC` starts. Once started there is no stop path, and the API exposes none.

`IWDG_SR` reports pending `PVU`, `RVU`, `WVU` updates; the adapter must wait for a flag to clear before refreshing, or the refresh can use the old value.

`WINR` adds a lower bound: a refresh while the counter is above `WIN` resets the device, and the earliest legal refresh is when the counter falls from \(RL\) to \(WIN\). Setting \(WIN = RL\) disables the bound, turning a deadline into a band.

#### The window watchdog: a band, not just a deadline

The window watchdog is clocked from PCLK1, so it detects software timing faults, not clock failure. Its 7-bit counter reloads to `0x7F`, resets at `0x3F`, and raises the early-wakeup interrupt at `0x40`. A refresh is legal only from `0x40` to \(W\).

`WDGTB` divides by 1 to 128; the tick is 4096 PCLK1 cycles times the divisor. At 2.048 MHz and divisor 1 the tick is 2 ms, the span from `0x7F` to `0x3F` is 128 ms, and the band from `0x5F` to `0x40` is 62 ms. The register span is not the band: 63 ms is one tick early and 127 ms one tick late.

An early refresh is evidence that the work between refresh points was skipped; a millisecond loop would satisfy a deadline-only watchdog forever.

#### Reset cause, brown-out, and the evidence problem

`RCC_CSR` distinguishes power-on, brown-out, pin, software, independent-watchdog, window-watchdog, and low-power resets. The flags must be read before `RMVF` clears them and survive the next reset; that is the fault log's first job.

The BOR supervisor holds the device in reset below the option-byte threshold, typically 1.66 to 2.90 V. It is not a substitute for decoupling: a page erase draws 3.5 mA average and 7 mA peak, and a rail near the threshold can dip mid-erase, producing the torn record the commit word detects. The log detects that record; it cannot recover records erased before the write began.

#### A fault log is a flash data structure

The STM32G474 page is 2 KiB in dual-bank mode; erasing takes 24.47 ms maximum, programming a 64-bit word 81.7 µs, and endurance is 10,000 cycles at 105 °C. A 24-byte record holds magic, sequence, code, detail, CRC, and commit; four fit in a page.

The write order is the protocol: magic, payload, CRC, then commit. A failure before the commit leaves a magic with no commit; a failure during the CRC write fails the check; recovery ignores both. The commit is the linearization point: before it the record does not exist, after it the record is complete.

Sequence comparison uses the signed difference, correct for records fewer than \(2^{31}\) apart. `0xFFFF_FFFE` followed by `1` means the second is newer by three, not older by four billion; an unsigned comparison loses the newest record at the wrap.

### Mathematical Derivations

#### 1. Superloop service interval and starvation

A priority-ordered cooperative loop visits every job once per pass. The pass duration is the sum of execution times and dispatch overhead:

$$
T_{\text{loop}} = \sum_{i=1}^{n} \left(C_i + O_i\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{loop}}\) | duration of one complete pass | s |
| \(C_i\) | worst-case execution time of job \(i\) | s |
| \(O_i\) | dispatch and bookkeeping overhead before job \(i\) | s |
| \(n\) | number of jobs in the pass | job |

For the line-3 jobs, \(C = 120, 40, 300, 80\ \mu s\) in loop order and \(O = 20\ \mu s\), so \(T_{\text{loop}} = 540 + 80 = 620\ \mu s\). A job's service interval is the pass duration:

$$
T_{\text{service},i} = T_{\text{loop}}, \qquad T_{\text{loop}} \le D_{\min}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{service},i}\) | interval between successive starts of job \(i\) | s |
| \(D_{\min}\) | smallest job deadline in the pass | s |

The pass leaves 380 µs of slack for jitter, interrupts, and overrun. A blocking handler removes the upper bound:

$$
C_{\text{comm}} \to \infty \quad \Longrightarrow \quad T_{\text{service,telemetry}} \to \infty.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(C_{\text{comm}}\) | execution time of `Comms`, unbounded while it waits | s |
| \(T_{\text{service,telemetry}}\) | service interval seen by `Telemetry` | s |

A 50 ms wait makes the pass 50.62 ms, so `Telemetry` misses at once. An endless wait makes the interval infinite; the 512 ms reset arrives long after the miss.

In a preemptive system the same starvation is a utilization condition:

$$
U_{\text{hp}(i)} = \sum_{j \in \text{hp}(i)} \frac{C_j}{T_j} \ge 1
\quad \Longrightarrow \quad
\text{task } i \text{ receives no CPU}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U_{\text{hp}(i)}\) | utilization of tasks above task \(i\) | dimensionless |
| \(C_j\) | worst-case execution time of task \(j\) | s |
| \(T_j\) | period of task \(j\) | s |
| \(\text{hp}(i)\) | set of tasks with priority higher than \(i\) | set |

Two higher-priority tasks at 60 and 45 percent sum to 105 percent; task \(i\) is starved although each is "fast".

#### 2. Independent watchdog timeout and LSI tolerance

The independent watchdog counts down from \(RL\) at the prescaled LSI rate:

$$
t_{\text{IWDG}} = \frac{4 \cdot 2^{PR}\left(RL + 1\right)}{f_{\text{LSI}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{IWDG}}\) | nominal timeout | s |
| \(PR\) | prescaler exponent, 0 to 6 | dimensionless |
| \(RL\) | 12-bit reload value, 0 to 4095 | count |
| \(f_{\text{LSI}}\) | LSI frequency | Hz |

With \(PR = 0\), \(RL = 4095\), and \(f_{\text{LSI}} = 32\ \text{kHz}\), the timeout is 512 ms. The guard must use the fastest specified oscillator because a faster clock shortens the deadline:

$$
t_{\min} = \frac{4 \cdot 2^{PR}\left(RL + 1\right)}{f_{\text{LSI,max}}},
\qquad
t_{\max} = \frac{4 \cdot 2^{PR}\left(RL + 1\right)}{f_{\text{LSI,min}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\min}\) | shortest timeout, at the fastest LSI | s |
| \(t_{\max}\) | longest timeout, at the slowest LSI | s |
| \(f_{\text{LSI,max}}\) | 34 kHz over the full temperature range | Hz |
| \(f_{\text{LSI,min}}\) | 29.5 kHz over the full temperature range | Hz |

The same configuration gives 481.9 to 555.3 ms. A 500 ms budget is late in the worst case; the safe budget is below 482 ms. The host model runs at 34,000 Hz for the guard.

The window option adds a lower bound:

$$
t_{\text{early,IWDG}} =
\frac{4 \cdot 2^{PR}\left(RL - WIN\right)}{f_{\text{LSI,max}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early,IWDG}}\) | earliest legal refresh with the window option | s |
| \(WIN\) | 12-bit window value, 0 to \(RL\) | count |
| \(RL - WIN\) | number of counter ticks before the window opens | count |

With \(PR = 2\), \(RL = 999\), \(WIN = 500\), the early bound is 249 ms nominally and 234.8 ms at 34 kHz. Both edges shift with the LSI, so a nominal band can close before the application refreshes.

#### 3. Window watchdog tick and legal band

The window watchdog tick is 4096 PCLK1 cycles divided by the prescaler:

$$
t_{\text{tick}} = \frac{4096 \cdot 2^{WDGTB}}{f_{\text{PCLK1}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{tick}}\) | counter tick | s |
| \(WDGTB\) | 3-bit prescaler exponent, 0 to 7 | dimensionless |
| \(f_{\text{PCLK1}}\) | APB1 clock | Hz |

At 2.048 MHz and \(WDGTB = 0\), the tick is 2 ms; at 170 MHz it is 24.09 µs, and at \(WDGTB = 6\) it is 1.542 ms. The public unit is one millisecond, so a tick that truncates to zero is rejected; 170 MHz with divisor 1 is invalid.

The legal refresh times follow from the counter's position:

$$
t_{\text{early}} = \left(T_{\text{reload}} - W\right)t_{\text{tick}},
\qquad
t_{\text{late}} = \left(T_{\text{reload}} - 0x40\right)t_{\text{tick}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early}}\) | first legal refresh time | s |
| \(t_{\text{late}}\) | last legal refresh time | s |
| \(T_{\text{reload}}\) | reload value, `0x7F` | count |
| \(W\) | 7-bit window register | count |
| `0x40` | early-wakeup guard, 64 decimal | count |

With \(T_{\text{reload}} = 127\), \(W = 95\), and a 2 ms tick, the window opens at 64 ms and closes at 126 ms:

$$
W_{\text{band}} = t_{\text{late}} - t_{\text{early}}
= \left(W - 0x40\right)t_{\text{tick}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W_{\text{band}}\) | duration of the legal refresh band | s |
| \(W - 0x40\) | number of ticks in the band | count |

The band is 31 ticks, or 62 ms, not the 126 ms spanned by the register: 63 ms is too early, 64 ms legal, 126 ms the last legal tick, 127 ms too late. A refresh is admissible only when progress and timing agree:

$$
A(t) = P \land \left(t \ge t_{\text{early}}\right) \land
       \left(t \ge t_{\text{early,IWDG}}\right) \land
       \left(t \le t_{\text{late}}\right) \land
       \left(t < t_{\text{IWDG,min}}\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(A(t)\) | refresh admissible at elapsed time \(t\) | boolean |
| \(P\) | every required progress bit advanced in this window | boolean |
| \(t\) | elapsed time since the previous refresh | s |
| \(t_{\text{early,IWDG}}\) | IWDG window lower bound | s |
| \(t_{\text{IWDG,min}}\) | worst-case independent watchdog deadline | s |

The joint window exists only if the lower bounds do not cross the upper bounds:

$$
\max\left(t_{\text{early}}, t_{\text{early,IWDG}}\right) \le
\min\left(t_{\text{late}}, t_{\text{IWDG,min}} - 1\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| left side | latest of the two lower bounds | s |
| right side | earliest of the two upper bounds | s |

If the bounds cross, `can_refresh` reports a design error; the test includes an IWDG window opening at 249 ms and a WWDG band closing at 126 ms, which no refresh satisfies.

#### 4. Progress bitmap: history is not liveness

The `seen` mask records that an activity has reported at least once; the `advanced` mask records that it reported in the current window. The refresh gate is

$$
G_k = \left[\left(S_k \& R\right) = R\right] \land
      \left[\left(A_k \& R\right) = R\right] \land
      \left(R \neq 0\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(G_k\) | refresh gate in window \(k\) | boolean |
| \(S_k\) | seen mask, history | 64-bit mask |
| \(A_k\) | advanced mask, current window | 64-bit mask |
| \(R\) | required mask | 64-bit mask |
| \(k\) | window generation | count |

Both masks are necessary. A task that reports in window 0 and dies leaves \(S_1\) fully set and \(A_1\) empty; a history-only test passes forever, the two-mask test fails at window 1. An empty required mask also fails: a watchdog that monitors nothing must not report progress.

A successful refresh consumes the current window and preserves the history:

$$
S_{k+1} = S_k, \qquad A_{k+1} = 0, \qquad k \leftarrow k + 1.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(S_{k+1}\) | seen mask after the refresh | 64-bit mask |
| \(A_{k+1}\) | advanced mask after the refresh | 64-bit mask |
| \(k\) | generation after the refresh | count |

The snapshot stores both masks and the generation, so the log distinguishes "never ran" from "ran, then stopped".

#### 5. Brown-out hold-up and the flash erase

The bulk capacitor supplies the erase current while the rail falls to the BOR threshold; the ceramic supplies the short peak:

$$
C_{\text{bulk}} \ge
\frac{I_{\text{erase}} \, t_{\text{erase}}}{V_{\text{nom}} - V_{\text{BOR}}},
\qquad
C_{\text{ceramic}} \ge
\frac{I_{\text{peak}} \, t_{\text{peak}}}{\Delta V}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(C_{\text{bulk}}\) | bulk capacitance | F |
| \(I_{\text{erase}}\) | average erase current, 3.5 mA | A |
| \(t_{\text{erase}}\) | page erase time, 24.47 ms maximum | s |
| \(V_{\text{nom}}\) | nominal supply, 3.3 V | V |
| \(V_{\text{BOR}}\) | selected BOR threshold, 2.90 V | V |
| \(C_{\text{ceramic}}\) | ceramic decoupling | F |
| \(I_{\text{peak}}\) | 7 mA erase peak | A |
| \(t_{\text{peak}}\) | 67 µs peak duration | s |
| \(\Delta V\) | allowed droop, 0.4 V | V |

At 3.3 V with a 2.90 V BOR, the bulk requirement is 214 µF, so 220 µF is the nearest standard value; the peak requirement is 1.17 µF, covered by 2.2 µF at the flash pins. The ceramic supplies the fast edge, the bulk holds the rail through the erase. A design with only 100 nF can pass every bench test and still tear a page.

#### 6. Flash endurance and the reset loop's cost

A compacting two-page log erases each page once per pool cycle. Each cycle adds \(P\) records, so the record count before wear-out is approximately

$$
N_{\text{records}} \approx P \cdot E_{\text{page}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{records}}\) | records logged before page wear-out | record |
| \(P\) | records per page | record |
| \(E_{\text{page}}\) | page erase endurance, 10,000 | cycle |

For \(P = 4\) the log holds about 40,000 records; for \(P = 16\), about 160,000. The reset-loop period is boot time plus watchdog timeout plus reset assertion:

$$
T_{\text{cycle}} = t_{\text{boot}} + t_{\text{IWDG}} + t_{\text{reset}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{cycle}}\) | reset-loop period | s |
| \(t_{\text{boot}}\) | reset-to-main plus initialization, 1.0 s | s |
| \(t_{\text{IWDG}}\) | watchdog timeout, 0.512 s nominal | s |
| \(t_{\text{reset}}\) | reset assertion and vector fetch, 0.25 ms | s |

The line-3 cycle is \(1.0 + 0.512 + 0.00025 \approx 1.512\ \text{s}\), so the log's lifetime is

$$
t_{\text{wear}} = \frac{N_{\text{records}} \, T_{\text{cycle}}}{3600}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{wear}}\) | time to exhaust the log | h |
| \(3600\) | seconds per hour | s/h |

For \(P = 4\) the lifetime is 16.8 h; for \(P = 16\), 67.2 h. The instrument that should explain the reset loop wears out in under three days.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :------------------------ | :------------------- | :----------------------- |
| Device resets periodically, outputs correct up to the reset | Refresh in a low-priority task, or a handler that blocks | Measure the service interval; assert the refresh authority is the timer ISR or health monitor |
| Watchdog fires early at cold or hot temperature | Timeout computed with nominal LSI, not \(f_{\text{LSI,max}}\) | Recompute \(t_{\min}\) at 34 kHz; set the budget below it |
| Refresh accepted before the work is done | WWDG window disabled, or \(W\) set to `0x7F` | Read `CFR.W`; test the early edge at \(W - 1\) ticks |
| Refresh accepted immediately after the previous one | No `advanced` mask, only `seen` | Mark once, clear, refuse to refresh; snapshot both masks |
| Fault log loses its newest record after power loss | Commit written before the payload, or source erased before the copy | Inspect the write order; test a torn record and an interrupted compaction |
| Reset cause misattributed to software | `RCC_CSR` cleared before it is read | Latch `CSR` first, store it, then write `RMVF` |
| Flash page wears out during a reset loop | Compaction frequency and records per page | Compute \(P E_{\text{page}}\); rate-limit the log or increase \(P\) |
| Handler overruns but the watchdog is refreshed | Refresh in an unrelated high-priority context | Compare the per-job execution counter with the progress bit |

### Structured Diagrams & Register Maps

The contract is a race between two counters and one software verdict. The IWDG counts down from its reload; the WWDG counts from `0x7F` to `0x3F`; a refresh is legal only where progress is complete and elapsed time is inside both bounds.

```
IWDG counter (LSI, /16)                WWDG counter (PCLK1, /1)
RL 999  |*                            0x7F |*
        | \                                 | \
        |  \                                |  \
WIN 500 |   *  window opens                 |   *  W = 0x5F, 64 ms
        |    \                              |    \
        |     \                             |     \
0       |      *  deadline 500 ms       0x40 |      *  last legal tick, 126 ms
        +----------------------> t      0x3F |       *  reset
         0   249 ms   500 ms                 +----------------------> t
                                            0   64 ms   126 ms
                                                |< 62 ms >|
```

The diagram is not to scale, but the ordering is the contract. The IWDG window is optional; the WWDG window is optional only if \(W = 0x7F\). Enabling both gives the software two independent reasons to be honest.

The machine has four concrete states and one inheritance edge. The `reset` arrow is written once, on `Faulted`, and inherited by `Recovering`.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Running: start
    Running --> Idle: stop
    Running --> Faulted: fault
    Running --> Idle: reset
    Faulted --> Recovering: recover
    Faulted --> Idle: reset
    Recovering --> Running: tick
    Recovering --> Faulted: fault
    Recovering --> Idle: reset (inherited)
```

The transition table is the single source of truth; the parent table declares the hierarchy.

| Source | Event | Target | Source of the row |
| :----- | :---- | :----- | :---------------- |
| `idle` | `start` | `running` | direct |
| `idle` | `fault` | `faulted` | direct |
| `running` | `stop` | `idle` | direct |
| `running` | `fault` | `faulted` | direct |
| `running` | `reset` | `idle` | direct |
| `faulted` | `recover` | `recovering` | direct |
| `faulted` | `reset` | `idle` | direct |
| `recovering` | `tick` | `running` | direct |
| `recovering` | `fault` | `faulted` | direct |
| `recovering` | `reset` | `idle` | inherited from `faulted` |

The register map for the watchdogs and the reset-cause register is:

| Address | Register | Offset | Field | Bits | Access | Meaning |
| :------ | :------- | :----- | :---- | :--- | :----- | :------ |
| `0x4000_3000` | `IWDG_KR` | `0x00` | `KEY` | `[15:0]` | W | `0x5555` unlock, `0xAAAA` refresh, `0xCCCC` start |
| `0x4000_3004` | `IWDG_PR` | `0x04` | `PR` | `[2:0]` | RW | Prescaler exponent, 0 to 6 |
| `0x4000_3008` | `IWDG_RLR` | `0x08` | `RL` | `[11:0]` | RW | Reload value, 0 to 4095 |
| `0x4000_300C` | `IWDG_SR` | `0x0C` | `PVU`, `RVU`, `WVU` | `[2:0]` | RO | Pending update flags |
| `0x4000_3010` | `IWDG_WINR` | `0x10` | `WIN` | `[11:0]` | RW | Window lower bound |
| `0x4000_2C00` | `WWDG_CR` | `0x00` | `T` | `[6:0]` | RW | 7-bit counter |
| `0x4000_2C00` | `WWDG_CR` | `0x00` | `WDGA` | `[7]` | RW | Activation |
| `0x4000_2C04` | `WWDG_CFR` | `0x04` | `W` | `[6:0]` | RW | Window value |
| `0x4000_2C04` | `WWDG_CFR` | `0x04` | `EWI` | `[9]` | RW | Early-wakeup interrupt enable |
| `0x4000_2C04` | `WWDG_CFR` | `0x04` | `WDGTB` | `[13:11]` | RW | Prescaler, 1 to 128 |
| `0x4000_2C08` | `WWDG_SR` | `0x08` | `EWIF` | `[0]` | RW | Early-wakeup flag |
| `0x4002_1094` | `RCC_CSR` | `0x94` | `RMVF` | `[23]` | RW | Clear the reset flags |
| `0x4002_1094` | `RCC_CSR` | `0x94` | `BORRSTF` | `[27]` | RO | Brown-out reset |
| `0x4002_1094` | `RCC_CSR` | `0x94` | `SFTRSTF` | `[28]` | RO | Software reset |
| `0x4002_1094` | `RCC_CSR` | `0x94` | `IWDGRSTF` | `[29]` | RO | Independent watchdog reset |
| `0x4002_1094` | `RCC_CSR` | `0x94` | `WWDGRSTF` | `[30]` | RO | Window watchdog reset |
| `0x4002_2020` | `FLASH_OPTR` | `0x20` | `BOR_LEV` | `[10:8]` | Option | BOR threshold, 0 to 4 |

The record is 24 bytes; the CRC covers the first four words and the commit is last.

```
byte offset   0       4       8      12      16      20      24
            +-------+-------+-------+-------+-------+-------+
record      | magic | seq   | code  | detail| crc   | commit|
            +-------+-------+-------+-------+-------+-------+
             <--------- CRC covers ---------> ^       ^
                                                |       |
                                      written before   last write
                                      commit
```

A four-record page pair after the fourth append:

```
Page 0 (active, full)                  Page 1 (next, erased)
+--------+--------+--------+--------+   +--------+--------+--------+--------+
| seq 1  | seq 2  | seq 3  | seq 4  |   | erased | erased | erased | erased |
| commit | commit | commit | commit |   |        |        |        |        |
+--------+--------+--------+--------+   +--------+--------+--------+--------+
  append here until full                  next append goes here
```

Compaction writes the retained window to the destination before it erases the source:

1. Collect the valid records and sort them by sequence.
2. Remove duplicates left by an interrupted compaction.
3. Erase the destination page.
4. Write the newest \(P\) records and verify the commit words.
5. Erase the source page and activate the destination.

### Implementation — Verified C++20

The header contains four types with one discipline: each exposes
invariant-preserving operations and is a bounded, allocation-free step. The
listings show the transition table, the run-to-completion dispatch, the joint
refresh predicate, and the two-mask progress contract. The fault log is
described above and remains in the compiled header.

The transition table is the single source of truth. `next_state()` first looks
for a direct row and then offers the event to the parent, which is how
`Recovering` inherits `Faulted`'s reset transition.

```cpp
@@EXCERPT:code/include/hal/ch06_hfsm_wdt.hpp:46:120@@
```

Dispatch must not allocate or branch through a vtable: `std::visit` emits a
switch on the variant index. Construction is one entry, a transition one exit
plus one entry, an ignored event nothing.

```cpp
@@EXCERPT:code/include/hal/ch06_hfsm_wdt.hpp:203:224@@
```

Only the joint predicate authorizes a refresh; it requires progress, both lower
bounds, the WWDG upper bound, and the IWDG deadline. No overload omits progress;
that convenience form would become the bypass.

```cpp
@@EXCERPT:code/include/hal/ch06_hfsm_wdt.hpp:403:415@@
```

`ProgressBitmap` keeps two masks. `seen` is history and never clears; `advanced`
is liveness and clears at every refresh. `all_marked()` requires both, so a task
that reported once and then died cannot authorize the next refresh.

```cpp
@@EXCERPT:code/include/hal/ch06_hfsm_wdt.hpp:423:493@@
```

::: {.note title="Resolution limit of the millisecond model"}
The model is exact for the 2.048 MHz PCLK1 and for IWDG configurations whose LSI product is a whole millisecond. It is not bit-exact at 170 MHz with a fractional tick; the adapter computes WWDG edges from the cycle count or picks an integer-millisecond prescaler.
:::

The log's append is a two-phase write: magic, payload, CRC, commit. `valid()` requires magic, commit, and CRC. `recover()` finds the newest record with the wrap-safe comparator and resumes numbering. `compact()` sorts oldest first, dedupes, erases the destination, writes the retained records, and erases the source. The test covers a torn record, bad CRC, a full pool, a page wrap, an interrupted compaction, and a sequence wrap from `0xFFFF_FFFE` to `1`.

The test excerpt is the liveness proof: after `clear()`, the history mask still
contains the old bits, but `advanced` is empty and the refresh is refused until
every required task reports again.

```cpp
@@EXCERPT:code/tests/test_ch06.cpp:130:149@@
```

The verification command:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch06.cpp \
    -o /tmp/test_ch06
/tmp/test_ch06
```

The observed result:

```text
test_ch06: ok
```

The Cortex-M footprint follows from the member types; the host build uses a 64-bit `usize`, so `FaultLog<4>` is eight bytes larger.

| Object | Size on Cortex-M | Contents |
| :----- | :--------------- | :------- |
| `Hfsm` | 16 B | three 32-bit counters, one action tag, two-byte variant |
| `IwdgConfig` | 12 B | 32-bit LSI frequency, 8-bit prescaler, two 16-bit counts |
| `WwdgConfig` | 8 B | 32-bit PCLK1 frequency, three 8-bit fields |
| `WatchdogWindow` | 20 B | the two configurations |
| `ProgressBitmap` | 20 B | two 64-bit masks and a 32-bit generation |
| `FaultLog<4>` | 204 B | eight 24-byte records plus three 32-bit fields |
| `FaultLog<4>::Record` | 24 B | six 32-bit words |

`Hfsm::dispatch` scans at most nine rows, follows at most one parent fallback, and performs one variant visit. `WatchdogWindow::can_refresh` is four comparisons; the bitmap check touches two words. `FaultLog::append` writes one slot and computes a 16-byte CRC; `recover` and `latest` scan at most \(P\) records; `compact` is an insertion sort over at most \(P\) records, so its worst case is \(P(P-1)/2\) record moves, with \(P \le 16\) fixed at compile time. No operation allocates.

MISRA C++:2023 rationale:

- every narrowing conversion is an explicit `static_cast`; register fields use fixed-width `u8`, `u16`, and `u32`;
- the flash pages are `std::array` objects indexed by bounded `usize`; no pointer arithmetic leaves the array;
- no `reinterpret_cast`, virtual dispatch, exception, or RTTI; `std::variant` and `std::visit` are compile-time dispatch, not run-time type identification;
- `Event`, `StateId`, `Action`, and `FaultLogError` are scoped enumerations with fixed underlying types;
- semantic magic numbers are named, and `slot()` is a host-test seam; the adapter uses `append`, `recover`, and `compact`.

### Lab 1 — Guided: Implement a cooperative scheduler

**Goal.** Build a priority-ordered cooperative scheduler whose service interval and progress bitmap are observable, then inject a blocking handler and watch the interval become unbounded.

1. Define a five-column job table: name, period, worst-case execution, deadline, and progress bit. Use `Comms` at bit 1, `Motion` at bit 2, `Telemetry` at bit 4, and `Health` at bit 3. `Comms`, `Motion`, and `Health` are required; telemetry is diagnostic.
2. Implement the loop with a monotonic millisecond tick. Dispatch every due job in table order, record start and finish with a cycle counter, and compute pass duration and start jitter.
3. Add a `ProgressBitmap`; each job marks its bit at completion. `Health` evaluates `all_marked(required)` but does not refresh. Run 100 nominal passes and tabulate \(C_i\), pass duration, jitter, and margin.
4. Add a 5 ms busy-wait to `Comms` after 20 passes. Observe the pass duration, telemetry start, and verdict: expect 5.62 ms, a telemetry miss, and a false verdict once the advanced mask is cleared. Stop when the verdict turns false, not when the watchdog would fire.
5. Move the refresh decision into the tick interrupt or a highest-priority health job; keep the bitmap updates in the workers. In the blocking case the refresh must be withheld even though the interrupt runs.

**Deliverable.** A per-job table of measured \(C_i\), start jitter, deadline, and verdict; a second table for the blocking case with the first missing bit, missed deadline, and both masks. Explain why interrupt liveness is not worker liveness.

### Lab 2 — Independent: Design a watchdog checkpoint protocol

**Goal.** Turn the invariant into a protocol with a required mask, a legal window, and a host-testable refresh decision, then map it to the IWDG and WWDG registers.

1. Choose a 500 ms safety deadline. With the worst-case LSI of 34 kHz, select \(PR\) and \(RL\) so the minimum timeout is at least 500 ms. With \(PR = 2\), divisor 16, \((RL + 1) \ge 500\ \text{ms} \cdot 34\ \text{kHz} / 16 = 1062.5\). The smallest legal reload is 1062; choose \(RL = 1063\) for margin. The minimum is \(16 \cdot 1064 / 34000 = 500.7\ \text{ms}\), nominal 532 ms, maximum 577 ms.
2. Choose a WWDG configuration that opens no earlier than 300 ms and closes after the IWDG deadline. At PCLK1 = 2.048 MHz the divisor-1 tick is 2 ms and the maximum span 126 ms, too short; use \(WDGTB = 3\), the divisor-8 tick of 16 ms. For an early bound near 350 ms, \((127 - W) \cdot 16 \ge 350\) gives \(W = 105\): early 352 ms, late 1008 ms, band 656 ms.
3. Write `IWDG_PR = 2`, `IWDG_RLR = 1063`, `IWDG_WINR = 425`, `WWDG_CFR = (3 << 11) | (1 << 9) | 105`, and `WWDG_CR = 0xFF`. Explain the key sequence and update-flag wait. With `WINR = 425`, the IWDG window opens at \(638 \cdot 16 / 34000 = 300.2\ \text{ms}\), so the joint lower bound is the WWDG 352 ms.
4. Implement `CheckpointProtocol` with `mark(task)`, `try_refresh(now_ms)`, and `snapshot()`. Host-test at 300, 352, 450, 500, and 501 ms. The first is too early, the middle two are accepted when the bits are set, and the last two are rejected by the IWDG deadline.
5. Add a task that marks once and stops. Show that the next window is rejected and the snapshot identifies the missing bit. Add a task that marks twice in one window and show that the second mark creates no second refresh opportunity.

**Deliverable.** The register values, computed early, late, and deadline times, and host-test output for all five times and both histories. Explain which failures the window catches that the deadline alone does not.

### Lab 3 — Challenge: Inject a hung task and verify reset

**Goal.** Prove that the target resets on a genuine hang, captures the cause, and keeps the log across the reset loop.

1. Add a hook to `Comms` that enters an infinite loop after a configurable number of dispatches. Keep interrupts enabled so the watchdog and tick run. Toggle one GPIO at the refresh check and another in the reset handler.
2. Compute the expected reset time from the minimum IWDG timeout. With Lab 2 the minimum is 500.7 ms; the scope should show the marker stop, reset assertion, and boot marker within LSI tolerance.
3. In the reset handler, read `RCC_CSR` before clearing anything. Store the flags, progress snapshot, and last action counter in reserved RAM or the fault log. Clear `RMVF` last. On the next boot, verify the IWDG flag and the missing bit.
4. Repeat ten times. Measure the reset period, count records, and compute wear time. If the log would wear out before maintenance, log the first reset of a burst and a suppressed-reset count.
5. Compare copy-then-erase compaction with erase-both-first under a power-fail injection. The first leaves the source readable until the destination is complete; the second loses the window. Document the residual risk and the third-page or hold-up fix.

**Deliverable.** A timing table or scope capture with marker stop, reset, and boot times; the `RCC_CSR` value; the log record; and the wear calculation. Argue that the reset was correct for the injected hang but would have been false for the line-3 starvation.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Refreshing unconditionally in the timer ISR"}
**Root cause.** The refresh sits in the tick interrupt because the interrupt always runs, so the watchdog "cannot" fire. **Symptom.** The device survives a dead control task, a corrupted queue, and a stalled CAN stack; the watchdog becomes a clock monitor. **Fix.** The interrupt owns timing, not the verdict: it calls `can_refresh(elapsed, progress.all_marked(required))` and refreshes only when both inputs are true.
:::

::: {.pitfall title="Pitfall 2 — Monitoring a best-effort task"}
**Root cause.** Every task is added to the required mask because "the watchdog should know about everything". **Symptom.** A soft deadline miss in a diagnostic logger resets a machine whose safety functions are healthy, and the loop returns after every boot. **Fix.** Derive the mask from the hazard analysis: required activities gate the refresh, diagnostic activities get a miss counter and a snapshot. Fix a starved required task rather than removing it.
:::

::: {.pitfall title="Pitfall 3 — A run-to-completion handler that waits"}
**Root cause.** The handler loops until an external event arrives because "it will arrive in a few milliseconds". **Symptom.** The superloop stops, every later job is starved, and the watchdog resets a device with no hardware fault. **Fix.** Make the wait a state. Each dispatch performs one bounded step and returns. Add a timeout and a `Failed` state that drives the safe outputs; measure the worst-case step, not the operation.
:::

::: {.pitfall title="Pitfall 4 — Erasing the source before the copy is complete"}
**Root cause.** Compaction erases both pages first because that is the simplest way to free space. **Symptom.** A brown-out during compaction leaves no complete page; the log loses every record, including the cause that would explain the brown-out. **Fix.** Copy to the destination, verify the commit words, erase the source last, and test a reset between copy and source erase. Add a third page or a supply hold-up if the residual window is unacceptable.
:::

### Chapter Summary

A watchdog is a liveness contract, not a timer with a reset output. Its halves are progress since the previous refresh and a refresh inside the legal window. The line-3 palletizer failed both: the refresh was owned by the least-scheduled task, `Comms` blocked so the interval became unbounded, and the required mask was implicit. The reset was a true report of a false contract.

The HFSM bounds each handler to one transition and one pair of actions; the tables are the single source of truth. The bitmap separates history from liveness: a task that reported once and died leaves the seen mask set and the advanced mask empty. The watchdog window combines the IWDG deadline with the WWDG band, and the predicate refuses any refresh lacking either verdict. The log writes magic, payload, CRC, commit; recovery skips a torn or corrupt record; compaction copies before erasing; the comparator survives the wrap.

### Exercises

1. **Superloop service interval.** Four jobs run in priority order with \(C = 40, 120, 300, 80\ \mu s\) and \(O = 20\ \mu s\). Compute \(T_{\text{loop}}\), utilization, the last job's service interval, and the slack against a 1 ms deadline. Then set \(C_{\text{comm}} = 5\ \text{ms}\) and identify every missed deadline. Replace `Comms` with an infinite wait and explain why the service interval is no longer a number.
2. **IWDG register selection.** The LSI is specified from 29.5 to 34 kHz; the safety deadline is 500 ms. Choose \(PR\) and \(RL\) so the minimum timeout is at least 500 ms, compute the nominal and maximum timeout, and choose `WIN` so the window opens exactly 100 ms before the 500 ms safety deadline at the fastest LSI. Write `PR`, `RLR`, `WINR`, and the key sequence.
3. **WWDG register arithmetic.** PCLK1 is 170 MHz, \(WDGTB = 6\), \(W = 0x60\), and the counter reloads to `0x7F`. Compute the exact tick, early bound, late bound, and legal band. Explain why \(WDGTB = 0\) is rejected by the millisecond model although the hardware accepts it, and what truncation implies for \(WDGTB = 6\). Write the `CFR` value.
4. **Progress bitmap.** The required mask is `0b1011` (bits 0, 1, 3). Window 0 starts with all three marked; the gate is true and the window is cleared. In window 1, task 1 reported in window 0 but not in window 1, tasks 0 and 3 report twice, and task 2 reports although it is not required. Compute the seen and advanced masks at the end of window 1, the gate, and the snapshot after a forced second clear. Explain why the protocol must not perform that clear. Repeat with required mask `1 << 63` and with an empty required mask.
5. **Fault log endurance and recovery.** A two-page log uses four 24-byte records per page and a 10,000-cycle endurance. Derive the record capacity, records before wear-out, and lifetime under a 1.512 s reset loop. Inject a torn record with valid magic and no commit, a record with a bad CRC, and a reset after the destination is written but before the source is erased. State what `recover()` returns and what `compact()` does next. Compute the sequence difference between `0xFFFF_FFFE` and `1`.

### Connections

This chapter closes the bare-metal volume's treatment of time. Chapter 5 built the timer and field-I/O layer that supplies elapsed time and the GPIO marker. Chapter 7 carries the progress contract into the RTOS, where scheduler and watchdog share one response-time budget. Chapter 8 formalises \(R_i \le D_i\), the obligation this chapter uses. The blocking handshake is a CAN receive path; Chapter 13 and Appendix B cover the peripheral and frame protocol. Appendix A documents the fault and reset-cause registers, and Appendix C contains the worked solutions.
