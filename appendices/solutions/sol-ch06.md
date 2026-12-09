### Chapter 6 — Bare-Metal Patterns & Watchdogs

#### Exercise 1 — Superloop service interval and starvation

The four jobs run in the stated priority order. The pass duration is the sum of
execution times and dispatch overhead:

$$
T_{\text{loop}} = \sum_{i=1}^{4}\left(C_i + O_i\right)
= (40 + 120 + 300 + 80) + 4 \cdot 20
= 620\ \mu s.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{loop}}\) | duration of one complete pass | µs |
| \(C_i\) | worst-case execution time of job \(i\) | µs |
| \(O_i\) | dispatch and bookkeeping overhead per job | µs |
| \(4\) | number of jobs in the pass | job |

Utilization is the fraction of the pass spent executing:

$$
U = \frac{\sum_{i=1}^{4} C_i}{T_{\text{loop}}}
= \frac{540}{620} = 0.871.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U\) | loop utilization | dimensionless |
| \(\sum C_i\) | total execution time per pass | µs |
| \(T_{\text{loop}}\) | pass duration | µs |

The response time of job \(i\) is the cumulative cost of every job at or above
its priority:

$$
R_i = \sum_{j=1}^{i}\left(C_j + O_j\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(R_i\) | response time of job \(i\) from the start of the pass | µs |
| \(C_j, O_j\) | execution time and overhead of job \(j\) | µs |
| \(i\) | priority position, 1 is highest | position |

The pass leaves 380 µs against the 1 ms deadline:

| Job | \(C_i\) (µs) | \(R_i\) (µs) | Slack \(1000 - R_i\) (µs) | Verdict at 1 ms |
| :-- | ----------: | -----------: | --------------------------: | :-------------- |
| J1 | 40 | 60 | 940 | meets |
| J2 | 120 | 200 | 800 | meets |
| J3 | 300 | 520 | 480 | meets |
| J4 | 80 | 620 | 380 | meets |

The last job's service interval is the pass duration, 620 µs, and the smallest
slack is 380 µs. Now the 120 µs job becomes a blocking `Comms` handler with
\(C_{\text{comm}} = 5\ \text{ms}\):

$$
T_{\text{loop}}' = T_{\text{loop}} - 120 + 5000
= 620 - 120 + 5000 = 5500\ \mu s.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{loop}}'\) | pass duration with the blocking handler | µs |
| \(120\) | original execution time of the 120 µs job | µs |
| \(5000\) | blocking execution time \(C_{\text{comm}}\) | µs |

The utilization rises to

