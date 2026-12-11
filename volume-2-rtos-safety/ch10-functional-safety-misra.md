## Functional Safety & MISRA

::: {.chaptermeta}
Chapter 10 of 37 · Volume II · test_ch10
:::

::: {.patterncard title="Core invariant"}
Functional safety is the residual risk left after every credible fault has a detection mechanism and a safe response. A claim is only as strong as its weakest uncovered assumption, a watchdog is kicked only on complete progress, and a monitor reads only a complete value.
:::

The Therac-25 was a medical linear accelerator whose safety interlock had been reimplemented in software. Between 1985 and 1987, six patients received massive radiation overdoses. The mechanism was a race between the keyboard handler and the treatment task over a shared flag that recorded whether the operator had finished editing the prescription. The treatment task read the flag, the keyboard handler wrote a new value, and the software proceeded with a mixture of old and new data. The hardware would have refused; the software was the only barrier. The same shape appears in every control loop: a monitor polls a shared flag written by an interrupt handler, the compiler keeps the flag in a register, and the monitor reports healthy while the plant is in trouble.

::: {.designcard title="Design invariant"}
No actuator is enabled without a complete safety argument; no watchdog is kicked without progress from every monitored task; no monitor reads a shared value unless the read is complete or fails closed. The four mechanisms are separate because the failure modes are separate.
:::

### Learning Objectives

By the end of this chapter you can:

1. Derive a probabilistic failure rate per hour from a failure rate, a diagnostic coverage figure, and a proof-test interval, and place the result in an IEC 61508 SIL band or an ISO 26262 ASIL band.
2. Build a HAZOP and FMEA hazard log, trace each safety requirement to code and test, and state the evidence that would falsify the claim.
3. Implement `SafetySupervisor` with an `Init -> Run -> Degraded -> SafeStop -> Fault` ladder, a bounded fault bitmap and log, and a progress-gated watchdog.
4. Implement a three-channel `PlausibilityVoter` that returns a majority, measures disagreement, and exposes its common-cause residual.
5. Replace an unprotected monitor word with a sequence lock, prove the read is complete or fails closed, and enforce the MISRA C++:2023 subset in continuous integration.

### The Problem

The Therac-25 failure is usually told as a missing hardware interlock. The software also contained a shared variable, `dataEntryComplete`, written by the keyboard handler and read by the treatment task. On a single processor the write and the read are not atomic with respect to the decision that uses them. The treatment task read the flag, concluded that the prescription was complete, and used a mixture of old and new prescription because the operator had edited the field between the read and the use. The software had no independent monitor and no safe state defined independently of itself.

A modern controller reproduces the defect. A 10 ms safety monitor reads a shared `estop_latched` word written by a 1 ms interrupt handler:

```cpp
while (true) {
  if (estop_latched != 0u) {  // the compiler may cache this load
    drive_safe_stop();
  }
  kick_watchdog();
  sleep_until(next_period);
}
```

The loop calls no opaque function that could modify the word, so the compiler may load it once and keep it in a register. The handler writes memory, the register copy survives, and the monitor kicks the watchdog without ever seeing the latch.

The compiler is not wrong; it does exactly what the language allows. The program never told it that the word can change, and never gave the monitor an independent way to notice a stale view. Three properties hide the defect: it depends on optimization, so debug passes and release fails; it is a race, so a single-thread test never exercises it; and it is invisible in review, because the missing ingredient is an ordering annotation, not a line of code. A static-analysis score of "no violations" checks the code that exists, not the synchronization that does not.

The consequence is not only a wrong reading. A safety function has a budget from fault to safe state, the fault-tolerant time interval, or FTTI. Two detection windows, the supervisor's worst-case execution, the actuator response, and the settle time must fit inside it. An unprotected read has no bounded detection time: it may detect on the next iteration, or never. The rest of the chapter turns that "or never" into a proof obligation.

### The Solution

The solution is a small set of mechanisms with one invariant: **a safety function may proceed only on evidence it can name, and it must fail closed when the evidence is missing.** The mechanisms are separate because the failure modes are separate.

The first is a **falsifiable safety claim**: a statement plus assumptions plus evidence items, each naming the assumption indices it covers. `SafetyClaim` is satisfied only when a non-null statement, at least one assumption, at least one evidence item, and full coverage of the assumption mask are all present. Adding an assumption invalidates a previous satisfaction, because the new assumption has no evidence yet. This is the mechanical form of the rule that a safety case is a living argument, not a certificate.

