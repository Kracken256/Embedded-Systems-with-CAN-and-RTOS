## BACnet MS/TP, LonWorks

::: {.chaptermeta}
Chapter 26 of 37 · Volume V · test_ch26
:::

At 07:40 one January morning, the Northgate Tower head-end showed forty-one
controllers online and every value frozen. AHU-7's supply-air temperature had
not moved for nineteen minutes, the chilled-water valve sat at its last
commanded position, and the alarm log was empty. Two technicians had already
replaced the supervisor and the repeater. The bus was not dead: the oscilloscope
showed clean frames, and each controller answered a scan alone. The segment
failed only when the whole building was connected.

The cause was a commissioning clone: a spare VAV controller had been given the
MAC address of the original, still in service. Two masters answered to address
7. When the token reached 7, both took it, both enabled their transceivers
inside the 40-bit turnaround window, and both transmitted. The differential
pair cancelled the two frames, the next master saw a CRC failure instead of a
token, and the ring stopped. Every master waited out \(T_{\text{no\_token}}\)
and began polling for a master. Both copies of address 7 answered. The ring
could never contain exactly one address 7, so the segment stayed frozen while
every device looked healthy in isolation.

::: {.designcard title="The one-token invariant"}
A BACnet MS/TP segment is valid only when exactly one master holds the token,
the header and data CRCs pass, and the APDU tag encoding is unambiguous. The
token grants the right to transmit, the CRCs prove the frame survived the wire,
and the tag encoding proves the bytes mean what the sender intended.
:::

### Learning Objectives

By the end of this chapter you will be able to:

1. Derive the token-rotation budget from bit rate, master count, frame size, and
   reply delay, then decide whether a scan cycle meets the operator's latency
   requirement.
2. Trace every transition of the MS/TP master state machine, naming its timer
   and the condition that declares the token lost.
3. Compute the header CRC-8 and data CRC-16 by hand, verify them against a known
   frame, and explain why the two scopes differ.
4. Encode and decode BACnet APDU tags across class, extended numbers and
   lengths, and opening/closing forms, rejecting a malformed tag before it
   reaches the object model.
5. Compare the deterministic token bus with LonTalk's predictive p-persistent
   CSMA/CD, and explain which failure modes each MAC removes and which it makes
   less likely.
6. Implement a fixed-capacity MS/TP master table and reproducible LonTalk
   backoff model in C++20, with no heap, exceptions, or global state.

### The Problem

#### Northgate Tower, 07:40

The Northgate segment was a single 1200 m shielded twisted-pair trunk at
19,200 bit/s, with twenty-eight masters, nine slaves, and one repeater. It had
run for six years. When a VAV controller failed, the maintenance procedure
cloned the configuration from spare inventory, set the device instance, and
plugged the controller in. Nobody set the MAC address, because the tool copied
it with the application program. The duplicate was invisible in the head-end:
device instances were unique, the IP gateway mapped each instance to a separate
object, and the point database showed forty-one healthy devices. Only the MS/TP
layer knew that two transceivers shared address 7.

The mechanism explains why this looks like a software freeze, not a wiring
fault.

1. Master 3 finishes its turn and sends a Token frame to master 5:
   `55 FF 00 05 03 00 00` plus the header CRC. It carries no data and no data
   CRC.
2. Master 5 uses the token, sends a Data Expecting Reply frame to a slave, waits
   for the reply, and passes the token to master 7.
3. Both nodes at address 7 receive the Token frame and consider themselves the
   owner. Each waits its 40-bit \(T_{\text{turnaround}}\), then enables its
   RS-485 driver.
4. Both drivers now drive the same pair in opposite states during the
   overlapping bits. The differential voltage collapses, and every other node
   sees a frame that fails its header CRC.
5. Neither copy passes the token, because each believes the other is a corrupted
   transmission. The successor waits. After \(T_{\text{no\_token}}\), every
   master abandons the ring for the no-token state.
6. The poll cycle begins. A Poll For Master frame addressed to 7 receives two
   replies. The polling master accepts only one successor; the second collides
   or arrives from an unexpected source. The ring is rebuilt around the
   duplicate and fails again at the next rotation.

The result is a stable deadlock, not a transient error: each controller is
correct, but the segment violates the invariant because two masters can hold
the same token.

A second, quieter failure sits in the same frame. The APDU tag byte carries the
tag number, class, and length in one octet. If a gateway clears the class bit
while rewriting a request, context tag 0 becomes application tag 0, the length
is reinterpreted, and the responder parses the next bytes as a different value.
A read returns the wrong point or a write changes the wrong property, and the
CRC cannot catch it: the bytes are intact, the tag is simply wrong. The segment
needs both an unambiguous token owner and an unambiguous tag.

### The Solution

The solution is a token bus with a single owner per address, two CRC scopes, and
an explicit tag encoding.

