### Chapter 33 — FlexRay, TDMA Bus

#### Exercise 1 — Microtick and macrotick at the ppm boundary

The microtick is one oscillator period and the macrotick is a fixed count of
microticks:

$$
t_\mu = \frac{1}{f_{\text{osc}}}, \qquad T_{MT} = n_\mu t_\mu.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(t_\mu\) | microtick | s |
| \(T_{MT}\) | macrotick | s |
| \(f_{\text{osc}}\) | oscillator frequency | Hz |
| \(n_\mu\) | microticks per macrotick | 1 |

At the nominal 80 MHz and \(n_\mu=80\),

$$
t_\mu = \frac{1}{80\,000\,000} = 12.5\ \text{ns} = 12\,500\ \text{ps},
$$

$$
T_{MT} = 80 \times 12.5\ \text{ns} = 1000\ \text{ns}.
$$

The signed deviation is

$$
\delta = \frac{f_{\text{osc}} - f_0}{f_0}\times 10^6.
$$

For 80.08 MHz,

$$
\delta = \frac{80\,080\,000 - 80\,000\,000}{80\,000\,000}\times 10^6
       = +1000\ \text{ppm}.
$$

The integer microtick is the floor of \(10^{12}/f_{\text{osc}}\), because the
picosecond result is truncated toward zero:

$$
t_\mu = \left\lfloor\frac{10^{12}}{80\,080\,000}\right\rfloor
      = 12\,487\ \text{ps}.
$$

The macrotick uses the untruncated microtick in the numerator:

$$
T_{MT} = \left\lfloor\frac{80 \times 10^9}{80\,080\,000}\right\rfloor
       = 999\ \text{ns}.
$$

The deviation is 1000 ppm, so `validate()` accepts the node.

For 79.88 MHz the same arithmetic gives

$$
\delta = \frac{-120\,000}{80\,000\,000}\times 10^6 = -1500\ \text{ppm},
$$

$$
t_\mu = 12\,518\ \text{ps}, \qquad T_{MT} = 1001\ \text{ns}.
$$

The deviation is exactly minus 1500 ppm. `validate()` tests
`deviation_ppm_abs() > 1500`, so equality passes. This is the inclusive edge,
not a near miss.

| Nominal \(f_0\) | Actual \(f_{\text{osc}}\) | \(\delta\) | \(t_\mu\) | \(T_{MT}\) | `validate()` |
|--:|--:|--:|--:|--:|:--|
| 80.00 MHz | 80.00 MHz | 0 ppm | 12,500 ps | 1,000 ns | pass |
| 80.00 MHz | 80.08 MHz | +1,000 ppm | 12,487 ps | 999 ns | pass |
| 80.00 MHz | 79.88 MHz | -1,500 ppm | 12,518 ps | 1,001 ns | pass |
| 80.00 MHz | 80.12008 MHz | +1,501 ppm | 12,481 ps | 998 ns | `oscillator_range` |

Two nodes at opposite edges differ by 3000 ppm. Over a double cycle of
\(2L=10\) ms the phase difference is

$$
\Delta t_{2L} = 2L\,\Delta\delta
             = 10\times10^{-3}\times3000\times10^{-6}
             = 30\ \mu\text{s}.
$$

At 12.5 ns per microtick,

$$
\frac{30\,000\ \text{ns}}{12.5\ \text{ns}} = 2400\ \text{microticks}.
$$

The 2400-microtick window is exactly the worst-case pair, which is why it is
the measurement limit. One node at plus 1500 ppm drifts only 15 microseconds,
or 1200 microticks, so it consumes half the window. A single node at the edge is
measurable; two nodes at opposite edges are the case the window must still
contain.

#### Exercise 2 — Frame bits, slot budget, and utilization

A frame has a five-byte header, \(p\) payload bytes, and a three-byte trailer.
Each byte is ten coded bits: a two-bit byte start sequence plus eight data bits.
The transmission start sequence is eight bits, the frame start sequence is one,
and the frame end sequence is two, so

$$
B(p) = 8 + 1 + 2 + 10(5 + p + 3)
     = 91 + 10p.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(B(p)\) | coded frame bits | bit |
