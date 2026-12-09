### Chapter 10 — Functional Safety & MISRA

The five exercises are worked in the order they appear in the chapter. Each
solution states the computation, the result, and the engineering consequence.
The chapter's notation is used throughout: \(\lambda\) is a dangerous failure
rate per hour, \(\mathrm{DC}\) is diagnostic coverage, \(\mathrm{MTTR}\) is the
mean time to repair, \(T_p\) is the proof-test interval, \(T_s\) is the
supervisor period, \(C_s\) is the supervisor's worst-case execution time, and
\(t_a\), \(t_s\) are the actuator response and plant settle times.

#### Exercise 1 — PFH and diagnostic coverage

The channel has \(\lambda = 2 \times 10^{-6}\) per hour and
\(\mathrm{DC} = 0.95\). The detected and undetected rates are

$$
\lambda_D = \lambda \cdot \mathrm{DC}
= 2 \times 10^{-6} \cdot 0.95
= 1.9 \times 10^{-6}\ \text{per hour},
$$

$$
\lambda_U = \lambda \cdot (1 - \mathrm{DC})
= 2 \times 10^{-6} \cdot 0.05
= 1.0 \times 10^{-7}\ \text{per hour}.
$$

An undetected dangerous failure stays latent until the proof test, so it
contributes its full rate. A detected failure is repaired, and its contribution
is the detected rate multiplied by the repair time over the proof-test
interval. With \(\mathrm{MTTR} = 4\) hours and \(T_p = 8760\) hours:

$$
\mathrm{PFH}_{1oo1}
= \lambda_U + \frac{\lambda_D \cdot \mathrm{MTTR}}{T_p}
= 1.0 \times 10^{-7}
+ \frac{1.9 \times 10^{-6} \cdot 4}{8760}.
$$

The repair term is

$$
\frac{1.9 \times 10^{-6} \cdot 4}{8760}
= \frac{7.6 \times 10^{-6}}{8760}
= 8.6758 \times 10^{-10}\ \text{per hour},
$$

so

$$
\mathrm{PFH}_{1oo1}
= 1.0 \times 10^{-7} + 8.6758 \times 10^{-10}
= 1.0087 \times 10^{-7}\ \text{per hour}.
$$

This is inside the SIL 2 band, which runs from \(10^{-7}\) to \(10^{-6}\) per
hour. It is close to the lower edge of the band, which means the undetected
rate dominates and the repair term is almost irrelevant.

For a SIL 3 target of \(1 \times 10^{-8}\) per hour, the required coverage is

$$
\mathrm{DC} \ge 1 - \frac{\mathrm{PFH}_{\mathrm{target}}}{\lambda}
= 1 - \frac{1 \times 10^{-8}}{2 \times 10^{-6}}
= 1 - 0.005
= 0.995.
$$

The channel has \(0.95\), so it fails the SIL 3 target. The undetected rate is
\(1.0 \times 10^{-7}\) per hour, ten times the target. There are two ways to
close the gap: raise the coverage from \(0.95\) to \(0.995\), or reduce the
channel failure rate to

$$
\lambda \le \frac{\mathrm{PFH}_{\mathrm{target}}}{1 - \mathrm{DC}}
= \frac{1 \times 10^{-8}}{0.05}
= 2.0 \times 10^{-7}\ \text{per hour},
$$

which is one tenth of the present rate. The first option is a better diagnostic;
the second option is a better channel. A claim that says "the channel is SIL 3"
without naming which option was taken is not falsifiable.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(\lambda\) | \(2 \times 10^{-6}\) | per hour |
| \(\mathrm{DC}\) | 0.95 | dimensionless |
| \(\lambda_D\) | \(1.9 \times 10^{-6}\) | per hour |
| \(\lambda_U\) | \(1.0 \times 10^{-7}\) | per hour |
| \(\mathrm{PFH}_{1oo1}\) | \(1.0087 \times 10^{-7}\) | per hour |
| SIL band | SIL 2 | band |
| SIL 3 required coverage | 0.995 | dimensionless |

#### Exercise 2 — Voter reliability and mission time

Let one channel have reliability \(R(t) = e^{-\lambda t}\) with
\(\lambda = 5 \times 10^{-7}\) per hour. A 2oo3 voter works when at least two of
three channels work, so

$$
R_{2oo3}(t) = 3R(t)^2 - 2R(t)^3.
$$

The difference from a single channel is

