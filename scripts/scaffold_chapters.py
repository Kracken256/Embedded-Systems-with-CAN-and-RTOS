#!/usr/bin/env python3
"""Generate the catalogue, volume openers, chapter stubs, appendices, and
running order for *Embedded Systems with CAN and RTOS*.

The book is organised as three volumes:

    Volume I   — Bare Metal Foundations      chapters 1–6
    Volume II  — RTOS Safety                 chapters 7–10
    Volume III — CAN Protocols               chapters 11–17

Running

    python3 scripts/scaffold_chapters.py

regenerates the Markdown scaffolds and ``book/contents.txt`` from the catalogue
in this file. A chapter that has been written by hand (its draft note has been
removed) is never replaced unless ``--force`` is passed.

Usage
-----
    python3 scripts/scaffold_chapters.py              # refresh stubs and index
    python3 scripts/scaffold_chapters.py --dry-run    # show the plan
    python3 scripts/scaffold_chapters.py --check      # verify consistency
    python3 scripts/scaffold_chapters.py --force      # re-stub written chapters
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

ROMAN = ["I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X",
         "XI", "XII", "XIII", "XIV", "XV", "XVI", "XVII"]

VOLUMES = [
    {
        "index": 1,
        "slug": "bare-metal",
        "title": "Bare Metal Foundations",
        "blurb": "Startup code, linker scripts, zero-overhead C++20, exception "
                 "latency, DMA ordering, timer I/O, and watchdog supervision. "
                 "The volume builds the machine-level contract the rest of the "
                 "book stands on.",
    },
    {
        "index": 2,
        "slug": "rtos-safety",
        "title": "RTOS Safety",
        "blurb": "Context switches, fixed-priority scheduling, response-time "
                 "analysis, zero-copy synchronization, and functional safety "
                 "under MISRA. The volume turns the bare-metal mechanisms into "
                 "a schedulable, analysable kernel.",
    },
    {
        "index": 3,
        "slug": "can-protocols",
        "title": "CAN Protocols",
        "blurb": "Bit timing, CAN FD controllers, fault confinement, DBC "
                 "serialization, SAE J1939, CANopen, and ISO-TP secure boot. "
                 "The volume carries the real-time kernel onto the bus.",
    },
]

# ---------------------------------------------------------------------------
# The catalogue
#
# Fields: n, volume, file, title, hook, invariant, time, space, cues, labs,
# problem, solution, pitfall, exercises.
# ---------------------------------------------------------------------------
CATALOGUE = [
    {
        "n": 1, "volume": 1, "file": "ch01-boot-sequence-linker.md",
        "title": "Boot Sequence & Linker Scripts",
        "hook": "Before `main()` runs, the reset handler must copy `.data`, "
                "clear `.bss`, initialize the FPU, and hand the application a "
                "memory map that matches the linker script exactly.",
        "invariant": "The boot sequence is a contract between the linker script "
                     "and the reset handler: every symbol the startup code "
                     "reads is an address the linker resolved, and every "
                     "initialization runs before the first C++ constructor.",
        "time": "O(1) boot", "space": "O(1) ROM",
        "cues": ["reset vector", "vector table", "section placement",
                 "startup code"],
        "labs": ["Trace the reset vector on Cortex-M",
                 "Split a linker script by memory region",
                 "Add a boot-time self-test"],
        "problem": "A firmware image boots on the evaluation board but not on "
                   "the production board, because the production linker script "
                   "places the vector table in a different flash bank.",
        "solution": "Make the linker script the single source of addresses; the "
                    "startup code reads only linker-defined symbols and copies "
                    "the vector table to the runtime location.",
        "pitfall": "Assuming `.bss` is zeroed by hardware and forgetting to "
                   "copy `.data` before the first constructor runs.",
        "exercises": ["Map the sections of a minimal image.",
                      "Write a linker script with two flash banks.",
                      "Measure the reset-to-main latency."],
    },
    {
        "n": 2, "volume": 1, "file": "ch02-zero-overhead-cpp20.md",
        "title": "Zero-Overhead C++20",
        "hook": "C++20 can express registers, state machines, and protocols "
                "without a runtime: `constexpr`, templates, concepts, and RAII "
                "compile down to the same instructions the C version emits.",
        "invariant": "A C++ abstraction is zero-overhead when every language "
                     "feature used maps to a machine instruction the C version "
                     "would also need, and no runtime support is emitted.",
        "time": "O(1) compile-time", "space": "O(1) ROM",
        "cues": ["constexpr", "concepts", "RAII", "no RTTI",
                 "placement new"],
        "labs": ["Compile a constexpr register map",
                 "Replace a virtual interface with a CRTP",
                 "Audit a binary for runtime helpers"],
        "problem": "A driver written with virtual functions and exceptions "
                   "pulls in a runtime that does not fit the 32 KB flash part.",
        "solution": "Replace dynamic dispatch with CRTP or function pointers, "
                    "replace exceptions with expected-like return values, and "
                    "verify the object dump for helper symbols.",
        "pitfall": "Using `std::function` or `std::shared_ptr` in an interrupt "
                   "path and calling the result zero-overhead.",
        "exercises": ["Write a `constexpr` bit-field descriptor.",
                      "Build a CRTP register facade.",
                      "Prove the absence of runtime helpers with `nm`."],
    },
    {
        "n": 3, "volume": 1, "file": "ch03-exceptions-nvic-latency.md",
        "title": "Exceptions, NVIC Latency",
        "hook": "An interrupt is a hardware-mediated function call. The latency "
                "from the pin edge to the first instruction of the handler is a "
                "sum of stacking, vector fetch, and priority selection.",
        "invariant": "NVIC latency is the sum of the stacking sequence, the "
                     "vector fetch, and the first instruction of the handler; "
                     "priorities decide which pending exception wins.",
        "time": "O(1) entry", "space": "O(1) stack frame",
        "cues": ["NVIC", "tail-chaining", "priority grouping",
                 "vector fetch"],
        "labs": ["Measure exception entry latency",
                 "Configure priority grouping",
                 "Build a tail-chained ISR"],
        "problem": "Two peripherals share an interrupt priority and the "
                   "higher-rate one starves the other under load.",
        "solution": "Assign preemption priorities by deadline, group the "
                    "sub-priorities so the urgent handler preempts, and verify "
                    "the worst-case stacking depth.",
        "pitfall": "Changing priority grouping after interrupts are enabled "
                   "and leaving a pending exception with an invalid priority.",
        "exercises": ["Measure the 12-cycle entry path.",
                      "Draw a priority-grouping table.",
                      "Construct a tail-chained sequence."],
    },
    {
        "n": 4, "volume": 1, "file": "ch04-dma-memory-ordering.md",
        "title": "DMA Memory Ordering",
        "hook": "A DMA controller writes memory while the CPU reads it. Correct "
                "firmware must transfer ownership and insert the barriers that "
                "make the compiler and the cache agree on the order.",
        "invariant": "DMA and CPU share memory; ordering is enforced by "
                     "ownership transfer and memory barriers, not by the "
                     "compiler or by a cache that neither side controls.",
        "time": "O(1) per transfer", "space": "O(1) buffer",
        "cues": ["DMA", "cache clean", "memory barrier",
                 "double buffering"],
        "labs": ["Write a cache-clean DMA handoff",
                 "Double-buffer an ADC stream",
                 "Prove ordering with a stress test"],
        "problem": "A UART receive buffer occasionally contains stale bytes "
                   "because the CPU reads the buffer before the DMA completion "
                   "flag is observed.",
        "solution": "Publish the DMA descriptor with a release barrier, wait "
                    "for the completion flag with an acquire barrier, and "
                    "invalidate the data cache before reading.",
        "pitfall": "Relying on `volatile` alone to order a DMA descriptor and a "
                   "data buffer.",
        "exercises": ["Place acquire and release barriers.",
                      "Measure the cost of cache maintenance.",
                      "Design a two-buffer ownership protocol."],
    },
    {
        "n": 5, "volume": 1, "file": "ch05-timers-field-io-pid.md",
        "title": "Timers, Field I/O, PID",
        "hook": "A control loop is a periodic task. Its quality depends on the "
                "timer that triggers it, the jitter of the ISR, and the "
                "arithmetic of the PID update.",
        "invariant": "A control loop is a periodic task whose deadline and "
                     "jitter are determined by the timer that triggers it and "
                     "by the work done inside the ISR.",
        "time": "O(1) per tick", "space": "O(1) state",
        "cues": ["input capture", "quadrature", "PID", "jitter",
                 "fixed-point"],
        "labs": ["Measure timer jitter",
                 "Decode quadrature in hardware",
                 "Tune a PID loop with real deadlines"],
        "problem": "A motor control loop oscillates because the timer jitter "
                   "is larger than the derivative term's time step.",
        "solution": "Use a hardware timer with input capture, timestamp the "
                    "control sample, and compute the derivative against the "
                    "measured interval rather than the nominal period.",
        "pitfall": "Computing PID gains in floating point on a Cortex-M0 and "
                   "missing the deadline during the software emulation.",
        "exercises": ["Capture a PWM period with input capture.",
                      "Implement a fixed-point PID.",
                      "Plot jitter against interrupt load."],
    },
    {
        "n": 6, "volume": 1, "file": "ch06-bare-metal-patterns-wdt.md",
        "title": "Bare-Metal Patterns & Watchdogs",
        "hook": "A watchdog is a liveness contract. It must be refreshed only "
                "when every monitored activity has reported progress, or it "
                "turns a dead subsystem into a reset.",
        "invariant": "A watchdog is a liveness contract: refresh it only when "
                     "every monitored activity has reported progress since the "
                     "last refresh.",
        "time": "O(1) check", "space": "O(1) state",
        "cues": ["watchdog", "state machine", "non-blocking",
                 "progress bitmap"],
        "labs": ["Implement a cooperative scheduler",
                 "Design a watchdog checkpoint protocol",
                 "Inject a hung task and verify reset"],
        "problem": "A watchdog resets a healthy device because a low-priority "
                   "task never gets CPU time to post its checkpoint.",
        "solution": "Make the watchdog depend on a progress bitmap updated by "
                    "each task, and refresh only when every bit has advanced "
                    "since the previous window.",
        "pitfall": "Refreshing the watchdog from the timer ISR, which proves "
                   "only that the timer works, not that the application does.",
        "exercises": ["Build a state-machine framework.",
                      "Implement a progress bitmap.",
                      "Fault-inject a blocked task."],
    },
    {
        "n": 7, "volume": 2, "file": "ch07-kernel-context-switch.md",
        "title": "Kernel Context Switch",
        "hook": "A context switch saves the current stack pointer and register "
                "set, then loads another. The kernel must make that change "
                "atomic with respect to scheduling and interrupts.",
        "invariant": "A context switch is a change of the stack pointer plus "
                     "the saved register set; the kernel's job is to make that "
                     "change atomic with respect to scheduling and interrupts.",
        "time": "O(1) switch", "space": "O(1) stack frame",
        "cues": ["PendSV", "stack frame", "critical section",
                 "context switch"],
        "labs": ["Trace PendSV on Cortex-M",
                 "Measure switch cost",
                 "Add a stack overflow check"],
        "problem": "A context switch corrupts the FPU state because the lazy "
                   "stacking policy is disabled but the switch routine does not "
                   "save the extended frame.",
        "solution": "Enable lazy FPU stacking or save the extended frame in "
                    "the switch path; verify the stack alignment and the "
                    "EXC_RETURN value.",
        "pitfall": "Switching context inside an interrupt without masking the "
                   "highest-priority exception.",
        "exercises": ["Trace a PendSV switch.",
                      "Measure the switch in cycles.",
                      "Paint the stack with a canary."],
    },
    {
        "n": 8, "volume": 2, "file": "ch08-scheduling-wcet-rta.md",
        "title": "Scheduling, WCET, RTA",
        "hook": "A set of periodic tasks is schedulable only when every task's "
                "worst-case response time fits its deadline under the chosen "
                "priority assignment.",
        "invariant": "A task set is schedulable if and only if every task's "
                     "worst-case response time is at most its deadline under "
                     "the chosen priority assignment.",
        "time": "O(N log N) analysis", "space": "O(N) state",
        "cues": ["rate-monotonic", "response time", "WCET",
                 "priority inversion"],
        "labs": ["Compute response times by hand",
                 "Implement rate-monotonic priority assignment",
                 "Stress-test a deadline miss"],
        "problem": "A task set passes a utilisation test but misses deadlines "
                   "because blocking on a shared mutex adds unbounded "
                   "priority inversion.",
        "solution": "Add the blocking term to the response-time recurrence, "
                    "use priority inheritance, and bound the critical section.",
        "pitfall": "Using average execution time instead of worst-case execution "
                   "time in the response-time test.",
        "exercises": ["Compute a response-time table.",
                      "Implement priority inheritance.",
                      "Construct an unschedulable task set."],
    },
    {
        "n": 9, "volume": 2, "file": "ch09-sync-zero-copy-pools.md",
        "title": "Synchronization, Zero-Copy Pools",
        "hook": "A zero-copy queue transfers ownership of a buffer instead of "
                "copying it. That is safe only when the producer and consumer "
                "agree on exactly one owner at every point.",
        "invariant": "Shared ownership must be transferred by a protocol; "
                     "zero-copy is safe only when ownership is unambiguous at "
                     "every point in the pipeline.",
        "time": "O(1) queue operation", "space": "O(1) per buffer",
        "cues": ["mutex", "priority inheritance", "zero-copy",
                 "memory pool"],
        "labs": ["Build a zero-copy queue",
                 "Add priority inheritance to a mutex",
                 "Find a lost-wakeup race"],
        "problem": "A high-priority consumer spins forever because the "
                   "producer posted a pointer to a buffer that the consumer "
                   "had already returned to the pool.",
        "solution": "Separate the free list from the ready queue, transfer "
                    "ownership with a single atomic exchange, and wake the "
                    "consumer only after the buffer is published.",
        "pitfall": "Using a counting semaphore for buffer ownership and then "
                   "freeing the buffer twice.",
        "exercises": ["Implement a lock-free single-producer queue.",
                      "Bound a priority-inheritance chain.",
                      "Reproduce a lost wakeup."],
    },
    {
        "n": 10, "volume": 2, "file": "ch10-functional-safety-misra.md",
        "title": "Functional Safety & MISRA",
        "hook": "Functional safety is a claim about the residual risk after "
                "every credible fault has a detection mechanism and a safe "
                "response. MISRA restricts the language so the analysis can "
                "stay tractable.",
        "invariant": "Functional safety is the residual risk left after every "
                     "credible fault has a detection mechanism and a safe "
                     "response; MISRA limits the language so the analysis "
                     "stays tractable.",
        "time": "O(1) safe state", "space": "O(1) diagnostic",
        "cues": ["hazard analysis", "safe state", "MISRA C++",
                 "static analysis"],
        "labs": ["Write a hazard analysis",
                 "Enforce MISRA C++ rules in CI",
                 "Design a safe-state transition"],
        "problem": "A safety monitor shares a variable with the control task "
                   "without a protection mechanism, so the compiler caches the "
                   "value and the monitor misses a fault.",
        "solution": "Declare the shared variable with the appropriate "
                    "concurrency annotation, use a seqlock or a critical "
                    "section, and add a static-analysis rule for the pattern.",
        "pitfall": "Treating a MISRA conformance score as a functional-safety "
                   "argument without a hazard analysis.",
        "exercises": ["Perform a hazard analysis for a watchdog.",
                      "Add MISRA rule checks to CI.",
                      "Design a safe-state ladder."],
    },
    {
        "n": 11, "volume": 3, "file": "ch11-can-physical-bit-timing.md",
        "title": "CAN Physical Bit Timing",
        "hook": "A CAN bit is a budget. The propagation segment, the phase "
                "segments, and the oscillator tolerance must fit inside one "
                "bit time for every node on the bus.",
        "invariant": "Bit timing is a budget: propagation segment plus phase "
                     "segments must absorb oscillator tolerance and propagation "
                     "delay for every node on the bus.",
        "time": "O(1) register write", "space": "O(1) configuration",
        "cues": ["bit time", "sample point", "synchronization jump width",
                 "propagation delay"],
        "labs": ["Calculate a 500 kbit/s bit timing",
                 "Measure sample-point margin",
                 "Stress the bus with worst-case stubs"],
        "problem": "A 1 Mbit/s bus works on the bench but fails in the field "
                   "because the sample point is too early for the cable delay.",
        "solution": "Move the sample point to roughly 75–80 % of the bit time, "
                    "increase the SJW, and verify against the oscillator "
                    "tolerance of every node.",
        "pitfall": "Computing bit timing with nominal cable delay and ignoring "
                   "transceiver loop delay.",
        "exercises": ["Compute a bit-timing table.",
                      "Measure the sample-point margin.",
                      "Vary the bus length to find the limit."],
    },
    {
        "n": 12, "volume": 3, "file": "ch12-can-fd-mcan-controller.md",
        "title": "CAN FD, M_CAN Controller",
        "hook": "CAN FD gains payload efficiency by switching to a faster data "
                "phase. The controller must switch bit rate at the BRS edge "
                "and keep the CRC coherent across the switch.",
        "invariant": "CAN FD gains payload efficiency by switching to a faster "
                     "data phase; the controller must switch bit rate exactly "
                     "at the BRS edge and keep the CRC coherent across it.",
        "time": "O(1) frame", "space": "O(1) message RAM",
        "cues": ["CAN FD", "BRS", "M_CAN", "message RAM",
                 "DLC"],
        "labs": ["Configure an M_CAN for FD",
                 "Map the message RAM",
                 "Inject a BRS timing error"],
        "problem": "An M_CAN transmits FD frames with corrupt CRC because the "
                   "data-phase timing is programmed for the wrong clock "
                   "divider.",
        "solution": "Program the data bit timing from the same clock source as "
                    "the arbitration timing, verify the BRS polarity, and "
                    "check the transceiver's FD capability.",
        "pitfall": "Using a classic CAN transceiver for FD frames and "
                   "assuming the bit-rate switch is transparent.",
        "exercises": ["Configure nominal and data bit timing.",
                      "Map a filter to message RAM.",
                      "Compare standard and FD frame traces."],
    },
    {
        "n": 13, "volume": 3, "file": "ch13-fault-confinement-gatekeeper.md",
        "title": "Fault Confinement, Gatekeeper",
        "hook": "A defective node must not take down the bus. Error counters "
                "detect the defect, and a gatekeeper decides when the node may "
                "rejoin after a bus-off.",
        "invariant": "Fault confinement keeps a defective node from disrupting "
                     "the bus; error counters are the trigger for state "
                     "transitions and the gatekeeper decides when to rejoin.",
        "time": "O(1) state check", "space": "O(1) counters",
        "cues": ["TEC", "REC", "bus-off", "error passive",
                 "gatekeeper"],
        "labs": ["Implement TEC/REC transitions",
                 "Build a bus-off recovery policy",
                 "Simulate a babbling node"],
        "problem": "A node resets itself after every bus-off and immediately "
                   "transmits again, causing the bus to oscillate between "
                   "recovery and failure.",
        "solution": "Implement an exponential back-off with a quiet period, "
                    "gate re-entry on a clean bus sample, and expose the "
                    "error counters to diagnostics.",
        "pitfall": "Clearing the error counters by reset without waiting for "
                   "the bus to become idle.",
        "exercises": ["Trace the TEC/REC state machine.",
                      "Implement a recovery timer.",
                      "Inject dominant bits and observe confinement."],
    },
    {
        "n": 14, "volume": 3, "file": "ch14-dbc-serialization-codegen.md",
        "title": "DBC, Serialization, Codegen",
        "hook": "A DBC file is an encoding contract. Bit position, length, "
                "endianness, scale, and offset must agree across every producer "
                "and consumer of the signal.",
        "invariant": "A CAN signal is an encoding contract: bit position, "
                     "length, endianness, scale, and offset must agree across "
                     "every producer and consumer.",
        "time": "O(1) pack/unpack", "space": "O(1) frame",
        "cues": ["DBC", "signal", "endianness", "scaling",
                 "code generation"],
        "labs": ["Parse a DBC file",
                 "Generate pack/unpack code",
                 "Fuzz the serializer contracts"],
        "problem": "A generated packer writes a little-endian signal in the "
                   "wrong bit order because the DBC start bit is interpreted "
                   "as an MSB position.",
        "solution": "Implement the DBC bit numbering explicitly, generate tests "
                    "from the signal table, and compare against a reference "
                    "vector for both endiannesses.",
        "pitfall": "Mixing bit numbering conventions between the DBC parser "
                   "and the code generator.",
        "exercises": ["Parse a DBC signal table.",
                      "Generate a packer and test it.",
                      "Fuzz a serializer with random frames."],
    },
    {
        "n": 15, "volume": 3, "file": "ch15-sae-j1939-stack.md",
        "title": "SAE J1939 Stack",
        "hook": "J1939 is a layered contract over CAN. PGNs and SPNs identify "
                "payload semantics, and the transport protocol fragments "
                "messages larger than one frame.",
        "invariant": "J1939 is a layered contract over CAN: PGN/SPN identify "
                     "payload semantics, and the transport protocol fragments "
                     "messages larger than a frame.",
        "time": "O(1) per PGN", "space": "O(1) per connection",
        "cues": ["PGN", "SPN", "transport protocol", "address claim",
                 "J1939"],
        "labs": ["Decode a PGN by hand",
                 "Build a TP.CM reassembly",
                 "Stress the address-claim state machine"],
        "problem": "A diagnostic tool sees the wrong engine speed because it "
                   "decodes the PGN before reassembling the transport "
                   "protocol.",
        "solution": "Reassemble TP.CM/TP.DT sessions before dispatching by PGN, "
                    "validate the sequence numbers, and apply the SPN scaling "
                    "after reassembly.",
        "pitfall": "Assuming a PGN fits in one frame and ignoring the "
                   "transport protocol.",
        "exercises": ["Decode a PGN and its SPNs.",
                      "Implement a TP.CM receiver.",
                      "Run an address-claim simulation."],
    },
    {
        "n": 16, "volume": 3, "file": "ch16-canopen-cia301.md",
        "title": "CANopen, CiA 301",
        "hook": "CANopen models a device as an object dictionary. PDOs and SDOs "
                "are communication views onto that dictionary, and NMT controls "
                "the state machine.",
        "invariant": "CANopen models a device as an object dictionary; PDOs and "
                     "SDOs are just communication views onto that dictionary.",
        "time": "O(1) object access", "space": "O(1) per object",
        "cues": ["object dictionary", "PDO", "SDO", "NMT",
                 "heartbeat"],
        "labs": ["Implement an object dictionary",
                 "Configure a PDO mapping",
                 "Run NMT state transitions"],
        "problem": "A CANopen node ignores a PDO because the mapping is "
                   "configured after the node enters operational state.",
        "solution": "Configure PDO mappings in pre-operational state, validate "
                    "the mapping length against the object dictionary, and "
                    "start the heartbeat only after the transition succeeds.",
        "pitfall": "Writing to an object dictionary entry while it is mapped "
                   "into an active PDO.",
        "exercises": ["Build an object dictionary.",
                      "Map a PDO and trace it.",
                      "Drive an NMT state machine."],
    },
    {
        "n": 17, "volume": 3, "file": "ch17-isotp-secure-bootloader.md",
        "title": "ISO-TP, Secure Bootloader",
        "hook": "A secure bootloader is a chain of trust from ROM to "
                "application. ISO-TP carries the update in segmented frames, "
                "and each stage verifies the next before transferring control.",
        "invariant": "A secure bootloader is a chain of trust from ROM to "
                     "application; each stage verifies the next before "
                     "transferring control, and ISO-TP carries the update in "
                     "segmented frames.",
        "time": "O(N) transfer", "space": "O(1) page buffer",
        "cues": ["ISO-TP", "segmented transfer", "signature",
                 "secure boot", "rollback"],
        "labs": ["Implement ISO-TP segmentation",
                 "Verify a signed firmware image",
                 "Design a rollback-safe boot slot"],
        "problem": "A bootloader accepts a firmware image that passes the "
                   "transport check but has an invalid signature, because the "
                   "signature covers only the payload and not the header.",
        "solution": "Sign the header and payload together, verify the "
                    "signature before any flash write, and keep the previous "
                    "slot intact until the new image reaches a valid state.",
        "pitfall": "Verifying the signature after writing the image to flash.",
        "exercises": ["Implement ISO-TP flow control.",
                      "Verify an image signature.",
                      "Test a power loss during update."],
    },
]


# ---------------------------------------------------------------------------
# Rendering
# ---------------------------------------------------------------------------
def roman(n: int) -> str:
    return ROMAN[n - 1]


def volume_of(ch: dict) -> dict:
    return VOLUMES[ch["volume"] - 1]


def slugify(text: str) -> str:
    text = text.replace("–", "-").replace("—", "-")
    text = text.replace("'", "").replace("’", "")
    text = re.sub(r"[`$*]", "", text)
    text = text.replace("&", " and ").replace("/", " ")
    text = re.sub(r"[^A-Za-z0-9]+", "-", text).strip("-").lower()
    return re.sub(r"-{2,}", "-", text)


def chapter_md(ch: dict) -> str:
    vol = volume_of(ch)
    cue_rows = "\n".join(f"| {cue} | {ch['title']} |" for cue in ch["cues"])
    exercises = "\n".join(f"{i}. {exercise}"
                          for i, exercise in enumerate(ch["exercises"], 1))
    lab1, lab2, lab3 = ch["labs"]
    template = """## %(title)s