$$
U' = \frac{40 + 5000 + 300 + 80}{5500} = \frac{5420}{5500} = 0.985,
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(U'\) | utilization with the blocking handler | dimensionless |
| \(5420\) | execution time per pass with \(C_{\text{comm}}\) | µs |
| \(5500\) | pass duration with \(C_{\text{comm}}\) | µs |

and every response time exceeds the 1 ms deadline:

| Job | \(R_i'\) (µs) | \(R_i' - 1000\) (µs) | Verdict at 1 ms |
| :-- | ------------: | -------------------: | :-------------- |
| J1 | 60 | \(-940\) | meets |
| J2 (`Comms`) | 5080 | 4080 | misses |
| J3 | 5400 | 4400 | misses |
| J4 | 5500 | 4500 | misses |

The highest-priority job still meets; the blocking job and every job below it
miss. A finite 5 ms wait is already a deadline failure for three jobs, and the
loop utilization of 98.5 percent leaves no room for jitter. If the wait is
replaced by an infinite loop,

$$
C_{\text{comm}} \to \infty
\quad\Longrightarrow\quad
T_{\text{service},i} \to \infty \ \text{for every } i \ge 2,
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(C_{\text{comm}}\) | execution time of the blocking handler | µs |
| \(T_{\text{service},i}\) | interval between successive starts of job \(i\) | µs |
| \(i \ge 2\) | jobs at or below the blocking job in priority | position |

so the service interval is no longer a number. J3 and J4 never receive the CPU,
the only watchdog refresh at the end of the low-priority job never executes, and
the independent watchdog expires 512 ms after the last refresh. The reset is
correct for the contract it enforces and wrong about the health of the machine.

#### Exercise 2 — IWDG register selection

The prescaler divides the LSI by \(4 \cdot 2^{PR}\). With \(PR = 2\):

$$
\text{divisor} = 4 \cdot 2^{2} = 16.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(PR\) | prescaler exponent, 0 to 6 | dimensionless |
| \(\text{divisor}\) | LSI division factor | dimensionless |

The nominal timeout and its tolerance extremes are

$$
t_{\text{IWDG}} = \frac{16\left(RL + 1\right)}{f_{\text{LSI}}}
= \frac{16 \cdot 1064}{32{,}000} = 532\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(RL\) | 12-bit reload value, 1063 | count |
| \(f_{\text{LSI}}\) | nominal LSI frequency, 32 kHz | Hz |
| \(t_{\text{IWDG}}\) | nominal timeout | ms |

with the fastest and slowest oscillators giving

$$
t_{\min} = \frac{16 \cdot 1064}{34{,}000} = 500.7\ \text{ms},
\qquad
t_{\max} = \frac{16 \cdot 1064}{29{,}500} = 577.1\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\min}\) | timeout at the fastest LSI, 34 kHz | ms |
| \(t_{\max}\) | timeout at the slowest LSI, 29.5 kHz | ms |
| \(1064\) | \(RL + 1\), the counter reload span | count |

The minimum is 500.7 ms, so a 500 ms deadline is met with 0.7 ms of margin at
the fastest LSI. Choose the window value so the lower bound opens exactly 100 ms
before the 500 ms budget at the fastest LSI:

$$
t_{\text{early}} = \frac{16\left(RL - WIN\right)}{34{,}000}
= \frac{16 \cdot 850}{34{,}000} = 400.0\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early}}\) | earliest legal refresh | ms |
| \(WIN\) | 12-bit window value, 213 | count |
| \(850\) | \(RL - WIN\), counter ticks before the window opens | count |

Thus \(PR = 2\), \(RL = 1063\), and \(WIN = 213\). The legal band at the fastest
LSI is \(500.7 - 400.0 = 100.7\) ms, rendered as 100 ms by the integer-ms model.
The register sequence is:

1. Write `IWDG_KR = 0x5555` to unlock `PR`, `RLR`, and `WINR`.
2. Wait until `IWDG_SR` reports `PVU`, `RVU`, and `WVU` clear.
3. Write `IWDG_PR = 2`, `IWDG_RLR = 1063`, `IWDG_WINR = 213`.
4. Write `IWDG_KR = 0xAAAA` to reload the counter.
5. Write `IWDG_KR = 0xCCCC` to start the watchdog. There is no stop path.

| Register | Value | Meaning |
| :------- | ----: | :------ |
| `IWDG_KR` | `0x5555` | unlock the prescaler, reload, and window |
| `IWDG_PR` | 2 | divide the LSI by 16 |
| `IWDG_RLR` | 1063 | reload value, 500.7 ms minimum |
| `IWDG_WINR` | 213 | window opens at 400 ms |
| `IWDG_KR` | `0xAAAA` | reload the counter |
| `IWDG_KR` | `0xCCCC` | start, one-way door |

A refresh while the counter is above `WIN` resets the device; the earliest legal
refresh is the transition from `RL` to `WIN`. Setting \(WIN = RL\) disables the
lower bound, and \(WIN > RL\) is invalid because the window would never open.

#### Exercise 3 — WWDG register arithmetic

At 170 MHz with \(WDGTB = 6\), one tick is