$$
R_{2oo3}(t) - R(t)
= 3R^2 - 2R^3 - R
= -R(2R^2 - 3R + 1)
= R(1 - R)(2R - 1).
$$

The product is positive exactly when \(R > 0.5\). The crossover is therefore

$$
R(t) = e^{-\lambda t} = \frac{1}{2}
\quad\Longrightarrow\quad
t = \frac{\ln 2}{\lambda}
= \frac{0.693147}{5 \times 10^{-7}}
= 1.3863 \times 10^{6}\ \text{hours}.
$$

In years, with 8760 hours per year, the crossover is

$$
t = \frac{1.3863 \times 10^{6}}{8760}
= 158.3\ \text{years}.
$$

For missions shorter than that, the vote is more reliable than a single
channel. For longer missions the vote is less reliable, because the vote needs
two channels alive while a single channel needs only itself.

The mean time to failure of the vote is the integral of its reliability:

$$
\mathrm{MTTF}_{2oo3}
= \int_0^\infty \left(3e^{-2\lambda t} - 2e^{-3\lambda t}\right) dt
= \frac{3}{2\lambda} - \frac{2}{3\lambda}
= \frac{9 - 4}{6\lambda}
= \frac{5}{6\lambda}.
$$

With \(\lambda = 5 \times 10^{-7}\) per hour:

$$
\mathrm{MTTF}_{2oo3}
= \frac{5}{6 \cdot 5 \times 10^{-7}}
= \frac{5}{3 \times 10^{-6}}
= 1.6667 \times 10^{6}\ \text{hours}.
$$

A single channel has

$$
\mathrm{MTTF}_{1oo1} = \frac{1}{\lambda}
= 2.0 \times 10^{6}\ \text{hours}.
$$

The vote's MTTF is lower even though the vote is more reliable for short
missions. The reason is the tail of the distribution: when two channels have
failed, the vote fails even if the third channel is still alive, while a single
channel fails only when it fails. The integral weights the whole mission space,
including that tail. This is why a 2oo3 architecture is chosen for its
behaviour inside the mission and for its ability to tolerate one lying channel,
not because it maximizes MTTF. If the mission is shorter than 158 years, and a
safety mission usually is, the vote wins on the measure that matters.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(\lambda\) | \(5 \times 10^{-7}\) | per hour |
| Crossover \(t\) | \(1.3863 \times 10^{6}\) | hour |
| Crossover in years | 158.3 | year |
| \(\mathrm{MTTF}_{2oo3}\) | \(1.6667 \times 10^{6}\) | hour |
| \(\mathrm{MTTF}_{1oo1}\) | \(2.0 \times 10^{6}\) | hour |

#### Exercise 3 — Latency budget

The supervisor period is \(T_s = 2\) ms, the worst-case execution time is
\(C_s = 40\,\mu s = 0.04\) ms, the actuator response is \(t_a = 6\) ms, and the
plant settle time is \(t_s = 2\) ms. Detection needs two windows because the
first missing report degrades the function and the second removes the actuator
supply:

$$
t_{\mathrm{det}} = 2T_s = 2 \cdot 2 = 4\ \text{ms}.
$$

The decision time is the supervisor's worst case:

$$
t_{\mathrm{dec}} = C_s = 0.04\ \text{ms}.
$$

The reaction time is actuation plus settling:

$$
t_{\mathrm{react}} = t_a + t_s = 6 + 2 = 8\ \text{ms}.
$$

The total latency is

$$
t_{\mathrm{lat}} = t_{\mathrm{det}} + t_{\mathrm{dec}} + t_{\mathrm{react}}
= 4 + 0.04 + 8 = 12.04\ \text{ms}.
$$

Against a 15 ms fault-tolerant time interval the margin is

$$
t_{\mathrm{margin}} = 15 - 12.04 = 2.96\ \text{ms},
$$

or

$$
\frac{2.96}{15} = 0.1973 = 19.73\ \text{percent}.
$$

The largest legal period for the same interval is found by rearranging the
budget:

$$
T_s \le \frac{t_{\mathrm{FTTI}} - C_s - t_a - t_s}{2}
= \frac{15 - 0.04 - 6 - 2}{2}
= \frac{6.96}{2}
= 3.48\ \text{ms}.
$$

The design uses 2 ms, so it has room. If the actuator response doubles to
12 ms, the total becomes

$$
t_{\mathrm{lat}} = 4 + 0.04 + 12 + 2 = 18.04\ \text{ms},
$$

