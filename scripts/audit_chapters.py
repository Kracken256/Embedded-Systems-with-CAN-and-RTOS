#!/usr/bin/env python3
"""Audit the manuscript against the chapter contract.

The word count deliberately excludes fenced code, Markdown tables, and HTML
comments, because SPEC.md §12 counts body prose only. The audit is mechanical:
it reports, it does not rewrite. The orchestrator decides what to fix.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

CHAPTERS = [
    (1, "volume-1-bare-metal/ch01-boot-sequence-linker.md", "test_ch01"),
    (2, "volume-1-bare-metal/ch02-zero-overhead-cpp20.md", "test_ch02"),
    (3, "volume-1-bare-metal/ch03-exceptions-nvic-latency.md", "test_ch03"),
    (4, "volume-1-bare-metal/ch04-dma-memory-ordering.md", "test_ch04"),
    (5, "volume-1-bare-metal/ch05-timers-field-io-pid.md", "test_ch05"),
    (6, "volume-1-bare-metal/ch06-bare-metal-patterns-wdt.md", "test_ch06"),
    (7, "volume-2-rtos-safety/ch07-kernel-context-switch.md", "test_ch07"),
    (8, "volume-2-rtos-safety/ch08-scheduling-wcet-rta.md", "test_ch08"),
    (9, "volume-2-rtos-safety/ch09-sync-zero-copy-pools.md", "test_ch09"),
    (10, "volume-2-rtos-safety/ch10-functional-safety-misra.md", "test_ch10"),
    (11, "volume-3-can-protocols/ch11-can-physical-bit-timing.md", "test_ch11"),
    (12, "volume-3-can-protocols/ch12-can-fd-mcan-controller.md", "test_ch12"),
    (13, "volume-3-can-protocols/ch13-fault-confinement-gatekeeper.md", "test_ch13"),
    (14, "volume-3-can-protocols/ch14-dbc-serialization-codegen.md", "test_ch14"),
    (15, "volume-3-can-protocols/ch15-sae-j1939-stack.md", "test_ch15"),
    (16, "volume-3-can-protocols/ch16-canopen-cia301.md", "test_ch16"),
    (17, "volume-3-can-protocols/ch17-isotp-secure-bootloader.md", "test_ch17"),
]

TITLES = {
    1: "Boot Sequence & Linker Scripts",
    2: "Zero-Overhead C++20",
    3: "Exceptions, NVIC Latency",
    4: "DMA Memory Ordering",
    5: "Timers, Field I/O, PID",
    6: "Bare-Metal Patterns & Watchdogs",
    7: "Kernel Context Switch",
    8: "Scheduling, WCET, RTA",
    9: "Synchronization, Zero-Copy Pools",
    10: "Functional Safety & MISRA",
    11: "CAN Physical Bit Timing",
    12: "CAN FD, M_CAN Controller",
    13: "Fault Confinement, Gatekeeper",
    14: "DBC, Serialization, Codegen",
    15: "SAE J1939 Stack",
    16: "CANopen, CiA 301",
    17: "ISO-TP, Secure Bootloader",
}

FRONT_MATTER = [
    ("I", "volume-1-bare-metal/00-front-matter.md"),
    ("II", "volume-2-rtos-safety/00-front-matter.md"),
    ("III", "volume-3-can-protocols/00-front-matter.md"),
]

APPENDICES = [
    ("A", "appendices/app-a-cortex-m-registers.md", 1500, 4),
    ("B", "appendices/app-b-stm32-fdcan-map.md", 1500, 4),
]

CHAPTERS += [
    (18, "volume-4-board-level-serial/ch18-uart-rs485-framing.md", "test_ch18"),
    (19, "volume-4-board-level-serial/ch19-modbus-rtu-ascii-tcp.md", "test_ch19"),
    (20, "volume-4-board-level-serial/ch20-spi-qspi-dma.md", "test_ch20"),
    (21, "volume-4-board-level-serial/ch21-i2c-smbus-i3c.md", "test_ch21"),
    (22, "volume-4-board-level-serial/ch22-onewire-lin-sent.md", "test_ch22"),
    (23, "volume-5-industrial-fieldbuses/ch23-profibus-dp-pa.md", "test_ch23"),
    (24, "volume-5-industrial-fieldbuses/ch24-devicenet-can-cip.md", "test_ch24"),
    (25, "volume-5-industrial-fieldbuses/ch25-hart-field-comm.md", "test_ch25"),
    (26, "volume-5-industrial-fieldbuses/ch26-bacnet-mstp-lonworks.md", "test_ch26"),
    (27, "volume-5-industrial-fieldbuses/ch27-iso11783-isobus.md", "test_ch27"),
    (28, "volume-6-industrial-ethernet/ch28-ethernet-mac-phy-ptp.md", "test_ch28"),
    (29, "volume-6-industrial-ethernet/ch29-ethercat-internals.md", "test_ch29"),
    (30, "volume-6-industrial-ethernet/ch30-profinet-rt-irt.md", "test_ch30"),
    (31, "volume-6-industrial-ethernet/ch31-ethernet-ip-cip-sync.md", "test_ch31"),
    (32, "volume-6-industrial-ethernet/ch32-tsn-opcua-pubsub.md", "test_ch32"),
    (33, "volume-7-automotive-safety-wireless/ch33-flexray-tdma-bus.md", "test_ch33"),
    (34, "volume-7-automotive-safety-wireless/ch34-automotive-ethernet-someip.md", "test_ch34"),
    (35, "volume-7-automotive-safety-wireless/ch35-black-channel-safety.md", "test_ch35"),
    (36, "volume-7-automotive-safety-wireless/ch36-industrial-wireless-ble-lora.md", "test_ch36"),
    (37, "volume-7-automotive-safety-wireless/ch37-protocol-gateways-digital-twin.md", "test_ch37"),
]

TITLES.update({
    18: "UART, RS-485 Framing",
    19: "Modbus RTU, ASCII, TCP",
    20: "SPI, QSPI, DMA",
    21: "I2C, SMBus, I3C",
    22: "1-Wire, LIN, SENT",
    23: "PROFIBUS DP, PA",
    24: "DeviceNet, CAN, CIP",
    25: "HART, FieldComm",
    26: "BACnet MS/TP, LonWorks",
    27: "ISO 11783, ISOBUS",
    28: "Ethernet MAC, PHY, PTP",
    29: "EtherCAT, Internals",
    30: "PROFINET RT, IRT",
    31: "EtherNet/IP, CIP Sync",
    32: "TSN, OPC UA PubSub",
    33: "FlexRay, TDMA Bus",
    34: "Automotive Ethernet, SOME/IP",
    35: "Black-Channel Safety",
    36: "Industrial Wireless, BLE, LoRa",
    37: "Protocol Gateways, Digital Twin",
})

FRONT_MATTER += [
    ("IV", "volume-4-board-level-serial/00-front-matter.md"),
    ("V", "volume-5-industrial-fieldbuses/00-front-matter.md"),
    ("VI", "volume-6-industrial-ethernet/00-front-matter.md"),
    ("VII", "volume-7-automotive-safety-wireless/00-front-matter.md"),
]

APPENDICES += [
    ("D", "appendices/app-d-protocol-comparison-matrix.md", 1500, 8),
]

HEADINGS = [
    "Learning Objectives",
    "The Problem",
    "The Solution",
    "Theoretical Foundations",
    "Mathematical Derivation",
    "Pattern Recognition",
    "Structured Diagrams",
    "Implementation",
    "Lab 1",
    "Lab 2",
    "Lab 3",
    "Common Pitfalls",
    "Chapter Summary",
    "Exercises",
    "Connections",
]


def body_words(text: str) -> int:
    in_fence = False
    words = 0
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        if stripped.startswith("|") or stripped.startswith("<!--"):
            continue
        if stripped.startswith(":") and "::" in stripped:
            continue
        words += len(re.findall(r"\b[\w'’µ-]+\b", stripped))
    return words


def section(text: str, title: str) -> str:
    pattern = re.compile(
        r"^###\s+" + re.escape(title) + r".*?$(.*?)(?=^###\s|\Z)",
        re.MULTILINE | re.DOTALL,
    )
    match = pattern.search(text)
    return match.group(1) if match else ""


def main() -> int:
    problems: list[str] = []
    rows: list[tuple] = []

    for n, rel, test in CHAPTERS:
        path = ROOT / rel
        if not path.is_file():
            problems.append(f"Ch{n}: missing chapter file {rel}")
            continue
        text = path.read_text(encoding="utf-8")
        words = body_words(text)
        draft = text.count(".draftnote")
        first_h2 = re.search(r"^##\s+(.+)$", text, re.MULTILINE)
        heading = first_h2.group(1).strip() if first_h2 else ""
        if heading != TITLES[n]:
            problems.append(
                f"Ch{n}: heading '{heading}' != catalogue '{TITLES[n]}'")
        exercise_numbers = sorted({int(m) for m in re.findall(
            r"^####\s+Exercise\s+(\d+)", text, re.MULTILINE)})
        exercises = len(exercise_numbers)
        if exercises == 0:
            ex = section(text, "Exercises")
            exercise_numbers = sorted({int(m) for m in re.findall(
                r"^(\d+)\.\s+", ex, re.MULTILINE)})
            exercises = len(exercise_numbers)
        missing = [h for h in HEADINGS if not re.search(
            r"^###\s+" + re.escape(h), text, re.MULTILINE)]
        star = text.count("*{\\text{")
        escaped = text.count("\\_{\\text{")
        todo = len(re.findall(r"TODO|TBD|placeholder", text, re.IGNORECASE))
        fences = text.count("```cpp")
        if n == 1:
            # Chapter 1 was authored directly into Appendix C.
            manual = ROOT / "appendices/app-c-solutions-manual.md"
            manual_text = manual.read_text(encoding="utf-8") if manual.is_file() else ""
            cut = manual_text.find("### Chapter 2")
            if cut >= 0:
                manual_text = manual_text[:cut]
            sol_count = len(re.findall(
                r"^####\s+Exercise\s+\d+", manual_text, re.MULTILINE))
        else:
            sol = ROOT / "appendices/solutions" / f"sol-ch{n:02d}.md"
            sol_count = 0
            if sol.is_file():
                sol_count = len(re.findall(
                    r"^####\s+Exercise\s+\d+",
                    sol.read_text(encoding="utf-8"), re.MULTILINE))
        rows.append((n, words, draft, exercises, sol_count, fences, missing,
                     star + escaped, todo))

        if n > 1:
            if words < 3500:
                problems.append(f"Ch{n}: body words {words} < 3500")
            if words > 5500:
                problems.append(f"Ch{n}: body words {words} > 5500")
            if draft:
                problems.append(f"Ch{n}: {draft} .draftnote block(s) remain")
            if exercises < 5:
                problems.append(f"Ch{n}: {exercises} exercises found, need 5")
            elif exercise_numbers != [1, 2, 3, 4, 5]:
                problems.append(
                    f"Ch{n}: exercise numbers {exercise_numbers}, need 1-5")
            if sol_count < 5:
                problems.append(f"Ch{n}: solution has {sol_count} exercises, need 5")
            if missing:
                problems.append(f"Ch{n}: missing headings {missing}")
            if star or escaped:
                problems.append(f"Ch{n}: LaTeX subscript escapes remain")
            if todo:
                problems.append(f"Ch{n}: placeholder tokens remain")
            if fences == 0:
                problems.append(f"Ch{n}: no ```cpp production listing")

    print(f"{'ch':>3} {'words':>6} {'dft':>4} {'ex':>3} {'sol':>4} "
          f"{'cpp':>4} {'badtex':>7}  headings")
    for n, words, draft, exercises, sol_count, fences, missing, badtex, todo in rows:
        print(f"{n:>3} {words:>6} {draft:>4} {exercises:>3} {sol_count:>4} "
              f"{fences:>4} {badtex:>7}  {','.join(missing) if missing else 'ok'}")

    extras: list[tuple] = []
    for label, rel in FRONT_MATTER:
        path = ROOT / rel
        if not path.is_file():
            problems.append(f"Volume {label}: missing opener {rel}")
            continue
        text = path.read_text(encoding="utf-8")
        words = body_words(text)
        draft = text.count(".draftnote")
        tables = len(re.findall(r"^\|:--", text, re.MULTILINE))
        todo = len(re.findall(r"TODO|TBD|placeholder", text, re.IGNORECASE))
        partintro = ".partintro" in text
        connections = bool(re.search(r"^###\s+Connections", text, re.MULTILINE))
        extras.append((f"Vol {label}", words, draft, tables,
                       "ok" if partintro and connections else "missing"))
        if words < 2000:
            problems.append(f"Volume {label}: body words {words} < 2000")
        if not partintro:
            problems.append(f"Volume {label}: no .partintro callout")
        if not connections:
            problems.append(f"Volume {label}: no Connections heading")
        if draft:
            problems.append(f"Volume {label}: {draft} .draftnote block(s) remain")
        if todo:
            problems.append(f"Volume {label}: placeholder tokens remain")
        if tables < 3:
            problems.append(f"Volume {label}: only {tables} tables")

    for label, rel, min_words, min_tables in APPENDICES:
        path = ROOT / rel
        if not path.is_file():
            problems.append(f"Appendix {label}: missing file {rel}")
            continue
        text = path.read_text(encoding="utf-8")
        words = body_words(text)
        draft = text.count(".draftnote")
        tables = len(re.findall(r"^\|:--", text, re.MULTILINE))
        todo = len(re.findall(r"TODO|TBD|placeholder", text, re.IGNORECASE))
        heading = bool(re.search(r"^##\s+Appendix\s+" + label, text,
                                 re.MULTILINE))
        extras.append((f"App {label}", words, draft, tables,
                       "ok" if heading else "missing"))
        if words < min_words:
            problems.append(
                f"Appendix {label}: body words {words} < {min_words}")
        if tables < min_tables:
            problems.append(
                f"Appendix {label}: only {tables} tables, need {min_tables}")
        if draft:
            problems.append(
                f"Appendix {label}: {draft} .draftnote block(s) remain")
        if todo:
            problems.append(f"Appendix {label}: placeholder tokens remain")
        if not heading:
            problems.append(f"Appendix {label}: no appendix heading")

    print()
    print(f"{'part':>7} {'words':>6} {'dft':>4} {'tables':>6}  checks")
    for label, words, draft, tables, status in extras:
        print(f"{label:>7} {words:>6} {draft:>4} {tables:>6}  {status}")

    print()
    if problems:
        print(f"AUDIT: {len(problems)} problem(s)")
        for problem in problems:
            print(" -", problem)
        return 1
    print("AUDIT: clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())