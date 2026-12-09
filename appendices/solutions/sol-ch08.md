### Chapter 8 — Scheduling, WCET, RTA

#### Exercise 1 — The four-task table

The utilisation is the sum of the four ratios:

$$
U = \frac{100}{1000} + \frac{200}{2000} + \frac{300}{4000} + \frac{100}{5000}
= 0.1 + 0.1 + 0.075 + 0.02 = 0.295.
$$

The four-task Liu–Layland bound is

$$
4\left(2^{1/4}-1\right) = 4\left(1.189207 - 1\right) = 0.7568.
$$

The number \(0.295\) is below the bound, but the bound does not apply to this
set: task \(D\) has \(D_D = 1500\) µs and \(T_D = 5000\) µs, and the theorem
assumes \(D_i = T_i\). The subset \(\{A, B, C\}\) has \(U = 0.275\), below the
three-task bound of 0.7798, so that subset is guaranteed schedulable under
rate-monotonic order. Task \(D\) needs the exact recurrence.

Rate-monotonic order is \(A\) (1000), \(B\) (2000), \(C\) (4000), \(D\) (5000).
The evaluations are:

| Task | \(R^{(0)}\) | \(R^{(1)}\) | \(R^{(2)}\) | \(R^{(3)}\) | \(D_i\) | Verdict |
|:--|--:|--:|--:|--:|--:|:--|
| \(A\) | 100 | — | — | — | 1000 | met |
| \(B\) | 200 | 300 | 300 | — | 2000 | met |
| \(C\) | 300 | 600 | 600 | — | 4000 | met |
| \(D\) | 100 | 700 | 700 | — | 1500 | met |

The first iteration for \(D\) is
\(100 + 100 + 200 + 300 = 700\), counting one release of each higher-priority
task. The second iteration repeats 700, because none of the three periods
divides into a window shorter than itself. The set is schedulable, and the
tightest task is \(D\) with 800 µs of slack.

The largest blocking term on \(B\) is found by the piecewise method of Section
2. Task \(B\) has \(C = 200\), \(T_{hp} = 1000\), \(C_{hp} = 100\), and
\(D = 2000\):

| Least-fixed-point regime | \(k\) | Fixed point \(R\) | Regime condition | Feasible |
|:--|--:|:--|:--|:--|
| \(R \le T_{hp}\) | 1 | \(300 + B\) | \(B \le 700\) | yes |
| \(T_{hp} < R \le 2T_{hp}\) | 2 | \(400 + B\) | \(700 < B \le 1600\) | yes, up to 1600 |
| — | \(\ge 3\) | \(> 2000\) | \(B > 1600\) | no |

The largest consistent value is \(B = 1600\) µs. At that value the base is
1800, the first evaluation is \(2000\), and the second repeats 2000, so
\(R_B = D_B\) exactly. At \(B = 1601\) the first evaluation is 2001 and the
task misses on the first iteration. The answer is a boundary of the
recurrence, not a rounded safety factor.

#### Exercise 2 — The counter that lies

Two mechanisms produce a sample near \(2^{32}\) cycles.

The first is a genuine long window. If interrupts are enabled and the task is
blocked, or if the harness measures a response window instead of the task
body, the counter difference really is close to \(2^{32}\). The sample is a
valid count but not a \(C_i\): it contains the blocking or the interference
that the recurrence adds separately. Inserting it as \(C_i\) double-counts.

The second is aliasing. The subtraction returns
\((E - S) \operatorname{mod} 2^{32}\), so a true interval of
\(2^{32} + \delta\) cycles reports \(\delta\). A sample near \(2^{32}\) is
therefore consistent with a true interval of \(2 \times 2^{32} - 296\) cycles,
which is 50.5 s, as well as with a true interval of \(2^{32} - 296\). The
harness cannot distinguish them from the counter alone.

The wrap time at 170 MHz is

$$
t_{\text{wrap}} = \frac{2^{32}}{170 \times 10^{6}}
= 25.2645\ \text{s}.
$$

The largest interval that can be measured unambiguously is strictly less than
\(2^{32}\) cycles, that is 25.2645 s; a single wrap is handled by the unsigned
subtraction, and a second wrap is not. One cycle is
\(1/170\times10^{6} = 5.8824\) ns.

The bring-up sequence distinguishes the three failure modes:

1. Set `DEMCR.TRCENA` (bit 24) and read `DEMCR` back.
2. Set `DWT_CTRL.CYCCNTENA` (bit 0).
3. Read `DWT_CYCCNT`, spin a bounded volatile loop, and read it again. Require
   the difference to be greater than zero and smaller than the loop's upper
   bound.
4. If the difference is zero, read `DWT_LAR`. A locked value means a debug
   probe owns the DWT; the lock is released only with the key `0xC5ACCE55`, and
   only when the probe permits it. If the register is not locked, check that the
   debug clock is enabled and that the core is not in a sleep mode that gates
   the counter.
5. Reject zero samples in the profiler, and reject samples longer than the
   measured task's period in the analysis: a \(C_i\) larger than \(T_i\) means
   the sample is not a task body.

The check is a second read, not a read-back of the enable bit. The enable bit
reads as written even when the counter is frozen.

#### Exercise 3 — Two blocking bounds, one API