**One owner per address.** Every master keeps a fixed table of discovered
addresses, indexed by MAC address, so the duplicate check is one array lookup. A
claimant whose bit is already set is rejected with `duplicate_mac` before it can
join the ring. The table holds 128 entries for masters 0 through 127; slaves use
0 through 254 and 255 is broadcast, so the table omits them. The owner passes the
token to the next set entry, or to itself if none is set.

**One token at a time.** The master state machine has seven phases: idle,
use-token, wait-for-reply, done-with-token, pass-token, no-token, and
poll-for-master. Every phase has a deadline. \(T_{\text{usage\_timeout}}\)
bounds the turn from token receipt to frame start;
\(T_{\text{reply\_timeout}}\) bounds the wait for a reply;
\(T_{\text{no\_token}}\) declares loss when the successor is silent;
\(T_{\text{slot}}\) spaces the Poll For Master attempts; and
\(T_{\text{poll\_for\_master}}\) is the window after which the master rebuilds
the ring. \(N_{\text{poll}}\) counts token uses between poll cycles, and
\(N_{\text{retry}}\) bounds retransmission of an unseen token.

**Two CRC scopes.** The header CRC-8 covers the five header octets after the
preamble: frame type, destination, source, length high, length low. It excludes
the preamble. The data CRC-16 covers only the data field. A receiver that
computes either CRC over the wrong span rejects healthy frames or mislocates the
damage.

**An explicit tag.** The APDU tag carries a tag number, class bit, and
length/value/type field. The class distinguishes an application value, typed by
its BACnet tag number, from a context value, typed by the service parameter.
Opening and closing tags are separate forms. The decoder copies number, class,
form, length, and value into a fixed-size `ApduTag`; a primitive whose declared
length exceeds the remaining input is rejected as `bad_length`, and a reserved
extended tag number as `bad_tag`.

**A different answer for LonWorks.** LonTalk uses no token. Its predictive
p-persistent CSMA/CD MAC has each node estimate the backlog, compute a
probability \(p\), draw a random slot, and transmit if the draw wins. Priority
levels occupy fixed early slots so critical traffic does not wait behind
background traffic. The protocols solve the same coordination problem with
opposite assumptions: MS/TP makes collisions impossible on a healthy segment,
while LonTalk assumes they are inevitable and makes them cheap by reducing
\(p\) as the backlog grows.

### Theoretical Foundations

#### RS-485 is a shared differential pair

MS/TP runs on EIA-485, a balanced two-wire bus. The driver asserts a
differential voltage across A and B; the receiver subtracts the two and compares
the result with a threshold. Common-mode noise cancels. Only one driver may be
enabled at a time: two drivers with opposite data fight each other and collapse
the differential signal.

A segment is terminated at both physical ends with a resistor matched to the
cable impedance, typically 120 \(\Omega\). Long stubs are transmission-line
branches that produce reflections. Bias resistors hold a defined idle state when
no driver is active, so a receiver does not oscillate during the turnaround gap.
Isolation protects the transceiver from ground-potential differences between
buildings; the shield is earthed at one point.

The unit load is the standardised input impedance of an RS-485 receiver. A
classic transceiver presents one unit load, and a driver is specified for 32. A
1/8 unit-load transceiver draws one eighth, so electrical fan-out can reach 256
receivers. BACnet MS/TP caps the segment at 32 nodes anyway: the cap is a
topology and timing rule, because more nodes mean more capacitance and a longer
token rotation. Repeaters divide the segment into separately terminated sections
and restore the node budget on each side.

The standard rates are 9,600, 19,200, 38,400, and 76,800 bit/s. Each octet
carries a start bit, eight data bits, and a stop bit, so the byte time is ten
bit periods: 1.0417 ms at 9,600 bit/s, 0.1302 ms at 76,800. The 1200 m limit
assumes good cable; at 76,800 bit/s, verify the loss and reflection budget
rather than assume it transfers unchanged.

#### The frame is a state machine in eight octets

Every MS/TP frame begins with `55 FF`; the alternating preamble lets each
receiver recover bit timing and byte framing before the header arrives. The
header is five octets: frame type, destination, source, length high, length low,
followed by a header CRC-8. A zero length ends the frame. A nonzero length adds
the data field and a data CRC-16, transmitted low byte first.

The types are token (0), poll-for-master (1), reply-to-poll (2), test-request
(3), test-response (4), data-expecting-reply (5), data-not-expecting-reply (6),
reply-to-data-request (7), and encapsulated NPDU (8). A token frame is the
smallest legal frame: eight octets, no data, no data CRC. A data frame carries an
NPDU, which carries an APDU. The data field caps at 480 octets; because the NPDU
header lives inside it, the APDU is smaller.

#### The token ring is maintained, not assumed

