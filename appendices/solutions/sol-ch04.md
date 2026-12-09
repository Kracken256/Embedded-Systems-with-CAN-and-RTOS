### Chapter 4 — DMA Memory Ordering

#### Exercise 1 — Bandwidth and deadline

The transfer is 512 bytes on a 32-bit AHB at \(f_{\text{HCLK}} = 170\ \text{MHz}\). Three masters compete, each beat pays two wait states, and arbitration adds one cycle per beat. The raw beat rate is four bytes per clock, so the effective bandwidth of one master is

$$
B_{\text{eff}} = \frac{4\,f_{\text{HCLK}}}{M_{\text{asters}}\,(1 + w_s + a)}
= \frac{4 \times 170\times10^6}{3 \times (1 + 2 + 1)}
= \frac{680\times10^6}{12}
= 56.67\times10^6\ \text{B/s}.
$$

The transfer time follows from the byte count:

$$
T_{\text{transfer}} = \frac{N_{\text{bytes}}}{B_{\text{eff}}}
= \frac{512}{56.67\times10^6}
= 9.04\ \mu\text{s}.
$$

The worst-case response adds the arbitration boundary before the first beat and charges every beat the full three-master round:

$$
R_{\text{transfer}} =
\left(\left\lceil \frac{512}{4} \right\rceil + 1\right)
\frac{3 \times (1 + 2 + 1)}{170\times10^6}
= (128 + 1)\frac{12}{170\times10^6}
= \frac{1548}{170\times10^6}
= 9.11\ \mu\text{s}.
$$

The M7 handoff maintains the cache one 32-byte line at a time. A 512-byte buffer spans

$$
N_{\text{lines}} = \left\lceil \frac{512}{32} \right\rceil = 16
$$

lines, so

$$
T_{\text{handoff}} =
\frac{c_{\text{dmb}} + N_{\text{lines}}\,c_{\text{cache}}}{f_{\text{HCLK}}}
= \frac{2 + 16 \times 32}{170\times10^6}
= \frac{514}{170\times10^6}
= 3.02\ \mu\text{s}.
$$

If the deadline covers the transfer and the CPU-side handoff, the total is

$$
T_{\text{total}} = R_{\text{transfer}} + T_{\text{handoff}}
= 9.11 + 3.02 = 12.13\ \mu\text{s}.
$$

The 20-microsecond deadline holds with \(20 - 12.13 = 7.87\ \mu\text{s}\) of margin, or 39.4 percent. The margin belongs to the worst case, not the average: if a fourth master is added later, the response term rises from \(3 \times 4 = 12\) to \(4 \times 4 = 16\) cycles per beat, \(R_{\text{transfer}}\) becomes \(129 \times 16 / 170\times10^6 = 12.14\ \mu\text{s}\), and the total becomes \(15.16\ \mu\text{s}\). The deadline still holds, but the margin falls to 4.84 microseconds. A budget that used the 9.04-microsecond average would have hidden that growth.

#### Exercise 2 — Register decode

Write `CCR = 0x0000_00D1` as 16 bits:

```text
bit  15 14 13 12 11 10  9  8  7  6  5  4  3  2  1  0
val   0  0  0  0  0  0  0  0  1  1  0  1  0  0  0  1
```

The decoded fields are:

| Field | Bits | Value | Meaning |
| :---- | :--- | :---- | :------ |
| `EN` | `[0]` | 1 | Channel enabled |
| `DIR` | `[4]` | 1 | Memory-to-peripheral |
| `CIRC` | `[5]` | 0 | Normal mode, not circular |
| `PINC` | `[6]` | 1 | Peripheral address increments |
| `MINC` | `[7]` | 1 | Memory address increments |
| `PSIZE` | `[9:8]` | 00 | 8-bit peripheral transfers |
| `MSIZE` | `[11:10]` | 00 | 8-bit memory transfers |
| `PRIO` | `[13:12]` | 00 | Low priority |
| `MEM2MEM` | `[14]` | 0 | Not memory-to-memory mode |

`CNDTR = 0x0000_0040` is 64 data items. Because both `PSIZE` and `MSIZE` are 00, each item is one byte, so the remaining payload is

$$
N_{\text{remaining}} = 64 \times 1 = 64\ \text{B}.
$$