The second is the **safe-state ladder**. `Init` runs the self-test with actuators de-energized. `start` moves to `Run`, where every monitored task must report progress. A missing report moves `Run` to `Degraded`; a second missing window moves `Degraded` to `SafeStop`, where the supply is removed. A `SafeStop` not confirmed before the next window moves to `Fault`, latched until reset. The transitions are a table, so a state with no matching row ignores the event. The ladder is the latency budget: two detection windows, the supervisor's worst case, the actuator response, and the settle time must fit the FTTI.

The third is the **three-channel voter**. One sensor driving a safe state is a single point of failure. Two of three channels tolerate one liar if the channels fail independently. `PlausibilityVoter` returns the median when all agree, the midpoint of the first agreeing pair when exactly one pair agrees, and `no_majority` otherwise. Disagreement is counted, and a disagreeing majority moves the supervisor to `Degraded`. The voter does not remove common-cause failure; it makes the residual risk visible for a beta factor.

The fourth is the **monitor cell**. The shared word is 64 bits, published by one writer and read by the supervisor. On a 32-bit Cortex-M the value is two stores, so a reader can see a new low half and an old high half. `MonitorCell` uses a sequence lock: the writer raises the sequence to odd, publishes both halves, and raises it to even. The reader accepts only when the sequence is even before and after the data and both reads are equal. A writer interrupted between halves leaves the sequence odd; the reader fails closed, and the next complete writer re-bases to even. The supervisor turns a refused read into `monitor_stale` and drives `Fault`.

The fifth is the **MISRA subset and CI gate**. MISRA C++:2023 removes exceptions, RTTI, dynamic allocation, implicit narrowing, pointer arithmetic outside arrays, and multiple inheritance in hot paths. The header uses fixed-width types, scoped enumerations, explicit `static_cast`, `std::array`, and one transition table. CI compiles header and test with the normative warning set and fails on the first warning. The gate does not prove safety; it proves the analysed subset is the compiled subset.

The mechanisms answer the story: the cached read becomes an opaque acquire call; the torn read becomes a sequence lock; the single sensor becomes a voter with a stated common-cause residual; unbounded detection becomes the ladder and FTTI budget; the unfalsifiable claim becomes evidence coverage; the language subset becomes the compiler and CI flags.

### Theoretical Foundations & Hardware Architecture

Functional safety is system engineering, not a library. IEC 61508 defines a lifecycle from hazard analysis through safety requirements, allocation, and validation. SIL 1–4 are bands of probabilistic failure rate per hour in high demand: about \(10^{-6}\)–\(10^{-5}\) for SIL 1, \(10^{-7}\)–\(10^{-6}\) for SIL 2, \(10^{-8}\)–\(10^{-7}\) for SIL 3, and \(10^{-9}\)–\(10^{-8}\) for SIL 4. The bands are a budget, not a score. ISO 26262 carries the idea to road vehicles as ASIL A–D and adds the fault-tolerant time interval, the safe state, and the SPFM and LFM metrics.

The Therac-25 is canonical because the lifecycle omitted independence. Software was the safety mechanism, but it was also the treatment logic, so a fault there could disable protection. IEC 61508 calls this a lack of independence; ISO 26262 calls it a violation of freedom from interference. The fix is a separate monitor with its own timing, state, and evidence, plus a hardware path that removes energy without asking software.

HAZOP asks what happens when a process parameter deviates from design intent, using guide words `no`, `more`, `less`, `as well as`, `part of`, `reverse`, `other than`, `early`, and `late`. For a conveyor gate the parameters are gate position, motor current, light curtain, and operator presence. FMEA assigns severity, occurrence, and detection, and computes a risk priority. The hazard log traces cause, effect, detection, response, requirement, code location, and test.

At silicon level, the Cortex-M4F has a 32-bit bus and a memory model where naturally aligned 32-bit loads and stores are single-copy atomic. A 64-bit value is not: it is two accesses, and an interrupt between them tears. The core provides `LDREX`/`STREX`, `DMB`, `DSB`, and `ISB`. The C++ model offers `std::atomic` with acquire and release semantics. `volatile` tells the compiler the object can change, but gives neither 64-bit atomicity nor ordering, so it is not synchronization. The monitor cell uses acquire/release atomics and a sequence counter; the critical section masks `PRIMASK` on target and counts nesting on host, so the RAII shape is testable on a laptop.

The watchdog is the liveness half, derived in Chapter 6. It is a contract to refresh only when every monitored activity reported progress since the last refresh. The supervisor owns the bitmap and window. The kick is conditional on `missing == 0`; a missing bit is logged, moves `Run` to `Degraded`, then `Degraded` to `SafeStop`, and an unconfirmed `SafeStop` moves to `Fault`. It is a liveness detector with a bounded response, not a heartbeat.