::: {.chaptermeta}
Chapter %(n)d of 17 · Volume %(roman)s · Time %(time)s · Space %(space)s
:::

::: {.draftnote}
Scaffold: the chapter card, the invariant, and the lab ladder are in place. The
prose, the worked examples, and the C++20 implementation notes are still to be
written.
:::

::: {.patterncard title="Core invariant"}
%(invariant)s
:::

### Introduction

%(hook)s

This chapter is a self-contained entry in the *%(volume_title)s* volume. It
states the problem, the invariant that solves it, and the three labs that turn
the invariant into working firmware.

### The Problem

#### Problem — %(short)s

%(problem)s

### The Solution

%(solution)s

### Pattern Recognition

| Cue in the statement | What it points at |
|:---|:---|
%(cue_rows)s

### Implementation

```cpp
// C++20 skeleton — header-only, no exceptions, no RTTI.
// The concrete types live in code/include; this block is the shape of the
// implementation the chapter will fill in.
namespace embedded::%(slug_ns)s {

struct Config {
  static constexpr std::uint32_t kBase = 0x40000000u;
};

template <typename Derived>
class Facade {
 public:
  constexpr void step() noexcept { static_cast<Derived*>(this)->step_impl(); }
};

}  // namespace embedded::%(slug_ns)s
```