which is 3.04 ms over the 15 ms budget. The largest legal period becomes

$$
T_s \le \frac{15 - 0.04 - 12 - 2}{2}
= \frac{0.96}{2}
= 0.48\ \text{ms}.
$$

The lesson is that the sampling period cannot be chosen before the actuator is
chosen. A period that looks comfortable with a 6 ms actuator is illegal with a
12 ms actuator, even though the supervisor code did not change. The budget is a
property of the whole loop, and the FTTI must be compared with the sum, not with
each term separately.

| Quantity | Value | Unit |
| :------- | :---- | :--- |
| \(T_s\) | 2 | millisecond |
| \(C_s\) | 0.04 | millisecond |
| \(t_a\) | 6 | millisecond |
| \(t_s\) | 2 | millisecond |
| \(t_{\mathrm{det}}\) | 4 | millisecond |
| \(t_{\mathrm{dec}}\) | 0.04 | millisecond |
| \(t_{\mathrm{react}}\) | 8 | millisecond |
| \(t_{\mathrm{lat}}\) | 12.04 | millisecond |
| Margin in 15 ms FTTI | 2.96 | millisecond |
| Largest legal \(T_s\) | 3.48 | millisecond |
| Largest legal \(T_s\), doubled actuator | 0.48 | millisecond |

#### Exercise 4 — Bitmap and fault-log decode

The supervisor has `MaxTasks = 8` and `FaultCapacity = 4`, and five faults have
been reported oldest first:

1. `task_stalled`, task 2, detail `0b100`
2. `channel_disagreement`, invalid task, detail 3
3. `safe_state_unconfirmed`, invalid task, detail 0
4. `task_stalled`, task 3, detail `0b1000`
5. `monitor_stale`, invalid task, detail 0

The ring buffer has four slots. The first four reports fill slots 0, 1, 2, and
3, and the fifth report overwrites slot 0, which held the oldest record. After
the fifth report the write head is at slot 1:

$$
\operatorname{head} = 5 \operatorname{mod} 4 = 1.
$$

The retained records are reports 2 through 5. The `fault(index, out)` accessor
computes the oldest retained slot as

$$
\operatorname{start}
= (\operatorname{head} + \mathrm{FaultCapacity} - \operatorname{count})
  \operatorname{mod} \mathrm{FaultCapacity}
= (1 + 4 - 4) \operatorname{mod} 4
= 1.
$$

The logical order is therefore:

| Logical index | Ring slot | Record | Code | Task | Detail |
| :------------ | :-------- | :----- | :--- | :--- | :----- |
| 0 (oldest) | 1 | report 2 | `channel_disagreement` | invalid | 3 |
| 1 | 2 | report 3 | `safe_state_unconfirmed` | invalid | 0 |
| 2 | 3 | report 4 | `task_stalled` | 3 | `0b1000` |
| 3 (newest) | 0 | report 5 | `monitor_stale` | invalid | 0 |

The first report, `task_stalled` for task 2, is gone from the log but its code
is still in the bitmap. The bitmap is sticky: it is the live diagnostic, and it
is cleared only by `reset()`. The four retained records contain one
`task_stalled` entry, but the bitmap records that the code occurred at least
once.

The bitmap is the OR of the fault bits of all five reports. With
`task_stalled = 2`, `channel_disagreement = 3`, `safe_state_unconfirmed = 5`,
and `monitor_stale = 8`:

$$
0b1'0010'1100
= 2^{8} + 2^{5} + 2^{3} + 2^{2}
= 256 + 32 + 8 + 4
= 300
= 0x12C.
$$

Bit 0 is reserved for `none`, so the pattern `0b1'0010'1100` has bit 8 set for
`monitor_stale`, bit 5 for `safe_state_unconfirmed`, bit 3 for
`channel_disagreement`, and bit 2 for `task_stalled`. Bits 1 and 0 are zero, so
`self_test` and `none` are clear.

The first missing task in the mask `0b1001` is found by scanning from task 0
upward. The mask has bit 0 set (task 0) and bit 3 set (task 3). The scan stops
at the first set bit:

$$
\operatorname{first\_missing}(0b1001) = 0.
$$

The answer is task 0, not task 3. The function returns the lowest missing task
identifier, because the log and the ladder need one canonical detail value.