The safety budget sums detection, decision, actuation, and settle. Detection is two windows; decision is supervisor plus voter worst case; actuation is command to energy removal; settle is time to a stable safe state. The sum must fit the FTTI with margin for clock tolerance and measurement uncertainty.

### Mathematical Derivation

#### Derivation 1 — PFH and diagnostic coverage for a 1oo1 channel

Let a dangerous failure occur at rate \(\lambda\) per hour, and let a diagnostic mechanism detect a fraction \(\mathrm{DC}\) of them. The detected and undetected rates are

$$
\lambda_D = \lambda \cdot \mathrm{DC},
\qquad
\lambda_U = \lambda \cdot (1-\mathrm{DC}).
$$

An undetected dangerous failure stays latent until a proof test, so it contributes its full rate. A detected failure is repaired, and contributes the detected rate multiplied by the mean time to repair divided by the proof-test interval:

$$
\mathrm{PFH}_{1oo1} = \lambda_U + \frac{\lambda_D \cdot \mathrm{MTTR}}{T_p}.
$$

For \(\lambda = 1 \times 10^{-6}\) per hour, \(\mathrm{DC} = 0.90\), \(\mathrm{MTTR} = 8\) hours, and \(T_p = 8760\) hours, the undetected rate is \(1 \times 10^{-7}\) per hour and the detected contribution is \(9 \times 10^{-7} \cdot 8 / 8760 = 8.22 \times 10^{-10}\) per hour. The total is \(1.0082 \times 10^{-7}\) per hour, inside SIL 2.

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\lambda\) | Dangerous failure rate of the channel | per hour |
| \(\mathrm{DC}\) | Diagnostic coverage, fraction of dangerous failures detected | dimensionless |
| \(\lambda_D\) | Detected dangerous failure rate | per hour |
| \(\lambda_U\) | Undetected dangerous failure rate | per hour |
| \(\mathrm{MTTR}\) | Mean time to repair a detected failure | hour |
| \(T_p\) | Proof-test interval | hour |
| \(\mathrm{PFH}_{1oo1}\) | Probabilistic failure rate per hour | per hour |

#### Derivation 2 — Diagnostic coverage needed for a target PFH

The residual risk is the undetected rate. To meet a target \(\mathrm{PFH}_{\mathrm{target}}\), coverage must satisfy

$$
\lambda \cdot (1-\mathrm{DC}) \le \mathrm{PFH}_{\mathrm{target}},
$$

which rearranges to

$$
\mathrm{DC} \ge 1 - \frac{\mathrm{PFH}_{\mathrm{target}}}{\lambda}.
$$

For \(\lambda = 1 \times 10^{-6}\) per hour and a SIL 2 target of \(1 \times 10^{-7}\) per hour, the required coverage is \(1 - 10^{-7}/10^{-6} = 0.90\). A SIL 3 target of \(1 \times 10^{-8}\) requires \(0.99\), and SIL 4 at \(1 \times 10^{-9}\) requires \(0.999\). "High diagnostic coverage" is meaningless without a number and a target.

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\mathrm{PFH}_{\mathrm{target}}\) | Target probabilistic failure rate | per hour |
| \(\mathrm{DC}\) | Required diagnostic coverage | dimensionless |
| \(\lambda\) | Dangerous failure rate | per hour |

#### Derivation 3 — Safe-state transition latency

Let \(T_s\) be the supervisor period, \(C_s\) the worst-case execution time, \(t_a\) the actuator response, and \(t_s\) the plant settle time. Detection needs two windows:

$$
t_{\mathrm{det}} = 2 T_s.
$$

Decision and reaction are

$$
t_{\mathrm{dec}} = C_s,
\qquad
t_{\mathrm{react}} = t_a + t_s.
$$

The fault-tolerant time interval must contain the sum:

$$
t_{\mathrm{FTTI}} \ge 2 T_s + C_s + t_a + t_s.
$$

For \(T_s = 1\) ms, \(C_s = 25\) microseconds, \(t_a = 4\) ms, and \(t_s = 1.5\) ms, the latency is \(2 + 0.025 + 4 + 1.5 = 7.525\) ms. Inside a 10 ms FTTI the margin is 2.475 ms, or 24.75 percent. The largest legal period is

$$
T_s \le \frac{t_{\mathrm{FTTI}} - C_s - t_a - t_s}{2} = 2.2375\ \mathrm{ms}.
$$

A design with a 4 ms period violates the budget even though each term looks small.

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_s\) | Supervisor sampling period | millisecond |
| \(C_s\) | Supervisor worst-case execution time | millisecond |
| \(t_a\) | Actuator response time | millisecond |
| \(t_s\) | Plant settle time | millisecond |
| \(t_{\mathrm{FTTI}}\) | Fault-tolerant time interval | millisecond |