### Lab 1 — Guided: %(lab1)s

Walk through the smallest example that exercises the invariant. Write down the
state before and after the operation, then compile the skeleton and inspect the
generated code.

### Lab 2 — Independent: %(lab2)s

Extend the skeleton with the real peripheral or protocol data. Keep the
invariant visible in the type system and add a host-side test that fails when
the invariant is broken.

### Lab 3 — Challenge: %(lab3)s

Remove the safety net: run the same scenario with interrupts enabled, a
different clock, and a fault injected at the least convenient point. Document
the detection mechanism and the safe response.

### Common Pitfalls

::: {.pitfall title="Pitfall"}
%(pitfall)s
:::

### Exercises

%(exercises)s

### Connections

This chapter belongs to Volume %(roman)s — %(volume_title)s. Read the volume
opener first for the shared vocabulary, then follow the neighbouring chapters
for the mechanisms this one assumes. Appendix A holds register maps; Appendix C
holds the worked solutions.
"""
    return template % {
        "title": ch["title"],
        "n": ch["n"],
        "roman": roman(ch["volume"]),
        "time": ch["time"],
        "space": ch["space"],
        "invariant": ch["invariant"],
        "hook": ch["hook"],
        "volume_title": vol["title"],
        "short": slugify(ch["title"]).replace("-", " "),
        "problem": ch["problem"],
        "solution": ch["solution"],
        "cue_rows": cue_rows,
        "slug_ns": slugify(ch["title"]).replace("-", "_"),
        "lab1": lab1,
        "lab2": lab2,
        "lab3": lab3,
        "pitfall": ch["pitfall"],
        "exercises": exercises,
    }


def volume_md(vol: dict) -> str:
    chapters = [ch for ch in CATALOGUE if ch["volume"] == vol["index"]]
    rows = "\n".join(
        f"| {ch['n']} | {ch['title']} | {ch['time']} |"
        for ch in chapters
    )
    template = """# Volume %(roman)s — %(title)s

