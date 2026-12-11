### Chapter 30 — PROFINET RT, IRT

#### Exercise 1 — Twelve-drive green-phase budget

The packer is sequential: it fills the open frame until the next device would
violate a capacity, then closes that frame permanently. Each device carries
\(L_{\mathrm{io}} = 24\) bytes and \(S = 2\) submodules. The IO capacity binds
first: ten devices need \(10 \times 24 = 240\) bytes, while eleven would need
\(11 \times 24 = 264 > 256\). The first frame therefore holds ten devices and
the second holds two.

| Frame | Devices | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) |
|:--|--:|--:|--:|--:|--:|--:|
| 1 | 10 | 240 | 20 | 288 | 308 | 328 |
| 2 | 2 | 48 | 4 | 64 | 84 | 104 |

The lengths follow the chapter's equations:

$$
L_{\mathrm{pdu}} = 8 + L_{\mathrm{io}} + 2S,
\qquad
L_{\mathrm{l2}} = \max(64,\;20 + L_{\mathrm{pdu}}),
$$

$$
L_{\mathrm{slot}} = 8 + L_{\mathrm{l2}} + 12.
$$

For frame 1, \(L_{\mathrm{pdu}} = 8 + 240 + 40 = 288\),
\(L_{\mathrm{l2}} = 20 + 288 = 308\), and
\(L_{\mathrm{slot}} = 8 + 308 + 12 = 328\). For frame 2,
\(L_{\mathrm{pdu}} = 8 + 48 + 8 = 64\), \(L_{\mathrm{l2}} = 84\), and
\(L_{\mathrm{slot}} = 104\).

At 100 Mbit/s the octet time is

$$
t_{\mathrm{oct}} = \frac{8000}{100} = 80\ \mathrm{ns}.
$$

The slot times are \(328 \times 80 = 26{,}240\) ns and
\(104 \times 80 = 8{,}320\) ns. The required red phase is their sum:

$$
R_{\mathrm{red}} = 26{,}240 + 8{,}320 = 34{,}560\ \mathrm{ns}.
$$

With \(C = 1{,}000{,}000\) ns and \(Y = 20{,}000\) ns, the green window is

$$
G = C - R_{\mathrm{red}} - Y
  = 1{,}000{,}000 - 34{,}560 - 20{,}000
  = 945{,}440\ \mathrm{ns}.
$$

The number of 6,720 ns frames admitted by that window is

$$
N_g = \left\lfloor \frac{945{,}440}{6{,}720} \right\rfloor
    = \lfloor 140.69\ldots \rfloor = 140.
$$

The 140 frames occupy \(140 \times 6{,}720 = 940{,}800\) ns, leaving 4,640 ns
unused. A 141st frame would need 947,520 ns and would not fit.

The minimum cycle with a nonempty red phase and the guard is
\(34{,}560 + 20{,}000 = 54{,}560\) ns. At 1 Gbit/s the octet time is
\(8000/1000 = 8\) ns, so the same 432 slot octets cost
\(432 \times 8 = 3{,}456\) ns. The guard remains 20,000 ns, so the minimum
cycle becomes \(3{,}456 + 20{,}000 = 23{,}456\) ns. The red phase shrinks by
a factor of ten, but the guard does not.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{io}}\) | IO bytes in a frame | byte |
| \(S\) | submodules in a frame | dimensionless |
| \(L_{\mathrm{pdu}}\) | PROFINET PDU length | byte |
| \(L_{\mathrm{l2}}\) | L2 length after padding | byte |
| \(L_{\mathrm{slot}}\) | slot length including preamble and IFG | byte |
| \(t_{\mathrm{oct}}\) | time to serialize one octet | ns |
| \(R_{\mathrm{red}}\) | red-phase duration | ns |
| \(C\) | cycle time | ns |
| \(Y\) | yellow guard | ns |
| \(G\) | green window | ns |
| \(N_g\) | green frames admitted | frame |

#### Exercise 2 — Decode a captured RT PDU