A master that receives the token does not own it forever: it may send one frame,
wait for one reply, then pass the token. The pass is a frame like any other and
can be lost; \(N_{\text{retry}}\) retransmissions are allowed before the token
is declared lost. After \(N_{\text{poll}}\) uses, the master inserts a Poll For
Master cycle to find a master powered on since the ring was built. The poll
addresses one station at a time and waits one \(T_{\text{slot}}\). A reply adds
the station; silence advances; a full wrap without a reply means the ring is
broken and re-arms the long poll window.

#### APDU tags are a compact type system

BACnet encodes service parameters as tags. The first octet holds the tag number
in bits 7 through 4, the class in bit 3, and the length/value/type field in bits
2 through 0. Tag number 15 means the real number follows in an extended octet.
Lengths 0 through 4 are encoded in the field; 5 means an extended length octet
follows; 6 opens a constructed value; 7 closes it.

Application tags are self-describing: tag 12 with length 4 is an object
identifier, tag 2 with length 2 an unsigned integer, tag 9 with length 1 an
enumeration. Context tags are not: context tag 0 in a ReadProperty request means
an object identifier because the service says so. The class bit is semantic, not
decorative; clearing it changes every following octet.

Opening and closing tags delimit constructed values. The opening tag has the
same number and class as its closing partner; the contents between are a
sequence of tags. A decoder that treats an opening tag as a primitive consumes
the first inner tag as data and loses synchronisation for the rest of the APDU.
The fixed-capacity `ApduTag` models the three forms explicitly.

#### LonTalk's Neuron core and predictive MAC

A LonWorks node is built around the Neuron core, with three cooperating
processors: the MAC processor owns the transceiver and wire timing, the network
processor handles addressing and routing, and the application processor runs the
device program.

LonTalk's medium access is predictive p-persistent CSMA/CD. The MAC processor
estimates how many nodes wait to transmit. When the channel goes idle, it
computes \(p\) from that estimate and draws a random number: below \(p\), the
node transmits in its priority slot; otherwise it defers. A collision raises the
backlog estimate, lowering \(p\) and spreading the next attempts over more slots.
The first sixteen slots serve priority levels 0 through 15, so a priority-0
alarm does not compete equally with a background trend log.

The physical layer is not RS-485: TP/FT-10 runs at 78.125 kbit/s over
free-topology twisted pair with Manchester encoding and transformer isolation.
The comparison is one of MAC philosophy, not a shared wire.

| Property | BACnet MS/TP | LonTalk TP/FT-10 |
|:--|:--|:--|
| Medium access | token passing, no collisions | predictive p-persistent CSMA/CD |
| Nominal rate | 9,600 to 76,800 bit/s | 78.125 kbit/s |
| Topology | daisy-chained RS-485 trunk | free topology, transformer-coupled |
| Determinism | bounded by token rotation | probabilistic, priority-assisted |
| Collision handling | prevented by the token | detected and backed off |
| Addressing | master 0 to 127, slave 0 to 254 | Neuron ID and domain/subnet/node |
| Typical role | building automation field bus | sensor/actuator and control network |

### Mathematical Derivation

#### Byte time, frame time, and token rotation

Each octet carries ten bit periods, so its duration is fixed by the bit rate:

$$T_{\text{byte}}=\frac{10}{R}$$

A frame of \(N_{\text{oct}}\) octets takes

$$T_{\text{frame}}=N_{\text{oct}}T_{\text{byte}}=\frac{10N_{\text{oct}}}{R}$$

A full rotation over \(N_m\) masters, each sending one data frame and waiting
one reply, takes

$$T_{\text{rot}}=N_m\left(T_{\text{token}}+T_{\text{frame}}+T_{\text{reply}}\right)$$

The token frame is eight octets. The reply term is charged per master because
the worst case is a confirmed request from each.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(R\) | bit rate | bit/s |
| \(N_{\text{oct}}\) | octets in the frame, including preamble and CRCs | octet |
| \(T_{\text{byte}}\) | time for one ten-bit octet | s |
| \(T_{\text{frame}}\) | time for one frame | s |
| \(N_m\) | number of masters on the segment | 1 |
| \(T_{\text{token}}\) | time for the eight-octet token frame | s |
| \(T_{\text{reply}}\) | reply delay, 250 ms | s |
| \(T_{\text{rot}}\) | token rotation time | s |

At 9,600 bit/s the token is \(80/9600=8.333\) ms. A 50-octet data field makes
a 60-octet frame, \(600/9600=62.5\) ms. With the 250 ms reply delay, each master
costs 320.833 ms; 32 masters rotate in 10.267 s. At 76,800 bit/s the frame is
7.8125 ms and the token 1.0417 ms, so rotation is 8.283 s. The reply delay
dominates: an eightfold bit-rate increase cuts wire time eightfold but rotation
by only 19 percent.