::: {.partintro title="About Volume %(roman)s"}
%(blurb)s
:::

### Chapters in this volume

| # | Chapter | Time |
|:--|:----------------------------------------|:------------------|
%(rows)s

::: {.checkpoint title="Before you start"}
Read this opener first. The chapters assume the vocabulary introduced here and
the build conventions in `BUILDING.md`. Each chapter is a self-contained entry,
but the volume is written to be read in order.
:::
"""
    return template % {
        "roman": roman(vol["index"]),
        "title": vol["title"],
        "blurb": vol["blurb"],
        "rows": rows,
    }


def appendix_a_md() -> str:
    return """# Appendices

::: {.partintro title="About the Appendices"}
The appendices hold the material that is useful across volumes: the Cortex-M
register map, the STM32 FDCAN message-RAM map, and the worked solutions.
:::

```{=latex}
\\appendix
```

## Appendix A — Cortex-M Registers

### System control block

| Register | Address | Purpose |
|:--|:--|:--|
| `SCB->VTOR` | `0xE000ED08` | Vector-table offset |
| `SCB->AIRCR` | `0xE000ED0C` | Priority grouping and reset |
| `SCB->SCR` | `0xE000ED10` | Sleep and deep-sleep control |
| `SCB->CCR` | `0xE000ED14` | Stack alignment and fault handling |