| \(p\) | payload length | byte |
| 5 | header bytes | byte |
| 3 | trailer bytes | byte |
| 10 | coded bits per byte | bit |

At 10 Mbit/s one bit is 100 ns. The static slot must also hold the 11-bit
channel idle delimiter, so

$$
S(p) = \left\lceil
\frac{(B(p)+11)\times100\ \text{ns}}{T_{MT}}
\right\rceil.
$$

With \(T_{MT}=1000\) ns,

| \(p\) | \(B(p)\) | Frame time | \(S(p)\) |
|--:|--:|--:|--:|
| 32 B | 411 bit | 41.1 µs | 43 MT |
| 128 B | 1,371 bit | 137.1 µs | 139 MT |
| 254 B | 2,631 bit | 263.1 µs | 265 MT |

The 128-byte case is \(1\,371+11=1\,382\) bit times, or 138.2 microseconds,
which rounds up to 139 macroticks. It does not round down to 138: the ceiling
is the difference between a frame that fits and a frame that overruns by a
fraction of a macrotick.

The static segment is sixty slots of fifty macroticks, or 3000 macroticks. A
32-byte frame uses 43, so sixty of them use 2580 macroticks:

$$
\frac{2580}{3000}=0.860, \qquad \frac{2580}{5000}=0.516.
$$

The slots are 86.0 percent occupied, and the useful slot time is 51.6 percent of
the 5000-macrotick cycle. The raw payload is \(60\times32\times8=15{,}360\) bits
against \(3000\times10=30{,}000\) bit times, or 51.2 percent of the static
segment. The difference between 86 and 51.6 percent is the header, trailer,
byte coding, and channel idle delimiter that every frame pays.

A static slot carries one frame per channel per cycle. A 32-byte frame leaves
seven macroticks of its fifty-slot budget, so exactly one fits. A 254-byte frame
needs 265 macroticks and exceeds the slot by 215; the next slot's header would
collide with its trailer. `validate_cycle()` returns `slot_overrun`, not
`bad_cycle`, because the cycle layout itself is legal — 60 static slots of 50,
80 minislots of 5, a 10-macrotick symbol window, and 1590 of NIT sum to 5000,
inside the 10 to 16,000 limit. `bad_cycle` describes a malformed schedule;
`slot_overrun` describes a well-formed schedule whose frame does not fit.

#### Exercise 3 — Startup budget and a 3200 ppm crystal

Each coldstart attempt spans \(R=6\) cycles: four collision-avoidance cycles and
two consistency cycles. With \(A=3\) attempts and \(L=5\) ms per cycle,

$$
T_{\text{startup}} = A\,R\,L = 3\times6\times5\ \text{ms} = 90\ \text{ms},
$$

or 18 cycles. That is the time from the first `startup_request` until the third
`startup_failed`, after which the attempt budget is zero.

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(T_{\text{startup}}\) | worst-case startup time | s |
| \(A\) | coldstart attempts | 1 |
| \(R\) | cycles per attempt, 6 | cycle |
| \(L\) | cycle length | s |

The POC path begins with `configure_startup(3, 3)` while the controller is in
`default_config`. Configuration supplies a valid slot table; without one,
`config_complete` returns the cycle or oscillator error instead of entering
`ready`.

| Step | Event | State | Attempts left |
|--:|:--|:--|--:|
| 0 | `configure_startup(3, 3)` | `default_config` | 3 |
| 1 | `config_request` | `config` | 3 |
| 2 | `config_complete` | `ready` | 3 |
| 3 | `startup_request` | `startup` | 3 |
| 4 | six `startup_round` | `startup` | 3 |
| 5 | `startup_failed` | `ready` | 2 |
| 6 | `startup_request` | `startup` | 2 |
| 7 | six `startup_round` | `startup` | 2 |
| 8 | `startup_failed` | `ready` | 1 |
| 9 | `startup_request` | `startup` | 1 |
| 10 | six `startup_round` | `startup` | 1 |
| 11 | `startup_failed` | `ready` | 0 |
| 12 | `halt_request` | `halt` | 0 |
| 13 | `reset` | `default_config` | 3 |