The worst case uses the full 480-octet data field: a 490-octet frame,
\(4900/9600=510.417\) ms at 9,600 bit/s, so 32 masters rotate in 24.6 s; at
76,800 bit/s, 10.1 s. A head-end that polls every point in one rotation
therefore has a latency budget in tens of seconds.

#### The silence and poll windows

The no-token declaration is fixed at 500 ms. The poll window adds one slot per
address, so the longest wait before a rebuild is

$$T_{\text{poll\_for\_master}}=T_{\text{no\_token}}+N_{\text{max}}T_{\text{slot}}$$

with \(N_{\text{max}}=128\) addresses, including the master's own. Substituting
\(T_{\text{no\_token}}=500\) ms and \(T_{\text{slot}}=10\) ms gives
\(500+1280=1780\) ms. The per-station delay uses the station's own address as
the slot index:

$$T_{\text{poll}}(a)=T_{\text{no\_token}}+aT_{\text{slot}}$$

so address 7 waits 570 ms and address 127 waits 1770 ms. The staggering prevents
every master from polling address 0 at once after a common silence. This
chapter's state machine uses the conservative full window: it enters
`poll_for_master` only after \(T_{\text{poll\_for\_master}}\) has elapsed since
the token was declared lost. A production stack may use the shorter per-station
delay once the ring is known silent.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{no\_token}}\) | silence that declares the token lost | ms |
| \(N_{\text{max}}\) | number of master addresses, 128 | 1 |
| \(T_{\text{slot}}\) | one poll slot | ms |
| \(T_{\text{poll\_for\_master}}\) | longest poll window | ms |
| \(a\) | station address, 0 to 127 | 1 |
| \(T_{\text{poll}}(a)\) | poll delay for station \(a\) | ms |

#### CRC detection probability

A CRC is not a proof. The header CRC-8 has 256 residues, so an undetected
random corruption has probability \(2^{-8}=1/256\). The data CRC-16 has
\(2^{16}=65,536\) residues, so its undetected-error probability is
\(1/65,536\). If the events are independent, the combined probability is

$$P_{\text{undetected}}=2^{-8}\cdot2^{-16}=2^{-24}=\frac{1}{16,777,216}$$

Independence is an assumption: a burst damaging both fields can correlate the
residues, and a wrong implementation can return zero for every frame. The
probability argument explains why CRC is useful; it does not replace the
known-answer test.

#### APDU tag length

For a primitive tag with value length \(L\), the encoded length is

$$L_{\text{tag}}=1+[n\ge15]+[L>4]+L$$

where the second term is the extended tag-number octet, the third the extended
length octet, and the last the value itself. For \(n=0\) and \(L=4\), the tag is
one octet plus four value octets, five total. For \(n=20\) and \(L=1\), it is a
first octet, an extended tag octet, and a value octet, three total.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | APDU tag number | 1 |
| \(L\) | primitive value length | octet |
| \(L_{\text{tag}}\) | encoded tag length | octet |
| \([\,\cdot\,]\) | 1 when the condition holds, 0 otherwise | 1 |

#### LonTalk success probability

If \(n\) ready nodes each transmit with probability \(p\) in a slot, the
probability that exactly one transmits, and the slot succeeds, is

$$P_s=np(1-p)^{n-1}$$

Differentiating with respect to \(p\) and setting the result to zero gives the
optimum \(p=1/n\); the maximum success probability is

$$P_{s,\max}=\left(1-\frac{1}{n}\right)^{n-1}$$

For \(n=8\), \(P_{s,\max}=(7/8)^7=0.393\); for large \(n\) the limit is
\(e^{-1}=0.368\). A p-persistent MAC therefore cannot promise determinism: even
at the optimum, about 63 percent of contention slots are wasted. Raising \(p\)
reduces empty slots but increases collisions; lowering it does the reverse. The
backlog estimate moves the operating point along that trade-off.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(n\) | ready nodes | 1 |
| \(p\) | per-slot transmission probability | 1 |
| \(P_s\) | probability that a slot has exactly one transmitter | 1 |
| \(P_{s,\max}\) | success probability at \(p=1/n\) | 1 |
| \(e\) | base of the natural logarithm | 1 |

The slot time is ten bit periods at 78.125 kbit/s, 128 µs. Priority 0 waits at
most one slot; priority 15 waits fifteen, 1.92 ms. A losing draw falls into one
of 64 backoff slots above the priority range, so the longest delay is
\((15+64)\cdot128=10.112\) ms.

### Pattern Recognition

