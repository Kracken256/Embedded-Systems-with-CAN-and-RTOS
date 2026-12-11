## DMA Memory Ordering

::: {.chaptermeta}
Chapter 4 of 37 · Volume I · test_ch04
:::

A UART interrupt fires, the handler reads the completion flag, and the payload it copies is one frame old. The flag said "new data"; the bytes said "last week". The fault is not in the UART or the DMA channel: the DMA engine and the CPU share SRAM, and no cache makes one side's writes visible to the other. Correct firmware transfers ownership at a defined instant and orders payload against flag with barriers. This chapter derives that contract from the STM32G4 bus matrix, builds a C++20 channel and double-buffer model, and proves the lock-free queue that carries the frames.

::: {.designcard title="Core invariant"}
DMA and CPU share memory; ordering is enforced by ownership transfer and barriers, not by the compiler or by a cache that neither side controls.
:::

The primary target is an ARM Cortex-M4F with no data cache; the Cortex-M7 case is stated explicitly where it changes the solution. The DMA model is the STM32G4 channel model: `DMA_CCR`, `DMA_CNDTR`, `DMA_CPAR`, `DMA_CMAR`, `DMA_ISR`, `DMA_IFCR`, and the `DMAMUX` request router. The buffer protocol is a single-producer/single-consumer ring with release/acquire publication. The code is header-only, testable on the host, and free of exceptions, RTTI, and dynamic allocation.

### Learning Objectives

By the end of this chapter the reader can:

1. Decompose an STM32G4 transfer into masters, slaves, arbitration rounds, and wait states, and compute effective bandwidth at a stated clock.
2. Decode the DMA channel registers that define a transfer: `CCR` direction, circular mode, pointer increments, transfer size, and priority; `CNDTR` as the item counter; `CPAR` and `CMAR` as the address pair; `ISR` and `IFCR` as the interrupt and clear interface.
3. Distinguish the Cortex-M4F path, where the compiler and posted write buffer still reorder, from the Cortex-M7 path, where `SCB->DCIMVAC`, `SCB->DCCMVAC`, `SCB->DCCSW`, `DSB`, and `ISB` are part of the handoff.
4. Map C++20 `std::atomic` orders onto ARM barriers: relaxed to no barrier, acquire to `LDR` plus `DMB SY` on ARMv7-M (or `LDAR` on ARMv8-M), release to `STR` plus `DMB SY` (or `STLR`), and sequentially consistent to `DMB SY` plus a compiler barrier.
5. Prove the single-producer/single-consumer ring invariants \(0 \le H - T \le N - 1\), monotonic indices, no lost item, no duplicate, and no read of a partially written slot, and identify the linearization points.
6. Implement and test `DmaDescriptor`, `DmaChannel`, `DoubleBuffer`, and `OrderingBarrier`, and diagnose a stale UART frame by locating the missing ownership transfer or barrier.

### The Problem

#### Problem — the UART receive buffer that returns last week's bytes

A production gateway receives configuration frames on a UART. The DMA channel runs in circular mode: `CPAR` points at the UART data register, `CMAR` at a 64-byte SRAM buffer, `CNDTR` is 16, and completion sets a flag the CPU polls. On the line, one device in twenty delivers a frame that mixes the previous frame's first four bytes with the current frame's last sixty; another delivers a frame already processed. The failure is load-dependent, vanishes under the debugger, and never reproduces in a unit test that writes flag and buffer from one thread.

The receive path has this exact load/store sequence. The producer is the DMA engine; the consumer is the CPU interrupt handler.

```text
producer: DMA channel, peripheral-to-memory, circular
  D1  mem[0..63] <- UART->RDR       16 word beats, posted through the matrix
  D2  DMA_ISR.GIF1 <- 1             transfer-complete flag, posted write

consumer: CPU handler
  L1  status <- DMA_ISR            load the completion flag
  L2  repeat L1 while GIF1 = 0
  L3  frame[0..63] <- mem[0..63]   payload loads
```

There is no ordering relationship between the payload beats of D1 and the flag write of D2 at the bus level, or between the flag load of L1 and the payload loads of L3 in the C++ abstract machine. The compiler may hoist L3 above the polling loop of L1 because the language does not know a DMA engine exists. The peripheral bridge may make the flag visible before the final data beat reaches SRAM. Each mechanism produces the same symptom by a different route.

On the reference Cortex-M4F there is no data cache, but there is still a store buffer, a bus-matrix write buffer, and a compiler that does not know `mem` changes behind its back. A `volatile` flag fixes one narrow thing: every flag access becomes a real load or store. It does not order the payload. A `volatile` flag and a plain buffer let the compiler move the buffer load before the flag load, and the ARMv7-M memory model lets the core commit it there. The handler sees `GIF1 == 1` and reads a slot the DMA engine has not finished writing.

On a Cortex-M7 the failure is easier to see and harder to excuse. A 32-byte D-cache line covering the buffer may hold a clean, valid copy of the previous frame. The DMA engine writes SRAM directly. The CPU load hits the stale line and returns old bytes although SRAM holds new bytes. No amount of `volatile` changes that state. The line must be invalidated after the flag is observed and before the payload is read.

The failure is not a UART bug. The same sequence appears in every DMA channel: ADC streams, SPI frames, CAN message-RAM copies, and memory-to-memory table updates. Until the DMA engine publishes completion, the buffer belongs to the DMA engine and the CPU must not read it. After the CPU observes completion, the buffer belongs to the CPU and the DMA engine must not write it until the CPU returns it. A flag without a barrier is a rumour of ownership transfer, not a transfer.

