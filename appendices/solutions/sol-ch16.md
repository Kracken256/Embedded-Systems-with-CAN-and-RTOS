### Chapter 16 — CANopen, CiA 301

#### Exercise 1 — Pack a TPDO and trip the payload budget

The bit offset of each entry is the sum of the declared lengths before it:

$$
s_1 = 0,
\qquad
s_2 = 16,
\qquad
s_3 = 16 + 4 = 20,
\qquad
s_4 = 16 + 4 + 12 = 32.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(s_i\) | bit offset of entry \(i\) | bit |
| \(b_i\) | declared bit length of entry \(i\) | bit |
| \(m\) | number of mapping entries, 4 | count |

The total and the frame length are

$$
B = \sum_{i=1}^{4} b_i = 16 + 4 + 12 + 32 = 64,
\qquad
\text{DLC} = \left\lceil \frac{64}{8} \right\rceil = 8.
$$

Packing places each value at its offset, least significant bit first, masked
to its declared length:

$$
V = 0x1234 + 0xA \cdot 2^{16} + 0xBCD \cdot 2^{20}
    + 0xDEADBEEF \cdot 2^{32}
  = 0xDEADBEEFBCDA1234.
$$

The byte order on the wire is the little-endian decomposition of \(V\):

| Byte | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Value | 0x34 | 0x12 | 0xDA | 0xBC | 0xEF | 0xBE | 0xAD | 0xDE |

Byte 2 carries two fields: its low nibble is the 4-bit 0xA, and its high
nibble is the low nibble 0xD of the 12-bit 0xBCD, whose remaining 0xBC lands
in byte 3. Nothing is padded between fields, which is why the 4-bit and 12-bit
entries cannot be copied as bytes.

A fifth entry 0x2102:02 with 32 bits raises \(B\) to 96, and the budget test
runs before the entry walk:

$$
B = 64 + 32 = 96 > 64
\quad\Longrightarrow\quad
\mathtt{payload\_exceeds\_8\_bytes}.
$$

`PdoError::payload_exceeds_8_bytes` is therefore the first failure, not a
duplicate or a length error. A stack that truncated the payload to the first
64 bits would transmit a well-formed frame with the fifth object silently
dropped, which is the same class of failure as the Line 4 mapping write.

#### Exercise 2 — Enumerate NMT and time the heartbeat

Each cell is (next state, boot-up owed, configuration accepted). The command
bytes are 0x01 start, 0x02 stop, 0x80 enter pre-operational, 0x81 reset node,
and 0x82 reset communication.

| State | 0x01 | 0x02 | 0x80 | 0x81 | 0x82 |
|:--|:--|:--|:--|:--|:--|
| initialising | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) | (initialising, no, no) |
| pre-operational | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |
| operational | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |
| stopped | (operational, no, no) | (stopped, no, no) | (pre-operational, no, yes) | (pre-operational, yes, yes) | (pre-operational, yes, yes) |

The initialising row is the one the pure transition function and the executed
API disagree on, deliberately. \(\delta\) maps a reset command from
initialising to pre-operational, but `apply` refuses every command from
initialising with `not_ready` before calling \(\delta\), because a node that
has not finished its self-test must not be commanded into a running state.
Configuration is accepted only in pre-operational state, so the third element
is `yes` exactly in the cells whose next state is pre-operational.

The trace of node 0x41, taking the owed heartbeat at each step:

| Step | Action | State | Boot-up owed | Byte |
|:--|:--|:--|:--|:--|
| 0 | power-up | initialising | no | — |
| 1 | `finish_initialisation` | pre-operational | yes | 0x00 |
| 2 | 0x80 | pre-operational | no | 0x7F |
| 3 | 0x02 | stopped | no | 0x04 |
| 4 | 0x01 | operational | no | 0x05 |
| 5 | 0x82 | pre-operational | yes | 0x00 |

Step 2 is a self-transition; it does not owe a second boot-up. Step 5 owes a
boot-up because both reset commands do, and it also clears 0x1017, so
heartbeat production stays off until `configure_heartbeat` is called again.
Until the boot-up is taken, `heartbeat_byte()` returns 0x00 regardless of
state, which is why the table records the byte after the owed message.

For \(T_p = 1000\) ms and \(f = 3\),