The capture is 44 bytes: four bytes of EtherType and Frame ID, 32 IO bytes,
two IOPS bytes, two IOCS bytes, two counter bytes, and two status bytes. The
EtherType is `0x8892`, so the frame is PROFINET. The Frame ID is `0x8001`,
which lies in `0x8000`–`0xBFFF`; the frame is RT_CLASS_1, not IRT.

| Field | Bytes | Value | Meaning |
|:--|--:|:--|:--|
| EtherType | 2 | `0x8892` | PROFINET IO |
| Frame ID | 2 | `0x8001` | RT_CLASS_1 cyclic frame |
| IO data | 32 | `00`–`1F` | process image |
| IOPS | 2 | `80 80` | both providers good |
| IOCS | 2 | `80 80` | both consumers good |
| cycle counter | 2 | `0x1234` | 4,660 decimal |
| DataStatus | 1 | `0xC0` | valid, provider RUN |
| TransferStatus | 1 | `0x00` | no transfer problem |

The PDU, L2, and slot lengths are

$$
L_{\mathrm{pdu}} = 8 + 32 + 2 \times 2 = 44,
$$

$$
L_{\mathrm{l2}} = \max(64,\;20 + 44) = 64,
\qquad
L_{\mathrm{slot}} = 8 + 64 + 12 = 84.
$$

At 100 Mbit/s, \(t_{\mathrm{oct}} = 80\) ns, so the wire time including the
preamble and SFD but excluding the inter-frame gap is
\((8 + 64) \times 80 = 5{,}760\) ns. The slot time including the 12-byte gap is
\(84 \times 80 = 6{,}720\) ns.

DataStatus `0xC0` is `1100 0000` in binary. Bit 7 is DataValid, bit 6 is
ProviderState, and both are one; bit 5, the StationProblemIndicator, is zero;
bits 4–2 are zero; bit 1, Redundancy, is zero, so this is not a redundant
copy; bit 0, State, is also zero. Because Redundancy is clear, the State bit
has no paired primary and the frame is a simplex frame; it does not mean the
process data is a stale backup. IOPS `0x80` has bit 7 set, so the provider
status is good for both submodules. IOCS `0x80` has bit 7 set, so the consumer
status is good for both. Because the declared submodule count is two, both
submodules are usable in both directions.

The Application Relation declares 28 IO bytes and two submodules, so its PDU
length is

$$
L_{\mathrm{AR}} = 8 + 28 + 2 \times 2 = 40\ \mathrm{bytes}.
$$

The captured PDU is 44 bytes, and `decode` compares the input size with the
layout's exact size. It returns `bad_length`. This is the correct answer, not a
failure to be patched by guessing: the wire carries no IO length and no
submodule count, so a frame that is four bytes longer belongs to a different
layout. Accepting it and interpreting the last four bytes as status would mix
two configurations and silently corrupt the process image.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{capture}}\) | captured PDU length | byte |
| \(L_{\mathrm{AR}}\) | PDU length declared by the AR | byte |
| \(L_{\mathrm{pdu}}\) | decoded PDU length | byte |
| \(L_{\mathrm{l2}}\) | padded L2 length | byte |
| \(L_{\mathrm{slot}}\) | slot length | byte |
| \(t_{\mathrm{oct}}\) | octet time at 100 Mbit/s | ns |

#### Exercise 3 — Packing order and the AR contract

The sequential packer never reopens a closed frame. It processes the devices in
the order 200, 150, 106, 56. The first device opens frame 0. The second does
not fit beside it, \(200 + 150 = 350 > 256\), so frame 0 closes with 200 bytes
and frame 1 opens with 150. The third fits exactly, \(150 + 106 = 256\), so it
joins frame 1. The fourth does not fit in the full frame 1, so frame 2 opens
with 56 bytes. The result is three frames:

| Frame | Devices (IO bytes) | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) | \(t_{\mathrm{slot}}\) |
|:--|:--|--:|--:|--:|--:|--:|--:|
| 0 | 200 | 200 | 1 | 210 | 230 | 250 | 20,000 ns |
| 1 | 150, 106 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |
| 2 | 56 | 56 | 1 | 66 | 86 | 106 | 8,480 ns |

