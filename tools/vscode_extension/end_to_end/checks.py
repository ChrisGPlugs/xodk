# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""gdb's side of run.js (FLOW and TARGET set by it): "symbols" - a breakpoint before the title runs, a step, a variable;
"nosymbols" - registers, memory (the XBE header at 0x10000), threads, disassembly, continue and pause, detach."""

import threading

import gdb


def check(name, passed, detail=""):
    print(f"extension_end_to_end: {'PASS' if passed else 'FAIL'} {name} {detail}", flush=True)


def frame_name():
    try:
        return gdb.selected_frame().name() or "?"
    except gdb.error:
        return "?"


gdb.execute(f"target {TARGET}", to_string=True)  # noqa: F821
check("gdb attached to the resolved server", True, TARGET)  # noqa: F821
if FLOW == "symbols":  # noqa: F821
    gdb.Breakpoint("StepTarget")
    stopped = False
    for _ in range(4):
        gdb.execute("continue", to_string=True)
        if frame_name() == "StepTarget":
            stopped = True
            break
    check("F5: stops at a breakpoint set before the title ran", stopped, frame_name())
    gdb.execute("next", to_string=True)
    check("F5: a step and a variable", int(gdb.parse_and_eval("doubled")) == 2, str(gdb.parse_and_eval("doubled")))
    gdb.execute("delete", to_string=True)
    gdb.execute("detach", to_string=True)
else:
    eip = int(gdb.parse_and_eval("$eip"))
    check("no symbols: the registers", eip != 0, f"eip {eip:#x}")
    header = bytes(gdb.selected_inferior().read_memory(0x10000, 4))
    check("no symbols: memory (the XBE header)", header == b"XBEH", repr(header))
    threads = gdb.execute("info threads", to_string=True)
    check("no symbols: the threads", threads.count("Thread") >= 2, f"{threads.count('Thread')} threads")
    disassembly = gdb.execute("x/3i $pc", to_string=True)
    check("no symbols: disassembly", disassembly.count("\n") >= 3, disassembly.strip().split("\n")[0])
    check("no symbols: a backtrace of raw addresses", "#0" in gdb.execute("backtrace 3", to_string=True))
    # Pause as VS Code's pause button does: an interrupt while the title runs, posted from a timer into gdb's event loop
    # (the blocking continue below keeps it running).
    signals = []
    gdb.events.stop.connect(lambda event: signals.append(getattr(event, "stop_signal", "stop")))
    threading.Timer(2.0, lambda: gdb.post_event(lambda: gdb.execute("interrupt"))).start()
    gdb.execute("continue", to_string=True)
    check("no symbols: continue, then pause", "SIGINT" in signals, str(signals))
    gdb.execute("detach", to_string=True)
print("extension_end_to_end: done", flush=True)
