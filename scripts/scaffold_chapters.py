#!/usr/bin/env python3
"""Generate the catalogue, volume openers, chapter stubs, appendices, and
running order for *Embedded Systems with CAN and RTOS*.

The book is organised as seven volumes:

    Volume I   — Bare Metal Foundations             chapters 1–6
    Volume II  — RTOS Safety                        chapters 7–10
    Volume III — CAN Protocols                      chapters 11–17
    Volume IV  — Board-Level Serial Protocols       chapters 18–22
    Volume V   — Industrial Fieldbuses              chapters 23–27
    Volume VI  — Deterministic Industrial Ethernet  chapters 28–32
    Volume VII — Automotive, Safety & Wireless      chapters 33–37

Running

    python3 scripts/scaffold_chapters.py

regenerates the Markdown scaffolds, ``book/contents.txt``, and the two
print-edition manifests from the catalogue in this file. A chapter that has been written by hand (its draft note has been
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
    {
        "index": 4,
        "slug": "board-level-serial",
        "title": "Board-Level Serial Protocols",
        "blurb": "Asynchronous UART/RS-485 framing, Modbus RTU and TCP, SPI and "
                 "QSPI with DMA, I2C/SMBus/I3C, and 1-Wire/LIN/SENT. The volume "
                 "turns the chip's serial peripherals into deterministic "
                 "point-to-point links with proven timing budgets.",
    },
    {
        "index": 5,
        "slug": "industrial-fieldbuses",
        "title": "Industrial Fieldbuses",
        "blurb": "PROFIBUS DP/PA, DeviceNet and CIP, HART and the 4-20 mA "
                 "loop, BACnet MS/TP, LonWorks, and ISO 11783 ISOBUS. The "
                 "volume compares the legacy and heavy-industry fieldbuses "
                 "that still run the plant.",
    },
    {
        "index": 6,
        "slug": "industrial-ethernet",
        "title": "Deterministic Industrial Ethernet",
        "blurb": "Ethernet MAC/PHY and PTP, EtherCAT, PROFINET RT/IRT, "
                 "EtherNet/IP CIP Sync, and TSN with OPC UA PubSub. The volume "
                 "builds a deterministic Layer 2 and Layer 3 real-time path.",
    },
    {
        "index": 7,
        "slug": "automotive-safety-wireless",
        "title": "Automotive, Safety & Wireless",
        "blurb": "FlexRay and automotive Ethernet, black-channel functional "
                 "safety, BLE and LoRaWAN, and the multi-protocol gateway. The "
                 "volume closes the series with x-by-wire determinism and the "
                 "industrial wireless trade-off.",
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
# Volumes IV–VII catalogue (Chapters 18–37).
# ---------------------------------------------------------------------------
CATALOGUE += [
    {
        "n": 18, "volume": 4, "file": "ch18-uart-rs485-framing.md",
        "title": "UART, RS-485 Framing",
        "hook": "A UART frame is a start bit, eight data bits, and a stop bit; when "
                "the baud-rate prescaler is wrong the receiver samples at the wrong "
                "instant and the frame becomes a different byte.",
        "invariant": "A baud rate is valid only when the prescaler and the "
                     "oversampling ratio place every sample point inside the same "
                     "bit over the full frame, including the clock drift of the "
                     "sender and the receiver.",
        "time": "O(1) baud-rate solve", "space": "O(1) configuration",
        "cues": ["baud rate", "oversampling", "RS-485 turnaround", "clock drift"],
        "labs": ["Derive the baud-rate prescaler for a 16x oversampled UART",
                 "Add RS-485 DE/RE turnaround timing",
                 "Stress the framing machine with a drifting clock"],
        "problem": "A Modbus RTU link runs at 115.2 kbit/s on an internal RC "
                   "oscillator rated plus or minus 2 percent; the third byte of a "
                   "response is occasionally read as a different value when the "
                   "cabinet is warm.",
        "solution": "Compute the oversampling prescaler and the sample point as a "
                    "function of the clock, then reject a baud rate whose "
                    "accumulated drift crosses the last sample point.",
        "pitfall": "Computing the prescaler with integer division and forgetting "
                   "that the remainder is a sample-point error that accumulates "
                   "over ten bits.",
        "exercises": ["Derive the 16x oversampling prescaler for 115.2 kbit/s.",
                      "Compute the worst-case sample-point drift over one frame.",
                      "Write the framing state machine as an enum class."],
    },
    {
        "n": 19, "volume": 4, "file": "ch19-modbus-rtu-ascii-tcp.md",
        "title": "Modbus RTU, ASCII, TCP",
        "hook": "Modbus RTU delimits frames by silence: 3.5 characters end a frame "
                "and 1.5 characters separate characters. The timer that measures "
                "the interval is the protocol.",
        "invariant": "A Modbus RTU frame is valid only when the silent-interval "
                     "timer and the CRC-16/IBM check both agree on the frame "
                     "boundary and the payload.",
        "time": "O(1) timer state", "space": "O(1) frame buffer",
        "cues": ["silent interval", "CRC-16", "function code", "MBAP header"],
        "labs": ["Implement the RTU silent-interval timer",
                 "Compute CRC-16/IBM by table and by bit",
                 "Frame an MBAP request for Modbus TCP"],
        "problem": "A gateway forwards a Modbus response before the 3.5-character "
                   "silent interval has elapsed, so the master concatenates two "
                   "frames and the CRC fails.",
        "solution": "Measure the silent interval from the last byte with a state "
                    "machine and hand the frame to CRC only after the interval "
                    "expires.",
        "pitfall": "Using the 1.5-character inter-character interval as the "
                   "3.5-character frame boundary, or resetting the timer on every "
                   "byte.",
        "exercises": ["Derive the 3.5-character interval at 9600 bit/s.",
                      "Compare the CRC-16 table and bitwise algorithms.",
                      "Encode an MBAP header and its length field."],
    },
    {
        "n": 20, "volume": 4, "file": "ch20-spi-qspi-dma.md",
        "title": "SPI, QSPI, DMA",
        "hook": "SPI has no address and no acknowledgement: the master selects a "
                "slave, clocks a bit, and the slave's setup/hold window decides "
                "whether the bit is the one the master sent.",
        "invariant": "An SPI transfer is valid only when the round-trip setup and "
                     "hold margins are positive at every slave for the chosen "
                     "CPOL/CPHA mode and clock.",
        "time": "O(1) clock phase", "space": "O(N) descriptor ring",
        "cues": ["CPOL", "CPHA", "setup/hold", "DMA ring", "QSPI"],
        "labs": ["Derive the setup/hold margins for a 16 MHz SPI clock",
                 "Trace a full-duplex DMA transfer across a descriptor ring",
                 "Map a QSPI flash into the memory-mapped XIP window"],
        "problem": "A QSPI flash works on the bench at 80 MHz but returns "
                   "corrupted IDs on the production board because the PCB trace "
                   "adds 3 ns and the hold margin was 1 ns.",
        "solution": "Derive setup and hold from the clock period, the slave "
                    "requirements, the trace delay, and the master output delay, "
                    "then derate until both margins are positive.",
        "pitfall": "Selecting CPHA after the first byte has been clocked, which "
                   "puts the sample point on the wrong edge.",
        "exercises": ["Derive setup and hold at 80 MHz with a 3 ns trace.",
                      "Size a DMA descriptor ring for a 64 KiB transfer.",
                      "Compute the QSPI XIP latency."],
    },
    {
        "n": 21, "volume": 4, "file": "ch21-i2c-smbus-i3c.md",
        "title": "I2C, SMBus, I3C",
        "hook": "I2C is an open-drain bus: the high level is an RC rise, and the "
                "clock can be stretched by a slave that is not ready.",
        "invariant": "An I2C bus is valid only when the pull-up resistor is inside "
                     "the Rmin/Rmax window for the bus capacitance, and every "
                     "master observes the same arbitration and timeout rules.",
        "time": "O(1) pull-up solve", "space": "O(1) bus state",
        "cues": ["open drain", "pull-up", "clock stretching", "arbitration",
                 "SMBus timeout"],
        "labs": ["Compute Rmin and Rmax for a 400 pF bus at 400 kHz",
                 "Trace a multi-master arbitration loss",
                 "Add an SMBus timeout and a PEC byte"],
        "problem": "A 400 kHz I2C bus works with one sensor and fails when a "
                   "second sensor adds 80 pF, because the rise time exceeds the "
                   "standard and a repeated start is interpreted as a stop.",
        "solution": "Compute the pull-up from the bus capacitance and the rise "
                    "time, choose the nearest E-series value inside the window, "
                    "and add a timeout state.",
        "pitfall": "Sizing the pull-up for DC current only and ignoring the "
                   "open-drain rise time.",
        "exercises": ["Compute Rmin and Rmax for 400 pF at 400 kHz.",
                      "Trace clock stretching and arbitration.",
                      "Add the SMBus PEC byte."],
    },
    {
        "n": 22, "volume": 4, "file": "ch22-onewire-lin-sent.md",
        "title": "1-Wire, LIN, SENT",
        "hook": "1-Wire and LIN share a single wire for power and data; the "
                "slave's time slot is defined by a falling edge and the master's "
                "sampling instant.",
        "invariant": "A 1-Wire or LIN time slot is valid only when the slave's "
                     "response window and the master's sample point are both "
                     "inside the same slot after the wire RC delay and the node "
                     "clock drift.",
        "time": "O(N) ROM search", "space": "O(1) time slot",
        "cues": ["time slot", "ROM search", "LIN sync break", "enhanced "
                 "checksum", "SENT nibble"],
        "labs": ["Implement the 1-Wire binary-tree ROM search",
                 "Frame a LIN 2.2A schedule table",
                 "Decode a SENT nibble from tick time"],
        "problem": "A LIN schedule runs at 19.2 kbit/s and the tenth frame is "
                   "occasionally missed because the master's sync break is "
                   "shorter than 13 bits after the transceiver delay.",
        "solution": "Derive the sync break and slot timing from the clock, "
                    "enforce a 13-bit break, and verify the enhanced checksum "
                    "over the protected identifier and data.",
        "pitfall": "Counting the break in bit times without adding the "
                   "transceiver propagation delay.",
        "exercises": ["Run the 1-Wire ROM search on three devices.",
                      "Compute a LIN PID and enhanced checksum.",
                      "Decode a SENT nibble from 12 tick times."],
    },
    {
        "n": 23, "volume": 5, "file": "ch23-profibus-dp-pa.md",
        "title": "PROFIBUS DP, PA",
        "hook": "PROFIBUS DP is a token-passing ring over RS-485; the token "
                "rotation time is the contract that tells a master when it will "
                "next own the bus.",
        "invariant": "A PROFIBUS token ring is valid only when the measured token "
                     "rotation time does not exceed the configured target and "
                     "every station's slot time fits the telegram.",
        "time": "O(1) token state", "space": "O(1) slot budget",
        "cues": ["token ring", "slot time", "TTR", "FDL frame", "MBP safety"],
        "labs": ["Derive SLOT, SDR, and TR from the baud rate",
                 "Trace a token rotation across 32 stations",
                 "Build an MBP intrinsically safe segment"],
        "problem": "A DP segment runs at 1.5 Mbit/s with 32 stations and the "
                   "token rotation exceeds TTR, so the watchdog trips and the PLC "
                   "drops to fail-safe.",
        "solution": "Derive the slot time, station delay, and token rotation from "
                    "the baud rate, station count, and telegram length, then "
                    "reject a configuration whose worst case exceeds TTR.",
        "pitfall": "Setting TTR to the sum of telegram times without the idle "
                   "and token frames.",
        "exercises": ["Derive TTR for 32 stations at 1.5 Mbit/s.",
                      "Encode an FDL frame header.",
                      "Compute the MBP intrinsic-safety power budget."],
    },
    {
        "n": 24, "volume": 5, "file": "ch24-devicenet-can-cip.md",
        "title": "DeviceNet, CAN, CIP",
        "hook": "DeviceNet carries CIP objects over CAN 2.0B; the 11-bit Group "
                "1/2/3 identifier allocation decides which nodes can coexist.",
        "invariant": "A DeviceNet network is valid only when every MAC ID is "
                     "unique and every explicit or I/O connection has a "
                     "producer/consumer pair with a matching expected packet "
                     "rate.",
        "time": "O(1) object access", "space": "O(1) per object",
        "cues": ["CIP object", "MAC ID", "Group 1/2/3", "explicit messaging",
                 "I/O poll"],
        "labs": ["Run the duplicate MAC ID check",
                 "Build a CIP class/instance/attribute dictionary",
                 "Choose explicit, polled, COS, or cyclic I/O"],
        "problem": "Two DeviceNet scanners claim the same MAC ID after a "
                   "replacement, and the second scanner's I/O connection "
                   "silently never opens.",
        "solution": "Run a duplicate MAC ID check in the explicit message, model "
                    "the device as a CIP object dictionary, and drive a "
                    "connection state machine.",
        "pitfall": "Allocating Group 2 only and ignoring the Group 1 explicit "
                   "messaging budget.",
        "exercises": ["Run a duplicate MAC ID check.",
                      "Fragment a CIP message over CAN.",
                      "Compare polled and change-of-state I/O."],
    },
    {
        "n": 25, "volume": 5, "file": "ch25-hart-field-comm.md",
        "title": "HART, FieldComm",
        "hook": "HART superimposes a 1200/2200 Hz FSK signal on the 4-20 mA "
                "loop; the digital signal shares the wire with the analog "
                "measurement.",
        "invariant": "A HART frame is valid only when the phase-continuous FSK "
                     "demodulator recovers both frequencies inside the bit "
                     "window and the loop current stays inside the analog range.",
        "time": "O(1) demodulate", "space": "O(1) sample",
        "cues": ["Bell 202", "FSK", "4-20 mA", "burst mode", "Goertzel"],
        "labs": ["Derive the Bell 202 mark and space frequencies",
                 "Implement a Goertzel demodulator",
                 "Trace a HART burst-mode transaction"],
        "problem": "A HART transmitter works at 25 C but the demodulator loses "
                   "bit sync at minus 20 C because the ceramic resonator drifts "
                   "and the band-pass filter shifts.",
        "solution": "Use a Goertzel or correlator demodulator at both "
                    "frequencies with a phase-continuous mark/space and a "
                    "drift-tolerant bit clock.",
        "pitfall": "Treating HART as a pure analog signal and forgetting the "
                   "1 mA digital swing.",
        "exercises": ["Derive the Bell 202 bit period.",
                      "Compute the Goertzel bin for 1200 Hz.",
                      "Trace the burst-mode state machine."],
    },
    {
        "n": 26, "volume": 5, "file": "ch26-bacnet-mstp-lonworks.md",
        "title": "BACnet MS/TP, LonWorks",
        "hook": "BACnet MS/TP is a master-slave token bus over RS-485; the "
                "token, not the collision, decides who transmits.",
        "invariant": "A BACnet MS/TP segment is valid only when exactly one "
                     "master holds the token, the header and data CRCs pass, and "
                     "the APDU tag encoding is unambiguous.",
        "time": "O(1) token state", "space": "O(1) APDU",
        "cues": ["token pass", "CRC-8", "CRC-16", "APDU tag", "LonTalk CSMA"],
        "labs": ["Implement the MS/TP token state machine",
                 "Compute the header CRC-8 and data CRC-16",
                 "Encode an APDU tag context"],
        "problem": "A BACnet MS/TP segment with two masters configured at the "
                   "same MAC address loses the token and all points freeze.",
        "solution": "Run a token-passing state machine with Npoll and Nretry, "
                    "check the header CRC-8 and data CRC-16, and encode APDU "
                    "tags with an explicit context.",
        "pitfall": "Computing the header CRC over the wrong octet count.",
        "exercises": ["Trace the MS/TP token state machine.",
                      "Compute the header and data CRCs.",
                      "Compare BACnet MS/TP and LonTalk CSMA."],
    },
    {
        "n": 27, "volume": 5, "file": "ch27-iso11783-isobus.md",
        "title": "ISO 11783, ISOBUS",
        "hook": "ISO 11783 extends J1939 to agricultural implements: the "
                "Virtual Terminal and Task Controller are object pools that a "
                "tractor uploads to an implement.",
        "invariant": "An ISOBUS network is valid only when the VT object-pool "
                     "upload completes with stable object IDs and the TC "
                     "process data is assigned to a documented DDOP.",
        "time": "O(1) VT state", "space": "O(1) object pool",
        "cues": ["Virtual Terminal", "object pool", "Task Controller", "DDOP",
                 "ETP"],
        "labs": ["Run a VT object-pool upload",
                 "Build a Task Controller DDOP",
                 "Trace an Extended Transport Protocol transfer"],
        "problem": "An implement VT object pool uploads on one tractor and "
                   "fails on another because the working-set object IDs are not "
                   "stable across power cycles.",
        "solution": "Keep object IDs stable, run an upload state machine with "
                    "version negotiation, and assign TC process data through an "
                    "explicit DDOP.",
        "pitfall": "Assuming the VT supports every object type in the standard.",
        "exercises": ["Trace the VT upload state machine.",
                      "Build a DDOP data-element assignment.",
                      "Size an ETP transfer for a 100 KiB pool."],
    },
    {
        "n": 28, "volume": 6, "file": "ch28-ethernet-mac-phy-ptp.md",
        "title": "Ethernet MAC, PHY, PTP",
        "hook": "Ethernet MAC/PHY is a clocked pipeline: the MII transfers a "
                "nibble per clock and the PHY PTP clock timestamps the frame at "
                "the wire.",
        "invariant": "A deterministic Ethernet frame is valid only when the DMA "
                     "descriptor ring has a free slot, the setup/hold margins "
                     "are positive at the PHY, and the PTP servo keeps the path "
                     "delay inside the budget.",
        "time": "O(1) ring op", "space": "O(N) descriptors",
        "cues": ["MII", "RMII", "descriptor ring", "PTP", "PI servo"],
        "labs": ["Size a zero-copy DMA descriptor ring",
                 "Derive the PTP path delay",
                 "Tune the PI clock servo"],
        "problem": "A PROFINET device misses its cycle because a zero-copy TX "
                   "descriptor ring overruns when the stack bursts three frames.",
        "solution": "Use a fixed-capacity descriptor ring with ownership bits, "
                    "PTP hardware timestamping, and a PI servo with a bounded "
                    "correction.",
        "pitfall": "Sharing one descriptor ring between TX and RX and losing the "
                   "ownership bit.",
        "exercises": ["Size the descriptor ring for a 1 ms cycle.",
                      "Derive the PTP path delay from four timestamps.",
                      "Choose the PI gains for a 1 s sync interval."],
    },
    {
        "n": 29, "volume": 6, "file": "ch29-ethercat-internals.md",
        "title": "EtherCAT, Internals",
        "hook": "EtherCAT processes frames on the fly: each slave reads and "
                "writes its slice of the datagram as the frame passes, without "
                "store-and-forward.",
        "invariant": "An EtherCAT datagram is valid only when the FMMU "
                     "logical-to-physical mapping agrees with the sync manager "
                     "and the working counter matches the expected number of "
                     "slaves.",
        "time": "O(1) FMMU", "space": "O(1) datagram",
        "cues": ["on-the-fly", "FMMU", "sync manager", "working counter",
                 "distributed clock"],
        "labs": ["Configure an FMMU entry",
                 "Implement the working-counter check",
                 "Compensate a distributed clock drift"],
        "problem": "An EtherCAT slave maps a PDO to the wrong FMMU entry after "
                   "a firmware update, and the master's working counter still "
                   "matches because the slave echoes the frame.",
        "solution": "Configure FMMU entries with explicit logical start and "
                    "length and a sync-manager direction, and validate the "
                    "working counter per datagram.",
        "pitfall": "Trusting the working counter without checking the FMMU "
                   "direction.",
        "exercises": ["Map a PDO through an FMMU entry.",
                      "Compute the distributed-clock drift.",
                      "Read a CoE object over EtherCAT."],
    },
    {
        "n": 30, "volume": 6, "file": "ch30-profinet-rt-irt.md",
        "title": "PROFINET RT, IRT",
        "hook": "PROFINET IO RT and IRT share Ethernet but not the same "
                "schedule: RT uses a VLAN priority and IRT reserves "
                "isochronous bandwidth.",
        "invariant": "A PROFINET frame is valid only when the dynamic frame "
                     "packing fits the cycle, the DCP discovery completed, and "
                     "the MRP redundancy path is inside the 200 ms failover "
                     "budget.",
        "time": "O(1) frame schedule", "space": "O(1) DCP record",
        "cues": ["RT", "IRT", "frame packing", "DCP", "MRP"],
        "labs": ["Derive the dynamic frame packing for a cycle",
                 "Run a DCP discovery sequence",
                 "Measure the MRP failover budget"],
        "problem": "A PROFINET IRT line drops to RT after a redundancy switch "
                   "because the MRP failover exceeds the IRT cycle.",
        "solution": "Compute the frame packing per cycle, validate the MRP "
                    "failover budget, and keep the IRT schedule in the device.",
        "pitfall": "Commissioning DCP with a device name that contains the "
                   "wrong port.",
        "exercises": ["Pack three frames into a 1 ms cycle.",
                      "Run the DCP state machine.",
                      "Compute the MRP failover time."],
    },
    {
        "n": 31, "volume": 6, "file": "ch31-ethernet-ip-cip-sync.md",
        "title": "EtherNet/IP, CIP Sync",
        "hook": "EtherNet/IP encapsulates CIP over TCP and UDP; class 0/1 "
                "implicit I/O is cyclic and class 3 explicit messaging is not.",
        "invariant": "An EtherNet/IP connection is valid only when the "
                     "encapsulation header length and session handle match the "
                     "CIP connection and the RPI jitter is inside the "
                     "consumer's tolerance.",
        "time": "O(1) header", "space": "O(1) session",
        "cues": ["encapsulation header", "class 1", "RPI", "CIP Sync",
                 "explicit message"],
        "labs": ["Encode the encapsulation header",
                 "Derive the RPI from the jitter budget",
                 "Synchronize a CIP Sync node"],
        "problem": "An implicit I/O connection runs at a 10 ms RPI but the "
                   "consumer jitter reaches 14 ms because TCP explicit traffic "
                   "shares the same stack.",
        "solution": "Separate the implicit UDP path from the explicit TCP path, "
                    "derive the RPI from the jitter budget, and use the CIP "
                    "Sync IEEE 1588 profile.",
        "pitfall": "Sending class 1 I/O over TCP.",
        "exercises": ["Encode an encapsulation header.",
                      "Derive an RPI from a jitter budget.",
                      "Trace a CIP Sync sync/delay request."],
    },
    {
        "n": 32, "volume": 6, "file": "ch32-tsn-opcua-pubsub.md",
        "title": "TSN, OPC UA PubSub",
        "hook": "IEEE 802.1AS gPTP distributes time; the Time-Aware Shaper "
                "gates transmission into windows, and OPC UA PubSub carries "
                "the payload.",
        "invariant": "A TSN stream is valid only when the shaper gate list and "
                     "the guard bands leave a positive transmission window for "
                     "every frame at every bridge.",
        "time": "O(1) shaper gate", "space": "O(1) frame",
        "cues": ["gPTP", "Time-Aware Shaper", "guard band", "preemption",
                 "UADP"],
        "labs": ["Build a gate control list",
                 "Derive the guard band from the frame size",
                 "Encode an OPC UA PubSub UADP message"],
        "problem": "A TSN talker misses its gate window because the guard band "
                   "was computed without the maximum frame size, and the frame "
                   "is preempted after the gate closes.",
        "solution": "Compute gate control lists with guard bands from the frame "
                    "size and link rate, use 802.1Qbu preemption, and encode OPC "
                    "UA PubSub over UADP.",
        "pitfall": "Using a single gate for all priorities.",
        "exercises": ["Build a gate list for three priorities.",
                      "Derive the guard band at 1 Gbit/s.",
                      "Encode a UADP network message."],
    },
    {
        "n": 33, "volume": 7, "file": "ch33-flexray-tdma-bus.md",
        "title": "FlexRay, TDMA Bus",
        "hook": "FlexRay is a dual-channel TDMA bus: every node owns a static "
                "slot and the cycle repeats with a known macrotick.",
        "invariant": "A FlexRay cycle is valid only when every static slot fits "
                     "its frame, the macrotick sync keeps the nodes inside the "
                     "fault-tolerant midpoint, and the dynamic minislots do not "
                     "overrun.",
        "time": "O(1) TDMA slot", "space": "O(1) macro tick",
        "cues": ["TDMA", "macrotick", "microtick", "startup", "POC"],
        "labs": ["Derive the macrotick from the cluster clock",
                 "Trace the startup and wakeup state machines",
                 "Walk the POC state machine"],
        "problem": "A FlexRay cluster loses synchronization at startup because "
                   "one node's crystal is outside the plus or minus 1500 ppm "
                   "window and the startup pattern never completes.",
        "solution": "Derive macrotick and microtick, run the startup and wakeup "
                    "state machines, and enforce the POC state transitions.",
        "pitfall": "Configuring the static slot length in microticks instead of "
                   "macroticks.",
        "exercises": ["Derive the macrotick for a 10 Mbit/s cluster.",
                      "Trace the FlexRay startup pattern.",
                      "Walk the POC state machine."],
    },
    {
        "n": 34, "volume": 7, "file": "ch34-automotive-ethernet-someip.md",
        "title": "Automotive Ethernet, SOME/IP",
        "hook": "Automotive Ethernet uses a single twisted pair with PAM3 and "
                "echo cancellation; SOME/IP carries service discovery and RPC "
                "over it.",
        "invariant": "An automotive Ethernet link is valid only when the PAM3 "
                     "echo canceller converges, the SOME/IP header length "
                     "matches the payload, and DoIP diagnostic routing is inside "
                     "the ISO 13400 budget.",
        "time": "O(1) serialization", "space": "O(1) header",
        "cues": ["100BASE-T1", "PAM3", "echo cancellation", "SOME/IP", "DoIP"],
        "labs": ["Derive the PAM3 symbol rate",
                 "Serialize a SOME/IP RPC header",
                 "Route a DoIP diagnostic request"],
        "problem": "A 100BASE-T1 camera link drops frames when the harness "
                   "length changes because the echo canceller was trained on "
                   "the bench cable.",
        "solution": "Retrain the PAM3 echo canceller, serialize SOME/IP with "
                    "service discovery, and activate DoIP routing explicitly.",
        "pitfall": "Assuming 1000BASE-T1 and 100BASE-T1 share the same PHY "
                   "training.",
        "exercises": ["Derive the PAM3 symbol rate.",
                      "Serialize a SOME/IP header.",
                      "Trace a DoIP routing activation."],
    },
    {
        "n": 35, "volume": 7, "file": "ch35-black-channel-safety.md",
        "title": "Black-Channel Safety",
        "hook": "The black channel is the space between two safety endpoints: "
                "the channel may corrupt, repeat, reorder, or delay, and the "
                "safety code must detect it.",
        "invariant": "A black-channel claim is valid only when the CRC, the "
                     "sequence number, and the watchdog timer together keep the "
                     "residual error probability below the SIL target.",
        "time": "O(1) CRC", "space": "O(1) frame",
        "cues": ["black channel", "SIL 3", "CRC", "sequence number",
                 "watchdog"],
        "labs": ["Derive the residual error probability",
                 "Implement the SIL 3 CRC and sequence number",
                 "Trace the watchdog timer"],
        "problem": "A PROFIsafe device passes SIL 3 validation on the bench but "
                   "a repeated frame after a network loop is accepted because "
                   "the sequence number wraps without a restart.",
        "solution": "Run a SIL 3 CRC over the whole frame, validate the sequence "
                    "number delta, arm a watchdog timer, and detect masquerade.",
        "pitfall": "Validating only the payload and not the sequence number.",
        "exercises": ["Derive the residual error probability.",
                      "Compute a SIL 3 CRC.",
                      "Size the watchdog timer."],
    },
    {
        "n": 36, "volume": 7, "file": "ch36-industrial-wireless-ble-lora.md",
        "title": "Industrial Wireless, BLE, LoRa",
        "hook": "BLE and LoRa are wireless, but determinism comes from the "
                "connection interval and the time-on-air budget, not from the "
                "radio.",
        "invariant": "A wireless link is valid only when the connection interval "
                     "or the LoRa time-on-air plus the retransmission budget "
                     "fits the application deadline.",
        "time": "O(1) interval", "space": "O(1) air time",
        "cues": ["connection interval", "spreading factor", "time-on-air",
                 "link budget", "duty cycle"],
        "labs": ["Derive a BLE connection interval from the deadline",
                 "Compute LoRa time-on-air from SF and bandwidth",
                 "Close a link budget"],
        "problem": "A BLE sensor misses its 100 ms deadline because the "
                   "connection interval is 45 ms but three retransmissions push "
                   "the worst case past the deadline.",
        "solution": "Derive the connection interval from the deadline and the "
                    "retransmission count; for LoRa compute time-on-air from SF, "
                    "bandwidth, and preamble.",
        "pitfall": "Sizing the connection interval from the average instead of "
                   "the worst case.",
        "exercises": ["Derive a BLE connection interval.",
                      "Compute LoRa time-on-air for SF9.",
                      "Close a 10 km link budget."],
    },
    {
        "n": 37, "volume": 7, "file": "ch37-protocol-gateways-digital-twin.md",
        "title": "Protocol Gateways, Digital Twin",
        "hook": "A gateway between CAN FD, EtherCAT, Modbus TCP, and OPC UA is a "
                "set of rings and a routing matrix, not a stack of protocol "
                "conversions.",
        "invariant": "A multi-protocol gateway is valid only when every ingress "
                     "frame finds a zero-copy route to an egress ring and the "
                     "end-to-end latency budget is positive at the worst case.",
        "time": "O(1) route", "space": "O(1) ring",
        "cues": ["gateway matrix", "zero-copy", "ring", "latency budget",
                 "digital twin"],
        "labs": ["Build the gateway routing matrix",
                 "Derive the end-to-end latency budget",
                 "Size the ingress and egress rings"],
        "problem": "A gateway between CAN FD and OPC UA drops frames at the "
                   "peak because the routing matrix copies each frame twice and "
                   "the egress ring is one slot deep.",
        "solution": "Route descriptor handles zero-copy, give every ring a "
                    "compile-time capacity, and prove the worst-case latency "
                    "budget per route.",
        "pitfall": "Measuring average latency and ignoring worst-case "
                   "queueing.",
        "exercises": ["Build a three-protocol routing matrix.",
                      "Derive the worst-case latency budget.",
                      "Size the rings for a 1 ms cycle."],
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
Chapter %(n)d of 37 · Volume %(roman)s · Time %(time)s · Space %(space)s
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


def appendix_c_md(numbers: list[int] | None = None,
                  scope_note: str | None = None) -> str:
    selected = [ch for ch in CATALOGUE if numbers is None or ch["n"] in numbers]
    rows = "\n".join(
        f"| {ch['n']} | {ch['title']} | {ch['labs'][0]} | {ch['labs'][1]} | {ch['labs'][2]} |"
        for ch in selected
    )
    note = f"{scope_note}\n\n" if scope_note else ""
    return """## Appendix C — Solutions Manual