### NVIC registers

| Register | Address | Purpose |
|:--|:--|:--|
| `NVIC->ISER[0]` | `0xE000E100` | Interrupt set-enable |
| `NVIC->IP[0]` | `0xE000E400` | Interrupt priority |
| `NVIC->STIR` | `0xE000EF00` | Software-triggered interrupt |

### SysTick and DWT

| Register | Address | Purpose |
|:--|:--|:--|
| `SysTick->CTRL` | `0xE000E010` | Timer control |
| `SysTick->LOAD` | `0xE000E014` | Reload value |
| `DWT->CYCCNT` | `0xE0001004` | Cycle counter |
| `DWT->CTRL` | `0xE0001000` | Trace control |

::: {.note title="Reading the tables"}
Addresses are the architectural addresses from the ARMv7-M manual. The vendor
may alias them; the chapter on boot sequence explains how the linker script
maps the aliases.
:::
"""


def appendix_b_md() -> str:
    return """## Appendix B — STM32 FDCAN Map

### Message RAM layout

| Region | Offset | Size | Purpose |
|:--|:--|:--|:--|
| Standard filters | `0x000` | 128 B | 11-bit filter elements |
| Extended filters | `0x080` | 256 B | 29-bit filter elements |
| RX FIFO 0 | `0x180` | 512 B | Received frames |
| RX FIFO 1 | `0x380` | 512 B | Received frames |
| TX FIFO | `0x580` | 512 B | Frames to transmit |
| TX event FIFO | `0x780` | 128 B | Transmission events |

