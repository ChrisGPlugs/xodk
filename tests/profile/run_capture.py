#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""The profiler end to end in xemu: tests/profile's title (its own checks first), then `xodk profile capture` against it
while it draws, and `xodk profile report --json` on the capture: frames, the title's span on the main thread and its
worker's, the SDK's swap waits, the counters and marks, and the draws. Prints "profile_capture: PASS/FAIL ..." and
"profile_capture: done, N passed, M failed". The capture records draws (--draws): ten a frame in the title's "scene" span,
blending and the matrix sent again each. xemu writes no GPU times, so the GPU's track is checked on a console.

    python3 -I tests/profile/run_capture.py [--keep FILE] [--bios B --debugger XOS ...]
The prepare options name OXOS's files (default OXOS's release build; tests/common/xemu_console.py)."""

import argparse
import base64
import json
import os
import pathlib
import shutil
import struct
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


def tool(*arguments, seconds=120, env=None):
    result = subprocess.run([sys.executable, "-I", str(TOOL), *arguments], capture_output=True, text=True, timeout=seconds, env=env)
    return result.returncode, (result.stdout + result.stderr).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--keep", metavar="FILE", help="also copy the capture to FILE (to look at it in VS Code's profile view)")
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
            code, output = tool("profile", "capture", status["xodk.consoleAddress"], "--seconds", "3", "--symbols", str(symbols), "--out", str(capture),
                                "--draws")
            check(code == 0 and capture.is_file(), f"xodk profile capture ({output.splitlines()[-1] if output else ''})")
            if arguments.keep and capture.is_file():
                shutil.copyfile(capture, arguments.keep)
            code, output = tool("profile", "report", str(capture), "--json")
            report = json.loads(output) if code == 0 else {}
            frames = report.get("frames", {})
            spans = report.get("spans", {})
            check(frames.get("count", 0) >= 30, f"frames in 3 s: {frames.get('count')}, average {frames.get('averageMilliseconds', 0):.2f} ms")
            names = set((report.get("threadNames") or {}).values())
            check({"main", "worker"} <= names, f"thread names from NameThread: {report.get('threadNames')}")
            log_lines = [text for _, text in json.loads(capture.read_text()).get("log", [])]
            check(any(text.startswith("profile: log line ") for text in log_lines),
                  f"debug output lines in the capture's log: {log_lines[:3]}")
            simulate = spans.get("simulate", {})
            check(simulate.get("calls", 0) >= frames.get("count", 0) and simulate.get("selfMilliseconds", 0) / max(simulate.get("calls", 1), 1) >= 1.5,
                  f"the main thread's span: {simulate}")
            phase = spans.get("phase 0", {})
            check(phase.get("calls", 0) > 0 and phase.get("value", 0) > 0 and "phase 1" in spans,
                  f"a span named at run time with values summed: {phase}")
            check(report.get("threads", 0) >= 1 and "swap" in report.get("waits", {}), f"the swap's wait: {report.get('waits')}")
            counters = report.get("counters", {})
            check(all(name in counters for name in ("frame number", "free memory", "GPU heap used")), f"counters: {sorted(counters)}")
            check(report.get("marks", {}).get("a second", 0) >= 2, f"marks: {report.get('marks')}")
            draws = report.get("draws", {})
            check(abs(draws.get("perFrame", 0) - 10) < 0.5 and draws.get("bySpan", {}).get("scene", {}).get("draws", 0) > 9.5,
                  f"the draws: {draws.get('perFrame')} a frame, {draws.get('averageMicroseconds', 0):.1f} us each, in {list(draws.get('bySpan', {}))}")
            check(draws.get("groupsSent", {}).get("blend", 0) > 0.9 and draws.get("groupsSent", {}).get("transform", 0) > 0.9,
                  f"state sent again each draw: {draws.get('groupsSent')}")
            sites = draws.get("bySite", [])
            check(sites and "main.cpp:" in sites[0].get("site", "") and sites[0].get("draws", 0) > 9.5,
                  f"the draws by the line that called the GL: {[(site.get('site'), site.get('draws')) for site in sites[:3]]}")
            resources = report.get("resources", {})
            kinds = resources.get("byKind", {})
            texture = next((resource for resource in resources.get("largest", []) if resource["kind"] == "texture"), {})
            check(all(kind in kinds for kind in ("texture", "buffer", "staging ring", "framebuffers")) and texture.get("width") == 64
                  and texture.get("bytes", 0) >= 64 * 64 * 4 and "main.cpp:" in texture.get("madeAt", ""),
                  f"the resources at the end: {kinds}, the texture {texture}")
            files = report.get("files", {})
            own = files.get("byPath", {}).get("D:\\default.xbe", {})
            check(own.get("opens", 0) >= 2 and own.get("reads", 0) >= 4 and own.get("seeks", 0) >= 2 and own.get("readBytes", 0) >= 32 * 1024,
                  f"the title's file reads by path: {own}")
            file_sites = files.get("bySite", [])
            check(any("ReadOwnFile (" in site.get("site", "") and "main.cpp:" in site.get("site", "") for site in file_sites),
                  f"the file calls by the title's line that made them: {[site.get('site') for site in file_sites[:4]]}")
            memory = report.get("memory", {})
            check(all(memory.get(key) for key in ("freeMemoryLowest", "heapUsedHighest", "gpuHeapUsedHighest", "stagingBytesAFrameHighest",
                                                  "pushBufferBytesAFrameHighest")), f"memory's high-water marks: {memory}")
            code, output = tool("profile", "report", str(capture))
            header = output.splitlines()[0] if output else ""
            check(code == 0 and "frames: average" in output and "draw calls:" in output and "resources at" in output
                  and "threads: " in header and "main" in header and "worker" in header, "the text report, with the thread names in its header")
            print("\n".join("    " + line for line in output.splitlines()), flush=True)
            # One frame draw by draw: each draw's pixels (xemu writes no GPU time into its reports).
            frame_capture = work / "frame.xprof"
            code, output = tool("profile", "capture", status["xodk.consoleAddress"], "--seconds", "1", "--symbols", str(symbols),
                                "--out", str(frame_capture), "--frame")
            failure = "" if code == 0 else output.strip().splitlines()[-1:]
            code, output = tool("profile", "report", str(frame_capture), "--json") if code == 0 else (code, "")
            frame = json.loads(output).get("capturedFrame", {}) if code == 0 else {"failure": failure}
            check(frame.get("draws") == 10 and frame.get("pixels", 0) > 0 and "scene" in frame.get("bySpan", {}),
                  f"a frame captured draw by draw: {frame.get('draws')} draws, {frame.get('pixels')} pixels, "
                  f"{frame.get('overdraw', 0):.2f} times the screen, in {list(frame.get('bySpan', {}))} {frame.get('failure', '')}")
            # Pictures of one frame's draws: one a draw, the last showing the scene's quads over the clear colour.
            pictured = work / "pictures.xprof"
            code, output = tool("profile", "capture", status["xodk.consoleAddress"], "--seconds", "1", "--symbols", str(symbols),
                                "--out", str(pictured), "--pictures")
            code, output = tool("profile", "report", str(pictured), "--json") if code == 0 else (code, output)
            pictures = json.loads(output).get("pictures", {}) if code == 0 else {"failure": output.strip().splitlines()[-1:]}
            colours = set()
            if pictures.get("count"):
                items = {item[0]: item for item in json.loads(pictured.read_text())["pictures"]["items"]}
                last = base64.b64decode(items[pictures["draws"][-1]["picture"]][3])
                colours = set(struct.unpack(f"<{len(last) // 2}H", last))
            sizes = sorted({f"{entry['width']} x {entry['height']}" for entry in pictures.get("draws", [])})
            check(pictures.get("count", 0) >= 10 and len(colours) > 1,
                  f"pictures of a frame's draws: {pictures.get('count')} ({', '.join(sizes)}), {len(colours)} colours in the last "
                  f"{pictures.get('failure', '')}")
            # CPU samples, where the debugger has OXOS's sampler (oxos_gdb 1.2.3): simulate's 2 ms a frame spin in Work.
            sampled = work / "samples.xprof"
            # The tool finds the xemu's forwarded UDP port (the sampler's queries) through the work folder's status.json.
            code, output = tool("profile", "capture", status["xodk.consoleAddress"], "--seconds", "2", "--symbols", str(symbols),
                                "--out", str(sampled), "--samples", env={**os.environ, "XODK_XEMU_FOLDER": str(work)})
            if code != 0 and ("does not sample" in output or "oxos_gdb 1.2.3 or later is required" in output):
                print(f"profile_capture: SKIP CPU samples ({output.strip().splitlines()[-1]})", flush=True)
            else:
                code, output = tool("profile", "report", str(sampled), "--json") if code == 0 else (code, output)
                cpu = json.loads(output).get("cpu", {}) if code == 0 else {"failure": output.strip().splitlines()[-1:]}
                functions = [entry.get("function", "") for entry in cpu.get("bySpan", {}).get("simulate", {}).get("functions", [])]
                in_simulate = functions[0] if functions else ""
                # Work spins in Clock::now(): its hottest leaf is the clock function, or Work itself where that is inlined.
                check(cpu.get("samples", 0) > 500 and ("Work" in in_simulate or "steady_clock" in in_simulate)
                      and "main" in cpu.get("threads", {}),
                      f"CPU samples: {cpu.get('samples')}, in simulate mostly {in_simulate!r}, self {[entry['function'] for entry in cpu.get('self', [])[:4]]} "
                      f"in threads {sorted(cpu.get('threads', {}))} {cpu.get('failure', '')}")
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