The full worked solutions for the end-of-chapter labs. Each row names the
chapter, the guided walkthrough, the independent implementation, and the
challenge.

%(note)s| # | Chapter | Guided | Independent | Challenge |
|:--|:----------------------------------------|:----------------------------------------|:----------------------------------------|:----------------------------------------|
%(rows)s

### How to use the solutions

Read the invariant in the chapter first. The solution below the problem is a
witness, not the definition: reconstruct the mechanism from the invariant, then
compare the result. If the two differ, the invariant was too weak.
""" % {"rows": rows, "note": note}


def appendix_d_md() -> str:
    return """## Appendix D — Protocol Comparison Matrix

::: {.draftnote}
Scaffold: the comparison matrix stub is in place. The 20 protocol rows, the
determinism classes, and the topology and safety columns are still to be
written.
:::

A single table that compares every protocol in Volumes III–VII on bit rate,
maximum payload, determinism class, topology, physical medium, clock-sync
precision, safety-certification support, and MCU peripheral requirements.

| Protocol | Volume | Bit rate | Max payload | Determinism | Topology | Medium |
|:--|:--|:--|:--|:--|:--|:--|
| (to be filled) | | | | | | |
"""


def host_test(n: int) -> str:
    """The host-test name a chapter index row cites (Chapter 1 is special)."""
    return "test_boot_sequence" if n == 1 else f"test_ch{n:02d}"


def book_chapter_index_md(book: dict) -> str:
    volumes = set(book["volumes"])
    rows = "\n".join(
        f"| {ch['n']} | {roman(ch['volume'])} | {ch['title']} | "
        f"`{host_test(ch['n'])}` |"
        for ch in CATALOGUE if ch["volume"] in volumes
    )
    return """# Chapter Index