If the design intended 32-bit items, `PSIZE` and `MSIZE` would both have to be 10, which adds `0x0A00` to `CCR`; the given value does not, and 64 items would then mean 256 bytes. The given register says 64 bytes.

`ISR = 0x0000_0007` sets bits 0, 1, and 2:

| Field | Bit | Value | Meaning |
| :---- | :-- | :---- | :------ |
| `GIF1` | `[0]` | 1 | At least one channel-1 event is pending |
| `TCIF1` | `[1]` | 1 | Transfer complete |
| `HTIF1` | `[2]` | 1 | Half transfer |
| `TEIF1` | `[3]` | 0 | No transfer error |

The direction is memory-to-peripheral, and `CIRC = 0` means the channel is in normal mode.

Two consistency checks matter. First, both increment bits are set while `MEM2MEM = 0`. For a normal memory-to-peripheral transfer from a buffer to a fixed peripheral data register, the memory address increments and the peripheral address stays fixed, so the correct value would be `CCR = 0x0000_0091` (`EN | DIR | MINC`). The given `0xD1` adds `PINC`. That combination is legal hardware only if the destination peripheral really expects an incrementing address, which a UART data register does not. If the intent was a memory-to-memory copy, `MEM2MEM` must also be set; with `MEM2MEM = 0`, the descriptor is misconfigured for either normal use.

Second, in normal mode a completed transfer clears `EN` and leaves `CNDTR = 0`. The snapshot has `EN = 1`, `CNDTR = 64`, and `TCIF1 = 1`, so it cannot be a channel that has just finished. The consistent reading is a channel that was re-armed (reload `CNDTR`, set `EN`) before the stale flags were cleared, or a register snapshot taken across a re-arm. Firmware should clear the flags before re-arming and should never poll a flag it has not cleared.

The exact `IFCR` value that clears transfer-complete and half-transfer without writing the global-clear bit is

$$
\text{IFCR} = 2^1 + 2^2 = 0x0000_0006.
$$

Bit 0 (`CGIF1`) is zero in that write, so the global flag is not cleared directly. On STM32G4 `GIF1` is the logical OR of `TCIF1`, `HTIF1`, and `TEIF1`; once the two source flags fall, `GIF1` falls with them. There is no write that clears the sources and leaves the OR standing, because the OR is combinational.

#### Exercise 3 — Double-buffer ownership

Start from the default state of `DoubleBuffer<u32, 8>`: `write_index_ = 0`, `read_index_ = 0`, `write_ready_ = false`, `published_ = false`, `publish_count_ = 0`, `swap_count_ = 0`. The call sequence and the state after each call are:

| Step | Call | `write_index_` | `read_index_` | `write_ready_` | `published_` | `publish_count_` | `swap_count_` | Result |
| :--- | :--- | :------------- | :------------ | :------------- | :----------- | :--------------- | :------------ | :----- |
| 0 | initial state | 0 | 0 | false | false | 0 | 0 | — |
| 1 | `swap()` | 0 | 0 | false | false | 0 | 0 | false |
| 2 | `read_span()` | 0 | 0 | false | false | 0 | 0 | empty span |
| 3 | `publish()` | 0 | 0 | false | false | 0 | 0 | false |
| 4 | `write_span()` | 0 | 0 | true | false | 0 | 0 | span over half 0 |
| 5 | `publish()` | 1 | 0 | false | true | 1 | 0 | true |
| 6 | `publish()` | 1 | 0 | false | true | 1 | 0 | false |
| 7 | `write_span()` | 1 | 0 | true | true | 1 | 0 | span over half 1 |
| 8 | `publish()` | 1 | 0 | true | true | 1 | 0 | false |
| 9 | `swap()` | 1 | 0 | true | false | 1 | 1 | true |
| 10 | `publish()` | 0 | 1 | false | true | 2 | 1 | true |
| 11 | `swap()` | 0 | 1 | false | false | 2 | 2 | true |
| 12 | `swap()` | 0 | 1 | false | false | 2 | 2 | false |

The test that produces this table is:

```cpp
void test_double_buffer_ownership() {
  embedded::hal::DoubleBuffer<embedded::u32, 8> buffer;

  CHECK(!buffer.swap());
  CHECK(buffer.read_span().empty());
  CHECK(!buffer.publish());

  auto first = buffer.write_span();
  CHECK(first.size() == 8u);
  CHECK(buffer.publish());
  CHECK(!buffer.publish());

  auto second = buffer.write_span();
  CHECK(second.size() == 8u);
  CHECK(!buffer.publish());
  CHECK(buffer.swap());
  CHECK(buffer.publish());
  CHECK(buffer.swap());
  CHECK(!buffer.swap());
}
```

Step 1 proves that `swap()` cannot succeed without a published half. Step 3 proves that `publish()` cannot succeed before a `write_span()`. Steps 6 and 8 prove that `publish()` cannot succeed twice without an intervening `swap()`.

Step 8 is the important one. `write_span()` sets `write_ready_ = true` and leaves `write_index_ = 1`, so the producer has a half ready. But `published_` is still true from step 5: `read_index_ = 0`, and the consumer owns half 0. If `publish()` succeeded, it would execute `read_index_ = 1`, replacing the consumer's half with the producer's next half. The consumer's next `read_span()` would return half 1 while the producer started overwriting half 0, so the frame the consumer was reading would be lost or mixed. The `published_` flag is therefore the consumer's ownership token, not a duplicate of `write_ready_`; only `swap()` clears it.

Step 9 shows the correct handshake. `swap()` clears `published_` but leaves `write_ready_ = true`, because the producer's pending half 1 is still valid. Step 10 can then publish that half, sets `read_index_ = 1`, toggles `write_index_` to 0, and increments `publish_count_` to 2. Step 11 releases half 1, and step 12 fails because there is no published half left. The test fails if any of the five rejection checks returns true, if either span has the wrong size, or if the two successful publishes are not paired with a successful swap.

#### Exercise 4 — Stale UART frame

The handler polls `DMA_ISR.GIF1`, reads the 64-byte buffer at `-O2` on a Cortex-M7, and clears `GIF1` with `IFCR.CGIF1`. The buffer is in DMA-capable SRAM, so the CCM-address pitfall does not apply. Two operations are missing, and a third is in the wrong position for a circular channel.

1. **Missing acquire after the flag load.** The compiler may hoist the payload loads above the polling loop because it cannot see that the DMA engine writes the buffer. The core may also commit an independent payload load before the flag load becomes visible. Insert a `DMB SY` plus a compiler barrier after `GIF1` is observed and before any payload load. In C++20 this is `std::atomic_thread_fence(std::memory_order_acquire)` on the flag's atomic, or an explicit `OrderingBarrier::acquire()` in this book's model.

2. **Missing D-cache invalidate.** A 64-byte buffer aligned to 32 bytes spans two lines. The DMA engine writes SRAM and does not touch the D-cache, so a valid clean line can still hold the previous frame. After the acquire and before the payload loads, write `SCB->DCIMVAC` for the line at `buffer + 0` and for the line at `buffer + 32`, or use `SCB->DCISW` for a set/way invalidate. Follow the maintenance with `DSB` so the invalidation completes; add `ISB` as a safe pipeline flush.

3. **The clear must not run before the copy.** Clearing `GIF1` first acknowledges a completion the CPU has not consumed, and a second completion during the copy is then erased. Clearing after the copy is correct only if the channel cannot complete another transfer during the copy. In circular mode it can, so the single buffer needs a double buffer; the flag then selects the half and the handler clears the flag before processing the captured half while the DMA engine writes the other half.

Before the channel is armed, the receive buffer must also be cleaned and invalidated. If a dirty CPU line covers the buffer when the DMA engine starts writing, the line can be evicted later and overwrite the new data in SRAM. The pre-arm sequence is clean, then invalidate, then `DSB`, then set `CCR.EN`. The buffer must be 32-byte aligned so that the invalidate does not touch a neighbouring object.

The corrected single-frame sequence is:

```text
  poll: load DMA_ISR
        if GIF1 = 0: poll
        acquire barrier                 DMB SY and compiler barrier
        DCIMVAC <- &buffer[0]           invalidate line 0
        DCIMVAC <- &buffer[32]          invalidate line 1
        DSB                             wait for invalidation
        ISB                             refill pipeline
        copy 64 bytes to local frame    payload loads now see SRAM
        IFCR <- 0x0000_0001             clear CGIF1 after the copy
        process the local frame
```