A fourth `startup_request` at step 11 would return `startup_failed` and stay in
`ready`, because `required_startup_rounds()` refuses a zero budget. `halt` is
terminal: a sync recovery, wakeup, or startup request does not leave it. Only
`reset` does, and reset restores the cycle counter to zero, the startup rounds
to zero, and the attempt budget to its configured value of three.

A crystal at plus 3200 ppm drifts, over a 10 ms double cycle,

$$
\Delta t = 10\times10^{-3}\times3200\times10^{-6}
         = 32\ \mu\text{s}
         = 2560\ \text{microticks}.
$$

`update_sync()` compares the magnitude against 2400 microticks. Since
\(2560>2400\), it returns `sync_lost` and leaves the sync table unchanged; the
measurement is not clipped into a very large correction. `MacroTick::validate()`
also rejects the oscillator, because \(3200>1500\), with `oscillator_range`. In
a real startup the oscillator is rejected at `config_complete`, before any sync
frame is received, so the `update_sync` path is a second line of defence rather
than the first.

At exactly plus 1500 ppm the drift is

$$
\Delta t = 10\times10^{-3}\times1500\times10^{-6}
         = 15\ \mu\text{s}
         = 1200\ \text{microticks},
$$

which is inside the 2400-microtick window. `validate()` accepts it because the
comparison is strict: only a deviation greater than 1500 ppm fails. The same
inclusive boundary appears at 79.88 MHz, which is exactly minus 1500 ppm and is
accepted, while 80.12008 MHz at plus 1501 ppm is refused.

#### Exercise 4 — Fault-tolerant midpoint with seven and nine nodes

The FTM order is fixed by the node count, not by the measured spread:

| Sync nodes \(n\) | Order \(k\) |
|--:|--:|
| 1 to 2 | 0 |
| 3 to 7 | 1 |
| 8 to 15 | 2 |

Seven nodes therefore use \(k=1\). Sort the reported deviations:

$$
-100,\ 0,\ 0,\ 1,\ 1,\ 2,\ 100.
$$

Discard the \(k=1\) smallest and the \(k=1\) largest, leaving

$$
0,\ 0,\ 1,\ 1,\ 2.
$$

The correction is the midpoint of the retained extremes,

$$
c = \frac{d_{(k)} + d_{(n-1-k)}}{2}
  = \frac{0+2}{2} = 1\ \text{microtick},
$$

and the precision is their spread,

$$
s = d_{(n-1-k)} - d_{(k)} = 2 - 0 = 2\ \text{microticks}.
$$

The precision bound is four microticks. Since \(2\le4\), `sync_status()` accepts
the result.

For nine nodes at \(-4,-3,-2,-1,0,1,2,3,4\), `fr_ftm_order(9)` returns \(k=2\).
Discarding two per side leaves

$$
-2,\ -1,\ 0,\ 1,\ 2.
$$

The correction is \((-2+2)/2=0\) microticks and the spread is \(2-(-2)=4\)
microticks. The bound is inclusive, so the result is accepted exactly at the
limit. One more microtick of spread would return `sync_lost`.

The rate correction converts a phase offset over a double cycle into a relative
frequency error:

$$
\hat{\delta} = \frac{o_\mu\,t_\mu}{2L}\times10^6.
$$

| Symbol | Meaning | Unit |
|:--|:--|:--|
| \(\hat{\delta}\) | estimated frequency error | ppm |
| \(o_\mu\) | measured offset | microtick |
| \(t_\mu\) | microtick | s |
| \(2L\) | double cycle | s |

For \(o_\mu=100\), \(t_\mu=12.5\) ns, and \(2L=10\) ms,

$$
\hat{\delta}
= \frac{100\times12.5\times10^{-9}}{10\times10^{-3}}\times10^6
= 125\ \text{ppm}.
$$

The header performs the same arithmetic in integers: offset times microtick in
picoseconds times \(10^6\), divided by the double cycle in nanoseconds times
1000, returns 125.