#### Derivation 4 — Reliability of a 2oo3 majority voter

Let each channel have reliability \(R(t) = e^{-\lambda t}\) and the voter be perfect. A 2oo3 system works when at least two of three channels work:

$$
R_{2oo3}(t) = 3R(t)^2 - 2R(t)^3.
$$

The difference from a single channel is

$$
R_{2oo3} - R = R(1-R)(2R-1),
$$

positive exactly when \(R > 0.5\), that is, \(t < \ln 2 / \lambda\). The mean time to failure is the integral:

$$
\mathrm{MTTF}_{2oo3} = \int_0^\infty R_{2oo3}(t)\,dt
= \frac{3}{2\lambda} - \frac{2}{3\lambda}
= \frac{5}{6\lambda}.
$$

For \(\lambda = 1 \times 10^{-6}\) per hour, the vote beats a single channel for missions shorter than 693,147 hours (about 79 years), but its MTTF is 833,333 hours against 1,000,000. The tail explains the paradox: when two channels have failed the voter fails too, while a single channel may still be alive. A 2oo3 architecture is chosen for behaviour inside the mission and tolerance of one liar, not for maximum MTTF.

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(R(t)\) | Reliability of one channel at time \(t\) | dimensionless |
| \(R_{2oo3}(t)\) | Reliability of the majority vote | dimensionless |
| \(\lambda\) | Channel failure rate | per hour |
| \(t\) | Mission time | hour |
| \(\mathrm{MTTF}_{2oo3}\) | Mean time to failure of the vote | hour |

### Pattern Recognition

The table is the recognition vocabulary. The cue is what the reviewer sees in code or in the hazard log; the mechanism is what the chapter uses to answer it.

| Cue in the statement | Mechanism that answers it | Where it lives |
| :------------------- | :------------------------- | :------------- |
| A shared flag is polled in a loop | Sequence lock or atomic with acquire semantics; the read is an opaque call | `MonitorCell::read` |
| The watchdog is kicked unconditionally | Progress bitmap; kick only when every required task reported | `SafetySupervisor::evaluate_window` |
| One sensor drives a safe state | Three-channel voter with disagreement detection | `PlausibilityVoter::vote` |
| A safety claim has no evidence list | Claim object with assumption coverage and invalidation | `SafetyClaim::mark_satisfied` |
| The safe-state time is not bounded | Ladder plus FTTI budget with two-window detection | `SafetyState` and Derivation 3 |
| A fault log is lost on reset | Retained log with a ring buffer and bounded capacity | `SafetySupervisor::record_fault` |
| A MISRA deviation sits in a hot path | Documented deviation next to the code, plus a test | Header comments and CI |
| The compiler caches a shared value | `volatile` is not enough; use atomics, fences, or a critical section | `MonitorCell`, `hal::CriticalSection` |
| A single channel carries a SIL claim | Compute the required coverage; add a channel only with a beta factor | Derivations 1 and 2 |

The table is not a checklist. "A shared flag is polled in a loop" should raise "what is the publication protocol?", and "one sensor drives a safe state" should raise "what is the common-cause beta?". The mechanism is the answer only after the question is asked.

### Structured Diagrams & Register Maps

The state ladder has five states. The event is on each edge.

```text
   start          progress_lost        progress_lost
Init ----> Run ----------------> Degraded ----------------> SafeStop
 ^          |                        |                         |
 |          | stop                   | stop                    | fault
 |          v                        v                         v
 |       SafeStop <--------------- SafeStop                  Fault
 |          |                                                 |
 +----------+---------------------- reset ---------------------+
```

The timing diagram shows two-window detection and the FTTI budget. The first missing report moves to `Degraded`; the second removes the actuator supply. Confirmation must arrive before the next window, otherwise the state moves to `Fault`.

```text
tick         0        1        2        3        4        5
             |        |        |        |        |        |
progress     x        x        .        .        .        .
window closes         W1                W2                W3
state        Run      Run      Degraded SafeStop  SafeStop Fault
actuator     on       on       on       off       off      off
             <-------- detection -------><-- decision --><-> settle
             <---------------- FTTI ----------------------------->
```

The fault bitmap is a 32-bit word. Bit 0 is reserved for `none`, so the first real fault code starts at bit 1. The assignment is the single source of truth for the log and the `has_fault` query.

