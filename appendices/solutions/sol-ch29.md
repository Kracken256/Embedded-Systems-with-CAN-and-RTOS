### Chapter 29 — EtherCAT, Internals

#### Exercise 1 — Frame and traversal budget

The Ethernet frame is the Ethernet header, the EtherCAT frame header, the
datagram, and the FCS:

$$
L_{\text{eth}} = 14 + 2 + (10 + 64 + 2) + 4 = 96\ \text{bytes}.
$$

The wire also carries the preamble and inter-frame gap, so the length used for
serialization is

$$
L = L_{\text{eth}} + 20 = 116\ \text{bytes}.
$$

The byte time and the wire time at \(R = 100\ \text{Mbit/s}\) are

$$
t_{\text{byte}} = \frac{8}{100 \times 10^6} = 80\ \text{ns},
\qquad
t_{\text{wire}} = 116 \times 80\ \text{ns} = 9280\ \text{ns} = 9.28\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(L_{\text{eth}}\) | Ethernet frame length without preamble and gap | byte |
| \(L\) | wire length including preamble and gap | byte |
| \(R\) | link rate | bit/s |
| \(t_{\text{byte}}\) | time to serialize one byte | ns |
| \(t_{\text{wire}}\) | time to serialize the whole frame | µs |

The on-the-fly traversal adds one forwarding delay per slave and the master
budget:

$$
T_{\text{fly}} = 9.28 + 4(1.0) + 3.0 = 16.28\ \mu s.
$$

The margin in a \(250\ \mu s\) cycle with \(20\ \mu s\) of jitter is

$$
M = 250 - 20 - 16.28 = 213.72\ \mu s.
$$

For store-and-forward, each slave first receives the 96-byte Ethernet frame:

$$
t_{\text{frame}} = 96 \times 80\ \text{ns} = 7680\ \text{ns} = 7.68\ \mu s,
$$

$$
T_{\text{store}} = 9.28 + 4(7.68) + 3.0 = 43.0\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{fly}}\) | on-the-fly traversal time | µs |
| \(T_{\text{store}}\) | store-and-forward traversal time | µs |
| \(t_{\text{frame}}\) | serialization time of the 96-byte frame | µs |
| \(M\) | cycle margin after jitter | µs |

A broadcast read is served by all four slaves with weight one, so the expected
working counter is \(4 \times 1 = 4\). A logical read-write served by two slaves
has weight three, so the expected counter is \(2 \times 3 = 6\).

The term \(N_{\text{slave}}t_f\) grows with the number of slaves; the term
\(t_{\text{wire}}\) grows with frame size. The store-and-forward form replaces
\(t_f\) with \(t_{\text{frame}}\), which is why its penalty scales with both the
line length and the frame length.

#### Exercise 2 — FMMU intersection and overlap repair

Entry 0 covers \([0x1000, 0x1010)\) and entry 1 covers
\([0x1008, 0x1018)\). Their intersection is nonempty:

$$
\max(0x1000, 0x1008) = 0x1008
< \min(0x1010, 0x1018) = 0x1010,
$$

so the two entries overlap for \(0x1010 - 0x1008 = 8\) bytes. The configuration
is rejected with `fmmu_overlap`; one logical address cannot map to two physical
addresses.

Moving entry 1 to logical \(0x1010\) gives \([0x1010, 0x1020)\). The windows now
touch at the half-open boundary:

$$
\max(0x1000, 0x1010) = 0x1010 = \min(0x1010, 0x1020),
$$

so there is no overlap. A boundary touch is legal because the end address is
exclusive.

The datagram covers \([0x0FFC, 0x0FFC + 0x18) = [0x0FFC, 0x1014)\). For entry
0:

$$
b_0 = \max(0x0FFC, 0x1000) = 0x1000,
\qquad
e_0 = \min(0x1014, 0x1010) = 0x1010,
$$

$$
n_0 = 0x1010 - 0x1000 = 16,\quad
o_0 = 0x1000 - 0x0FFC = 4,\quad
p_0 = 0x0100 + (0x1000 - 0x1000) = 0x0100.
$$

For entry 1:

$$
b_1 = \max(0x0FFC, 0x1010) = 0x1010,
\qquad
e_1 = \min(0x1014, 0x1020) = 0x1014,
$$

$$
n_1 = 0x1014 - 0x1010 = 4,\quad
o_1 = 0x1010 - 0x0FFC = 20,\quad
p_1 = 0x0200 + (0x1010 - 0x1010) = 0x0200.
$$

| Symbol | Meaning | Byte address or byte |
|:--|:--|:--|
| \(A\) | datagram logical start | byte address |
| \(D\) | datagram length | byte |
| \(b, e\) | intersection begin and end | byte address |
| \(n\) | intersecting byte count | byte |
| \(o\) | offset in the datagram payload | byte |
| \(p\) | offset in the physical window | byte |

Entry 0 is read direction and serves the read with 16 bytes. Entry 1 is write
direction, so it refuses the read and does not contribute. If the entries are on
two different slaves, only entry 0's slave serves, and the expected working
counter is \(1 \times 1 = 1\). If both entries were on one slave, the counter
would still be one, because a slave contributes once per datagram.

The general overlap test is

$$
\max(L_i, L_j) < \min(L_i + N_i, L_j + N_j).
$$

The check is on logical windows because logical addresses are what the master
routes. Two entries may alias the same physical bytes without ambiguity: both
would read the same process value. Two overlapping logical windows, by contrast,
give one logical address two physical destinations, and the slave has no defined
priority. Physical overlap is therefore permitted; logical overlap is not.

#### Exercise 3 — Working-counter forensics

The write is served by slaves 1 and 2 with weight two:

$$
W_{\text{write}} = 2 \times 2 = 4.
$$

The read is served by slaves 3, 4, 5, and 6 with weight one:

$$
W_{\text{read}} = 4 \times 1 = 4.
$$

The observed write counter is 2, so only one of the two expected slaves served
it. The observed read counter is 4, so all four expected slaves served the read.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(S_{\text{write}}\) | slaves expected to serve the write | dimensionless |
| \(S_{\text{read}}\) | slaves expected to serve the read | dimensionless |
| \(w_{\text{write}}\) | write weight, 2 | dimensionless |
| \(w_{\text{read}}\) | read weight, 1 | dimensionless |
| \(W_{\text{write}}\) | expected write counter | count |
| \(W_{\text{read}}\) | expected read counter | count |

For the silent slave, check in this order: the FMMU entry exists and is enabled;
its logical window intersects the datagram; its direction permits a write; the
associated sync manager is active; the sync manager covers the physical window
and points in the output direction; the slave state allows outputs. The first
refusal explains the missing weight of two. A disabled entry and a direction
mismatch are the most common causes because both leave every other diagnostic
green.

After the write counter is repaired to 4, the actuator can still move at the
wrong station if the physical start is shifted. The counter proves that both
slaves served; it does not prove where the bytes landed. The check that catches
this is a read-back of the FMMU entry and a field-by-field comparison with the
engineering description, returning `fmmu_mismatch`.

A read-only input slave increments the counter by one because it served the read
by placing its input bytes into the frame. The counter measures participation,
not authorship: whether the slave wrote, read, or did both is encoded in the
weight, and a read is weight one regardless of how many bytes the slave supplied.

#### Exercise 4 — Distributed-clock correction

The residual subtracts the propagation delay from the raw timestamp difference:

$$
\Delta = (10{,}001{,}200 - 10{,}000{,}000) - 400
       = 1200 - 400 = 800\ \text{ns}.
$$

The fractional frequency error over a \(1\ \text{ms}\) cycle is

$$
\varepsilon = \frac{\Delta \times 10^6}{T_{\text{cycle}}}
            = \frac{800 \times 10^6}{1{,}000{,}000}
            = 800\ \text{ppm},
$$

so the correction is \(c = -\varepsilon = -800\ \text{ppm}\). The local
oscillator runs fast and must be slowed.

Without correction, the phase error after one second is

$$
\Delta_{1s} = 800 \times 10^{-6} \times 1\ \text{s}
            = 800\ \mu s.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_{\text{ref}}\) | reference time | ns |
| \(t_{\text{local}}\) | local timestamp | ns |
| \(t_{\text{prop}}\) | propagation delay | ns |
| \(\Delta\) | residual phase error | ns |
| \(T_{\text{cycle}}\) | cycle duration | ns |
| \(\varepsilon\) | fractional frequency error | ppm |
| \(c\) | frequency correction | ppm |
| \(\Delta_{1s}\) | phase error accumulated in one second | µs |

At a local timestamp of \(10{,}001{,}600\ \text{ns}\), the residual is
\(1600 - 400 = 1200\ \text{ns}\), the error is \(1200\ \text{ppm}\), and the
magnitude exceeds the \(1000\ \text{ppm}\) bound. The implementation returns
`dc_drift` and applies no correction.

SYNC0 marks the start of the process-data cycle and SYNC1 a configured phase
inside it. Both are generated from the corrected local clock, so the interval
between them stays fixed while the raw oscillator drifts. Propagation is
subtracted because the local timestamp already includes the time the frame spent
travelling from the reference. Adding it would overcorrect, and a stable sign
error drives the loop to twice the true delay.

#### Exercise 5 — CoE access plan

The object sizes determine the access mode. `0x1000` is 4 bytes, `0x6060` is 1
byte, and `0x607A` is 4 bytes, so each fits the expedited limit of four bytes.
`0x1C12` has one byte at subindex 0 and four 2-byte subindices:

$$
D_{1C12} = 1 + 4 \times 2 = 9\ \text{bytes}.
$$

Nine bytes exceed the expedited limit, so the object requires complete access.

| Object | Size | Access | Mode |
|:--|--:|:--|:--|
| `0x1000` sub 0 | 4 | read-only | expedited |
| `0x6060` sub 0 | 1 | read-write | expedited |
| `0x607A` sub 0 | 4 | read-write | expedited |
| `0x1C12` sub 0–4 | 9 | read-write | complete |

With a 64-byte mailbox and a 12-byte header, the complete read needs

$$
m = \left\lceil \frac{12 + 9}{64} \right\rceil
  = \left\lceil \frac{21}{64} \right\rceil = 1
$$

transaction. A 128-byte firmware object needs

$$
m = \left\lceil \frac{12 + 128}{64} \right\rceil
  = \left\lceil \frac{140}{64} \right\rceil = 3
$$

transactions.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(D\) | object data size | byte |
| \(H\) | mailbox and SDO header size | byte |
| \(B\) | mailbox size | byte |
| \(m\) | number of mailbox transactions | dimensionless |

A read of `0x1000` succeeds and returns 4 bytes. A write to `0x1000` returns
`coe_access`, because the object is read-only. A read of `0x1C13` returns
`coe_index`, because no object with that index exists.

A complete write of `0x1C12` sends subindex 0 first, then subindex 1 through 4,
each value little-endian, for \(1 + 2 + 2 + 2 + 2 = 9\) bytes in that order.

The CoE read of `0x6060` travels through the mailbox and the object dictionary.
The cyclic output mapping is a separate path: the master writes a logical
address, and the FMMU translates it to a physical address. A successful mailbox
read therefore says nothing about the FMMU entry, its direction, or its physical
start. The map must be read back and compared with the engineering description.