| Cue in the field | What it points at | First check |
|:--|:--|:--|
| Every point stale, every controller answers when tested alone | duplicate master address or broken ring | compare the token destination with the successor table at each master |
| One node reports CRC errors while its neighbours are clean | local transceiver, termination, or stub | scope A/B at that node, not at the head-end |
| Token rotates but one device never replies | reply timeout or wrong destination MAC | check \(T_{\text{reply\_timeout}}\) and the source address in the reply |
| A write changes the wrong property but the CRC is valid | APDU tag class or length misinterpreted | decode the first tag octet by hand before trusting the gateway |
| Ring rebuilds every few seconds | poll-for-master storm, duplicate address, or lost token | count Poll For Master frames per rotation; a healthy ring polls on \(N_{\text{poll}}\), not continuously |
| All nodes defer and throughput collapses as load rises | p-persistent backoff with a bad backlog estimate | compare the measured collision rate with the \(p=1/n\) optimum |
| A single priority message is late under load | priority slot not honoured or priority inverted | verify that priority 0 uses slot 0, not slot 15 |

The first row is Northgate's signature; the fourth is a tag bug no CRC can see.
Different failures, same surface: the head-end says the point is healthy and the
physical value is wrong.

### Structured Diagrams

The token-passing timeline for three masters is:

```text
Master 3            Master 5            Master 7
   |                   |                   |
   | Token(5) --------> |                   |
   |                   | Data(7) ---------> |
   |                   | <-------- Reply    |
   |                   | Token(7) --------> |
   |                   |                   | use token
   |                   |                   | Data(3) ---------> |
   | <-------------------------------------- Reply             |
   | <-------------------------------------- Token(3)          |
   | use token         |                   |
   | Data(5) ---------> |                   |
   | <-------- Reply   |                   |
   | Token(5) --------> |                   |
```

The timeout path replaces the middle of that diagram:

```text
Master 5 passes Token(7)
        |
        v
   wait Tno_token = 500 ms
        |
        +--> token seen -------------> continue ring
        |
        +--> silence, retry < Nretry --> resend Token(7)
        |
        +--> silence, retry exhausted --> no_token
                                              |
                                              v
                                   wait Tpoll_for_master = 1780 ms
                                              |
                                              v
                                   Poll For Master, one Tslot per address
```

The frame layout is:

| Octet | Field | Width | Covered by |
|:--|:--|:--|:--|
| 0 | preamble `55` | 8 bit | no CRC |
| 1 | preamble `FF` | 8 bit | no CRC |
| 2 | frame type | 8 bit | header CRC-8 |
| 3 | destination MAC | 8 bit | header CRC-8 |
| 4 | source MAC | 8 bit | header CRC-8 |
| 5 | data length high | 8 bit | header CRC-8 |
| 6 | data length low | 8 bit | header CRC-8 |
| 7 | header CRC-8 | 8 bit | check octets 2 through 6 |
| 8 to \(8+L-1\) | data, \(L\) octets | \(8L\) bit | data CRC-16 |
| \(8+L\) | data CRC low | 8 bit | check data only |
| \(9+L\) | data CRC high | 8 bit | check data only |

The APDU tag first octet is:

| Bits | Field | Meaning |
|:--|:--|:--|
| 7 to 4 | tag number | 0 to 14 directly; 15 means one extended octet follows |
| 3 | class | 0 application, 1 context |
| 2 to 0 | LVT | 0 to 4 length; 5 extended length; 6 opening; 7 closing |

The state transitions and their timers are:

| Phase | Event | Next phase | Timer or action |
|:--|:--|:--|:--|
| idle | Token received | use_token | arm \(T_{\text{usage\_timeout}}\) |
| use_token | frame finished, reply expected | wait_for_reply | arm \(T_{\text{reply\_timeout}}\) |
| use_token | frame finished, no reply | done_with_token | pass immediately |
| wait_for_reply | Reply received | done_with_token | clear reply timer |
| wait_for_reply | \(T_{\text{reply\_timeout}}\) expires | done_with_token | count reply timeout |
| done_with_token | Token passed to successor | pass_token | arm \(T_{\text{no\_token}}\) |
| pass_token | Token seen on the wire | idle | re-arm \(T_{\text{no\_token}}\) |
| pass_token | silence, retries below \(N_{\text{retry}}\) | pass_token | retransmit, re-arm \(T_{\text{no\_token}}\) |
| pass_token | silence, retries exhausted | no_token | arm \(T_{\text{poll\_for\_master}}\) |
| no_token | poll window elapsed | poll_for_master | first target is own successor |
| poll_for_master | Reply to Poll For Master | pass_token | arm \(T_{\text{no\_token}}\) |
| poll_for_master | \(T_{\text{slot}}\) expires | poll_for_master | advance target by one address |
| poll_for_master | search wraps to own address | no_token | re-arm \(T_{\text{poll\_for\_master}}\) |

### Implementation — Verified C++20

The header implements the invariant in five pieces. `BacnetTokenState` stores
the phase, next and poll targets, reply and retry counters, token counter, and
one deadline. `BacnetMstp` owns that state and a 128-entry master table indexed
by MAC address, so `add_master` rejects a duplicate before it can join the ring.
`BacnetMstp::encode` and `decode` implement the frame with exact CRC scopes,
`ApduTag` the three tag forms, and `LonTalkCsma` the p-persistent draw with a
32-bit LCG.