For a circular stream, the last two steps become: clear the flag for the half just captured, copy that half, then release it for reuse; the DMA engine writes the other half throughout. That is the ping-pong protocol, and it removes the single-buffer race.

A host test distinguishes the two missing operations with a fake cache and a trace. Model SRAM and a one-line cache holding a valid copy of the previous frame. The fake DMA writes the new frame into SRAM but leaves the cache line valid and stale. The invalidate hook drops the line; the next load misses and copies the new SRAM contents. The `OrderingBarrier` hook appends `A` when the acquire runs, and the payload copy appends `R`. The expected trace is `F`, `A`, `I`, `R`, and the expected payload is the new frame.

A missing acquire leaves the trace as `F`, `I`, `R`: the data check may still pass because the fake cache was invalidated, but the order assertion fails. A missing invalidate leaves the trace as `F`, `A`, `R`, or `F`, `A`, `I` absent while `R` returns the stale cache line: the order assertion passes and the payload assertion fails. If both are missing, both assertions fail, and the test reports the first failure without proving which operation was omitted; run the two single-fault variants to localize it.

#### Exercise 5 — SPSC proof and linearization

The ring has \(N = 8\), \(H = 13\), and \(T = 9\). The occupancy is

$$
H - T = 13 - 9 = 4,
$$

so four items are queued. The producer's slot is

$$
h = H \operatorname{mod} N = 13 \operatorname{mod} 8 = 5,
$$

and the consumer's slot is

$$
t = T \operatorname{mod} N = 9 \operatorname{mod} 8 = 1.
$$

The capacity invariant is \(0 \le H - T \le N - 1 = 7\), and \(4 \le 7\) holds.

For a push, the precondition is \(H - T < N - 1\), because one slot is reserved to distinguish full from empty. Here \(4 < 7\), so the push is legal. The producer writes slot 5, then release-stores \(H = 14\). The consumer's occupied window before the push is \(T, \ldots, H - 1 = 9, 10, 11, 12\), which maps to slots 1, 2, 3, and 4. Slot 5 is outside that window, so the push cannot overwrite an unconsumed item. After the release, the occupancy is \(14 - 9 = 5 \le 7\), so the invariant is preserved.

For a pop, the precondition is \(T < H\), and \(9 < 13\) holds. Slot 1 holds item 9. That item was published when the producer's release store advanced \(H\) to 10. The consumer's acquire load observes \(H = 13\), which is at least 10, so the release/acquire pair makes the item's payload visible. The pop reads slot 1 and release-stores \(T = 10\); the occupancy becomes \(13 - 10 = 3\), and the next consumer slot is \(10 \operatorname{mod} 8 = 2\).

A pop cannot read a partially written slot. The producer writes slot 5 before it publishes \(H = 14\), and the consumer at \(T = 9\) can read only slots 1 through 4. The consumer reaches slot 5 only when \(T = 13\), and at that point the acquire load must observe \(H \ge 14\) for the slot to be in the window, which means the push's release store has completed and the payload store is visible. The release/acquire pair closes the window on both sides: the consumer never reads a slot whose payload store is still in flight, and the producer never writes a slot the consumer is reading.

The linearization points are the release stores that publish the counters:

- push: the release store \(H: 13 \rightarrow 14\);
- pop: the release store \(T: 9 \rightarrow 10\).

The acquire load of \(H\) is the observation point, not the push's linearization point. The producer and consumer never write the same counter: the producer owns \(H\), the consumer owns \(T\), and each reads the other's counter only with acquire semantics.

On the M7, the same abstract proof needs cache maintenance on the payload and a non-cached control block. If the CPU is the producer and the DMA engine is the consumer, the CPU must clean each payload line with `DCCMVAC` and execute `DSB` before the release store to \(H\); otherwise the DMA engine reads stale SRAM. The word that holds \(H\) must live in DMA-capable, non-cached SRAM: a release store to a cacheable \(H\) can sit dirty, and the DMA engine will not observe the publication. If the CPU is the consumer and the DMA engine is the producer, the CPU must acquire-load \(H\) from non-cached SRAM, or invalidate its line before the load, then invalidate each payload line with `DCIMVAC`, execute `DSB`, and only then read the slot. The linearization points do not move: the release store still publishes, and the acquire load still observes, but the cache maintenance and its `DSB` must be ordered before the release or after the acquire, never in the middle of the payload copy.