$$
W = T_p f = 1000 \cdot 3 = 3000\ \text{ms},
\qquad
\Delta = (t_{\text{now}} - t_{\text{last}}) \operatorname{mod} 2^{32},
\qquad
\text{timeout} \iff \Delta > W.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_p\) | producer heartbeat period, 0x1017 | ms |
| \(f\) | consumer timeout factor | 1 |
| \(W\) | monitoring window | ms |
| \(\Delta\) | elapsed since the last heartbeat | ms |

With the last heartbeat at 0xFFFFFF00 and the poll at 0x00000100,

$$
\Delta_1 = 0x00000100 - 0xFFFFFF00
\equiv 0x200 = 512\ \text{ms} \le 3000,
$$

so the node is `alive`. With the poll at 0x00000D00,

$$
\Delta_2 = 0x00000D00 - 0xFFFFFF00
\equiv 0xE00 = 3584\ \text{ms} > 3000,
$$

so it is `timed_out`. The check 0xFFFFFF00 + 0x200 = 0x00000100 confirms the
first difference; a signed subtraction would have produced a negative number
and declared the healthy node dead. Before the first heartbeat is observed
the status is `unknown`, because the consumer has no timestamp to subtract
from.

#### Exercise 3 — Derive the connection set and gate three mappings

For node 0x2A the pre-defined set is:

| Function | COB-ID | Function | COB-ID |
|:--|:--|:--|:--|
| NMT | 0x000 | SDO server to client | 0x5AA |
| SYNC | 0x080 | SDO client to server | 0x62A |
| EMCY | 0x0AA | Heartbeat | 0x72A |
| TPDO 1 to 4 | 0x1AA, 0x2AA, 0x3AA, 0x4AA | RPDO 1 to 4 | 0x22A, 0x32A, 0x42A, 0x52A |

All twelve identifiers are distinct for the fixed node, and the seven-bit
node field keeps the ranges of any two different nodes disjoint.

The three mappings are judged against the dictionary in the chapter, and the
order of `configure`'s checks matters:

| Mapping | Existence | Length | Direction | Verdict |
|:--|:--|:--|:--|:--|
| (a) 0x2101:01, 16 bits, TPDO1 | yes | 16 = 16 | write-only, not readable | `object_not_readable` |
| (b) 0x1000:00, declared 16 bits, TPDO1 | yes | 16 \(\ne\) 32 | read-only, readable | `length_mismatch` |
| (c) 0x2104:00, 64 bits, TPDO1 | yes | 64 = 64 | read-write, readable | accepted |

(a) fails because a TPDO reads its mapped objects and 0x2101:01 is write-only.
(b) fails on the length comparison before the access check is reached; the
read-only device type would have passed the direction test, but its declared
length is half its 32 bits. (c) is accepted: \(B = 64\), DLC 8, default COB-ID
0x1AA, and the call must be made while the node is pre-operational. A
configuration attempted in operational state returns `wrong_state` before any
entry is examined.

#### Exercise 4 — Walk a segmented SDO transfer

The frame count for payload length \(L\) is

$$
N_f(L) =
\begin{cases}
2, & L \le 4, \\
2 + 2\left\lceil \dfrac{L}{7} \right\rceil, & L > 4.
\end{cases}
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L\) | payload length | byte |
| \(N_f\) | frames end to end | count |
| 7 | data bytes per segment | byte |
| 4 | expedited capacity | byte |

For the eight-byte object, \(N_f(8) = 2 + 2\lceil 8/7 \rceil = 6\) frames; for
a 64-byte object, \(N_f(64) = 2 + 2\lceil 64/7 \rceil = 2 + 2 \cdot 10 = 22\).
At 0.44 ms per frame the transfers take 2.64 ms and 9.68 ms, respectively.

Node 0x41 receives on 0x641 and answers on 0x5C1. The upload of 0x2104:00,
whose value is 0x0102030405060708 and whose bytes are 08 07 06 05 04 03 02 01:

| Step | COB-ID | Byte 0 | Bytes 1 to 7 |
|:--|:--|:--|:--|
| Upload initiate request | 0x641 | 0x40 | 04 21 00 00 00 00 00 |
| Upload initiate response | 0x5C1 | 0x41 | 04 21 00 08 00 00 00 |
| Upload segment 1 response | 0x5C1 | 0x00 | 08 07 06 05 04 03 02 |
| Upload segment 2 response | 0x5C1 | 0x1D | 01 00 00 00 00 00 00 |

The client's segment requests are 0x60 and 0x70, the command specifier 3 with
the toggle alternating; the server's responses carry specifier 0. The
initiate response has \(e = 0\), \(s = 1\), and the byte count 8 in bytes 4 to
7. The second segment response is 0x1D: toggle 1, six unused bytes
(\(n = 6\)), and the last-segment bit set, because only one data byte remains.

The download of the same object:

| Step | COB-ID | Byte 0 | Bytes 1 to 7 |
|:--|:--|:--|:--|
| Download initiate request | 0x641 | 0x21 | 04 21 00 08 00 00 00 |
| Download initiate response | 0x5C1 | 0x60 | 04 21 00 00 00 00 00 |
| Download segment 1 request | 0x641 | 0x00 | 08 07 06 05 04 03 02 |
| Download segment 2 request | 0x641 | 0x1D | 01 00 00 00 00 00 00 |

The initiate request has command specifier 1, \(n = 0\), \(e = 0\), \(s = 1\),
and the declared size 8 in bytes 4 to 7; the server acknowledges with 0x60.
The segment acknowledgements are 0x20 then 0x30 as the toggle alternates. A
wrong toggle on the second segment produces the abort frame

| Byte 0 | Bytes 1 to 3 | Bytes 4 to 7 |
|:--|:--|:--|
| 0x80 | 04 21 00 | 00 00 03 05 |

whose abort code 0x05030000 is `kAbortToggle`. A download that declares seven
bytes for the eight-byte object fails the length comparison in the initiate
and returns 0x06070013, `kAbortLengthLow` — the declared length is below the
object's length, and the transfer never starts.

#### Exercise 5 — Diagnose a post-start mapping write

Both observations follow from the commit rule. The reconfiguration runs while
the node is operational, so `configure` returns `wrong_state` before touching
the slot; the stored configuration is still the one committed at the earlier
transition and the producer keeps transmitting it on 0x1C1. Nothing in the
frame announces the rejected write, so the test sees the old COB-ID and the
payload still looks healthy. The later power cycle rebuilds the node from its
descriptor table, which installs the reset mapping, so 0x1C1 is not a
reversion of the late write but the default the late write never replaced.

The error is `PdoError::wrong_state`, and the two checks that pin the rule are:

```cpp
PdoConfig updated = telemetry;  // telemetry mapping from Lab 2
updated.cob_id = 0x2C1u;
const auto refused = pdo.configure(PdoDirection::transmit, 1u, updated,
                                   NmtState::operational);
CHECK(!refused.has_value());
CHECK(refused.error() == PdoError::wrong_state);
CHECK(pdo.configuration(PdoDirection::transmit, 1u).value().cob_id == 0x1C1u);
```

The first `CHECK` fails if `configure` ever accepts a mapping in operational
state; the second fails if a rejected call mutates the committed slot. The
corrected sequence is the one the standard prescribes:

1. command 0x80 and confirm the state is pre-operational;
2. call `configure` with the new COB-ID and check the result;
3. command 0x01 only after every `configure` has succeeded.

A second check pins that the committed configuration survives inside the
stack's `PdoServer`, which NMT does not clear — the reset command changes the
node state, not the slot — while the pre-operational mapping is what the
producer transmits after the next start:

```cpp
CHECK(pdo.configure(PdoDirection::transmit, 1u, updated,
                    NmtState::pre_operational).has_value());
CHECK(nmt.apply(NmtCommand::reset_node, 0x41u).has_value());
CHECK(nmt.state() == NmtState::pre_operational);
CHECK(pdo.configuration(PdoDirection::transmit, 1u).value().cob_id == 0x2C1u);
```

The commissioning script must treat the first `wrong_state` as a failure and
stop, because continuing past it is exactly how the Line 4 unit ended up
operational with a mapping no one had committed. The reversion after a power
cycle is the signature of a write that never became configuration: the
descriptor table rebuilds 0x1C1, and the same mis-ordered script will appear
to work again until the next reboot.