| Bit | Fault code | Set by | Cleared by | Meaning |
| :-- | :--------- | :----- | :--------- | :------ |
| 0 | `none` | never | never | no fault, the zero value |
| 1 | `self_test` | self-test failure | reset | the self-test did not complete |
| 2 | `task_stalled` | `evaluate_window` | reset | a monitored task missed its progress report |
| 3 | `channel_disagreement` | `observe_vote` | reset | the voter returned a majority or no majority |
| 4 | `watchdog_missed` | watchdog path | reset | the watchdog was not kicked in time |
| 5 | `safe_state_unconfirmed` | `evaluate_window` | reset | safe stop was not confirmed before the next window |
| 6 | `claim_unsupported` | claim path | reset | the safety claim lacks evidence |
| 7 | `configuration` | factory | reset | the configuration is invalid |
| 8 | `monitor_stale` | `observe_monitor` | reset | the monitor read was refused |
| 9–31 | reserved | never | never | must remain zero |

The progress mask uses the low eight bits for task identifiers and reserves the upper bits. A task identifier is the index in the supervisor's required set, not a scheduler handle. The mask is bounded because `MaxTasks` is a compile-time parameter and the supervisor refuses identifiers outside the range.

| Bits | Field | Width | Meaning |
| :--- | :---- | :---- | :------ |
| 0–7 | task bitmap | 8 | one bit per monitored task |
| 8–15 | reserved | 8 | must remain zero |
| 16–31 | reserved | 16 | must remain zero |

The monitor cell is a three-word object: a sequence counter and two halves. The writer publishes the halves in order and uses the sequence to mark publication in progress; the reader samples the sequence before and after.

| Offset | Field | Width | Access | Meaning |
| :----- | :---- | :---- | :----- | :------ |
| 0 | `sequence_` | 32 | atomic | odd during a write, even otherwise |
| 4 | `low_` | 32 | atomic | low 32 bits of the monitor word |
| 8 | `high_` | 32 | atomic | high 32 bits of the monitor word |

The fault record is 12 bytes on host and target. Timestamp and detail are naturally aligned, and three one-byte fields share a word.

| Offset | Field | Width | Meaning |
| :----- | :---- | :---- | :------ |
| 0 | `timestamp_ms` | 32 | time of the fault report |
| 4 | `detail` | 32 | missing mask or voter value |
| 8 | `code` | 8 | fault code |
| 9 | `task` | 8 | task identifier or `kInvalidTask` |
| 10 | `state` | 8 | state before the fault dispatch |
| 11 | padding | 8 | keeps the record 12 bytes |

### Implementation — Verified C++20

The header implements the mechanisms. It is self-contained, header-only, and
freestanding: no exceptions, no RTTI, no virtual dispatch, no dynamic
allocation, and no target peripheral. Its dependencies are
`embedded/types.hpp`, `embedded/expected.hpp`, `hal/sync.hpp`, and
`rtos/scheduler.hpp`.

`SafetyClaim` stores a statement, a fixed array of assumption strings, and a
fixed array of evidence items. The coverage mask is the OR of the evidence
masks; the uncovered mask is the complement inside the assumption mask.
Satisfaction requires a non-null statement and a zero uncovered mask.

The transition table is a `constexpr std::array` of source, event, and target.
`next_state` scans at most 14 entries and returns `nullopt` for an event the
ladder does not define.

```cpp
@@EXCERPT:code/include/rtos/ch10_safety_supervisor.hpp:108:134@@
```

`SafetySupervisor` stores the required mask, window, state, advanced mask, fault
bitmap, last missing mask, fault log, and counters. `mark_progress` refuses an
identifier outside `MaxTasks` or outside the required mask. `evaluate_window`
closes the window, kicks only when `required_ & ~present` is zero, and
otherwise records `task_stalled` and degrades. A `SafeStop` that is not
confirmed within the next window becomes `Fault`.

```cpp
@@EXCERPT:code/include/rtos/ch10_safety_supervisor.hpp:544:594@@
```

`MonitorCell` is the sequence lock. `begin_write` moves an odd sequence to the
next even boundary, and the guard destructor publishes an even sequence only
when both halves were stored. A half-write leaves the sequence odd, so the next
reader fails closed. `read` retries a bounded number of times and accepts only
when the sequence before and after the halves is even and equal. A failed read
leaves the output untouched.

```cpp
@@EXCERPT:code/include/rtos/ch10_safety_supervisor.hpp:183:263@@
```

`PlausibilityVoter` is the three-channel decision. `close` computes the absolute
difference in 64 bits, so subtracting 32-bit extremes cannot overflow. `vote`
evaluates the pairs in the fixed order `a,b`, `a,c`, `b,c`; the first agreeing
pair wins, so the result cannot depend on compiler evaluation order. `median3`
returns the middle value without sorting.