The arithmetic is the same as in Exercise 1. For frame 1,
\(L_{\mathrm{pdu}} = 8 + 256 + 4 = 268\),
\(L_{\mathrm{l2}} = 20 + 268 = 288\),
\(L_{\mathrm{slot}} = 8 + 288 + 12 = 308\), and
\(308 \times 80 = 24{,}640\) ns. The total is
\(20{,}000 + 24{,}640 + 8{,}480 = 53{,}120\) ns.

Reordering to 200, 56, 150, 106 packs two frames:

| Frame | Devices (IO bytes) | \(L_{\mathrm{io}}\) | \(S\) | \(L_{\mathrm{pdu}}\) | \(L_{\mathrm{l2}}\) | \(L_{\mathrm{slot}}\) | \(t_{\mathrm{slot}}\) |
|:--|:--|--:|--:|--:|--:|--:|--:|
| 0 | 200, 56 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |
| 1 | 150, 106 | 256 | 2 | 268 | 288 | 308 | 24,640 ns |

The total falls to \(2 \times 24{,}640 = 49{,}280\) ns, a saving of
\(53{,}120 - 49{,}280 = 3{,}840\) ns, or 7.2% of the original schedule.

The controller may not apply that reordering silently after the AR is
established. The AR fixes each device's frame and its byte offset inside that
frame. Device 1 expects its 150 bytes at the offset assigned when the
connection was created; moving it into another frame changes that offset, so it
would read the 200-byte device's data as its own. The packing order is part of
the connection contract. A reordering requires renegotiating the AR and
reconfiguring the offsets, which stops the application; it is not a local
optimization.

A `frame_of` accessor can recompute the frame index by replaying the same
sequential walk. It stores no second table:

```cpp
[[nodiscard]] constexpr Expected<u16, ProfinetError> frame_of(
    usize index) const noexcept {
  if (index >= count_) {
    return unexpected(ProfinetError::bad_length);
  }
  u32 frame = 0u;
  u32 io = 0u;
  u32 submodules = 0u;
  u32 devices_in_frame = 0u;
  for (usize i = 0u; i <= index; ++i) {
    const u32 next_io = io + static_cast<u32>(devices_[i].io_length);
    const u32 next_submodules =
        submodules + static_cast<u32>(devices_[i].submodule_count);
    if (devices_in_frame > 0u &&
        (next_io > kProfinetMaxIoBytes ||
         next_submodules > kProfinetMaxSubmodules)) {
      ++frame;
      io = static_cast<u32>(devices_[i].io_length);
      submodules = static_cast<u32>(devices_[i].submodule_count);
      devices_in_frame = 1u;
    } else {
      io = next_io;
      submodules = next_submodules;
      ++devices_in_frame;
    }
  }
  return static_cast<u16>(frame);
}
```

The first device is in frame 0 and the last device is in frame 2:

```cpp
CHECK(packing.frame_of(0u).has_value());
CHECK(packing.frame_of(0u).value() == 0u);
CHECK(packing.frame_of(3u).has_value());
CHECK(packing.frame_of(3u).value() == 2u);
CHECK(!packing.frame_of(4u).has_value());
```

The lower bound on the frame count is set by both capacities:

$$
F_{\min} = \max\left(
  \left\lceil \frac{\sum_i L_{\mathrm{io},i}}{256} \right\rceil,
  \left\lceil \frac{\sum_i S_i}{32} \right\rceil
\right)
= \max\left(\left\lceil \frac{512}{256} \right\rceil,
           \left\lceil \frac{4}{32} \right\rceil\right)
= 2.
$$

Sequential packing is not guaranteed to reach that bound. It commits to a frame
when the frame closes and never reconsiders it. Here the 56-byte device would
fit in frame 0's remaining 56 bytes, but frame 0 was closed when the 150-byte
device arrived; the packer cannot move the 56-byte device back. The lower bound
is a property of the capacities, while the sequential result is a property of
the order and the no-reopen rule. A true first-fit bin-packing algorithm, which
checks earlier frames before opening a new one, would place the 56-byte device
in frame 0 and reach two frames in the original order, but it would also change
the offsets that the AR has already published.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{io},i}\) | IO bytes of device \(i\) | byte |
| \(S_i\) | submodules of device \(i\) | dimensionless |
| \(F_{\min}\) | capacity lower bound on frame count | frame |
| \(f(i)\) | frame index of device \(i\) | frame |
| \(t_{\mathrm{slot}}\) | slot time of a frame | ns |