The table is a fixed-capacity array of critical sections, each naming the
owner, the mutex ceiling, and the measured length:

```cpp
struct CriticalSection {
  TaskId owner;
  Priority ceiling;      // most urgent user of that mutex
  u32 length_cycles;
};

template <usize Capacity>
class BlockingTable {
 public:
  Expected<void, BlockingError> add(const CriticalSection& section) noexcept;

  // Sum over lower-priority tasks sharing a mutex with the subject.
  Expected<u32, BlockingError> inheritance_bound(TaskId subject,
                                                 Priority base) const noexcept;

  // Maximum over lower-priority users whose ceiling is at least as urgent.
  Expected<u32, BlockingError> ceiling_bound(TaskId subject,
                                              Priority base) const noexcept;
};
```

The validation at `add` is the part that makes the table an argument rather
than a list. Each mutex has one ceiling, and that ceiling must equal the most
urgent base priority of its declared users; a section whose `ceiling` is more
urgent than its owner's base priority is a table error, because the owner could
never run at a priority more urgent than its own without inheritance. A section
of zero length is rejected, and the capacity is a template argument, so the
table never allocates.

The inheritance bound sums the longest section of every lower-priority task
that shares at least one mutex with the subject. The reason is that each such
task can block the subject once per shared mutex, and a task that shares two
mutexes can block twice; the sum is therefore the worst case over the set, not
a pessimism about one task. The ceiling bound takes the maximum over the same
tasks, filtered by the ceiling: the holder runs at the ceiling, so it cannot be
preempted by any declared user, and the subject can be blocked by at most one
section. The two bounds differ by a sum versus a maximum, which is the whole
safety argument of the protocol.

Both functions saturate at \(2^{32}-1\) and return the saturated value with a
flag, rather than wrapping. The subject's base priority is passed in, because
the table does not store the task set and the ceiling comparison is a property
of the caller's intended order.

#### Exercise 4 — The field failure in the table

The three modelling errors are:

1. **Mean WCET.** The logger's 1.1 ms mean replaces its 3 ms maximum. The long
   flash write is rare, so it barely moves the mean and completely determines
   the response.
2. **Zero blocking.** The 1.7 ms critical section is absent from \(B_i\), so
   telemetry is analysed as if the bus were private.
3. **Utilisation used as the proof.** The set is above the three-task bound of
   0.7798, so the utilisation table says nothing; the passing column is a
   necessary condition misread as a sufficient one.

The rate-monotonic order is *not* an error here, because every deadline equals
its period. It would be an error only if a deadline were shorter, in which case
rate-monotonic order could fail while another order passes.

Only the blocking term changes the verdict on its own. With the maximum WCET
and \(B = 0\), the responses are 100 µs, 300 µs, and 3,800 µs, all within their
deadlines. With \(B = 1.7\) ms, telemetry's first evaluation is 2.1 ms against
a 2 ms deadline and the set fails. The mean WCET alone, with \(B = 0\), still
passes; the utilisation argument alone never produced a miss verdict at all.

Fix the errors in this order: first measure the maximum WCET, so the table
describes the real task; then measure the longest critical section and insert
\(B_i\), which flips the verdict; then replace the utilisation argument with
the exact recurrence, so the report names telemetry as the first failing task
and records the iteration count. Each intermediate table is conservative: the
mean table understates the truth, the maximum table with \(B = 0\) is still an
under-approximation of the response, and the final table is the only one that
can prove a miss.

#### Exercise 5 — The chain

Under basic priority inheritance, \(H\) blocks on the mutex held by \(L_1\)
for 40 µs, and \(L_1\) is blocked on the mutex held by \(L_2\) for 30 µs. The
chain contributes both sections:

$$
B_H^{\text{inherit}} = 40 + 30 = 70\ \mu\text{s}.
$$

With \(C_H = 100\) µs and no higher-priority tasks, the response is

$$
R_H^{\text{inherit}} = 100 + 70 = 170\ \mu\text{s},
$$

which still meets the 1 ms deadline, so the chain costs margin rather than the
verdict in this example.

Under the full ceiling protocol, the mutex held by \(L_1\) has ceiling
\(P_H = 1\), because \(H\) is a user, and the mutex held by \(L_2\) has ceiling
\(P_{L_1} = 2\), because \(L_1\) is a user. The admission rule refuses a lock
when the caller's priority is not more urgent than the ceiling of a resource
held by another task. \(L_1\) at priority 2 cannot acquire the first mutex while
\(L_2\) holds the second, whose ceiling is 2: the request is refused before
\(L_1\) takes ownership. \(H\) therefore finds the first mutex free, or waits
only for a section that \(L_1\) already owns:

$$
B_H^{\text{ceiling}} = 40\ \mu\text{s}, \qquad
R_H^{\text{ceiling}} = 100 + 40 = 140\ \mu\text{s}.
$$

The difference is exactly the 30 µs section that the admission rule removes.
Note the scope of the header: `PriorityCeilingMutex<Ceiling>` implements the
single-mutex boost, which bounds one mutex at a time. A task that already owns
one mutex can still block on a second, so the chained bound of 70 µs is the
correct one unless the admission rule is added on top. The two-mutex example is
the reason the rule exists; the single-mutex type is the primitive on which it
is built.