```cpp
@@EXCERPT:code/include/rtos/ch10_safety_supervisor.hpp:296:345@@
```

The host test is the executable form of the invariants. It is a mutation
detector: removing the sequence check in `read`, the progress gate in
`evaluate_window`, or the coverage check in `mark_satisfied` each makes it fail.
The excerpt shows the torn read, the fail-closed half-write, and the recovery
after the next complete publication.

The SRAM footprint is dominated by the fault log and the claim. The table gives measured host sizes and computed 32-bit Cortex-M sizes. The host has a 64-bit `usize`, so the supervisor and claim are larger there; the target sizes matter for firmware.

| Object | Host size | Cortex-M size | Contents |
| :----- | :-------- | :------------ | :------- |
| `SafetySupervisor<8,8>` | 168 B | 152 B | masks, window, state, bitmap, 8 records, counters |
| `SafetySupervisor<8,8>::Record` | 12 B | 12 B | timestamp, detail, code, task, state, padding |
| `MonitorCell` | 12 B | 12 B | sequence, low, high |
| `MonitorCell::WriteGuard` | 16 B | 8 B | pointer, two flags, padding |
| `PlausibilityVoter` | 16 B | 16 B | tolerance, votes, disagreements, failures |
| `SafetyClaim` | 208 B | 104 B | statement, 6 assumptions, 8 evidence items, counts, flag |

The flash footprint is measured on the host with `-Os` for a unit instantiating supervisor, voter, claim, and monitor path: 1,596 bytes of text, zero data, and four bytes of BSS for the host critical-section counter. The Cortex-M build is typically smaller because the ABI is 32-bit and the compiler can use Thumb-2, but the exact number depends on inlining and log capacity. The chapter does not claim an unmeasured target number.

The ladder, fault-log append, voter, and monitor read touch a fixed number of words in the common case (retry bound four); the transition lookup scans at most 14 entries; coverage reads at most `kMaxEvidence` flags, eight on this build. No operation allocates, and no iteration is unbounded.

MISRA C++:2023 rationale for the header:

- Every narrowing conversion is an explicit `static_cast`, bounded by a preceding range check.
- Register fields and task identifiers use fixed-width types (`u8`, `u32`, `u64`) defined once in `embedded/types.hpp`.
- No pointer arithmetic leaves an array; the fault log is indexed by `usize`, and ring arithmetic is array indexing.
- No `reinterpret_cast`, virtual dispatch, exception, RTTI, or dynamic allocation.
- Scoped enumerations have fixed underlying types; the bitmap is derived from the enumerator, so a new code adds a bit without changing the log layout.
- Named constants replace semantic magic numbers: `kMaxRetries`, `kMaxAssumptions`, `kMaxEvidence`, `MaxTasks`, `FaultCapacity`.
- The supervisor's critical sections are the only shared-state protocol; the monitor uses acquire/release atomics, and the host model makes nesting observable.
- Evidence masks are compile-time constants, and coverage is checked at run time, so a missing item is reported rather than undefined.