The FTM discards extremes instead of averaging all nodes because a sync node can
fail with a large bias. If six nodes report zero and one reports 100, the mean is
14.3 microticks and the correction is pulled far from the healthy cluster. With
\(k=1\) the 100 is discarded and the retained interval is unchanged. The same
argument holds for a node that fails low. Discarding \(k\) per side contains up
to \(k\) faulty nodes on either side, provided the protocol guarantees at least
\(2k+1\) sync nodes; with seven nodes and \(k=1\) five remain, and with nine and
\(k=2\) five remain. The midpoint of the retained extremes is deterministic,
needs no division history, and its spread is a direct uncertainty estimate. The
price is that legitimate information in the extremes is ignored, which is the
correct trade for a fault-tolerant clock.

#### Exercise 5 — Checks for wrap, CRC, overrun, and terminal halt

The four checks are one host translation unit. The helper drives a controller
from `default_config` to `normal_active`, which is the state in which the cycle
counter may advance. The controller uses the reference schedule and one 32-byte
sync slot.

```cpp
#include "auto_net/ch33_flexray.hpp"

#include <array>

#include "test_support.hpp"

namespace {

using embedded::u32;
using embedded::u8;

using embedded::proto::auto_net::AutoNetError;
using embedded::proto::auto_net::FlexRayController;
using embedded::proto::auto_net::FlexRaySlot;
using embedded::proto::auto_net::FrChannel;
using embedded::proto::auto_net::FrCycleConfig;
using embedded::proto::auto_net::FrEvent;
using embedded::proto::auto_net::FrFrame;
using embedded::proto::auto_net::FrSegment;
using embedded::proto::auto_net::MacroTick;
using embedded::proto::auto_net::PocState;

constexpr MacroTick kTick{80'000'000u, 80'000'000u, 80u};
constexpr FrCycleConfig kCycle{60u, 50u, 80u, 5u, 10u, 1590u};
constexpr FlexRaySlot kSync1{1u, 32u, FrSegment::static_segment,
                             FrChannel::a, true, false};

void reach_normal_active(FlexRayController& poc) {
  CHECK(poc.configure_startup(2u, 3u).has_value());
  CHECK(poc.add_slot(kSync1).has_value());
  CHECK(poc.step(FrEvent::config_request).has_value());
  CHECK(poc.step(FrEvent::config_complete).has_value());
  CHECK(poc.step(FrEvent::startup_request).has_value());
  for (u8 i = 0u; i < 6u; ++i) {
    CHECK(poc.step(FrEvent::startup_round).has_value());
  }
  CHECK(poc.step(FrEvent::startup_complete).has_value());
  CHECK(poc.state() == PocState::normal_active);
}

void check_cycle_counter() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  reach_normal_active(poc);
  for (u32 i = 0u; i < 63u; ++i) {
    CHECK(poc.advance_cycle().has_value());
  }
  CHECK(poc.cycle_count() == 63u);
  CHECK(poc.advance_cycle().has_value());
  CHECK(poc.cycle_count() == 0u);

  FlexRayController ready{kTick, FrChannel::a, kCycle};
  CHECK(ready.configure_startup(2u, 3u).has_value());
  CHECK(ready.add_slot(kSync1).has_value());
  CHECK(ready.step(FrEvent::config_request).has_value());
  CHECK(ready.step(FrEvent::config_complete).has_value());
  CHECK(ready.state() == PocState::ready);
  const auto refused = ready.advance_cycle();
  CHECK(!refused.has_value());
  if (!refused.has_value()) {
    CHECK(refused.error() == AutoNetError::poc_transition);
  }
  CHECK(ready.cycle_count() == 0u);
}

void check_header_crc_flip() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  FrFrame frame{};
  frame.frame_id = 1u;
  frame.payload_words = 16u;
  std::array<u8, 64> wire{};
  CHECK(poc.encode_frame(frame, wire).has_value());
  wire[1] = static_cast<u8>(wire[1] ^ 0x01u);
  const auto rejected = poc.decode_frame(wire);
  CHECK(!rejected.has_value());
  if (!rejected.has_value()) {
    CHECK(rejected.error() == AutoNetError::bad_crc);
  }
}

void check_slot_overrun() {
  FlexRayController poc{MacroTick{}, FrChannel::a, kCycle};
  constexpr FlexRaySlot big_slot{7u, 254u, FrSegment::static_segment,
                                 FrChannel::both, false, false};
  CHECK(poc.add_slot(big_slot).has_value());
  const auto result = poc.validate_cycle();
  CHECK(!result.has_value());
  if (!result.has_value()) {
    CHECK(result.error() == AutoNetError::slot_overrun);
  }
}

void check_halt_terminal() {
  FlexRayController poc{kTick, FrChannel::a, kCycle};
  CHECK(poc.step(FrEvent::halt_request).has_value());
  CHECK(poc.state() == PocState::halt);
  const auto recovery = poc.step(FrEvent::sync_recovered);
  CHECK(!recovery.has_value());
  if (!recovery.has_value()) {
    CHECK(recovery.error() == AutoNetError::poc_transition);
  }
  const auto second_halt = poc.step(FrEvent::halt_request);
  CHECK(!second_halt.has_value());
  if (!second_halt.has_value()) {
    CHECK(second_halt.error() == AutoNetError::poc_transition);
  }
  const auto frozen = poc.advance_cycle();
  CHECK(!frozen.has_value());
  if (!frozen.has_value()) {
    CHECK(frozen.error() == AutoNetError::poc_transition);
  }
  CHECK(poc.step(FrEvent::reset).has_value());
  CHECK(poc.state() == PocState::default_config);
}

}  // namespace

int main() {
  check_cycle_counter();
  check_header_crc_flip();
  check_slot_overrun();
  check_halt_terminal();
  return embedded::test::finish("exercise-5-snippets");
}
```