#### Exercise 4 — The MRP/IRT mismatch

The failover time is the test interval plus the ring traversal plus the
reconfiguration:

$$
T_{\mathrm{fail}} = T_{\mathrm{test}} + N t_{\mathrm{node}}
+ T_{\mathrm{recfg}}.
$$

Substituting \(T_{\mathrm{test}} = 100{,}000\) µs, \(N = 40\),
\(t_{\mathrm{node}} = 5\) µs, and \(T_{\mathrm{recfg}} = 10{,}000\) µs:

$$
T_{\mathrm{fail}} = 100{,}000 + 40 \times 5 + 10{,}000
= 100{,}000 + 200 + 10{,}000
= 110{,}200\ \mu\mathrm{s}.
$$

The margin against the 200,000 µs MRP budget is

$$
M = 200{,}000 - 110{,}200 = 89{,}800\ \mu\mathrm{s}.
$$

In IRT cycles of \(C_{\mathrm{irt}} = 1{,}000\) µs, the failover is

$$
\frac{T_{\mathrm{fail}}}{C_{\mathrm{irt}}}
= \frac{110{,}200}{1{,}000} = 110.2\ \text{cycles}.
$$

At the minimum legal test interval of \(T_{\mathrm{test}} = 10{,}000\) µs,

$$
T_{\mathrm{fail,min}} = 10{,}000 + 200 + 10{,}000 = 20{,}200\ \mu\mathrm{s}
= 20.2\ \text{cycles}.
$$

No legal MRP configuration can protect a 1 ms IRT cycle. The floor is the test
interval plus the reconfiguration, \(10{,}000 + 10{,}000 = 20{,}000\) µs, or
twenty cycles, before any node delay is counted. Tightening the test interval
below its legal minimum does not change the mechanism; it only violates the
protocol.

The sequence after the cable fault is:

1. The cable breaks; test frames stop returning to the manager.
2. The manager waits for the test interval, up to 100,000 µs, before declaring
   the ring open.
3. The manager unblocks the blocked port and the switches reconfigure for
   10,000 µs. Traffic now reaches the far side by the surviving direction.
4. During the whole 110,200 µs, the controller's PTCP sync updates do not
   arrive. The drives free-run on their local clocks, and their IRT watchdog
   expires after a few missed cycles.
5. The controller aborts the RT_CLASS_3 Application Relation. It re-establishes
   the connection as RT, which has no red phase and no isochronous guarantee.
   The MRP manager reports a successful recovery at 110,200 µs, inside its
   200 ms budget, while the motion application has already lost the cycle.

The configuration gate must compare the recovery mechanism's actual data-path
recovery with the deadline of the traffic class. For MRP that is
`failover_us()`; for MRPD it is zero, because the duplicate frame is already in
flight. It must not compare either number with the generic 200,000 µs MRP
budget.

```cpp
[[nodiscard]] constexpr Expected<void, ProfinetError> admit_redundancy(
    const MrpClient& ring, u32 cycle_us, bool planned_duplication) noexcept {
  if (cycle_us == 0u || !ring.config_valid()) {
    return unexpected(ProfinetError::bad_cycle);
  }
  const u32 recovery_us = planned_duplication ? 0u : ring.failover_us();
  if (recovery_us > cycle_us) {
    return unexpected(ProfinetError::mrp_timeout);
  }
  return {};
}
```