### Bit timing registers

| Register | Field | Purpose |
|:--|:--|:--|
| `NBTP` | `NTSEG1` | Nominal phase segment 1 |
| `NBTP` | `NTSEG2` | Nominal phase segment 2 |
| `NBTP` | `NSJW` | Nominal synchronization jump width |
| `DBTP` | `DTSEG1` | Data phase segment 1 |
| `DBTP` | `DTSEG2` | Data phase segment 2 |
| `DBTP` | `DSJW` | Data synchronization jump width |

::: {.pitfall title="Message RAM aliasing"}
The message RAM is not part of the CAN register block. Its base address comes
from the chip's memory map, and a wrong offset silently corrupts filters or
FIFO elements. Check the reference manual for the exact base.
:::
"""


def appendix_c_md() -> str:
    rows = "\n".join(
        f"| {ch['n']} | {ch['title']} | {ch['labs'][0]} | {ch['labs'][1]} | {ch['labs'][2]} |"
        for ch in CATALOGUE
    )
    return """## Appendix C — Solutions Manual

The full worked solutions for the end-of-chapter labs. Each row names the
chapter, the guided walkthrough, the independent implementation, and the
challenge.

| # | Chapter | Guided | Independent | Challenge |
|:--|:----------------------------------------|:----------------------------------------|:----------------------------------------|:----------------------------------------|
%(rows)s