The wrap check advances 63 times, observes 63, advances once more, and observes
0. A counter that wraps at 255 would fail the last check; one that wraps at 64
but stores the result in a signed type could fail when the value is compared.
The `ready` controller proves the second half of the contract: the counter is
not a free-running software variable, and `advance_cycle()` in `ready` returns
`poc_transition` with the count unchanged.

The CRC check flips bit 0 of byte 1, which is the low byte of the frame ID. The
header CRC covers the frame ID, so `decode_frame()` returns `bad_crc`, not
`bad_frame`. The distinction matters: `bad_frame` would mean the identifier is
semantically invalid, while `bad_crc` means the received bits do not match the
protected header. The decoder checks the header CRC before it trusts the
payload length because a corrupted length would move the trailer offset past the
end of the received buffer. The header CRC protects the length, so a bad length
is rejected at the header and the length is used only after the protected bits
agree.

The second half of the question is about fault naming, not safety. `receive()`
checks the slot's channel against the received channel before it decodes,
because `decode_frame()` seeds the trailer CRC from the controller's own
channel. A frame received on B and decoded by an A controller is therefore
likely to fail as `bad_crc`; the channel check turns that into
`channel_mismatch`, which names the wiring or slot assignment instead of the
bytes, and skips a decode that cannot succeed. The host test's `wrong_channel`
check drives exactly this: slot 61 is assigned to channel A, the receiver
reports channel B, and `receive()` returns `channel_mismatch` before
`decode_frame()` runs.

The overrun check adds a well-formed 254-byte slot to a legal schedule.
`validate_cycle()` passes the oscillator, segment, and cycle-length checks and
then compares the 265-macrotick requirement against the 50-macrotick slot. The
error is `slot_overrun`, which tells the integrator to resize the slot or shrink
the frame; `bad_cycle` would send them to the segment arithmetic instead.

The halt check enters `halt` with a global `halt_request`, then tries sync
recovery, a second halt request, and a cycle advance. All three return
`poc_transition`; the second halt is refused because `halt` is already terminal,
not because the request is illegal from every state. Only `reset` leaves, and it
returns to `default_config`. The check also proves that `advance_cycle()` cannot
move the six-bit counter while the POC is halted, so a frame cannot be stamped
with a cycle that the cluster is not running.