$$
t_{\text{tick}} = \frac{4096 \cdot 2^{6}}{170 \cdot 10^{6}}
= \frac{262{,}144}{170 \cdot 10^{6}}
= 1.5414\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{tick}}\) | counter tick | ms |
| \(WDGTB\) | 3-bit prescaler exponent, 6 | dimensionless |
| \(4096\) | PCLK1 cycles per tick at divisor 1 | cycle |
| \(170 \cdot 10^{6}\) | PCLK1 frequency | Hz |

The counter reloads to `0x7F` (127) and resets at `0x3F` (63). With
\(W = 0x60 = 96\), the first legal refresh is

$$
t_{\text{early}} = \left(127 - 96\right) t_{\text{tick}}
= 31 \cdot 1.5414 = 47.78\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{early}}\) | first legal refresh | ms |
| \(127\) | reload value `0x7F` | count |
| \(96\) | window value \(W = 0x60\) | count |
| \(31\) | ticks from reload to the window | count |

the last legal refresh is one tick above the reset guard,

$$
t_{\text{late}} = \left(127 - 64\right) t_{\text{tick}}
= 63 \cdot 1.5414 = 97.11\ \text{ms},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{late}}\) | last legal tick before the reset | ms |
| \(64\) | early-wakeup guard value `0x40` | count |
| \(63\) | ticks from reload to the guard | count |

and the legal band is

$$
W_{\text{band}} = \left(96 - 64\right) t_{\text{tick}}
= 32 \cdot 1.5414 = 49.33\ \text{ms}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(W_{\text{band}}\) | duration of the legal refresh band | ms |
| \(32\) | ticks from the guard to the window | count |

The public unit is one millisecond, so the model truncates the tick:

| \(WDGTB\) | Cycles per tick | Exact tick | Integer `tick_ms()` | Verdict |
| --------: | --------------: | ---------: | ------------------: | :------ |
| 0 | 4096 | 24.09 µs | 0 ms | invalid, tick collapses |
| 6 | 262,144 | 1.5414 ms | 1 ms | valid, lossy |

With \(WDGTB = 0\) the hardware tick is 24.09 µs and the peripheral works, but
the millisecond model truncates it to zero and `valid()` rejects the
configuration rather than dividing by zero. With \(WDGTB = 6\) the model uses
1 ms instead of 1.5414 ms, which would report a 31 ms early bound and a 32 ms
band instead of 47.78 ms and 49.33 ms. That is a 35 percent loss of range, so the
register adapter must derive the edges from the cycle count or select a
prescaler whose tick is an integer number of milliseconds.

The `CFR` value packs the prescaler, early-wakeup enable, and window:

$$
\text{CFR} = \left(6 \ll 11\right) \mid \left(1 \ll 9\right) \mid 0x60
= 0x3000 \mid 0x200 \mid 0x60 = 0x3260.
$$

| Field | Bits | Value | Meaning |
| :---- | :--- | ----: | :------ |
| `WDGTB` | `[13:11]` | `110` | divide PCLK1 by 64 |
| `EWI` | `[9]` | `1` | early-wakeup interrupt enabled |
| `W` | `[6:0]` | `0x60` | window opens at 96 ticks |
| `CFR` | `[15:0]` | `0x3260` | packed register value |

The write requires the window option in the option bytes, the `EWI` enable, and
the update-flag wait before the value is used.

#### Exercise 4 — Progress bitmap windows

The required mask is \(R = 0b1011 = 0x0B\), covering tasks 0, 1, and 3. The
refresh gate is

$$
G_k = \left[\left(S_k \& R\right) = R\right] \land
      \left[\left(A_k \& R\right) = R\right] \land
      \left(R \neq 0\right).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(G_k\) | refresh gate in window \(k\) | boolean |
| \(S_k\) | seen mask, history of reports | 64-bit mask |
| \(A_k\) | advanced mask, reports in the current window | 64-bit mask |
| \(R\) | required mask | 64-bit mask |
| \(k\) | window generation | count |

Window 0 starts empty. Tasks 0, 1, and 3 mark once, so

$$
S_0 = A_0 = 0b0001011 = 0x0B,
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_0\) | seen after window 0 | `0x0B` |
| \(A_0\) | advanced after window 0 | `0x0B` |
| mark 0, 1, 3 | bits set by the three tasks | `0x0B` |