### How to use the solutions

Read the invariant in the chapter first. The solution below the problem is a
witness, not the definition: reconstruct the mechanism from the invariant, then
compare the result. If the two differ, the invariant was too weak.
""" % {"rows": rows}


def chapter_index_md() -> str:
    rows = "\n".join(
        f"| {ch['n']} | {roman(ch['volume'])} | {ch['title']} | "
        f"{ch['time']} | {ch['space']} |"
        for ch in CATALOGUE
    )
    return """# Chapter Index

Every chapter in the book, grouped by volume, with the cost signature that
makes it recognisable.

| # | Volume | Chapter | Time | Space |
|:--|:--|:----------------------------------------|:------------------|:------------|
%(rows)s

::: {.insight title="How to read the index"}
The time column is the dominant cost of the chapter's mechanism, not the cost
of reading the chapter. When two chapters look plausible, the constraint in the
problem usually settles the choice.
:::
""" % {"rows": rows}


def contents_md() -> str:
    lines = [
        "# ===========================================================================",
        "#  book/contents.txt — generated by scripts/scaffold_chapters.py",
        "#",
        "#  The running order of the body. One source file per line, relative to",
        "#  the repository root. build.sh concatenates these files in order.",
        "# ===========================================================================",
        "",
    ]
    for vol in VOLUMES:
        lines.append(f"# ------------------- Volume {roman(vol['index'])} · {vol['title']} "
                     "-------------------")
        lines.append(f"volume-{vol['index']}-{vol['slug']}/00-front-matter.md")
        for ch in CATALOGUE:
            if ch["volume"] == vol["index"]:
                lines.append(f"volume-{vol['index']}-{vol['slug']}/{ch['file']}")
        lines.append("")
    lines += [
        "# ----------------------------- APPENDICES ---------------------------------",
        "appendices/app-a-cortex-m-registers.md",
        "appendices/app-b-stm32-fdcan-map.md",
        "appendices/app-c-solutions-manual.md",
        "",
    ]
    return "\n".join(lines)


# ---------------------------------------------------------------------------
# Plan and consistency
# ---------------------------------------------------------------------------
def plan() -> list[tuple[Path, str]]:
    items: list[tuple[Path, str]] = []
    for vol in VOLUMES:
        directory = ROOT / f"volume-{vol['index']}-{vol['slug']}"
        items.append((directory / "00-front-matter.md", volume_md(vol)))
        for ch in CATALOGUE:
            if ch["volume"] == vol["index"]:
                items.append((directory / ch["file"], chapter_md(ch)))
    items += [
        (ROOT / "appendices" / "app-a-cortex-m-registers.md", appendix_a_md()),
        (ROOT / "appendices" / "app-b-stm32-fdcan-map.md", appendix_b_md()),
        (ROOT / "appendices" / "app-c-solutions-manual.md", appendix_c_md()),
        (ROOT / "book" / "frontmatter" / "13-chapter-index.md", chapter_index_md()),
        (ROOT / "book" / "contents.txt", contents_md()),
    ]
    return items


def is_written(path: Path) -> bool:
    """A generated stub carries a draft note; a hand-written chapter drops it."""
    if not path.exists():
        return False
    return "::: {.draftnote}" not in path.read_text(encoding="utf-8")


def check() -> list[str]:
    problems: list[str] = []
    if len(CATALOGUE) != 17:
        problems.append(f"catalogue has {len(CATALOGUE)} chapters, expected 17")
    numbers = [ch["n"] for ch in CATALOGUE]
    if numbers != list(range(1, 18)):
        problems.append("chapter numbers must be exactly 1..17 in order")
    for vol in VOLUMES:
        count = sum(1 for ch in CATALOGUE if ch["volume"] == vol["index"])
        expected = {1: 6, 2: 4, 3: 7}[vol["index"]]
        if count != expected:
            problems.append(f"volume {vol['index']} has {count} chapters, expected {expected}")
    for ch in CATALOGUE:
        for key in ("title", "hook", "invariant", "time", "space",
                    "problem", "solution", "pitfall"):
            if not ch.get(key):
                problems.append(f"chapter {ch['n']} has an empty {key}")
        if len(ch["labs"]) != 3:
            problems.append(f"chapter {ch['n']} has {len(ch['labs'])} labs, expected 3")
    return problems


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------
def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--dry-run", action="store_true",
                        help="show what would be written")
    parser.add_argument("--only-missing", action="store_true",
                        help="do not overwrite existing files")
    parser.add_argument("--force", action="store_true",
                        help="overwrite written chapters with fresh stubs")
    parser.add_argument("--check", action="store_true",
                        help="verify the catalogue and exit")
    args = parser.parse_args()

    problems = check()
    if args.check:
        for problem in problems:
            print(problem, file=sys.stderr)
        total_labs = sum(len(ch["labs"]) for ch in CATALOGUE)
        print(f"catalogue: {len(CATALOGUE)} chapters in {len(VOLUMES)} volumes, "
              f"{total_labs} labs"
              + (f", {len(problems)} problem(s)" if problems else ", all consistent"))
        return 1 if problems else 0

    written = 0
    skipped = 0
    for path, text in plan():
        if path.exists() and not args.force:
            if args.only_missing or is_written(path):
                skipped += 1
                continue
        if args.dry_run:
            print(f"would write {path.relative_to(ROOT)}")
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        written += 1

    if args.dry_run:
        return 0

    print(f"catalogue : {len(CATALOGUE)} chapters in {len(VOLUMES)} volumes")
    print(f"written   : {written} files" + (f", {skipped} skipped" if skipped else ""))
    for problem in problems:
        print(f"warning: {problem}", file=sys.stderr)
    print("next      : python3 scripts/make_highlight_theme.py && ./build.sh pdf")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())