Every fallible operation returns `Expected<T, FieldbusError>`, the shared
Volume V enumeration, so this chapter uses the same error codes as its
neighbours.

The implementation has no heap, exception, RTTI, or global state. The frame
object is a 486-byte value: a 480-byte data array, type, destination, source,
and length fields, and alignment padding. `BacnetMstp` is 152 bytes: a 16-byte
token machine, 128 address flags, a count, and padding. `ApduTag` is 36 bytes
and `LonTalkCsma` 12. An optimized Cortex-M0 build is under 2 KiB, dominated
by the two CRC loops and the tag codec.

Cost is linear in frame length for encode and decode, with a hard bound of
490 octets; token transitions touch a fixed number of fields. The ring search
is a bounded 127-address scan, and the LCG draw one multiply and one add.

MISRA C++:2023 rationale is visible in the code. Every narrowing conversion
is explicit, span lengths are checked before indexing, and frame length is
range-checked before the buffer is written. The CRC loops use a fixed iteration
count and unsigned accumulator. Each error stage has one return path, so the
caller can distinguish a bad frame from a lost token; no pointer arithmetic
leaves the encode buffer.

The frame has two CRC scopes: an 8-bit header CRC over type, destination,
source, and length, and a 16-bit data CRC over the data field only. Checking one
scope cannot say which half was damaged.

```cpp
@@EXCERPT:code/include/fieldbus/ch26_bacnet_mstp.hpp:110:142@@
```

`encode` writes the fixed preamble and header, computes the header CRC over the
five header octets, then appends the data and its CRC low byte first. `decode`
reports a wrong preamble, a length disagreement, a header CRC mismatch, and a
data CRC mismatch as separate errors.

```cpp
@@EXCERPT:code/include/fieldbus/ch26_bacnet_mstp.hpp:533:607@@
```

`on_silence` retries a passed token once, then declares it lost and arms the long poll-for-master window. The phase and the deadline move together, so a caller cannot poll from `use_token`.

```cpp
@@EXCERPT:code/include/fieldbus/ch26_bacnet_mstp.hpp:372:391@@
```

`LonTalkCsma::next_slot` compares the draw with \(p\); a loss falls into the backoff range above the sixteen priority slots. A collision raises the backlog and lowers \(p\), and the LCG makes the sequence reproducible from a seed.

```cpp
@@EXCERPT:code/include/fieldbus/ch26_bacnet_mstp.hpp:814:866@@
```

The test excerpt corrupts the three scopes separately: a bad preamble is `bad_preamble`, a changed frame type with a stale header CRC is `bad_header_crc`, and a changed NPDU byte with a stale data CRC is `bad_data_crc`.

```cpp
@@EXCERPT:code/tests/test_ch26.cpp:120:141@@
```

The token test pins the retry boundary: the first silence at the deadline retries and extends by another 500 ms; the second declares `token_lost` and arms the 1,780 ms poll window.

```cpp
@@EXCERPT:code/tests/test_ch26.cpp:265:305@@
```

### Lab 1 — Guided: Decode a ReadProperty frame by hand

Build the frame that reads the present value of Analog Input 1 from a device at
MAC 3, then verify every field with the implementation.

1. Write the NPDU `01 04`. The network control octet has bit 2 set, which means
   that a reply is expected.
2. Write the confirmed-request APDU `02 03 00 0C`. `02` is a confirmed request
   with segmented response accepted, `03` is the maximum APDU size, `00` is the
   invoke ID, and `0C` is ReadProperty.
3. Encode context tag 0 with length 4 and the object identifier
   `00 00 00 01`, then context tag 1 with length 1 and the property identifier
   `55`. The tag octets are `0C` and `19`.
4. Wrap the thirteen data octets in a type-5 frame from source 1 to destination
   3. Compute the header CRC over `05 03 01 00 0D`; it must be `98`.
5. Compute the data CRC over the thirteen octets; the transmitted octets must
   be `FE 87`. Compare the complete frame with
   `55 FF 05 03 01 00 0D 98 01 04 02 03 00 0C 0C 00 00 00 01 19 55 FE 87`.
6. Decode the frame with `BacnetMstp::decode`, then decode both tags. Confirm
   context, primitive, number 0, length 4 and context, primitive, number 1,
   length 1.

The checkpoint is that changing the class bit of `0C` to `04` must still produce
a valid tag, but an application-class tag with length 4. Replace the first tag
octet with `0D 05` and remove one value octet; the declared length 5 now exceeds
the three remaining value octets, so decode must return `bad_length`. A sender that computes the data CRC over the wrong tag still produces a valid
frame: the CRC protects the bytes, not their meaning.