A zero cycle or an invalid ring is a configuration error before the recovery
comparison. For the ring in this exercise, `ring.failover_us()` is 110,200 and
`admit_redundancy(ring, 1'000u, false)` returns `mrp_timeout`. The same call
with `planned_duplication = true` returns success, because MRPD removes the
reconfiguration from the data path even though MRP supervision continues in the
background. The gate belongs to AR admission, before the first cyclic frame is
scheduled.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\mathrm{test}}\) | MRP test interval | µs |
| \(N\) | ring nodes | dimensionless |
| \(t_{\mathrm{node}}\) | per-node traversal delay | µs |
| \(T_{\mathrm{recfg}}\) | switch reconfiguration time | µs |
| \(T_{\mathrm{fail}}\) | worst-case MRP failover | µs |
| \(M\) | margin against the MRP budget | µs |
| \(C_{\mathrm{irt}}\) | IRT cycle | µs |

#### Exercise 5 — DCP Identify-All burst

A 30-byte DCP frame is the ten-byte DCP header, a sixteen-byte name block for
the 12-byte name, and the four-byte End block:
\(10 + 16 + 4 = 30\). The L2 length is

$$
L_{\mathrm{l2}} = \max(64,\;20 + 30) = 64\ \mathrm{bytes},
$$

so the 30-byte frame is padded to the Ethernet minimum. The slot length is
\(8 + 64 + 12 = 84\) octets, and the slot time at 100 Mbit/s is

$$
t_{\mathrm{slot}} = 84 \times 80 = 6{,}720\ \mathrm{ns}.
$$

The burst of forty responses takes

$$
T_{\mathrm{burst}} = 40 \times 6{,}720 = 268{,}800\ \mathrm{ns}.
$$

The green window is \(G = 1{,}000{,}000 - 500{,}000 - 20{,}000 = 480{,}000\)
ns. The burst fits with margin

$$
M = 480{,}000 - 268{,}800 = 211{,}200\ \mathrm{ns}.
$$

The burst uses \(268{,}800 / 480{,}000 = 56\%\) of the green window and
26.9% of the whole cycle.

With a 240-byte name, the name block is \(4 + 240 = 244\) bytes and the DCP
frame is

$$
L_{\mathrm{frame}} = 10 + 244 + 4 = 258\ \mathrm{bytes}.
$$

The L2 length becomes \(20 + 258 = 278\) bytes, above the 64-byte floor. The
slot length is \(8 + 278 + 12 = 298\) octets, and the slot time is

$$
t_{\mathrm{slot,long}} = 298 \times 80 = 23{,}840\ \mathrm{ns}.
$$

The forty-response burst is

$$
T_{\mathrm{burst,long}} = 40 \times 23{,}840 = 953{,}600\ \mathrm{ns}.
$$

It does not fit the 480,000 ns green window. The deficit is
\(480{,}000 - 953{,}600 = -473{,}600\) ns, so the burst exceeds the window by
473.6 µs, or 98.7%. It would need at least
\(\lceil 953{,}600 / 480{,}000 \rceil = 2\) green windows, spread over two
cycles, even before any other green traffic is considered.

The design rule is that DCP is best-effort discovery traffic and must stay in
the green or open phase, never in the red phase. The red phase is provisioned
for RT_CLASS_3 frames and has no spare capacity; a DCP frame injected there
either displaces an IRT frame or misses its own slot. Discovery must be
rate-limited and staggered so that an Identify-All burst cannot exhaust the
green window in one cycle. If the worst-case response burst, including the
maximum 240-byte name, does not fit the green window, the tool must spread the
responses over several cycles or use a directed Identify for a single name
instead of Identify-All. A commissioning tool that assumes 30-byte responses
will work on short names and fail exactly when a station uses the full name
budget.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\mathrm{frame}}\) | DCP frame length | byte |
| \(L_{\mathrm{name}}\) | station-name payload | byte |
| \(L_{\mathrm{block}}\) | name block length including its header | byte |
| \(L_{\mathrm{l2}}\) | padded L2 length | byte |
| \(L_{\mathrm{slot}}\) | slot length | byte |
| \(t_{\mathrm{slot}}\) | slot time at 100 Mbit/s | ns |
| \(N\) | responding devices | dimensionless |
| \(T_{\mathrm{burst}}\) | burst duration | ns |
| \(G\) | green window | ns |
| \(M\) | green-window margin | ns |