and the gate is true because both masks contain \(R\) and \(R\) is non-zero. A
successful refresh clears only the advanced mask:

$$
S_1 = S_0, \qquad A_1 = 0, \qquad k = 1.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen retained across the refresh | `0x0B` |
| \(A_1\) | advanced after the clear | `0x00` |
| \(k\) | generation after the refresh | 1 |

In window 1, task 1 does not report; tasks 0 and 3 report twice; task 2 reports
although it is not required. The marks accumulate to

$$
S_1 = 0x0B \mid 0b0001 \mid 0b1000 \mid 0b0100 = 0x0F,
\qquad
A_1 = 0 \mid 0b0001 \mid 0b1000 \mid 0b0100 = 0x0D.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen after window 1 | `0x0F` |
| \(A_1\) | advanced after window 1 | `0x0D` |
| task 2 bit | not required, ignored by the gate | `0x04` |

The gate now fails on the advanced mask:

$$
S_1 \& R = 0x0F \& 0x0B = 0x0B = R,
\qquad
A_1 \& R = 0x0D \& 0x0B = 0x09 \neq R.
$$

| Expression | Value | Meaning |
| :--------- | ----: | :------ |
| \(S_1 \& R\) | `0x0B` | history covers every required task |
| \(A_1 \& R\) | `0x09` | task 1 missing in the current window |
| \(G_1\) | false | refresh refused |

If the protocol forces a second clear despite the false gate, the snapshot
becomes

$$
S = 0x0F, \qquad A = 0, \qquad k = 2.
$$

| Symbol | Meaning | After forced clear |
| :----- | :------ | -----------------: |
| \(S\) | seen mask | `0x0F` |
| \(A\) | advanced mask | `0x00` |
| \(k\) | generation | 2 |

That clear is a defect. It discards the partial advancement of tasks 0 and 3
without a successful refresh. If task 1 reports later, the gate still fails until
tasks 0 and 3 report again, because their window-1 marks were erased. A premature
clear can therefore starve the refresh and cause a false reset. The protocol must
clear only when the gate is true; a failed gate leaves the advanced mask intact
so the next window can complete it.

With the required mask at the top bit, \(R = \{0x00000000, 0x80000000\}\) for
`u64{1} << 63`, repeat the window sequence with task 63 as the required
activity. Window 0 marks task 63; the gate is true and the advanced mask is
cleared. In window 1 tasks 0 and 1 report and task 63 does not:

$$
S_1 = \{0x03, 0x80000000\}, \qquad
A_1 = \{0x03, 0x00000000\}.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(S_1\) | seen, task 63 marked in window 0 | `{0x03, 0x80000000}` |
| \(A_1\) | advanced, task 63 absent in window 1 | `{0x03, 0x00000000}` |
| word index | \(63 / 32 = 1\) | 1 |
| bit offset | \(63 \operatorname{mod} 32 = 31\) | 31 |

The gate fails because the advanced word does not contain the required bit,
although tasks 0 and 1 reported. A one-word implementation would read outside
the mask; the two-word snapshot is mandatory. A forced second clear leaves
\(S = \{0x03, 0x80000000\}\), \(A = \{0, 0\}\), and \(k = 2\), so the history of
task 63 survives while the current-window evidence is gone.

With an empty required mask, \(R = \{0, 0\}\), `all_marked` returns false before
it reads any mask:

$$
R = 0 \quad\Longrightarrow\quad G_k = \text{false for every } k.
$$

| Symbol | Meaning | Value |
| :----- | :------ | :---- |
| \(R\) | empty required mask | `{0, 0}` |
| \(G_k\) | gate with an empty requirement | false |
| \(S, A\) | masks after all bits set | all ones |