Every chapter in this book, grouped by volume, with the host test that proves
its core invariant. Run `make verify-code` to execute them all.

| # | Volume | Chapter | Host test |
|:--|:--|:----------------------------------------|:--|
%(rows)s

::: {.insight title="How to read the index"}
The host-test column is the executable form of the chapter's core invariant.
The test fails when the invariant is broken; it is not a demonstration of the
happy path. When two chapters look plausible, the constraint in the problem
usually settles the choice.
:::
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


BOOKS = [
    {
        "name": "book-one",
        "manifest": "contents-book-one.txt",
        "volumes": (1, 2, 3),
        "appendices": (
            "app-a-cortex-m-registers.md",
            "app-b-stm32-fdcan-map.md",
            "app-c-solutions-book-one.md",
        ),
    },
    {
        "name": "book-two",
        "manifest": "contents-book-two.txt",
        "volumes": (4, 5, 6, 7),
        "appendices": (
            "app-a-cortex-m-registers.md",
            "app-b-stm32-fdcan-map.md",
            "app-c-solutions-book-two.md",
            "app-d-protocol-comparison-matrix.md",
        ),
    },
]


def _contents_body(header: str, volumes: list[dict],
                   appendix_files: tuple[str, ...] | list[str]) -> str:
    lines = [
        "# ===========================================================================",
        f"#  {header}",
        "#",
        "#  The running order of the body. One source file per line, relative to",
        "#  the repository root. build.sh concatenates these files in order.",
        "# ===========================================================================",
        "",
    ]
    for vol in volumes:
        lines.append(f"# ------------------- Volume {roman(vol['index'])} · {vol['title']} "
                     "-------------------")
        lines.append(f"volume-{vol['index']}-{vol['slug']}/00-front-matter.md")
        for ch in CATALOGUE:
            if ch["volume"] == vol["index"]:
                lines.append(f"volume-{vol['index']}-{vol['slug']}/{ch['file']}")
        lines.append("")
    lines.append("# ----------------------------- APPENDICES ---------------------------------")
    for name in appendix_files:
        lines.append(f"appendices/{name}")
    lines.append("")
    return "\n".join(lines)