### Lab 2 — Independent: Budget a token rotation

A retrofit has 24 masters on a 38,400 bit/s segment. The largest periodic
request is a 120-octet APDU. The operator wants a five-second rotation.

1. Compute the token time, the data-frame time, and the reply delay.
2. Compute the rotation with the `BacnetTokenBudget` type and confirm the
   arithmetic by hand.
3. Find the largest data field that still meets five seconds with 24 masters, or
   show that no positive field does and find the minimum master count that can
   meet it.
4. Repeat the calculation at 76,800 bit/s and state whether the bit-rate change
   alone solves the problem.
5. Explain what happens to the budget when one master stops replying and the
   ring enters poll-for-master. Add the poll window to the worst rotation.

The deliverable is a table of rate, frame size, rotation, and margin. No
positive field fits: 24 times 250 ms is already 6 s, so the reply delay alone
exceeds the target, and a faster bit rate cannot repair an infeasible master
count.

### Lab 3 — Challenge: Reproduce and detect the duplicate MAC

Write a host-side scenario with two `BacnetMstp` objects that both claim address
7, and a third master at address 5 that owns the ring.

1. Start all three masters and give master 5 the token.
2. Pass the token from 5 to 7. Both copies of 7 accept it. Show that the token
   state of each copy is `use_token` at the same instant.
3. Model the collision by declaring both frames invalid and driving both copies
   into `no_token` after \(T_{\text{no\_token}}\).
4. Run the poll cycle and show that two replies arrive for target 7.
5. Add a wire rule: reject a Token frame whose source is not the expected
   predecessor, and log the source of every Reply To Poll For Master. Explain
   why this catches the duplicate before the ring freezes.
6. Prove by test that `add_master(7)` twice returns `duplicate_mac`, and that
   the fixed table cannot grow beyond 128 entries.

The challenge is to separate detection from prevention. The table prevents a
known duplicate; the wire rule detects one configured before the software
started. A production master needs both.

### Common Pitfalls

::: {.pitfall title="CRC over the wrong span"}
A receiver computes the header CRC over the preamble as well as the header, or
computes the data CRC over the whole frame. The first rejects every healthy
frame; the second reports a header error as a data error, so the two failure
modes cannot be told apart. Root cause: treating "CRC" as one checksum rather
than two checksums with two declared spans. Fix: pass `subspan(2, 5)` to the
header CRC and `subspan(8, L)` to the data CRC, and pin both with known-answer
vectors.
:::

::: {.pitfall title="The duplicate MAC that the table never sees"}
A controller is cloned from a spare, keeps the old MAC, and is inserted into a
segment where the original is still running. The head-end keys devices by
instance, so the duplicate is invisible until the token reaches the shared
address. Root cause: the commissioning tool copies the link-layer address, and the
database has no MAC uniqueness constraint. Fix: make the MAC a commissioning parameter that is written explicitly,
reject a duplicate at join, and log the source address of every token and poll
reply.
:::

::: {.pitfall title="Clearing the APDU class bit"}
A gateway rewrites a context tag as an application tag, or a hand-written
encoder forgets the `0x08` class bit. The CRC still passes because the bytes are
intact, but the responder parses the length and value under a different type
system. Root cause: treating the tag octet as an opaque number instead of three
fields. Fix: encode the class through `ApduTagClass`, decode into a typed
`ApduTag`, and test the exact tag octets for the service you implement.
:::

::: {.pitfall title="Assuming LonTalk is deterministic because it has priorities"}
A designer puts a safety trip on a LonTalk priority slot and expects the same
bounded latency as a token bus. The priority slot shortens the wait only when
the channel is idle; under a heavy backlog the node still draws against \(p\)
and may lose repeatedly. Root cause: confusing priority with reservation. Fix:
use a token bus or a time-triggered network for hard deadlines, and treat
LonTalk priority as a statistical bias, not a guarantee.
:::

### Chapter Summary

BACnet MS/TP is a deterministic token bus on RS-485. The token is the right to
transmit; the master table makes the token owner unique; and the two CRCs prove
that the header and the data survived the wire. The token machine has seven
phases and five named timers: \(T_{\text{usage\_timeout}}\) bounds the turn,
\(T_{\text{reply\_timeout}}\) the reply, \(T_{\text{no\_token}}\) the silence,
\(T_{\text{slot}}\) the polls, and \(T_{\text{poll\_for\_master}}\) the rebuild.
\(N_{\text{poll}}\) inserts the poll cycle and \(N_{\text{retry}}\) bounds
retransmission.

The arithmetic is dominated by the reply delay: on a large segment, the 250 ms
charged to every master sets the floor. A 32-master segment at 9,600 bit/s with
50-octet frames rotates in about 10.3 s; full 480-octet frames take 24.6 s.
Raising the bit rate to 76,800 bit/s helps the wire time but cannot remove the
reply delay, so the rotation only falls to 8.3 s in the small-frame case.