### The Solution

The solution has three parts: an ownership token, a pair of barriers, and, on a cached core, cache maintenance. The token is the completion flag. On a DMA receive channel the controller supplies the release side by asserting completion only after the final data beat is accepted; a CPU producer supplies it explicitly before enabling the channel. The consumer's acquire orders the flag load before every payload load. The invariant is one sentence: the DMA channel may write the buffer only while it owns it, the CPU may read it only after it has acquired ownership, and the flag transition is the only point at which ownership changes.

The producer side for a hardware DMA channel is the controller's completion indication. When the CPU fills a transmit buffer, it must supply the release itself:

```text
producer A: DMA completion, after the final payload beat
  payload beats accepted by SRAM
  hardware sets DMA_ISR.GIF1      publish ownership to the CPU

producer B: CPU fills a buffer for the DMA engine
  clean D-cache lines             Cortex-M7 only
  DSB                             wait for the clean to complete
  DMB                             order payload stores before the start
  DMA_CCR.EN <- 1                 start the channel
```

The consumer side is:

```text
consumer: CPU handler
  if DMA_ISR.GIF1 = 0: return
  DMB                         order the flag load before the payload loads
  invalidate mem cache lines  Cortex-M7 only
  DSB                         wait for the invalidate to complete
  word <- mem[0]              payload now owned by the CPU
```

On Cortex-M4F the consumer's acquire is a `DMB` plus a compiler barrier. On Cortex-M7 the same `DMB` is necessary but not sufficient: clean the D-cache before the DMA engine reads CPU-written data, and invalidate it before the CPU reads DMA-written data. Clean by address with `SCB->DCCMVAC`, or by set/way with `SCB->DCCSW`; invalidate with `SCB->DCIMVAC` or `SCB->DCISW`; `SCB->DCCISW` does both. Follow each with `DSB`. `ISB` is required when the maintenance changes the instruction stream and is a safe extra flush after a D-cache invalidate.

The protocol also fixes circular-buffer bookkeeping. `CNDTR` counts data items, and only the DMA engine decrements it; the CPU reads it as a diagnostic. The number of items the CPU may consume comes from the transfer-complete interrupt, the half-transfer interrupt, or the software write index, never from a racing `CNDTR` read. In circular mode the channel reloads `CNDTR` from its programmed value, so the handler must distinguish "half the buffer is ready" from "the buffer has wrapped". That is the ping-pong protocol: the same ownership argument applied to two halves.

The C++20 implementation makes the argument testable. `DmaDescriptor` validates the address pair, the byte count, and the direction before a channel is armed. `DmaChannel` moves the descriptor through `idle`, `armed`, `complete`, and `error`, and keeps a four-word register shadow so the host can assert the `CCR`, `CNDTR`, `CPAR`, and `CMAR` values. `DoubleBuffer` transfers ownership of one half at a time: `write_span()` marks the producer's half writable, `publish()` hands it to the consumer and flips the write side, `read_span()` exposes the last published half, and `swap()` is the consumer's acknowledgement that returns the older half. `OrderingBarrier` records the call order on the host and emits `dmb sy`, `dsb sy`, and `isb` on the target. The test asserts the order, not the intention.

::: {.insight title="A flag is a token, not a notification"}
A completion flag is meaningful only if the payload it announces is ordered before it. Without the release barrier the flag says "the transfer has started to finish"; without the acquire barrier the read says "the CPU has started to consume". Ownership transfer is the real subject; the flag is only the visible token.
:::

### Theoretical Foundations & Hardware Architecture

#### The STM32G4 bus matrix

The STM32G4 is built around a multi-master bus matrix. The Cortex-M4F core connects through the I-bus for instruction fetch, the D-bus for data, and the S-bus for the system region that contains private peripherals. DMA1 and DMA2 are separate AHB masters. The matrix arbitrates between these masters and routes each access to SRAM, CCM SRAM, the AHB peripherals, or the APB bridges. CCM SRAM is CPU-only: it is tightly coupled to the core, not on the DMA matrix, and a DMA descriptor must never point into it. The reference part places 128 KiB of DMA-capable SRAM at `0x2000_0000` and 32 KiB of CCM SRAM at `0x1000_0000`; the distinction is a hardware property, not a software convention.

Arbitration is why bandwidth is not simply the clock frequency. Each master presents a beat, the matrix chooses a winner, and the loser waits. The choice is governed by `DMA_CCR.PRIO` and the matrix's fixed priority between CPU buses and DMA masters. A high-priority DMA channel can starve the CPU's D-bus; a low-priority channel can be starved by instruction fetch. Wait states also depend on the slave: SRAM has a small access latency, the AHB and APB bridges add cycles, and flash adds wait states to instruction fetch. A bandwidth statement that omits arbitration and wait states is a marketing number.

The matrix also carries the ordering problem. A DMA write to SRAM and a CPU read of the same address are independent transactions. The matrix does not promise that a peripheral flag write becomes visible in the same order as the payload beats that preceded it. The AHB-to-peripheral bridge may post the flag while the last data beat is still in flight. The programmer therefore needs a release before the flag and an acquire after it.

#### The DMA channel model