def contents_md() -> str:
    return _contents_body(
        "book/contents.txt — generated by scripts/scaffold_chapters.py",
        VOLUMES,
        ("app-a-cortex-m-registers.md", "app-b-stm32-fdcan-map.md",
         "app-c-solutions-manual.md", "app-d-protocol-comparison-matrix.md"),
    )


def book_contents_md(book: dict) -> str:
    volumes = [vol for vol in VOLUMES if vol["index"] in book["volumes"]]
    return _contents_body(
        f"book/{book['manifest']} — generated by scripts/scaffold_chapters.py",
        volumes,
        book["appendices"],
    )


def machine_plan() -> list[tuple[Path, str]]:
    """Files that are always exactly their generated text.

    The contents manifests and the per-book chapter indexes are mechanical:
    a plain run rewrites them when the catalogue and the split change, and
    `--check` fails when they are stale.
    """
    items = [(ROOT / "book" / "contents.txt", contents_md())]
    for book in BOOKS:
        items.append((ROOT / "book" / book["manifest"], book_contents_md(book)))
        items.append((
            ROOT / "book" / "frontmatter" / book["name"] / "13-chapter-index.md",
            book_chapter_index_md(book),
        ))
    return items


MACHINE = {path for path, _ in machine_plan()}


def is_machine(path: Path) -> bool:
    return path in MACHINE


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
        (ROOT / "appendices" / "app-d-protocol-comparison-matrix.md", appendix_d_md()),
        (ROOT / "book" / "frontmatter" / "13-chapter-index.md", chapter_index_md()),
    ]
    items += machine_plan()
    return items