A forced clear leaves \(S\) all ones, \(A = \{0, 0\}\), and the generation
advanced by one; the verdict is still false because the requirement is absent. A watchdog that
monitors nothing must not report progress. The empty mask is a configuration
error, and failing closed is the safe outcome: the device resets until the mask
is derived from the hazard analysis. Clearing the window does not change the
verdict because the requirement itself is absent.

#### Exercise 5 — Fault log endurance and recovery

The two-page pool holds

$$
N_{\text{capacity}} = 2P = 2 \cdot 4 = 8\ \text{records}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{capacity}}\) | records in the pool | record |
| \(P\) | records per page, 4 | record |
| \(2\) | pages in the pool | page |

Each compaction erases each page once per full pool cycle, so the record count
before wear-out is

$$
N_{\text{records}} = P \, E_{\text{page}} = 4 \cdot 10{,}000 = 40{,}000\ \text{records}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{records}}\) | records logged before page wear-out | record |
| \(E_{\text{page}}\) | page erase endurance, 10,000 | cycle |
| \(P\) | records added per page cycle | record |

The reset-loop period is boot time plus watchdog timeout plus reset assertion:

$$
T_{\text{cycle}} = 1.0 + 0.512 + 0.00025 = 1.51225\ \text{s},
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{cycle}}\) | reset-loop period | s |
| \(1.0\) | reset-to-main and initialization | s |
| \(0.512\) | nominal IWDG timeout | s |
| \(0.00025\) | reset assertion and vector fetch | s |

so the log's lifetime is

$$
t_{\text{wear}} = \frac{40{,}000 \cdot 1.51225}{3600} = 16.8\ \text{h}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(t_{\text{wear}}\) | time to exhaust the log | h |
| \(3600\) | seconds per hour | s/h |
| \(1.51225\) | reset-loop period | s |

At one record per 1.512 s the instrument wears out in under a day, which is why
the reset loop destroys its own evidence. Doubling \(P\) to 16 raises the record
count to 160,000 and the lifetime to 67.2 h, still under three days.

Recovery treats a torn record as absent. A record with valid magic but no commit
word fails `valid()` before the CRC is considered:

$$
\text{valid}(r) = \left[r.\text{magic} = \text{kMagic}\right] \land
                 \left[r.\text{commit} = \text{kCommitWord}\right] \land
                 \left[r.\text{crc} = \text{CRC}(r)\right].
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\text{valid}(r)\) | record is complete and committed | boolean |
| `kMagic` | record magic, `0x464C4F47` | word |
| `kCommitWord` | commit marker, `0xA5A55A5A` | word |
| \(\text{CRC}(r)\) | CRC-32 over the first four words | word |

With four valid records and one torn record, `recover()` returns 4, `latest()`
returns the sequence-4 record, and the next append uses sequence 5. A record with
a bad CRC is skipped the same way; recovery never repairs a record in place.

A reset after the destination is written but before the source is erased leaves
both pages holding the same kept sequences. If the kept records are 5 through 8,
`recover()` returns 8 because both copies pass `valid()`, `latest()` still
returns sequence 8, and the next append uses sequence 9. The next `compact()`
collects the 8 valid records, sorts them oldest-first, dedupes by sequence
equality, keeps the newest 4, erases the destination, copies the kept records,
erases the source, and returns 4. Active page becomes the destination, and the
next append is sequence 9. The duplicates are removed without losing a record.

The sequence comparison is a signed difference modulo \(2^{32}\):

$$
\Delta = \left(1 - 0xFFFFFFFE\right) \operatorname{mod} 2^{32}
= \left(-4{,}294{,}967{,}293\right) \operatorname{mod} 4{,}294{,}967{,}296 = 3.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\Delta\) | signed sequence difference | count |
| `0xFFFFFFFE` | older sequence | count |
| \(1\) | newer sequence | count |
| \(2^{32}\) | sequence modulus | count |

The second record is newer by three, not older by four billion and not newer by
two: the sequence wraps through `0xFFFFFFFF` and `0`, so two increments are
consumed by the wrap. An unsigned comparison would lose the newest record at the
wrap and misorder the log.