A channel is configured by four registers. `DMA_CCR` carries `EN`, `DIR`, `CIRC`, `PINC`, `MINC`, `PSIZE`, `MSIZE`, `PRIO`, and `MEM2MEM`. `DMA_CNDTR` carries the number of data items still to transfer; with 32-bit `PSIZE`/`MSIZE`, a 64-byte frame programs `CNDTR` to 16. `DMA_CPAR` carries the peripheral address; `DMA_CMAR` carries the memory address. `DMA_ISR` carries `GIF`, `TCIF`, `HTIF`, and `TEIF` for each channel, and `DMA_IFCR` is the write-only clear interface for the same flags.

Circular mode changes the ownership rhythm. In normal mode the channel clears `EN` when `CNDTR` reaches zero and the CPU must reconfigure or re-arm it. In circular mode the channel reloads `CNDTR` and keeps `EN` set; transfer-complete marks a wrap, and half-transfer marks the midpoint. The two interrupts say "half the buffer is yours" and "the other half is yours". Ignoring half-transfer halves the rate and may read the half the DMA engine is writing.

The channel also has a request router. `DMAMUX_CCR` selects the peripheral request that drives the channel (`DMAREQ_ID`), the synchronization input and polarity (`SYNC_ID`, `SE`, `SPOL`), the synchronization-overrun and event-generation enables (`SOE`, `EGE`), and the request count per event (`NBREQ`). The router lets one DMA controller serve many peripherals without a crossbar per channel. It is also a source of configuration errors: a channel with the right `CPAR`, `CMAR`, and `CNDTR` but the wrong `DMAREQ_ID` will arm, report no error, and transfer nothing.

#### The cache question: M4F versus M7

The Cortex-M4F reference core has no data cache. Every payload load and store is an explicit bus transaction. That does not make the core sequentially consistent. The compiler reorders, the store buffer reorders, and the bus matrix reorders independent transactions. `DMB` is therefore still required: it does not flush a cache, it constrains the order in which explicit accesses become visible.

The Cortex-M7 adds a D-cache and an I-cache. The D-cache is write-back and write-allocate by default, so a CPU store may leave a dirty line that never reaches SRAM until eviction; the DMA engine then reads stale SRAM. Symmetrically, a DMA write bypasses the D-cache, so a CPU load can hit a stale valid line. The M7 handoff therefore has four operations rather than two:

- before the DMA engine reads a CPU-written buffer: clean the D-cache lines with `SCB->DCCMVAC` or `SCB->DCCSW`, then `DSB`;
- before the CPU reads a DMA-written buffer: invalidate the D-cache lines with `SCB->DCIMVAC` or `SCB->DCISW`, then `DSB` and `ISB`;
- around the flag: release before the flag store, acquire after the flag load;
- if the buffer address or the vector table changes how the core fetches instructions: `ISB` after the change.

`SCB->DCIMVAC` invalidates by address; `SCB->DCCMVAC` cleans by address; `SCB->DCCSW` cleans by set and way; `SCB->DCCISW` cleans and invalidates by set and way. The by-address forms are the precise choice for a single buffer; the set/way form suits whole-cache maintenance. The `DSB` waits for the cache controller before the DMA engine starts or the payload is read.

#### Memory ordering and the C++20 atomics

ARMv7-M is weakly ordered. The architecture guarantees that a load or store to a single address is atomic and that a dependent load observes its address dependency, but not order between independent accesses. C++20 exposes the same distinction through `std::memory_order`. On ARMv7-M the acquire and release forms are `LDR`/`STR` plus `DMB SY`; `LDAR`/`STLR` and `ISH` belong to ARMv8-M and the multi-core A/R profile. The mapping is:

| C++20 order | ARM instruction | Barrier required | Use in the DMA handoff |
| :---------- | :-------------- | :--------------- | :-------------------- |
| `relaxed` | plain `LDR`/`STR` | none | ring index arithmetic inside one owner |
| `acquire` | `LDR` + `DMB SY` on ARMv7-M; `LDAR` on ARMv8-M | `DMB SY` after the load on ARMv7-M | consumer observes the completion flag |
| `release` | `STR` + `DMB SY` on ARMv7-M; `STLR` on ARMv8-M | `DMB SY` before the store on ARMv7-M | producer publishes the completion flag |
| `acq_rel` | `DMB SY` between on ARMv7-M; `LDAR`/`STLR` pair on ARMv8-M | `DMB SY` both sides on ARMv7-M | read-modify-write ownership token |
| `seq_cst` | `DMB SY` plus compiler barrier | `DMB SY` both sides | rare, used when two tokens interact |

The three barriers have different jobs. `DMB` orders explicit memory accesses but does not wait for them; it is the tool for publication and observation. `DSB` waits until preceding accesses and cache maintenance have completed; it is the tool before starting a DMA engine or after cache maintenance. `ISB` flushes the pipeline and is required when the write changes the instruction stream, vector table, or cache configuration. A `DMB` is not a `DSB`, and an `ISB` is not a substitute for either.

`volatile` appears nowhere in this mapping. The C++ standard defines it as an observable side effect; it says nothing about inter-thread ordering, and it does not force a barrier on ARM. Every publication in the implementation uses either `std::atomic` with release/acquire or an explicit `OrderingBarrier`, and every payload is a plain array. The one place `volatile` is legitimate is the peripheral register, where the hardware may change the value without a store; even there, ordering comes from the barrier, not the keyword.

### Mathematical Derivation

#### 1. Transfer time and effective bandwidth

A transfer of \(N_{\text{bytes}}\) bytes is a sequence of 32-bit AHB beats. With \(M_{\text{asters}}\) competing masters, \(w_s\) wait states per beat, and \(a\) arbitration cycles per beat, the effective bandwidth seen by one master is the raw beat rate divided by the number of masters and the per-beat overhead:

$$
T_{\text{transfer}} = \frac{N_{\text{bytes}}}{B_{\text{eff}}},
\qquad
B_{\text{eff}} = \frac{4\,f_{\text{HCLK}}}{M_{\text{asters}}\,(1 + w_s + a)}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(N_{\text{bytes}}\) | payload size of one transfer | byte |
| \(B_{\text{eff}}\) | effective bandwidth of one master | byte/s |
| \(f_{\text{HCLK}}\) | AHB clock frequency | Hz |
| \(M_{\text{asters}}\) | number of competing AHB masters | count |
| \(w_s\) | wait states per 32-bit beat | cycle/beat |
| \(a\) | arbitration cycles per beat | cycle/beat |
| \(T_{\text{transfer}}\) | transfer time | s |

At \(f_{\text{HCLK}} = 170\,\text{MHz}\), a 32-bit AHB, two masters, one wait state, and one arbitration cycle, the effective bandwidth is \(4 \times 170\times10^6 / (2 \times 3) = 113.3\,\text{MB/s}\). A 1 KiB transfer takes \(1024 / 113.3\times10^6 = 9.04\,\mu s\). A 64-byte frame takes \(565\,\text{ns}\). These are budget numbers; measure with DWT `CYCCNT` before committing to a deadline.

#### 2. Worst-case response with competing masters

The average case above assumes that the other master yields every other beat. The worst case adds one arbitration boundary before the first beat and multiplies by the number of masters, because a low-priority channel can be delayed once per round:

$$
R_{\text{transfer}} = \left(\left\lceil \frac{N_{\text{bytes}}}{4} \right\rceil + 1\right)
\frac{M_{\text{asters}}\,(1 + w_s + a)}{f_{\text{HCLK}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(R_{\text{transfer}}\) | worst-case response time of one transfer | s |
| \(N_{\text{bytes}}\) | payload size | byte |
| \(M_{\text{asters}}\) | competing AHB masters | count |
| \(w_s\) | wait states per beat | cycle/beat |
| \(a\) | arbitration cycles per beat | cycle/beat |
| \(f_{\text{HCLK}}\) | AHB clock | Hz |

For the same 1 KiB transfer the beat count is \(1024/4 = 256\), the boundary adds one beat, and the worst case is \(257 \times 6 / 170\times10^6 = 9.07\,\mu s\). The worst case is the number a deadline must use, and it grows linearly with the number of masters. A third master raises the factor from 6 to 9 and the worst case to 13.6 microseconds.

#### 3. Barrier and cache-maintenance cost

The handoff itself costs cycles. A `DMB` is a pipeline constraint, not a cache flush; its cost is \(c_{\text{dmb}}\) cycles. On the M7 the cache maintenance walks one 32-byte line at a time and costs \(c_{\text{cache}}\) cycles per line. The total handoff cost is:

$$
T_{\text{handoff}} = \frac{c_{\text{dmb}} + \left\lceil \frac{N_{\text{bytes}}}{32} \right\rceil c_{\text{cache}}}{f_{\text{HCLK}}}.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(T_{\text{handoff}}\) | barrier plus cache-maintenance time | s |
| \(c_{\text{dmb}}\) | cycles for one DMB | cycle |
| \(c_{\text{cache}}\) | cycles per 32-byte cache line maintained | cycle/line |
| \(N_{\text{bytes}}\) | payload size | byte |
| \(f_{\text{HCLK}}\) | core clock | Hz |

With \(c_{\text{dmb}} = 2\), \(c_{\text{cache}} = 32\), and a 1 KiB buffer, the M7 handoff costs \(2 + 32 \times 32 = 1026\) cycles, or \(6.04\,\mu s\) at 170 MHz. The M4F path costs only the two cycles of the `DMB`, or \(11.8\,\text{ns}\). On the M4F the barrier is cheap; on the M7 cache maintenance dominates and must be budgeted.

#### 4. The SPSC ring invariants

Let \(H\) be the head counter written only by the producer and \(T\) the tail counter written only by the consumer. Both are monotonically increasing unbounded counters; the slot index is the counter modulo the storage size \(N\). The capacity invariant is:

$$
0 \le H - T \le N - 1.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(H\) | producer head counter, number of items published | count |
| \(T\) | consumer tail counter, number of items consumed | count |
| \(N\) | storage size including the reserved slot | slot |
| \(H - T\) | number of items in the queue | count |

The lower bound says the consumer cannot pass the producer; the upper bound says the producer cannot lap the consumer. One slot is reserved so that \(H = T\) means empty and \(H - T = N - 1\) means full; without the reservation, full and empty would share the encoding \(H = T\). The slot indices are:

$$
h = H \operatorname{mod} N, \qquad t = T \operatorname{mod} N.
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(h\) | slot index written by the producer | index |
| \(t\) | slot index read by the consumer | index |
| \(N\) | storage size, a power of two | slot |
| \(\operatorname{mod}\) | modulo arithmetic on the unbounded counters | operation |

Because \(N\) is a power of two, the modulo is a mask and the counter-to-slot mapping is a bijection over any \(N\) consecutive values. The producer writes slot \(H\) and then release-publishes \(H+1\) to the head. The consumer acquire-loads the head, reads slot \(T\), and then release-publishes \(T+1\) to the tail. The publication order is:

$$
\operatorname{store}_{\text{release}}(H+1)
\ \text{after}\
\operatorname{store}(slot_H),
\qquad
\operatorname{load}_{\text{acquire}}(H)
\ \text{before}\
\operatorname{load}(slot_T).
$$

| Symbol | Meaning | Unit |
| :----- | :------ | :--- |
| \(\operatorname{store}(slot_H)\) | payload write to the producer's slot | item |
| \(\operatorname{store}_{\text{release}}(H+1)\) | release publication of the head | count |
| \(\operatorname{load}_{\text{acquire}}(H)\) | acquire observation of the head | count |
| \(\operatorname{load}(slot_T)\) | payload read from the consumer's slot | item |

*No lost item.* The producer's release store to the head happens after the payload store. If the consumer's acquire load observes \(H+1\), the release/acquire pair makes the payload store visible, so the item cannot be lost between publication and observation. If the consumer does not observe \(H+1\), it does not consume; the item remains queued for a later pass.

*No duplicate.* The consumer increments \(T\) exactly once per successful pop, and the release store to the tail is the linearization point. The producer cannot overwrite slot \(T\) until the tail publication has advanced past it. Since \(T\) is monotonic, no item is returned twice.

*No partially written slot.* A push is legal only when \(H - T < N - 1\), so the producer writes slot \(H \operatorname{mod} N\), outside the consumer's window \(T \ldots H-1\), then advances \(H\) to \(H+1\); the new occupancy is at most \(N-1\). The consumer may read slot \(T\) only when \(T < H\), so the slot was published by a completed store. The release/acquire pair closes the window: the consumer never reads a slot whose payload store is in flight, and the producer never writes a slot the consumer is reading.

Every successful push is linearized at its release store of the head; every successful pop is linearized at its release store of the tail. The acquire load of the head establishes availability; the tail store completes the pop and returns the slot. This distinction is what makes the ring lock-free: the producer and the consumer never write the same counter, and the only shared state they both read is the other side's counter.

### Pattern Recognition

| Cue in the failure report | Mechanism to inspect | Test that proves the fix |
| :------------------------ | :------------------- | :----------------------- |
| UART frame is one transfer old | Completion flag observed before payload; missing acquire | Host test records flag load before payload load after `acquire()` |
| Whole frame is repeated | Double-buffer publish before consumer swap; producer overwrote the read half | Publish twice without `swap()` must fail |
| First bytes new, last bytes old | Transfer-complete interrupt fired before final beat; missing release | Release hook must precede the flag store in the trace |
| Failure disappears under debugger | Compiler hoisted the payload load; `volatile` flag only | Compile with optimization and assert the load order in the generated code |
| M7 returns stale line after DMA | D-cache line valid and clean; missing invalidate | `DCIMVAC`/`DCISW` hook must run after acquire, before read |
| DMA reads old CPU data | Dirty D-cache line not cleaned before DMA start | `DCCMVAC`/`DCCSW` then `DSB` before `CCR.EN` |
| Channel arms but transfers nothing | `DMAMUX_CCR.DMAREQ_ID` wrong or peripheral request not enabled | Read back the router shadow and the peripheral enable bit |
| Counter underflows or overflows | `CNDTR` read while the DMA engine is decrementing it | Use the interrupt/ownership count, not a racing `CNDTR` read |

The table is a diagnostic ladder. The first question is always the same: which side owns the buffer at the instant of the failing access? "Both" is an ownership bug; "the CPU, but it read a stale line" is a cache-maintenance bug; "the DMA engine, but it read a dirty line" is a clean-before-start bug. The fix follows from the answer, not the symptom.

### Structured Diagrams & Register Maps

The bus matrix is the physical stage on which the protocol runs. The diagram shows the three Cortex-M4F buses, the two DMA AHB masters, the SRAM arbiter, the CPU-only CCM region, and the bridges to the peripherals.

```
                 Cortex-M4F
        I-bus      D-bus      S-bus
          |          |          |
          v          v          v
     +----------------------------------+
     |           bus matrix             |
     +----------------------------------+
        ^          ^             ^
        |          |             |
     DMA1        DMA2       AHB/APB bridges
    (AHB)       (AHB)        |          |
        |          |        APB1        APB2
        v          v          |          |
   +------------------+    UART/USART  SPI/I2C
   |  SRAM arbiter    |       |          |
   +------------------+       v          v
        |             |
        v             v
   SRAM 128 KiB    CCM SRAM 32 KiB
   (DMA-capable)   (CPU-only)
```

The ping-pong timeline shows the ownership rhythm of a circular channel with half-transfer and transfer-complete interrupts. The critical observation is that the CPU and the DMA engine are never reading or writing the same half at the same time.

```
 DMA owns half 0          CPU owns half 1
      |                        |
      |  HTIF: half 0 ready    |
      +----------------------->|  CPU reads half 0
      |                        |
 DMA writes half 1            |
      |                        |
      |  TCIF: half 1 ready    |
      +----------------------->|  CPU reads half 1
      |                        |
 DMA writes half 0            |
      |                        |
      v                        v
   time ------------------------------------------------->
```

The register map below is the contract the channel model shadows. The addresses are the STM32G4 reference offsets for channel 1; the same layout repeats for the other channels.

| Register | Address | Bits | Field | Reset | Access | Description |
| :------- | :------ | :--- | :---- | :---- | :----- | :---------- |
| `DMA_CCR1` | `0x4002_0008` | `[0]` | `EN` | `0` | RW | Channel enable |
| `DMA_CCR1` | `0x4002_0008` | `[4]` | `DIR` | `0` | RW | Direction: 0 = peripheral-to-memory, 1 = memory-to-peripheral |
| `DMA_CCR1` | `0x4002_0008` | `[5]` | `CIRC` | `0` | RW | Circular mode |
| `DMA_CCR1` | `0x4002_0008` | `[6]` | `PINC` | `0` | RW | Peripheral address increment |
| `DMA_CCR1` | `0x4002_0008` | `[7]` | `MINC` | `0` | RW | Memory address increment |
| `DMA_CCR1` | `0x4002_0008` | `[9:8]` | `PSIZE` | `0` | RW | Peripheral data size: 8, 16, or 32 bits |
| `DMA_CCR1` | `0x4002_0008` | `[11:10]` | `MSIZE` | `0` | RW | Memory data size: 8, 16, or 32 bits |
| `DMA_CCR1` | `0x4002_0008` | `[13:12]` | `PRIO` | `0` | RW | Channel priority |
| `DMA_CCR1` | `0x4002_0008` | `[14]` | `MEM2MEM` | `0` | RW | Memory-to-memory mode |
| `DMA_CNDTR1` | `0x4002_000C` | `[15:0]` | `NDTR` | `0` | RW | Number of data items remaining |
| `DMA_CPAR1` | `0x4002_0010` | `[31:0]` | `PA` | `0` | RW | Peripheral address |
| `DMA_CMAR1` | `0x4002_0014` | `[31:0]` | `MA` | `0` | RW | Memory address |
| `DMA_ISR` | `0x4002_0000` | `[0]` | `GIF1` | `0` | RO | Global interrupt flag, channel 1 |
| `DMA_ISR` | `0x4002_0000` | `[1]` | `TCIF1` | `0` | RO | Transfer-complete flag, channel 1 |
| `DMA_ISR` | `0x4002_0000` | `[2]` | `HTIF1` | `0` | RO | Half-transfer flag, channel 1 |
| `DMA_ISR` | `0x4002_0000` | `[3]` | `TEIF1` | `0` | RO | Transfer-error flag, channel 1 |
| `DMA_IFCR` | `0x4002_0004` | `[0]` | `CGIF1` | `0` | WO | Clear `GIF1` |
| `DMA_IFCR` | `0x4002_0004` | `[1]` | `CTCIF1` | `0` | WO | Clear `TCIF1` |
| `DMA_IFCR` | `0x4002_0004` | `[2]` | `CHTIF1` | `0` | WO | Clear `HTIF1` |
| `DMA_IFCR` | `0x4002_0004` | `[3]` | `CTEIF1` | `0` | WO | Clear `TEIF1` |
| `DMAMUX_CCR1` | `0x4002_0804` | `[5:0]` | `DMAREQ_ID` | `0` | RW | Peripheral request identifier |
| `DMAMUX_CCR1` | `0x4002_0804` | `[8]` | `SOE` | `0` | RW | Synchronization overrun enable |
| `DMAMUX_CCR1` | `0x4002_0804` | `[9]` | `EGE` | `0` | RW | Event generation enable |
| `DMAMUX_CCR1` | `0x4002_0804` | `[10]` | `SE` | `0` | RW | Synchronization enable |
| `DMAMUX_CCR1` | `0x4002_0804` | `[12:11]` | `SPOL` | `0` | RW | Synchronization polarity |
| `DMAMUX_CCR1` | `0x4002_0804` | `[17:13]` | `NBREQ` | `0` | RW | Requests per synchronization event |
| `DMAMUX_CCR1` | `0x4002_0804` | `[27:24]` | `SYNC_ID` | `0` | RW | Synchronization input identifier |

### Implementation — Verified C++20

The implementation separates three concerns. `DmaChannel` models the channel and
its register shadow; `OrderingBarrier` is the only place that emits architectural
barriers; `DoubleBuffer` models the ping-pong ownership of a stream. The excerpts
show the state transitions and the two ownership protocols, not the register
constants or the host-address conversion.

```cpp
@@EXCERPT:code/include/hal/ch04_dma_spsc.hpp:125:224@@
```

`configure()` validates before it writes a shadow word, and `arm()` rejects a
second arm or a channel in the error state. `complete()` reloads a circular
transfer but disables a one-shot transfer.

```cpp
@@EXCERPT:code/include/hal/ch04_dma_spsc.hpp:298:346@@
```

Each barrier operation is a counted hook on the host, so the test can prove that
the payload store precedes the flag store and that the flag load precedes the
payload load.

```cpp
@@EXCERPT:code/include/hal/ch04_dma_spsc.hpp:385:451@@
```

`publish()` refuses until the producer has requested a write span and refuses
again while the consumer still owns the published half. `swap()` is the
consumer's acknowledgement and cannot succeed twice.

The host test is the executable form of the invariant. The excerpt records the
publish/acquire order around one flag and then proves that the payload read sees
the value written before the barrier.

```cpp
@@EXCERPT:code/tests/test_ch04.cpp:226:264@@
```

The verification command is:

```bash
g++ -std=c++20 -Wall -Wextra -Werror -pedantic -Wconversion \
    -Wsign-conversion -Wshadow -Wundef -fno-exceptions -fno-rtti \
    -Icode/include -Icode/tests code/tests/test_ch04.cpp -o /tmp/test_ch04
/tmp/test_ch04
```

The observed result is:

```text
test_ch04: ok
```

The footprint on the Cortex-M ABI follows from the pointer and counter sizes:

| Object | Size on Cortex-M | Contents |
| :----- | :--------------- | :------- |
| `DmaDescriptor` | 16 B | two pointers, one byte count, one direction, one flag |
| `DmaChannel` | 36 B | descriptor, four-word shadow, state |
| `DoubleBuffer<u32, 8>` | 84 B | two 32-byte halves, two indices, two flags, two counters |
| `OrderingBarrier` | 24 B | three function pointers, three counters |

Every operation touches a fixed number of shadow words or ring indices: `configure()`, `arm()`, `complete()`, `error()`, and `abort()` update the control block; `publish()`, `swap()`, and the ring `push()`/`pop()` touch a fixed number of indices and one payload element. The ring stores \(N\) elements and moves at most one per operation. The stress loop touches each of \(N_{\text{items}}\) items once and allocates nothing.

MISRA C++:2023 rationale for the headers:

- every narrowing conversion is an explicit `static_cast`;
- the only pointer-to-integer conversion is `detail::host_address()`, a documented host-model deviation;
- no pointer arithmetic is performed beyond the array bounds named by the descriptor;
- no `reinterpret_cast` appears outside the documented host-address conversion;
- no virtual dispatch, no exception, no RTTI, no dynamic allocation;
- function-pointer hooks are checked for null before use;
- `Expected` uses a trivially copyable union and is safe in interrupt context;
- the state enums have a fixed underlying type, so their size and ABI are stable;
- the `DoubleBuffer` power-of-two assertion makes the index mask a compile-time property.

::: {.budget title="Transfer and handoff budget"}
One 64-byte transfer at 170 MHz and two masters costs about 565 ns of bandwidth. The M4F handoff adds one DMB, about 11.8 ns. The M7 handoff adds about 388 ns including the DMB and two 32-byte lines. The ring touches one slot per item and never disables interrupts. No operation allocates, and no loop depends on the buffer size.
:::

### Lab 1 — Guided: cache-clean DMA handoff

**Goal.** Observe the handoff order on the host, then repeat the observation on the target with DWT `CYCCNT` and the M7 cache maintenance registers.

1. Build and run the chapter test with the normative flags. Confirm `test_ch04: ok` and read `test_barrier_order()`: the trace must be `W`, `M`, `F` on the producer side and `M`, `R` on the consumer side.

2. Move the `barrier.release()` call after the flag store in the test. Rebuild. The test must fail, because the trace no longer places the barrier before the flag. Restore the correct order.

3. On the target, set a breakpoint after `DMA_ISR.GIF1 == 1` and before the first payload load. Read `SCB->CCR` and inspect the D-cache state for the buffer address. On the M7, confirm that the line is invalid before the load; on the M4F, confirm that the only ordering evidence is the `DMB`.

4. Measure the handoff with DWT `CYCCNT`: record the cycle count before `barrier.release()` and after the flag store, then before `barrier.acquire()` and after the first payload load. Compare with the \(c_{\text{dmb}}\) budget.

5. Inject a fault: remove the acquire barrier, run under load, and capture a frame with a stale prefix. Restore the barrier and show that the failure disappears.

**Deliverable.** A table with columns: step, observed trace or register value, expected value, and whether the invariant holds. Complete every row and reproduce the step-5 failure at least once.

### Lab 2 — Independent: double-buffer an ADC stream

**Goal.** Replace the single receive buffer with a two-half double buffer and prove that the consumer never reads a half the producer is writing.

Instantiate `DoubleBuffer<u32, 16>` for an ADC stream sampled at 20 kHz. The producer is the DMA half-transfer interrupt; the consumer is a signal-processing task that runs at half the sample rate. Fill the write half in the interrupt, call `publish()`, and let the task call `read_span()` and `swap()`.

Add a host test that runs three interleaved patterns: producer-first, consumer-first, and simultaneous. The test must fail if `publish()` succeeds while a previously published half has not been swapped, if `read_span()` returns data before the first publish, or if `swap()` succeeds twice without an intervening publish. Measure the worst-case latency from `publish()` to `read_span()` and show that it fits the task period. Explain why the producer may write the other half while the consumer reads, and why it still may not publish until the consumer swaps.

### Lab 3 — Challenge: prove ordering with a stress test

**Goal.** Remove the safety net: run the handoff with interrupts enabled, a different clock, and a fault injected at the least convenient point, and document the detection mechanism and the safe response.

Extend `test_stress()` to 100,000 rounds with a checksum that mixes the payload and the round number. Inject three faults in turn: publish without a preceding `write_span()`, swap before the consumer has read, and a missing `release()`. For each fault, state which check fails first and why. Then run the same loop with a producer/consumer interleaving that alternates every item and prove the checksum still matches. Finally, add an M7 cache-maintenance hook and measure the added worst-case time; show that the deadline still holds at 170 MHz. Document the safe response when the checksum fails: stop the stream, mark the buffer invalid, and reset the channel rather than continue with unverified data.

### Common Pitfalls

::: {.pitfall title="Pitfall 1 — Treating volatile as a synchronization primitive"}
**Root cause.** `volatile` forces the compiler to emit the flag access, but it does not order the payload access and it does not emit an ARM barrier. **Symptom.** The handler sees the flag and reads stale payload; the failure disappears at `-O0` and returns at `-O2`. **Fix.** Keep the flag `volatile` only if the hardware changes it, and add an explicit release barrier before the flag store and an acquire barrier after the flag load.
:::

::: {.pitfall title="Pitfall 2 — Invalidating the cache after the read"}
**Root cause.** The cache maintenance is placed after the payload load, or only the flag is invalidated. **Symptom.** The first frame after a long idle period is stale, later frames are correct, and the failure looks like a warm-up problem. **Fix.** On the M7, invalidate the payload lines after the acquire and before the first payload load; on the M4F, place the `DMB` in the same position even though there is no cache.
:::

::: {.pitfall title="Pitfall 3 — Publishing a double buffer twice"}
**Root cause.** The producer calls `publish()` again before the consumer has called `swap()`, so the consumer's half is overwritten or the same half is published twice. **Symptom.** Duplicate frames, or a frame whose first half is new and second half is old. **Fix.** Make `publish()` require a completed `write_span()` and refuse while `published_` is set; make `swap()` the only operation that clears the flag. The host test asserts both refusals.
:::

::: {.pitfall title="Pitfall 4 — Placing a DMA buffer in CCM SRAM"}
**Root cause.** CCM SRAM is CPU-only; it is not on the DMA bus matrix. A descriptor that points into `0x1000_0000` arms successfully but the channel transfers nothing or faults. **Symptom.** The channel reports no error, `CNDTR` never decrements, and the CPU sees the initial buffer contents forever. **Fix.** Place every DMA buffer in the DMA-capable SRAM at `0x2000_0000`, align it to the transfer size, and keep the linker section for DMA buffers out of the CCM region.
:::

### Chapter Summary

The DMA handoff is an ownership protocol, not a data copy. The producer owns the buffer until it publishes completion with a release barrier; the consumer owns it after an acquire barrier observes that completion. On the M4F there is no data cache, but the compiler and posted write buffer still reorder. On the M7 the D-cache must be cleaned before the DMA engine reads CPU-written data and invalidated before the CPU reads DMA-written data, then `DSB` follows, and `ISB` where the instruction stream is affected.

The chapter turned that protocol into four types. `DmaDescriptor` validates a transfer before a channel is armed. `DmaChannel` moves it through idle, armed, complete, and error and keeps a register shadow the host can inspect. `DoubleBuffer` transfers ownership of one half at a time with `write_span()`, `publish()`, `read_span()`, and `swap()`. `OrderingBarrier` emits the architectural barrier on the target and records the call order on the host. The SPSC proof scales the same argument to a queue: monotonic indices, a reserved slot, release publication of the head, acquire observation of the head, and a tail store that returns the slot.

The invariant is stronger than any one peripheral. A correct handoff has no read of a buffer owned by the DMA engine, no write to a buffer owned by the CPU, and no cache line in a contradictory state. The host test is the executable form of that statement: it fails when a descriptor is accepted unvalidated, a channel double-arms, a buffer publishes twice, the barrier is on the wrong side of the flag, or the ring loses or duplicates an item.

### Exercises

1. **Bandwidth and deadline.** A 512-byte transfer runs at 170 MHz on a 32-bit AHB with three competing masters, two wait states per beat, and one arbitration cycle per beat. Compute \(B_{\text{eff}}\), \(T_{\text{transfer}}\), and \(R_{\text{transfer}}\). Then compute the M7 handoff cost for the same buffer with \(c_{\text{dmb}} = 2\) and \(c_{\text{cache}} = 32\), and state whether a 20-microsecond deadline holds.

2. **Register decode.** A channel has `CCR = 0x0000_00D1`, `CNDTR = 0x0000_0040`, and `ISR = 0x0000_0007`. Decode `EN`, `DIR`, `CIRC`, `PINC`, `MINC`, `PRIO`, `GIF1`, `TCIF1`, and `HTIF1`. State the transfer direction, the remaining byte count, whether the channel is circular, and the exact `IFCR` value that clears the transfer-complete and half-transfer flags without touching the global flag.

3. **Double-buffer ownership.** Design a host test that fails if `publish()` can succeed twice without an intervening `write_span()` or if `swap()` can succeed without a published half. Show the state of `write_index_`, `read_index_`, `write_ready_`, and `published_` after each call, and explain why the second `publish()` in the test must return false even after a new `write_span()`.

4. **Stale UART frame.** A handler polls `DMA_ISR.GIF1`, reads the 64-byte buffer, and clears `GIF1` with `IFCR.CGIF1`. The compiler is at `-O2`, the core is a Cortex-M7, and the buffer is in DMA-capable SRAM. List the missing operations in execution order, give the corrected sequence, and describe the host test that distinguishes a missing acquire from a missing cache invalidate.

5. **SPSC proof and linearization.** For a ring with \(N = 8\), \(H = 13\), and \(T = 9\), compute the occupancy, the producer's slot, and the consumer's slot. Prove that a push at this state cannot overwrite an unconsumed item, and that a pop cannot read a partially written slot. State the linearization point of the push and of the pop, and explain what changes on the M7 when the payload is written by the CPU and read by the DMA engine.

### Connections

Chapter 1 established the linker-defined memory map that makes a DMA buffer a named region rather than a hard-coded address. Chapter 3 established the exception entry and priority model that decides which handler observes the completion flag first. Chapter 5 builds on this chapter's timer and field-I/O model: a PWM or PID loop that shares a buffer with a DMA engine needs the same ownership protocol. Chapter 6 turns the pattern into a watchdog-supervised state machine. Appendix A maps the Cortex-M registers used by the barriers and the cache maintenance, Appendix B maps the STM32G4 DMA registers, and Appendix C holds the worked solutions to the five exercises.