def is_written(path: Path) -> bool:
    """A generated stub carries a draft note; a hand-written chapter drops it."""
    if not path.exists():
        return False
    return "::: {.draftnote}" not in path.read_text(encoding="utf-8")


def check() -> list[str]:
    problems: list[str] = []
    if len(CATALOGUE) != 37:
        problems.append(f"catalogue has {len(CATALOGUE)} chapters, expected 37")
    numbers = [ch["n"] for ch in CATALOGUE]
    if numbers != list(range(1, 38)):
        problems.append("chapter numbers must be exactly 1..37 in order")
    for vol in VOLUMES:
        count = sum(1 for ch in CATALOGUE if ch["volume"] == vol["index"])
        expected = {1: 6, 2: 4, 3: 7, 4: 5, 5: 5, 6: 5, 7: 5}[vol["index"]]
        if count != expected:
            problems.append(f"volume {vol['index']} has {count} chapters, expected {expected}")
    for ch in CATALOGUE:
        for key in ("title", "hook", "invariant", "time", "space",
                    "problem", "solution", "pitfall"):
            if not ch.get(key):
                problems.append(f"chapter {ch['n']} has an empty {key}")
        if len(ch["labs"]) != 3:
            problems.append(f"chapter {ch['n']} has {len(ch['labs'])} labs, expected 3")
    for path, expected in machine_plan():
        if not path.exists():
            problems.append(f"missing manifest {path.relative_to(ROOT)}")
        elif path.read_text(encoding="utf-8") != expected:
            problems.append(
                f"{path.relative_to(ROOT)} is stale; rerun scripts/scaffold_chapters.py")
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
            stale = (is_machine(path)
                     and path.read_text(encoding="utf-8") != text)
            if args.only_missing or (is_written(path) and not stale):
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