The APDU tag's class bit is semantic: context tag 0 in a ReadProperty request is
an object identifier because the service says so, while application tag 12 with
length 4 is one because the tag says so. A CRC cannot detect a tag that is
well-formed but misinterpreted.

LonTalk solves the same problem with a different assumption. Its predictive
p-persistent CSMA/CD MAC estimates the backlog, sets \(p\), and spreads
contenders over priority and backoff slots. The optimum \(p=1/n\) gives a
success probability near \(e^{-1}\), so collisions are managed rather than
eliminated. MS/TP suits a bounded rotation; LonTalk suits free topology and a
large address space when a hard latency bound matters less.

### Exercises

#### Exercise 1

A segment has 24 masters at 38,400 bit/s. Each master sends one 120-octet data
field and waits for a reply. The reply delay is 250 ms, the token frame is eight
octets, and every octet carries ten bits.

(a) Compute the token time, the data-frame time, and the rotation time.
(b) Find the largest data field \(L\) that keeps the rotation at or below 5 s.
(c) Repeat (a) at 76,800 bit/s and state the percentage improvement.
(d) The operator wants 16 masters, not 24, at 38,400 bit/s. Does the 480-octet
worst case fit in 5 s?

#### Exercise 2

The following five header octets are given:
`06 FF 03 00 15`. The data field is the 21-octet I-Am payload from the chapter.

(a) Compute the header CRC-8 by hand, showing the recurrence after each octet.
(b) Compute the data CRC-16, showing the transmitted low and high octets.
(c) Assemble the complete frame, including preamble and both CRCs.
(d) A receiver computes the header CRC over the preamble plus the five header
octets and gets a different value. Explain why this is not a valid check.

#### Exercise 3

A master at address 5 starts in idle at \(t=0\). The event list is:

| Time (ms) | Event |
|:--|:--|
| 100 | Token received from address 3 |
| 110 | Data frame sent, reply expected |
| 300 | Reply received |
| 310 | Token passed to address 7 |
| 810 | No token seen |
| 1310 | No token seen, retry exhausted |
| 3090 | Poll window expires, poll cycle begins |
| 3095 | Reply to poll received from address 6 |

(a) Give the phase and deadline after each event.
(b) State which events return an error and which error code.
(c) At \(t=810\), how many retries remain? At \(t=1310\), why does the machine
   enter no-token rather than retry again?
(d) What is the value of \(T_{\text{poll\_for\_master}}\), and when does the poll
window expire if the machine enters no-token at 1310?

#### Exercise 4

A WriteProperty request carries an opening tag for context 3, a context 0
object identifier of length 4, a context 1 property identifier of length 1, a
context 2 array index of length 1, a closing tag for context 3, and an
application tag 2 unsigned value of length 2.

(a) Encode the tag sequence and give the total octet count.
(b) Decode the sequence with `ApduTag::decode`, showing the consumed count at
   each step.
(c) Construct a malformed sequence in which the opening tag is replaced by
   `3D 05`, a primitive context tag 3 with extended length 5, but only three
   value octets follow. State the error.
(d) Explain why the closing tag must carry the same tag number and class as the
   opening tag.

#### Exercise 5

A LonTalk segment has \(n=10\) ready nodes and uses \(p=1/(n+1)\) rather than
the theoretical optimum.

(a) Compute \(p\), the success probability \(P_s\), and the probability that a
slot is empty.
(b) Compare with the optimum \(p=1/n\) and state which policy is more
conservative.
(c) The slot time is 128 µs. Compute the expected delay of a node that loses
the first three draws and then wins in the fourth, assuming each losing draw
selects a backoff slot uniformly from 0 to 63.
(d) Explain how the deterministic LCG in `LonTalkCsma` makes a collision
sequence reproducible, and why a real LonTalk implementation must not reuse the
same seed on every node.

### Connections

Chapter 25, *HART Field Comm*, shows the other extreme: a 1,200 bit/s current
loop that carries process variables and configuration over the pair that powers
the transmitter. HART's master-slave transaction is the opposite of MS/TP's
token rotation.

Chapter 27, *ISO 11783, ISOBUS*, moves the same address questions into
agricultural machinery: a CAN identifier and a network management layer replace
the RS-485 token, but unique address claim and bounded startup recur. Chapter
23, *PROFIBUS DP/PA*, is the closest token-bus relative, with a logical ring and
bounded rotation. Chapter 18, *UART, RS-485, Framing*, covers the electrical
layer MS/TP assumes.

Chapter 10, *Functional Safety and MISRA*, and Chapter 35, *Black Channel
Safety*, show how a protocol CRC is one layer in a larger safety case, not a
substitute for one. Appendix C has the solutions to all five exercises; Appendix
D compares the protocols in this volume.