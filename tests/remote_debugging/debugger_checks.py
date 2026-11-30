# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""gdb's side of the remote debugging test (run_debugger_test.py runs it inside gdb-multiarch with FLOW and TARGET set):
connects, sets breakpoints before the title runs, steps, reads variables; in the "debug" flow also the title's network
through the debugger's card, its second launch and its access violation; in the "attach" flow only attaches. Prints "remote_debugging: PASS ..." or
"FAIL ..." per check and "remote_debugging: done" at the end."""

import gdb

signals = []


def on_stop(event):
    if isinstance(event, gdb.SignalEvent):
        signals.append(event.stop_signal)


def check(name, passed, detail=""):
    print(f"remote_debugging: {'PASS' if passed else 'FAIL'} {name} {detail}", flush=True)
    return passed


def frame_name():
    try:
        return gdb.selected_frame().name() or "?"
    except gdb.error:
        return "?"


def value(expression):
    try:
        return int(gdb.parse_and_eval(expression))
    except gdb.error:
        return None


def continue_to(function, tries=4):
    """Continues until the title stops in function (a launch's wait for gdb or a library stop may come first)."""
    for _ in range(tries):
        gdb.execute("continue", to_string=True)
        if frame_name() == function:
            return True
    return False


gdb.events.stop.connect(on_stop)
gdb.execute(f"target {TARGET}", to_string=True)  # noqa: F821 (set by run_debugger_test.py)
check("connected", True, TARGET)  # noqa: F821

if FLOW == "attach":  # noqa: F821
    threads = gdb.execute("info threads", to_string=True)
    check("attached to what runs: its threads", threads.count("Thread") >= 2, f"{threads.count('Thread')} threads")
    gdb.execute("detach", to_string=True)
    print("remote_debugging: done", flush=True)
else:
    step_breakpoint = gdb.Breakpoint("StepTarget")
    check("a breakpoint set before the title runs", step_breakpoint.pending is False, step_breakpoint.location)
    check("stops at the breakpoint", continue_to("StepTarget"), frame_name())
    check("reads an argument", value("value") == 1, str(value("value")))
    gdb.execute("next", to_string=True)
    check("steps a line", value("doubled") == 2, f"doubled = {value('doubled')}")
    check("reads a global", value("launchNumber") == 1, f"launchNumber = {value('launchNumber')}")
    backtrace = gdb.execute("backtrace", to_string=True)
    check("the backtrace names main", "main" in backtrace, backtrace.strip().replace("\n", " | ")[:160])
    if FLOW == "debug":  # noqa: F821
        step_breakpoint.enabled = False
        gdb.Breakpoint("AfterNetwork")
        check("stops after the title's network ran", continue_to("AfterNetwork"), frame_name())
        check("the title's network worked while gdb stayed connected", value("networkResult") == 1, f"networkResult = {value('networkResult')}")
        step_breakpoint.enabled = True
        check("follows the title into its second launch", continue_to("StepTarget", tries=6) and value("launchNumber") == 2,
              f"{frame_name()}, launchNumber = {value('launchNumber')}")
        gdb.execute("delete", to_string=True)
        signals.clear()
        gdb.execute("continue", to_string=True)
        check("stops at the access violation", "SIGSEGV" in signals and frame_name() == "MakeAccessViolation", f"{signals} in {frame_name()}")
    gdb.execute("delete", to_string=True)
    gdb.execute("detach", to_string=True)
    print("remote_debugging: done", flush=True)