The CI gate runs the normative command:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch10.cpp -o /tmp/test_ch10
/tmp/test_ch10
```

The output is the evidence:

```text
test_ch10: ok
```

The test excerpt follows the monitor through an incomplete publication, an
abandoned write, and recovery.

```cpp
@@EXCERPT:code/tests/test_ch10.cpp:352:395@@
```

### Lab 1 — Guided: Build a hazard log and a safety claim

**Goal.** Turn a conveyor gate from an informal description into a hazard log, safety requirements, and a claim whose evidence you can name.

1. Define gate position, motor current, light curtain, and operator presence. Write the HAZOP deviations and their effect on the plant, in a table with cause, effect, detection, response, requirement, code, and test.
2. Write three requirements: "when the light curtain is broken, motor current is removed within 10 ms", "when the gate is open, the motor is disabled", and "when the monitor cannot read the shared word, the actuators are de-energized". Each names the safe state and the FTTI.
3. Create a `SafetyClaim` for "safe stop within 10 ms of a light-curtain break". Add assumptions for the 1 ms curtain sample, the 1 ms supervisor period, the 4 ms actuator response, and the complete-or-refused monitor read. Add one evidence item per assumption and verify that satisfaction waits for full coverage.
4. Instantiate `SafetySupervisor<8,8>` with three tasks and a 10 ms window. Mark all three and call `evaluate_window`; verify the kick. Remove one mark and verify `Degraded` with no kick.
5. Toggle a GPIO at the start of `evaluate_window` and another when the supply is removed. Repeat 100 cycles, record the worst case, and compare it with the 10 ms FTTI.

**Deliverable.** The hazard log, three requirements, the claim with evidence masks, and a latency table with measured margin.

### Lab 2 — Independent: Inject a stuck task and prove the safe stop

**Goal.** Prove that a stuck task is detected, detection is bounded by the FTTI, and the watchdog cannot be kicked by the stuck task's absence.

1. Add a fault-injection hook that stops marking a chosen task. Use one identifier inside the required mask and one outside it; verify that the unmonitored task cannot affect the ladder.
2. Run with a 1 ms window. At 100 ms, stop marking task 2. Observe `Degraded` after the first missing report and `SafeStop` after the second. Record the time from injection to supply removal.
3. Confirm with `confirm_safe_state` before the next window. Verify `SafeStop`, no kick, and no `safe_state_unconfirmed` fault. Repeat without confirmation and verify `Fault`.
4. Remove the progress gate from a copy of `evaluate_window` and rerun. The test must fail where the stalled task should remove the supply. Record the output as evidence that the gate is load-bearing.
5. Inspect the log: newest record `safe_state_unconfirmed`, older `task_stalled` still present, bitmap sticky until reset.

**Deliverable.** A latency table for the injected stall, the state trace, the mutated-gate failure output, and the fault-log dump.

### Lab 3 — Challenge: Vote three ADC channels and price the common cause

**Goal.** Design a three-channel plausibility vote for an ADC, calibrate the tolerance, and decide whether the vote is worth its common-cause risk.

1. Model three channels with a tolerance of 2 counts under common input and independent noise. Verify `agreed` when all three are within tolerance, `majority` when one is stuck high, and `no_majority` when two disagree.
2. Inject a common-mode offset of 50 counts on all three. Verify that the voter does not detect it, because all three agree. Explain why this is the beta-factor residual.
3. Compute the PFH of the voted channel for a channel rate of \(1 \times 10^{-6}\) per hour, coverage 0.90, and beta 0.02. Compare it with Derivation 1 and state the SIL band.
4. Implement a retained log across a simulated reset: copy the last record to a reserved array before reset and restore it on boot. Verify that the record survives and the bitmap does not, because the bitmap is a live diagnostic and the log is historical evidence.
5. Argue whether the vote is worth the extra voter for a SIL 2 function. Does the answer change if beta is 0.10? Use the formulas, not intuition.

**Deliverable.** The voter trace, the common-mode result, the PFH and SIL calculation, the retained-log test, and a one-page recommendation with beta sensitivity.

### Common Pitfalls

::: {.pitfall title="Pitfall: volatile is not synchronization"}
Adding `volatile` tells the compiler that the object can change, so it must reload. It does not make a 64-bit load atomic, and it does not order the load with respect to other memory operations. On a Cortex-M a 64-bit `volatile` load is still two 32-bit loads, so a writer between them produces a tear. The fix is an atomic with acquire semantics, a sequence lock, or a critical section. The test fails when the sequence check is removed, which proves that `volatile` alone would not pass.
:::

::: {.pitfall title="Pitfall: the watchdog is kicked by the monitor itself"}
A monitor that kicks the watchdog at the end of its own loop measures its own liveness, not the plant's. The Therac-25 software had no independent monitor; the modern version has one, but its progress is the only thing the watchdog observes. The fix is a progress bitmap owned by the supervisor: every task reports in the current window, and the kick is conditional on the complete mask. The bitmap is written by tasks, not the monitor. The stalled-task test fails if the gate is removed.
:::

::: {.pitfall title="Pitfall: a safety claim satisfied by a tool score"}
A static-analysis report of "zero violations" is not a safety argument. The analysis checks the code that exists; it does not know which assumption is unsupported, which fault is undetected, or which safe state is undefined. `SafetyClaim` refuses satisfaction until every assumption has covering evidence, and adding an assumption invalidates the claim. Evidence must name the test or analysis that demonstrates the claim; a score is not evidence because it cannot be falsified by a counterexample.
:::

::: {.pitfall title="Pitfall: the safe state is assumed to be off"}
Removing energy is not always safe. A brake that drops when the coil is de-energized can fail to stop a load; a valve that fails open can feed a process; a gate that falls can injure an operator. The safe state must be defined per actuator, with energy source, failure mode, and settle time. The supervisor's `SafeStop` is a state in the ladder, not a guarantee that the plant is safe; the guarantee comes from actuator design and hazard analysis. The FTTI budget must include actuator response and settle time, and the claim must name evidence for both.
:::

### Chapter Summary

Functional safety is the residual risk left after every credible fault has a detection mechanism and a safe response. The invariant: a safety function may proceed only on evidence it can name, and it must fail closed when evidence is missing. `SafetyClaim` makes the argument falsifiable by requiring coverage; `SafetySupervisor` makes the response bounded by the ladder, progress-gated watchdog, sticky bitmap, and bounded log; `PlausibilityVoter` tolerates one liar while exposing the common-cause residual; `MonitorCell` makes the shared word complete-or-refused.

The numbers are the budget. A channel with \(\lambda = 10^{-6}\) per hour and coverage 0.90 has a PFH of about \(1.008 \times 10^{-7}\) per hour, inside SIL 2. SIL 3 needs 0.99 coverage, SIL 4 needs 0.999. Two windows at 1 ms, a 25 microsecond supervisor, a 4 ms actuator, and 1.5 ms settle fit a 10 ms FTTI with 2.475 ms margin; a 4 ms period does not. A 2oo3 vote beats one channel for missions under 79 years but has lower MTTF because of the tail.

The test is the executable form of the invariant. It fails when the sequence check, the progress gate, or the evidence coverage is removed. Those mutations prove that the mechanisms are load-bearing. The residual risks are voter common cause, the channel proof-test interval, the monitor's own failure rate, and sequence-counter wrap on the host model. Each is stated in the claim rather than hidden in a comment.

### Exercises

#### Exercise 1 — PFH and diagnostic coverage

A channel has a dangerous failure rate of \(2 \times 10^{-6}\) per hour, coverage 0.95, mean time to repair 4 hours, and proof-test interval 8760 hours. Compute the detected and undetected rates, the PFH, and the SIL band. Compute the coverage needed for a SIL 3 target of \(1 \times 10^{-8}\) per hour, and state whether the channel meets it.

#### Exercise 2 — Voter reliability and mission time

Three channels have a failure rate of \(5 \times 10^{-7}\) per hour. Derive the reliability of a 2oo3 vote, find the mission time where the vote stops being more reliable than a single channel, and compute the MTTF. Explain why the MTTF is lower than the single-channel MTTF.

#### Exercise 3 — Latency budget

A supervisor runs every 2 ms with a worst-case execution time of 40 microseconds. Actuator response is 6 ms and plant settle time is 2 ms. Compute detection, decision, reaction, and total latency, and compare with a 15 ms FTTI. Find the largest legal period, and explain what happens to the margin if the actuator response doubles.

#### Exercise 4 — Bitmap and fault-log decode

A supervisor with `MaxTasks = 8` and `FaultCapacity = 4` has reported five faults, oldest first: `(task_stalled, task=2, detail=0b100)`, `(channel_disagreement, invalid, 3)`, `(safe_state_unconfirmed, invalid, 0)`, `(task_stalled, task=3, detail=0b1000)`, `(monitor_stale, invalid, 0)`. The bitmap is `0b1'0010'1100`. Identify the faulted codes, the four retained records and their order, the first missing task in mask `0b1001`, and the ring index where the next report stores. Explain why the count is 4 and not 5.

#### Exercise 5 — C++20 design and debugging

The monitor test fails intermittently on an optimized build: `read` returns `true` with a value that mixes the old high half and the new low half. The code has the sequence check, but the writer's guard destructor bumps the sequence to even unconditionally, even when only the low half was stored. Write the minimal patch to the guard and the reader's fence. Then write the test that fails before the patch and passes after it, using only the public API and `CHECK(...)`.

### Connections

This chapter is the safety vocabulary for Volume II. It builds on Chapter 6, which derives the watchdog as a liveness contract and owns the progress-bitmap idea; Chapter 7, which derives the context switch and critical-section cost; Chapter 8, which derives the response-time bound that the FTTI consumes; and Chapter 9, which derives the zero-copy publication protocols that the monitor cell specializes. The transition table and fault log are the safety counterparts of the scheduler tables in Chapters 7 and 8.

It feeds Volume III. Chapter 11 applies the timing budget to CAN bit timing, where sample point and oscillator tolerance are the bus safety margins. Chapter 12 applies it to CAN FD and the M_CAN controller, where frame length changes worst-case latency. Chapter 13 applies fault confinement to a gatekeeper that isolates a faulty node. Chapter 17 applies claim and evidence to a secure bootloader, where the safe state is a verified image rather than a de-energized actuator.

Appendix A holds the Cortex-M register maps used by the critical section and watchdog. Appendix B holds the STM32 FDCAN register maps that Volume III builds on. Appendix C holds the worked solutions to the five exercises. Chapter 11 is next; read it with the FTTI budget in mind, because a CAN bit time is a safety budget in miniature.