The next report is written at the current head, which is ring slot 1. That
overwrites the retained `channel_disagreement` record, which is the oldest
retained record. The count stays at 4, not 5, because `log_count_` saturates at
`FaultCapacity`:

$$
\operatorname{count} = \min(5, 4) = 4.
$$

The log is a bounded record of the most recent faults, not a full history. The
sticky bitmap is what preserves the fact that a fault code occurred, and the
ring buffer is what preserves the most recent detail for diagnosis. A design
that needs the full history must copy the records out before they are
overwritten, or use a larger capacity with a larger RAM budget.

#### Exercise 5 — C++20 design and debugging

The buggy guard destructor bumps the sequence to an even value
unconditionally. The constructor still marks the write in progress by storing
an odd sequence, so a complete writer is published correctly. The defect is the
guard that stores only the low half: the destructor publishes an even sequence
even though the high half is old. A reader then sees an even sequence before
and after the data, both sequence reads are equal, and the read succeeds with a
new low half and an old high half. That is the tear.

The buggy destructor is

```cpp
~WriteGuard() noexcept {
  const u32 sequence =
      cell_->sequence_.load(std::memory_order_relaxed);
  cell_->sequence_.store(sequence + 1u, std::memory_order_release);
}
```

The minimal patch is to publish the even sequence only when both halves were
stored:

```cpp
~WriteGuard() noexcept {
  if (low_done_ && high_done_) {
    const u32 sequence =
        cell_->sequence_.load(std::memory_order_relaxed);
    cell_->sequence_.store(sequence + 1u, std::memory_order_release);
  }
}
```

With the patch, a guard that stored only the low half leaves the sequence odd.
The next reader sees an odd sequence, retries, and fails closed. The next
complete writer sees the odd sequence in its constructor, moves it to the next
even boundary, stores the odd sequence again, publishes both halves, and
publishes the even sequence. The sequence counter is the publication protocol,
and an incomplete publication is a detected fault, not a stale value.

The reader must not reorder the second sequence load before the data loads.
The fence after the data loads is what makes the two sequence samples observe
the same publication state:

```cpp
[[nodiscard]] bool read(u64& value) const noexcept {
  for (u32 attempt = 0u; attempt < kMaxRetries; ++attempt) {
    const u32 before = sequence_.load(std::memory_order_acquire);
    if ((before & 1u) != 0u) {
      continue;
    }
    const u32 low = low_.load(std::memory_order_relaxed);
    const u32 high = high_.load(std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_acquire);
    const u32 after = sequence_.load(std::memory_order_relaxed);
    if (before == after) {
      value = (static_cast<u64>(high) << 32u)
              | static_cast<u64>(low);
      return true;
    }
  }
  return false;
}
```

The test that fails before the patch and passes after it uses a low-only guard.
The first complete publication establishes a full value. The low-only guard
then publishes a new low half and leaves the high half old. The buggy
destructor publishes an even sequence, so the reader accepts the mixed value
and returns `true`. The patched destructor leaves the sequence odd, so the
reader refuses the value, retries the bounded number of times, and returns
`false` with the output untouched. A complete publication afterwards recovers.

```cpp
TEST(MonitorCell, LowOnlyWriteFailsClosed) {
  MonitorCell cell{};
  cell.publish(0x0000'0001'0000'0002ull);
  u64 value = 0u;
  CHECK(cell.read(value));
  CHECK(value == 0x0000'0001'0000'0002ull);
  {
    MonitorCell::WriteGuard guard = cell.begin_write();
    guard.store_low(0x0000'0003u);
  }
  CHECK(!cell.read(value));
  CHECK(value == 0x0000'0001'0000'0002ull);
  cell.publish(0x0000'0004'0000'0005ull);
  CHECK(cell.read(value));
  CHECK(value == 0x0000'0004'0000'0005ull);
}
```

The mirrored test for a high-only guard is the same shape, with
`store_high(0x0000'0006u)`. In the buggy version the reader accepts
`0x0000'0006'0000'0002`; in the patched version it fails closed and the output
keeps the previous complete value.

The test is a mutation detector. Restore the unconditional destructor and the
low-only test fails on the `CHECK(!cell.read(value))` line, because the reader
returns `true` with the mixed value. Remove the acquire fence and the test can
fail intermittently under optimization, because the second sequence load can
move before the data loads. Remove the second sequence check and the reader
accepts the odd sequence. Each mutation has a distinct failure signature, which
is what makes the test evidence rather than a demonstration of the happy path.