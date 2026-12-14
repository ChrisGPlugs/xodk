#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""The profiler end to end in xemu: tests/profile's title (its own checks first), then `xodk profile capture` against it
while it draws, and `xodk profile report --json` on the capture: frames, the title's span on the main thread and its
worker's, the SDK's swap waits, the counters and marks. Prints "profile_capture: PASS/FAIL ..." and
"profile_capture: done, N passed, M failed". xemu writes no GPU times, so the GPU's track is checked on a console.

    python3 -I tests/profile/run_capture.py [--bios B --debugger XOS ...]
The prepare options name OXOS's files (default OXOS's release build; tests/common/xemu_console.py)."""

import argparse
import json
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
XODK = HERE.parent.parent
TOOL = XODK / "tools" / "xodk" / "xodk.py"
sys.path.insert(0, str(XODK / "tests" / "common"))
sys.path.insert(0, str(XODK / "tests" / "pad_input"))
import xemu_console  # noqa: E402
from run_pad_test import DebuggerLog  # noqa: E402

results = []


def check(condition, what):
    results.append(bool(condition))
    print(f"profile_capture: {'PASS' if condition else 'FAIL'} {what}", flush=True)


def tool(*arguments, seconds=120):
    result = subprocess.run([sys.executable, "-I", str(TOOL), *arguments], capture_output=True, text=True, timeout=seconds)
    return result.returncode, (result.stdout + result.stderr).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name, default in xemu_console.DEFAULTS.items():
        parser.add_argument("--" + name.replace("_", "-"), default=str(default))
    arguments = parser.parse_args()
    built = subprocess.run(["make", "-C", str(HERE), "-j8", "iso"], capture_output=True, text=True, timeout=900)
    if built.returncode != 0:
        print("profile_capture: FAIL the build", built.stdout[-2000:], built.stderr[-2000:], flush=True)
        return 1
    iso = next((XODK / "build" / "tests" / "profile").glob("*/Profile_test.iso"))
    symbols = XODK / "build" / "tests" / "profile" / "bin" / "main.exe"
    work = pathlib.Path(tempfile.mkdtemp(prefix="xodk_profile_"))
    log = None
    try:
        xemu_console.prepare(work, arguments.bios, arguments.debugger, arguments.launcher_iso, arguments.launcher_xbe, arguments.base_disk)
        status = xemu_console.start(work, iso=iso)
        log = DebuggerLog(status["discoveryAddresses"][1])
        ready = log.wait_for("profile: ready", 180)
        print("\n".join("    " + line for line in log.lines("profile: ")), flush=True)
        check(ready and not log.lines("profile: FAIL") and log.lines("profile: PASS"), "the title's own checks")
        if ready:
            capture = work / "capture.xprof"
            code, output = tool("profile", "capture", status["xodk.consoleAddress"], "--seconds", "3", "--symbols", str(symbols), "--out", str(capture))
            check(code == 0 and capture.is_file(), f"xodk profile capture ({output.splitlines()[-1] if output else ''})")
            code, output = tool("profile", "report", str(capture), "--json")
            report = json.loads(output) if code == 0 else {}
            frames = report.get("frames", {})
            spans = report.get("spans", {})
            check(frames.get("count", 0) >= 30, f"frames in 3 s: {frames.get('count')}, average {frames.get('averageMilliseconds', 0):.2f} ms")
            simulate = spans.get("simulate", {})
            check(simulate.get("calls", 0) >= frames.get("count", 0) and simulate.get("selfMilliseconds", 0) / max(simulate.get("calls", 1), 1) >= 1.5,
                  f"the main thread's span: {simulate}")
            check(report.get("threads", 0) >= 1 and "swap" in report.get("waits", {}), f"the swap's wait: {report.get('waits')}")
            counters = report.get("counters", {})
            check(all(name in counters for name in ("frame number", "free memory", "GPU heap used")), f"counters: {sorted(counters)}")
            check(report.get("marks", {}).get("a second", 0) >= 2, f"marks: {report.get('marks')}")
            code, output = tool("profile", "report", str(capture))
            check(code == 0 and "frames: average" in output, "the text report")
            print("\n".join("    " + line for line in output.splitlines()), flush=True)
    finally:
        if log:
            log.stop()
        xemu_console.stop(work)
        subprocess.run(["rm", "-rf", str(work)], timeout=60)
    failed = results.count(False)
    print(f"profile_capture: done, {len(results) - failed} passed, {failed} failed", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
