#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""The xodk tool's pieces that need no console (tools/xodk/xodk.py): settings from local.mk and XODK_TARGET=xemu, the INI
edits `console setup` makes, the log's --grep filter and late answers, and the status line's parsing."""
import importlib.util
import io
import json
import os
import pathlib
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

TOOL = pathlib.Path(__file__).resolve().parents[2] / "tools" / "xodk" / "xodk.py"
specification = importlib.util.spec_from_file_location("xodk_tool", TOOL)
xodk = importlib.util.module_from_spec(specification)
specification.loader.exec_module(xodk)
failures = 0


def check(condition, what):
    global failures
    print(f"xodk_tool_host: {'PASS' if condition else 'FAIL'} {what}", flush=True)
    failures += 0 if condition else 1


folder = pathlib.Path(tempfile.mkdtemp(prefix="xodk_tool_host_"))
os.chdir(folder)
for name in ("XODK_CONSOLE", "XODK_FTP", "XODK_TARGET", "XODK_XEMU_FOLDER"):
    os.environ.pop(name, None)
(folder / "local.mk").write_text("XODK_CONSOLE := 10.1.2.3:2159  # the console\nXODK_FTP ?= 10.1.2.4\n")
check(xodk.console_setting("XODK_CONSOLE") == "10.1.2.3:2159" and xodk.console_setting("XODK_FTP") == "10.1.2.4", "local.mk's settings")
os.environ["XODK_CONSOLE"] = "10.9.9.9"
check(xodk.console_setting("XODK_CONSOLE") == "10.9.9.9", "the environment over local.mk")
del os.environ["XODK_CONSOLE"]

# XODK_TARGET=xemu: the running xemu's addresses (this process stands in for xemu's pid), whatever local.mk names.
xemu = folder / "xemu"
(xemu / "run").mkdir(parents=True)
(xemu / "run" / "status.json").write_text(json.dumps({"pid": os.getpid(), "xodk.consoleAddress": "localhost:12159",
                                                     "xodk.ftpAddress": "localhost:12121"}))
os.environ.update({"XODK_TARGET": "xemu", "XODK_XEMU_FOLDER": str(xemu)})
check(xodk.console_setting("XODK_CONSOLE") == "localhost:12159" and xodk.console_setting("XODK_FTP") == "localhost:12121",
      "XODK_TARGET=xemu takes the running xemu's addresses over local.mk")
(xemu / "run" / "status.json").write_text(json.dumps({"pid": 2 ** 22 + 12345, "xodk.consoleAddress": "localhost:12159"}))
check(xodk.console_setting("XODK_CONSOLE") is None, "XODK_TARGET=xemu with no xemu running names nothing")
del os.environ["XODK_TARGET"]

# The INI edits of `console setup`.
settings = "[dashboard]\r\ndashboard_1 = C:\\OXOS\\apps\\other.xbe\r\n\r\n[boot_video]\r\nboot_video_enabled = yes\r\n"
edited = xodk.ini_with_section_values(settings, "dashboard", {"dashboard_1": xodk.DASH_PATH, "dashboard_2": "C:\\OXOS\\apps\\other.xbe"})
values = xodk.ini_section_values(edited, "dashboard")
check(values == {"dashboard_1": xodk.DASH_PATH, "dashboard_2": "C:\\OXOS\\apps\\other.xbe"}, "the dashboard list with XODK Dash first")
check(xodk.ini_section_values(edited, "boot_video") == {"boot_video_enabled": "yes"}, "other sections kept")
added = xodk.ini_with_section_values("", "boot_video", {"boot_video_enabled": "no"})
check(xodk.ini_section_values(added, "boot_video") == {"boot_video_enabled": "no"}, "a missing section added")
check(xodk.ini_section_values(xodk.with_debugger_section("[other]\r\nx = 1\r\n"), "oxos_gdb").get("enabled") == "yes",
      "oxos_gdb turned on in oxos_extensions.ini")

# The log's --grep: whole lines only, across answers that cut lines.
out = io.BytesIO()
wrapper = io.TextIOWrapper(out, write_through=True)
sys.stdout = wrapper
output = xodk.LogOutput("title:")
for piece in (b"kernel: x\ntitle: fr", b"ame 1\nkernel: y\nti", b"tle: frame 2\n"):
    output.write(piece)
sys.stdout = sys.__stdout__
printed = out.getvalue()
check(printed == b"title: frame 1\ntitle: frame 2\n", f"--grep prints whole matching lines ({printed!r})")

# --timestamps puts the PC's time before each whole line; --file gets the same text appended.
out = io.BytesIO()
wrapper = io.TextIOWrapper(out, write_through=True)
sys.stdout = wrapper
with tempfile.TemporaryDirectory() as folder:
    path = pathlib.Path(folder) / "log.txt"
    path.write_bytes(b"earlier\n")
    with open(path, "ab") as file:
        output = xodk.LogOutput(None, True, file)
        for piece in (b"one\ntw", b"o\n"):
            output.write(piece)
    kept = path.read_bytes()
sys.stdout = sys.__stdout__
printed = out.getvalue()
stamped = re.fullmatch(rb"(\d\d:\d\d:\d\d\.\d\d\d one\n)(\d\d:\d\d:\d\d\.\d\d\d two\n)", printed)
check(stamped is not None and kept == b"earlier\n" + printed, f"--timestamps stamps whole lines, --file appends them ({printed!r}, {kept!r})")

# A late answer to an earlier log question, waiting in the socket, is dropped: the answer read is the one to this question.
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as console, socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
    console.bind(("127.0.0.1", 0))
    console.settimeout(2)
    probe.bind(("127.0.0.1", 0))
    console.sendto(b"OXOS-LOG from=100 next=110 dropped=0\nold text\n", probe.getsockname())
    time.sleep(0.1)


    def answer_question():
        question, sender = console.recvfrom(64)
        position = question.split()[-1].decode()
        console.sendto(f"OXOS-LOG from={position} next={int(position) + 4} dropped=0\nnew\n".encode(), sender)


    thread = threading.Thread(target=answer_question)
    thread.start()
    answer = xodk.ask_log(probe, "127.0.0.1", 110, console.getsockname()[1])
    thread.join(5)
    check(answer is not None and answer[0] == 110 and answer[3] == b"new\n", f"a late log answer is dropped ({answer!r})")

# The profiler's report from a capture: frames, nested spans (self time without the child's) on two threads, a wait, the
# GPU's passes, counters and marks (the same capture as tools/vscode_extension/test/profile_model.test.js, which checks
# the view's numbers against these); and the ring read in written order, a slot being written (wrong sequence) dropped.
million = 1000000  # cycles a millisecond in the capture below (1e9 a second)
capture = {"format": "xodk-profile", "version": 1, "cyclesPerSecond": 1000 * million, "names": ["", "outer", "inner", "swap", "pass", "n", "m",
                                                                                    "OpenGL", "texture", "D:\\data.bin", "Work", "main"],
           "events": [[1, 0, 7, 1, 0, 1000 * million, 0], [2, 0, 7, 6, 0, 1, 0],
                      [3, 1 * million, 7, 2, 1, 0, 0], [4, 2 * million, 7, 2, 2, 0, 0],
                      [31, 3 * million, 7, 11, 0, 25771803776, 0], [32, 3 * million, 7, 12, 0, [1000, 200, 300, 400], 10],
                      [33, 3 * million, 7, 13, 0, 257, 2], [34, 4 * million, 7, 14, 0, [31, 250000, 1234], 0],
                      [35, 4 * million, 7, 15, 7, 1, 0], [36, 4 * million, 7, 16, 8, 21845 + 3 * 2 ** 32, 7],
                      [37, 4 * million, 7, 17, 0, [64, 32, 1, 0x83F3], 1],
                      [38, 4 * million, 7, 18, 9, 0, 1], [39, 4.5 * million, 7, 19, 9, 4096, 1],
                      [40, 4.6 * million, 7, 20, 0, [31, 0, 1], 0], [5, 5 * million, 7, 3, 2, 0, 0],
                      [6, 6 * million, 7, 3, 1, 0, 0], [7, 7 * million, 7, 7, 3, 0, 0], [8, 9 * million, 7, 8, 3, 0, 0],
                      [9, 10 * million, 7, 5, 5, 4, 0], [10, 10 * million, 7, 4, 6, 0, 0], [11, 10 * million, 7, 6, 0, 2, 0],
                      [12, 11 * million, 7, 9, 0, 4 * million, 2], [13, 11 * million, 7, 10, 4, 3 * million, 2],
                      [14, 12 * million, 9, 2, 1, 0, 0], [15, 13 * million, 9, 3, 1, 0, 0]],
           # Two samples of Work called from main: one inside inner (2 to 5 ms), one in the swap's wait (in no span).
           "pictures": {"format": "RGB565", "items": [[0, 2, 1, "APgfAA=="]]},
           "cpuSamples": {"hz": 1000, "words": 64, "dropped": 0, "stacks": [[10, 11]], "samples": [[2.5 * million, 7, 0], [7.5 * million, 7, 0]]}}
report = xodk.profile_report_data(capture)
outer, inner = report["spans"]["outer"], report["spans"]["inner"]
check(report["frames"]["count"] == 1 and abs(report["frames"]["averageMilliseconds"] - 10.0) < 1e-6, f"profile report: one frame of 10 ms ({report['frames']})")
check(outer["calls"] == 2 and abs(outer["milliseconds"] - 6.0) < 1e-6 and abs(outer["selfMilliseconds"] - 3.0) < 1e-6
      and abs(inner["milliseconds"] - 3.0) < 1e-6,
      f"profile report: a span's self time leaves its child's out ({outer}, {inner})")
check(abs(report["waits"]["swap"]["milliseconds"] - 2.0) < 1e-6 and report["gpu"]["frames"] == 1
      and abs(report["gpu"]["passes"]["pass"]["averageMilliseconds"] - 3.0) < 1e-6, f"profile report: waits and the GPU ({report['waits']}, {report['gpu']})")
check(report["counters"]["n"]["last"] == 4 and report["marks"]["m"] == 1, "profile report: counters and marks")
draws = report["draws"]
check(draws["count"] == 1 and abs(draws["averageMicroseconds"] - 2000.0) < 1e-6 and draws["elementsPerDraw"] == 6
      and [round(value, 2) for value in draws["parts"].values()] == [0.1, 0.2, 0.3, 0.4, 0.16, 0, 0, 0, 0, 1998.84]
      and draws["groupsSent"] == {"transform": 1.0, "blend": 1.0} and list(draws["bySpan"]) == ["inner"]
      and abs(draws["stagedKilobytesPerFrame"] - 128 / 1024) < 1e-9, f"profile report: a draw's parts, state and span ({draws})")
# The stack walker on a made-up title: outer (0x1000) calls inner (0x1100) with E8 at 0x1010 (returning to 0x1015);
# inner keeps 8 bytes on the stack (CFA=ESP+12), outer 0 (CFA=ESP+4) and returns to 0x9999 (outside the code: the end).
code = xodk.TitleCode.__new__(xodk.TitleCode)
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 12, {})]
code.row_starts = [row[0] for row in code.rows]
code.function_starts, code.function_names = [0x1000, 0x1100], ["outer", "inner"]
code.text_start = 0x1000
code.text = bytearray(0x200)
code.text[0x10] = 0xE8
code.text = bytes(code.text)
# Its line tables, as llvm-symbolizer would give them: the sample's address in inner, the call's in outer.
code.located = {0x1150: [("inner", "", xodk.TitleCode.OTHER)], 0x1014: [("outer", "", xodk.TitleCode.OTHER)]}
esp = 0x5000
words = [0, 0, 0x1015, 0x9999]  # inner's 8 bytes, the return into outer, outer's return out of the code
walked = code.walk(0x1150, esp, 0, words, True)
check(walked == [0x1150, 0x1015], f"profile samples: a stack walked with the unwind rows ({[hex(frame) for frame in walked]})")
# A sample whose words end before inner's return address: the walk says the stack goes deeper.
walked = code.walk(0x1150, esp, 0, [0, 0], True)
check(walked == [0x1150, xodk.TitleCode.DEEPER], f"profile samples: a stack deeper than the sample's words ({walked})")
# A sample of the sparse kind: only the words that matter, by index from esp. inner with a 400-byte frame (CFA=ESP+400)
# finds its return address at index 99.
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 400, {})]
walked = code.walk(0x1150, esp, 0, {0: 0, 99: 0x1015, 100: 0x9999}, True)
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 12, {})]
check(walked == [0x1150, 0x1015], f"profile samples: a deep frame's return address from the sparse words ({walked})")
# A sample of OXOS's scanned kind as the console sends it: the head, 2 stack words, the scan's counts, then entries by
# offset (inner's return address at word 99): walked and named like any other.
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 400, {})]
record = (xodk.SAMPLE.pack(1234, 0x1150, esp, 0, 7, 0, 0, 2, 0) + struct.pack("<2I", 0, 0) + xodk.SAMPLE_SCAN_COUNTS.pack(2, 0)
          + xodk.SAMPLE_SCAN_ENTRY.pack(99, 0x1015) + xodk.SAMPLE_SCAN_ENTRY.pack(100, 0x9999))
frame_table = xodk.CodeFrames()
scanned_stacks, scanned_samples, scanned_levels, scanned_deltas = xodk.profile_cpu_stacks([record], code, 2, frame_table, True)
scanned_stacks = [[frame_table.frames[index][0] for index in stack] for stack in scanned_stacks]
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 12, {})]
check(scanned_stacks == [["inner", "outer"]] and scanned_samples == [[1234, 7, 0]] and scanned_levels == [0] and scanned_deltas == [],
      f"profile samples: a scanned sample walked to its outermost function ({scanned_stacks}, {scanned_samples}, {scanned_levels})")
# A sample record with hardware counter deltas (contract C3, sampler revision 2): the two 32-bit deltas follow the
# 28-byte header and the stack words follow them.
pmc_record = (xodk.SAMPLE.pack(1234, 0x1150, esp, 0, 7, 0, 0, 2, 0) + struct.pack("<2I", 100, 200) + struct.pack("<2I", 0, 0))
pmc_table = xodk.CodeFrames()
code.rows = [(0x1000, 0x1100, "ESP", 4, {}), (0x1100, 0x1200, "ESP", 12, {})]
_, pmc_samples, _, pmc_deltas = xodk.profile_cpu_stacks([pmc_record], code, 2, pmc_table, pmc=True)
check(pmc_samples == [[1234, 7, 0]] and pmc_deltas == [[100, 200]] and scanned_levels == [0],
      f"profile samples: counter deltas after the sample header ({pmc_deltas}, {pmc_samples})")
header_pmc = xodk.SAMPLE_HEADER.match(b"OXOS-SAMPLES from=5155 next=5160 dropped=0 size=36 pmc=1\n")
header_both = xodk.SAMPLE_HEADER.match(b"OXOS-SAMPLES from=5160 next=5177 dropped=5160 size=40 scan=8 pmc=1\n")
check(header_pmc and header_pmc.group(4) == b"36" and header_pmc.group(6) == b"1" and header_both and header_both.group(5) == b"8"
      and header_both.group(6) == b"1", "profile samples: the sampler's pmc headers parse")
names_ipc, selects_ipc = xodk.profile_counter_setup("ipc")
names_float, selects_float = xodk.profile_counter_setup("float")
names_custom, selects_custom = xodk.profile_counter_setup("dcu_lines_in,FP_ASSIST")
check(names_ipc == ("INST_RETIRED", "CPU_CLK_UNHALTED") and selects_ipc == [0x000300C0, 0x00030079]
      and names_float == ("FP_MMX_TRANS", "FP_ASSIST") and selects_float == [0x000300CC, 0x00030011]
      and names_custom == ("DCU_LINES_IN", "FP_ASSIST") and selects_custom == [0x00030045, 0x00030011],
      f"profile counters: presets and selects ({selects_ipc}, {selects_float}, {selects_custom})")
# The sampler's Where and IRQL classify each sample, and kernel stretches are named by their level.
classification = [xodk.SAMPLE.pack(1, 0x1150, esp, 0, 7, 0, 0, 0, 0), xodk.SAMPLE.pack(2, 0x1150, esp, 0, 7, 0, 26, 0, 0),
                  xodk.SAMPLE.pack(3, 0x80012345, esp, 0, 7, 1, 0, 0, 0), xodk.SAMPLE.pack(4, 0x80012345, esp, 0, 7, 1, 2, 0, 0),
                  xodk.SAMPLE.pack(5, 0x80012345, esp, 0, 7, 1, 28, 0, 0), xodk.SAMPLE.pack(6, 0x80012345, esp, 0, 7, 3, 2, 0, 0)]
level_table = xodk.CodeFrames()
level_stacks, level_samples, sample_levels, _ = xodk.profile_cpu_stacks(classification, code, 0, level_table)
level_labels = [[level_table.frames[index][0] for index in stack] for stack in level_stacks]
check(sample_levels == [0, 1, 2, 3, 4, 5] and level_labels[1][0] == "(kernel, passive or APC)"
      and level_labels[2][0] == "(kernel, dispatch)" and level_labels[3][0] == "(kernel, above dispatch)"
      and level_labels[4][0] == "(OXOS extension)",
      f"profile samples: Where and IRQL split kernel and interrupt contexts ({sample_levels}, {level_labels})")
# Kernel function names from oxoskrnl.elf: a kernel sample's instruction pointer becomes a child of its level frame.
class StubKernelSymbols:
    def lookup(self, address):
        return "KeWaitForSingleObject" if address == 0x80012345 else None


stub_table = xodk.CodeFrames()
stub_stacks, _, _, _ = xodk.profile_cpu_stacks([xodk.SAMPLE.pack(9, 0x80012345, esp, 0, 7, 1, 2, 0, 0)], code, 0, stub_table,
                                               kernel_symbols=StubKernelSymbols())
stub_labels = [[stub_table.frames[index][0] for index in stack] for stack in stub_stacks]
check(stub_labels == [["KeWaitForSingleObject", "(kernel, dispatch)"]]
      and xodk.KernelSymbols.short_name("long __cdecl xk::filesystems::MountDiskVolume(struct _DEVICE_OBJECT *)") == "xk::filesystems::MountDiskVolume"
      and xodk.KernelSymbols.short_name("unsigned char __cdecl CallTitleRoutine<unsigned char, void *>(void *, void *)") == "CallTitleRoutine<unsigned char, void *>",
      f"profile samples: kernel functions from symbols under their level frame ({stub_labels})")
# Interrupted in the kernel: its words are skipped up to the first one that returns into the title after a call.
walked = code.walk(0x80012345, esp, 0, [0x80001111, 0x1016, 0x1015, 0x9999], False)
check(walked == [None, 0x1015], f"profile samples: a kernel stretch skipped to the title's return address ({walked})")
# Two captures side by side (the same one twice): the rows VS Code's comparison gives too (profile_model.test.js).
compared = [[row["section"], row["name"], round(row["a"], 6)] for row in xodk.profile_compare_rows(report, report)]
check(compared == [["frames", "average", 10], ["frames", "longest", 10], ["frames", "GPU average", 4], ["GPU passes", "pass", 3],
                   ["spans (self, ms/frame)", "inner", 3], ["spans (self, ms/frame)", "outer", 3], ["GPU waits (ms/frame)", "swap", 2],
                   ["draws", "per frame", 1], ["draws", "CPU per draw", 2000], ["CPU self time", "Work", 100],
                   ["CPU self samples (per frame)", "Work", 2], ["files", "total time", 0.5],
                   ["files", "bytes read", 4], ["resources", "texture", 21.333008]]
      and all(row["a"] == row["b"] for row in xodk.profile_compare_rows(report, report)), f"profile compare: the rows of two captures ({compared})")
pictures = report["pictures"]
check(pictures["count"] == 1 and pictures["draws"][0]["picture"] == 0 and pictures["draws"][0]["width"] == 2 and pictures["draws"][0]["upsideDown"]
      and pictures["draws"][0]["span"] == "inner",
      f"profile report: a frame's pictures linked to their draws ({pictures})")
with tempfile.TemporaryDirectory() as folder:
    capture_file = pathlib.Path(folder) / "capture.xprof"
    capture_file.write_text(json.dumps(capture))
    written = subprocess.run([sys.executable, "-I", str(TOOL), "profile", "pictures", str(capture_file), str(pathlib.Path(folder) / "out")],
                             capture_output=True, text=True, timeout=60)
    png = pathlib.Path(folder) / "out" / "draw_0000.png"
    check(written.returncode == 0 and png.is_file() and png.read_bytes()[:8] == b"\x89PNG\r\n\x1a\n"
          and "inner" in (pathlib.Path(folder) / "out" / "index.txt").read_text(), f"profile pictures: PNG files and an index ({written.stdout.strip()})")
cpu = report["cpu"]
leveled = json.loads(json.dumps(capture))
leveled["cpuSamples"]["levels"] = [0, 3]
leveled_cpu = xodk.profile_report_data(leveled)["cpu"]
check(leveled_cpu["levels"] == {"title passive": {"samples": 1, "share": 0.5}, "kernel dispatch": {"samples": 1, "share": 0.5}},
      f"profile report: samples by level ({leveled_cpu['levels']})")
# Hardware counters: totals and per-function self and total from sample deltas, rates per 1,000 instructions or per ms;
# per-frame and per-span totals from the recorder's counter events.
counted = json.loads(json.dumps(capture))
counted["cpuSamples"]["counters"] = {"events": ["INST_RETIRED", "CPU_CLK_UNHALTED"], "deltas": [[0, 0], [100, 200]]}
counted["events"].append([99, 8 * million, 7, 25, 1, [30, 40], 0])
counted["events"].append([100, 6 * million, 7, 24, 0, [5, 6], 2])
counted_cpu = xodk.profile_report_data(counted)["cpu"]
counter_report = counted_cpu.get("counters", {})
work = next((entry for entry in counter_report.get("functions", []) if entry["function"] == "Work"), {})
main_entry = next((entry for entry in counter_report.get("functions", []) if entry["function"] == "main"), {})
check(counter_report.get("totals") == [100, 200] and counter_report.get("rates", {}).get("unit") == "per 1000 instructions"
      and abs(counter_report["rates"]["value"] - 2000.0) < 1e-9 and work.get("self") == [100, 200] and work.get("total") == [100, 200]
      and main_entry.get("self") == [0, 0] and main_entry.get("total") == [100, 200]
      and counter_report.get("spans", {}).get("outer", {}).get("total") == [30, 40]
      and counter_report.get("frames", {}).get("count") == 1 and counter_report["frames"]["highest"] == [5, 6],
      f"profile report: hardware counters per function, span and frame ({counter_report})")
totals_only = json.loads(json.dumps(capture))
totals_only.pop("cpuSamples")
totals_only["pmc"] = {"events": ["DCU_LINES_IN", "L2_LINES_IN"], "totals": [400, 100], "seconds": 2.0}
totals_counters = xodk.profile_report_data(totals_only)["cpu"].get("counters", {})
check(totals_counters.get("totals") == [400, 100] and abs(totals_counters["rates"]["values"]["DCU_LINES_IN"] - 0.2) < 1e-9
      and totals_counters.get("functions") == [], f"profile report: counter totals without samples ({totals_counters})")
calls = cpu["callTree"]["children"]
check(len(calls) == 1 and calls[0]["function"] == "main" and calls[0]["totalMilliseconds"] == 2.0 and calls[0]["selfMilliseconds"] == 0.0
      and calls[0]["children"][0]["function"] == "Work" and calls[0]["children"][0]["selfMilliseconds"] == 2.0,
      f"profile report: the main thread's call tree in ms a frame ({cpu['callTree']})")
check(cpu["samples"] == 2 and cpu["self"][0] == {"function": "Work", "samples": 2, "share": 1.0} and cpu["threads"] == {"main thread": 2}
      and {entry["function"] for entry in cpu["total"]} == {"Work", "main"} and set(cpu["bySpan"]) == {"inner", "(no span)"},
      f"profile report: CPU samples by function and span ({cpu})")
files = report["files"]
check(files["calls"] == 1 and files["readBytes"] == 4096 and files["byPath"]["D:\\data.bin"]["reads"] == 1
      and abs(files["slowest"][0]["milliseconds"] - 0.5) < 1e-9, f"profile report: file calls by path ({files})")
resources = report["resources"]
check(resources["count"] == 1 and resources["byKind"] == {"texture": {"count": 1, "bytes": 21845}}
      and resources["largest"][0] == {"kind": "texture", "name": 3, "bytes": 21845, "levels": 7, "width": 64, "height": 32, "depth": 1,
                                      "format": "DXT5", "faces": 1}, f"profile report: a resource inventory ({resources})")
frame = report["capturedFrame"]
check(frame["draws"] == 1 and abs(frame["gpuMilliseconds"] - 0.25) < 1e-9 and frame["pixels"] == 1234 and list(frame["bySpan"]) == ["inner"],
      f"profile report: a captured frame's GPU time and pixels by draw ({frame})")
# The same capture with lines (code frames): the draws by the line that called the GL, a file call and the allocations
# outstanding by the title's line that made them (the allocator and the C library's frames passed over), and the title's
# lines in the CPU samples.
lined = json.loads(json.dumps(capture))
lined_names = lined["names"]


def lined_name(text):
    lined_names.append(text)
    return len(lined_names) - 1


lined["events"][4][4] = lined_name("DrawCrates (main.cpp:40)")
lined["events"][11][5] = 1
lined["codeFrames"] = [[lined_name("fread"), lined_name("stdio.c:10"), 0], [lined_name("LoadPart"), lined_name("main.cpp:80"), 2],
                       [11, lined_name("main.cpp:200"), 2], [lined_name("malloc"), lined_name("heap.cpp:50"), 0],
                       [lined_name("KeepBuffer"), lined_name("main.cpp:120"), 2], [10, lined_name("main.cpp:30"), 2]]
lined["callStacks"] = [[0, 1, 2], [3, 4, 2]]
lined["allocations"] = {"made": 10, "untracked": 0, "bytesMade": 5000, "records": 100, "outstanding": [[300, 0, 1], [200, 1, 1]]}
lined["cpuSamples"]["frameStacks"] = [[5, 2]]
lined_report = xodk.profile_report_data(lined)
check(lined_report["draws"]["bySite"][0]["site"] == "DrawCrates (main.cpp:40)" and lined_report["draws"]["bySite"][0]["draws"] == 1
      and lined_report["capturedFrame"]["costliest"][0]["site"] == "DrawCrates (main.cpp:40)",
      f"profile report: draws by the line that called the GL ({lined_report['draws']['bySite']})")
check(lined_report["files"]["bySite"][0]["site"] == "LoadPart (main.cpp:80)"
      and lined_report["files"]["bySite"][0]["stack"] == ["LoadPart (main.cpp:80)", "main (main.cpp:200)"],
      f"profile report: file calls by the title's line that made them ({lined_report['files'].get('bySite')})")
held = lined_report["allocations"]
check(held["outstanding"] == 2 and held["outstandingBytes"] == 500 and held["bySite"][0]["site"] == "KeepBuffer (main.cpp:120)" and held["bySite"][0]["count"] == 2
      and held["bySite"][0]["firstFrame"] == 0 and held["bySite"][0]["lastFrame"] == 1,
      f"profile report: outstanding allocations by the line that made them ({held})")
lined_calls = lined_report["cpu"]["callTree"]["children"][0]["children"][0]
check(lined_report["cpu"]["titleLines"][0]["line"] == "Work (main.cpp:30)" and lined_report["cpu"]["titleLines"][0]["samples"] == 2
      and lined_calls["lines"][0]["line"] == "main.cpp:30", f"profile report: the title's lines in the CPU samples ({lined_report['cpu']['titleLines']})")
# OXOS-MEM? / OXOS-MEMW (contract C2): the header line and bytes after the LF, a late answer to another address
# skipped, a short read at an unreadable page, and a word written back with its old value.
memory = bytearray(b"XBEH" + b"\0" * 12 + b"tail")
with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
    server.bind(("127.0.0.1", 0))
    server.settimeout(0.2)
    serving = threading.Event()
    serving.set()


    def serve_memory():
        while serving.is_set():
            try:
                question, sender = server.recvfrom(256)
            except socket.timeout:
                continue
            tokens = question.split()
            if question.startswith(b"OXOS-MEM? ") and len(tokens) == 3:
                address, length = int(tokens[1], 16), int(tokens[2])
                if address == 0x10000:
                    server.sendto(b"OXOS-MEM at=00020000 len=0 tsc=0000000000000001\n", sender)  # a late answer
                data = bytes(memory[address - 0x10000:address - 0x10000 + length]) if 0x10000 <= address < 0x10000 + len(memory) else b""
                server.sendto(f"OXOS-MEM at={address:08x} len={len(data)} tsc=00000003134c32f6\n".encode() + data, sender)
            elif question.startswith(b"OXOS-MEMW ") and len(tokens) == 3:
                address, value = int(tokens[1], 16), int(tokens[2], 16)
                if address & 3 or address >= 0x80000000:
                    server.sendto(b"OXOS-MEMW error not an aligned writable word below 0x80000000", sender)
                else:
                    old = struct.unpack_from("<I", memory, address - 0x10000)[0]
                    struct.pack_into("<I", memory, address - 0x10000, value)
                    server.sendto(f"OXOS-MEMW at={address:08x} old={old:08x} new={value:08x}".encode(), sender)


    serving_memory = threading.Thread(target=serve_memory, daemon=True)
    serving_memory.start()
    memory_client = xodk.DebuggerMemory("127.0.0.1", server.getsockname()[1], timeout=0.5)
    check(memory_client.read(0x10000, 16) == bytes(memory[:16]), "OXOS-MEM? reads the bytes after the header, past a late answer")
    check(memory_client.read(0x80000000, 16) == b"", "OXOS-MEM? stops at an unreadable page with len=0")
    check(memory_client.write(0x10004, 0x12345678) == 0 and memory_client.read(0x10004, 4) == struct.pack("<I", 0x12345678),
          "OXOS-MEMW writes a word and returns its old value")
    try:
        memory_client.write(0x80000000, 1)
        refused = False
    except ConnectionError:
        refused = True
    check(refused, "OXOS-MEMW reports the debugger's error line")
    memory_client.close()
    serving.clear()
    serving_memory.join(timeout=2)

# The memory service's ring read: events checked against their sequence and check byte; a torn event read again once,
# and counted lost when it still fails.
ring_events = bytearray(4 * 32)
for index in range(4):
    xodk.PROFILE_EVENT.pack_into(ring_events, index * 32, 0, index + 1, 7, 0, 4, (index + 1) & 0xFF, 0, index)


class TornRing:
    def __init__(self, always):
        self.always, self.reads = always, 0

    def read(self, address, length):
        data = bytearray(ring_events[address - 0x1000:address - 0x1000 + length])
        torn = 0x1000 + 2 * 32 + 8 - address  # event 2's sequence byte
        if 0 <= torn < length and (self.always or self.reads == 0):
            data[torn] ^= 0xFF
        self.reads += 1
        return bytes(data)


state = {"capacity": 4, "ring": 0x1000, "written": 4}
events_read, _, lost = xodk.profile_mem_events(TornRing(False), state)
check([event["sequence"] for event in events_read] == [1, 2, 3, 4] and lost == 0,
      "profile memory events: a torn event is read again once")
events_lost, _, lost = xodk.profile_mem_events(TornRing(True), state)
check([event["sequence"] for event in events_lost] == [1, 2, 4] and lost == 1,
      "profile memory events: an event that stays bad is counted lost")

# The frame budget: over-budget frames and the longest run of them, percentiles, a histogram in 1 ms buckets, and the
# default budget from the START event's refresh rate (60 Hz in millihertz).
budget_capture = {"format": "xodk-profile", "version": 1, "cyclesPerSecond": 1000 * million, "names": [""],
                  "events": [[1, 0, 7, 1, 0, 1000 * million, 60000]] +
                            [[number + 2, time_ * million, 7, 6, 0, number, 0]
                             for number, time_ in enumerate((0, 10, 20, 40, 45, 60))]}
budget_frames = xodk.profile_report_data(budget_capture, budget_ms=12)["frames"]
check(budget_frames["budgetMs"] == 12.0 and abs(budget_frames["averageMilliseconds"] - 12.0) < 1e-9
      and abs(budget_frames["p50Milliseconds"] - 10.0) < 1e-9 and abs(budget_frames["p90Milliseconds"] - 18.0) < 1e-9
      and abs(budget_frames["p95Milliseconds"] - 19.0) < 1e-9 and abs(budget_frames["p99Milliseconds"] - 19.8) < 1e-9
      and budget_frames["overBudget"] == 2 and budget_frames["longestOverBudgetRun"] == 1
      and len(budget_frames["histogram"]) == 21 and budget_frames["histogram"][5] == 1 and budget_frames["histogram"][10] == 2
      and budget_frames["histogram"][15] == 1 and budget_frames["histogram"][20] == 1
      and abs(budget_frames["longestMilliseconds"] - 20.0) < 1e-9,
      f"profile report: budget, percentiles, over-budget frames and the histogram ({budget_frames})")
check(xodk.profile_report_data(budget_capture)["frames"]["budgetMs"] == 16.7,
      f"profile report: the budget from the START event's refresh rate ({xodk.profile_report_data(budget_capture)['frames']['budgetMs']})")
# A LOG event's value is its text's position in the ring and its length, and the text is read back from the ring even
# when the line wraps around its end; a line the ring overwrote reads back empty.
ring_wrap = b"0123456789abcdef"
check(xodk.profile_event_value({"type": xodk.PROFILE_LOG_EVENT, "value": (5 << 32) | 123}) == [123, 5]
      and xodk.profile_event_value({"type": xodk.PROFILE_LOG_EVENT, "value": ((5 << 32) | 0x80000000) - (1 << 64)}) == [0x80000000, 5],
      "profile log: an event's value splits into position and length")
check(xodk.profile_log_entry(ring_wrap, 16, 20, 10, 6) == "abcdef" and xodk.profile_log_entry(ring_wrap, 16, 20, 14, 4) == "ef01"
      and xodk.profile_log_entry(ring_wrap, 16, 20, 16, 4) == "0123" and xodk.profile_log_entry(ring_wrap, 16, 20, 3, 2) == ""
      and xodk.profile_log_entry(ring_wrap, 16, 20, 18, 4) == "",
      "profile log: text read from the ring across its end, and empty once overwritten")
# Vertical blank marks: frames by the number of blanks they spanned.
blank_capture = json.loads(json.dumps(budget_capture))
for index, blank_time in enumerate((5, 12, 25, 30, 50)):
    blank_capture["events"].append([100 + index, blank_time * million, 7, xodk.PROFILE_VBLANK_EVENT, 0, 0, 0])
blank_frames = xodk.profile_report_data(blank_capture, budget_ms=12)["frames"]
check(blank_frames["blanks"] == [1, 3, 1], f"profile report: frames by vertical blanks spanned ({blank_frames['blanks']})")
# A streaming capture's gaps: the report names them rather than treating them as an error.
gapped = json.loads(json.dumps(capture))
gapped["gaps"] = [[10, 20], [30, 30]]
check(xodk.profile_report_data(gapped)["gaps"] == [[10, 20], [30, 30]], "profile report: streaming gaps are reported")
# The exact S3 datagrams from OXOS's console: an OXOS-PMC info line, and a 5-record OXOS-SAMPLES datagram with pmc=1
# (flags 0x0c on the first record, 0x04 after; two delta words after the 28-byte header).
pmc_info = xodk.PmcControl.__new__(xodk.PmcControl)
parsed_pmc = pmc_info.parse("OXOS-PMC on sel0=004300c0 sel1=00030079 c0=0000000000046c78 c1=00000000000b28dd tsc=0000000989251eb8")
check(parsed_pmc == {"on": True, "sel0": 0x004300C0, "sel1": 0x00030079, "c0": 0x46C78, "c1": 0xB28DD, "tsc": 0x989251EB8},
      f"profile counters: the OXOS-PMC info line parses ({parsed_pmc})")
s3_header = b"OXOS-SAMPLES from=5155 next=5160 dropped=0 size=36 pmc=1\n"
s3_match = xodk.SAMPLE_HEADER.match(s3_header)
# The records OXOS decoded from its console datagram: flags 0x0c then 0x04, and the deltas per tick.
s3_deltas_expected = [[0, 0], [542597, 733673], [378314, 733673], [458541, 733856], [395730, 733203]]
s3_records = [xodk.SAMPLE.pack(5155 + index, 0x7BB31, 0xD007B390, 0xD007B41C, 0xD0017EB8, 0, 0, 0, 0x0C if index == 0 else 0x04)
              + struct.pack("<II", *delta) for index, delta in enumerate(s3_deltas_expected)]
s3_table = xodk.CodeFrames()
_, s3_samples, _, s3_deltas = xodk.profile_cpu_stacks(s3_records, code, 0, s3_table, scanned=False, pmc=True)
check(s3_match and s3_match.group(4) == b"36" and s3_match.group(5) is None and s3_match.group(6) == b"1"
      and len(s3_samples) == 5 and s3_deltas == s3_deltas_expected,
      f"profile samples: the S3 pmc header and records parse ({s3_match.groups() if s3_match else None}, {s3_deltas})")
# The frame summary ring's records through OXOS-MEM?: field layout and old records that wrapped.
summary_ring = bytearray(xodk.PROFILE_FRAME_SUMMARY_BYTES * 4)
for index in range(4):
    xodk.PROFILE_FRAME_SUMMARY.pack_into(summary_ring, index * 64, 1000 + index, index + 1, 10 * (index + 1), 16 * (index + 1),
                                         2 * (index + 1), 3 * (index + 1), 10, 5000 + index, index % 2, 0, 0, 0, 0, 0, 0)


class SummaryMemory:
    def read(self, address, length):
        return bytes(summary_ring[address - 0x2000:address - 0x2000 + length])


summaries = xodk.profile_frame_summaries(SummaryMemory(), {"frameSummarySlots": 4, "frameSummaryWritten": 4, "frameSummaries": 0x2000})
check([record["frame"] for record in summaries] == [1, 2, 3, 4] and summaries[2]["frameCycles"] == 48
      and summaries[2]["waitCycles"] == 6 and summaries[2]["gpuNanoseconds"] == 9 and summaries[2]["draws"] == 10
      and summaries[2]["freeMemory"] == 5002 and summaries[2]["flags"] == 0 and summaries[2]["eventIndex"] == 30
      and xodk.profile_frame_summaries(SummaryMemory(), {"frameSummarySlots": 4, "frameSummaryWritten": 4, "frameSummaries": 0x2000}, first=2)[0]["frame"] == 3,
      f"profile frame summaries: records unpacked and read from an index ({summaries})")
# A span's value (Scope::SetValue, written in SCOPE_END): summed per span name in the report.
valued = json.loads(json.dumps(capture))
for event in valued["events"]:
    if event[0] == 5:  # inner's SCOPE_END
        event[5] = 42
valued_report = xodk.profile_report_data(valued)
check(valued_report["spans"]["inner"].get("value") == 42 and valued_report["spans"]["outer"].get("value", 0) == 0,
      f"profile report: span values summed by name ({valued_report['spans']})")
# Blocking waits (BLOCK_BEGIN and BLOCK_END): paired per thread, with the stack copied at the start attributed as the
# call site, and reported by kind, call site, object and thread.
blocked = json.loads(json.dumps(lined))
blocked["events"].append([60, 5 * million, 7, 26, 0xDEADBEEF, 2, 0])
blocked["events"].append([61, 9 * million, 7, 27, 0xDEADBEEF, 0, 0])
blocks = xodk.profile_report_data(blocked)["blocks"]
check(blocks["count"] == 1 and abs(blocks["longest"] - 4.0) < 1e-9 and blocks["byKind"]["sleep"]["calls"] == 1
      and blocks["bySite"][0]["site"] == "KeepBuffer (main.cpp:120)" and blocks["bySite"][0]["stack"][0].startswith("KeepBuffer")
      and blocks["byObject"][0]["object"] == "0xdeadbeef" and blocks["byObject"][0]["kind"] == "sleep"
      and blocks["byThread"][0]["thread"] == "thread 00000007",
      f"profile report: blocking waits by kind, call site, object and thread ({blocks})")
# The thread names NameThread recorded: in the report's map, the CPU thread table and its line rows; two threads with one
# name get their ids after it.
named = json.loads(json.dumps(capture))
named["threads"] = [[7, "main"], [9, "worker"]]
named_report = xodk.profile_report_data(named)
check(named_report.get("threadNames") == {"00000007": "main", "00000009": "worker"} and named_report["cpu"]["threads"] == {"main": 2}
      and named["threads"] == [[7, "main"], [9, "worker"]],
      f"profile report: thread names from NameThread ({named_report.get('threadNames')}, {named_report['cpu']['threads']})")
shared = json.loads(json.dumps(capture))
shared["threads"] = [[7, "same"], [9, "same"]]
shared_report = xodk.profile_report_data(shared)
check(shared_report["cpu"]["threads"] == {"same (00000007)": 2}, f"profile report: two threads with one name are told apart ({shared_report['cpu']['threads']})")
# OXOS-THREADS? (contract C4a): the exact 749-byte answer from oxos_gdb 1.3.3 (8 threads, the idle one first with no
# start), paged by FROM until count=0, and name merging with the capture's thread table: NameThread names win, an unnamed
# thread takes its start routine's symbol from the title's code or the kernel's, else its address; switches and kernel
# milliseconds are the end snapshot minus the start one.
threads_answer = bytes.fromhex(
    "4f584f532d544852454144532066726f6d3d30206e6578743d3820636f756e743d38207473633d3030303030303034356433323734636620"
    "73776974636865733d31313630380a743d38303034323230382073746174653d32207072693d302073773d35313232206b74696d653d3131"
    "37353720776169743d3020737461636b3d38303034383031302d38303034353031300a743d64303030343535382073746174653d35207072"
    "693d312073773d32206b74696d653d3020776169743d302073746172743d383030313166383320737461636b3d64303031653030302d6430"
    "3031623030300a743d64303032396264382073746174653d31207072693d382073773d34333137206b74696d653d3720776169743d302073"
    "746172743d303030303030303020737461636b3d64303033623030302d64303033373030300a743d64303031376562382073746174653d32"
    "207072693d392073773d31313730206b74696d653d3737343320776169743d302073746172743d303030366663353020737461636b3d6430"
    "3037633030302d64303033633030300a743d64303031386562382073746174653d35207072693d382073773d3134206b74696d653d302077"
    "6169743d302073746172743d303030366633383020737461636b3d64303039643030302d64303037643030300a743d643030313863353820"
    "73746174653d35207072693d392073773d333034206b74696d653d3020776169743d302073746172743d303030396561333020737461636b"
    "3d64303032323030302d64303031663030300a743d64303031383935382073746174653d35207072693d382073773d3133206b74696d653d"
    "313720776169743d342073746172743d303030366633383020737461636b3d64303062653030302d64303039653030300a743d6430303138"
    "3731382073746174653d35207072693d382073773d31206b74696d653d3020776169743d302073746172743d303030366633383020737461"
    "636b3d64303064663030302d64303062663030300a")
thread_lines = threads_answer.split(b"\n")[1:-1]


def serve_threads(answer_for):
    server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    server.bind(("127.0.0.1", 0))
    server.settimeout(0.2)
    stop = threading.Event()
    asked = []

    def loop():
        while not stop.is_set():
            try:
                question, sender = server.recvfrom(128)
            except OSError:
                continue
            asked.append(question)
            server.sendto(answer_for(question.decode()), sender)

    thread = threading.Thread(target=loop, daemon=True)
    thread.start()
    return server, stop, thread, asked


def threads_page(pages):
    def answer_for(question):
        position = int(question.split()[-1])
        following, lines = pages.get(position, (position, []))
        header = f"OXOS-THREADS from={position} next={following} count={len(lines)} tsc=000000045d3274cf switches=11608\n".encode()
        return header + b"".join(line + b"\n" for line in lines)

    return answer_for


server, stop, thread, asked = serve_threads(threads_page({0: (8, thread_lines)}))
try:
    listed = xodk.debugger_threads("127.0.0.1", server.getsockname()[1], timeout=0.5)
finally:
    stop.set()
    server.close()
    thread.join(2)
t = listed["threads"]
check(len(thread_lines) == 8 and len(t) == 8 and listed["tsc"] == 0x45D3274CF and listed["switches"] == 11608
      and t[0]["thread"] == 0x80042208 and t[0]["state"] == 2 and t[0]["priority"] == 0 and t[0]["switches"] == 5122
      and t[0]["kernelTime"] == 11757 and t[0]["wait"] == 0 and t[0]["start"] is None
      and t[0]["stackBase"] == 0x80048010 and t[0]["stackLimit"] == 0x80045010
      and t[1]["thread"] == 0xD0004558 and t[1]["state"] == 5 and t[1]["start"] == 0x80011F83
      and t[2]["start"] == 0 and t[3]["start"] == 0x6FC50 and t[6]["wait"] == 4
      and asked == [b"OXOS-THREADS? 0", b"OXOS-THREADS? 8"],
      f"debugger threads: the oxos_gdb 1.3.3 answer ({len(t)} threads, {listed['tsc']:x}, {asked})")
server, stop, thread, asked = serve_threads(threads_page({0: (4, thread_lines[:4]), 4: (8, thread_lines[4:])}))
try:
    paged = xodk.debugger_threads("127.0.0.1", server.getsockname()[1], timeout=0.5)
finally:
    stop.set()
    server.close()
    thread.join(2)
check([entry["thread"] for entry in paged["threads"]] == [entry["thread"] for entry in t]
      and asked == [b"OXOS-THREADS? 0", b"OXOS-THREADS? 4", b"OXOS-THREADS? 8"],
      f"debugger threads: pages followed by next until count=0 ({asked})")


class StubCode:
    def in_code(self, address):
        return 0x80011000 <= address < 0x80020000

    def function_of(self, address):
        return "WorkerMain"


class StubSymbols:
    def lookup(self, address):
        return "xk::core::RunLoopThread" if 0x60000 <= address < 0x80000 else None


started = {"threads": [{"thread": 0x80042208, "switches": 5100, "kernelTime": 11700},
                       {"thread": 0xD0004558, "switches": 0, "kernelTime": 0}]}
merged = xodk.profile_merge_threads([[0x80042208, "main"], [0xDEADBEEF, "gone"]], started, listed, StubCode(), StubSymbols())
by_thread = {entry[0]: entry for entry in merged}
check(by_thread[0x80042208] == [0x80042208, "main", 2, 0, 22, 57]
      and by_thread[0xD0004558] == [0xD0004558, "WorkerMain", 5, 1, 2, 0]
      and by_thread[0xD0017EB8][1] == "xk::core::RunLoopThread"
      and by_thread[0xD0029BD8][1] == "thread d0029bd8"
      and by_thread[0xDEADBEEF] == [0xDEADBEEF, "gone", None, None, 0, 0] and len(merged) == 9
      and xodk.profile_merge_threads([[7, "a"]], None, None, StubCode()) == [[7, "a"]],
      f"profile merge threads: names from NameThread, the start routine's symbol or the address; deltas ({merged})")
# Thread switches (contract C4b): the exact 20-byte and 28-byte datagrams from oxos_gdb 1.3.4, the command/query exchange
# with a local debugger, and the report's CPU time, preemptions, ready time and subtraction of other threads' counters
# from a preempted span.
switch_plain = bytes.fromhex("4f584f532d53574954434845532066726f6d3d363931206e6578743d3639322064726f707065643d302073697a653d32300a"
                             "7f0771b40d00000048a10380b8bc01d002000008")
switch_pmc = bytes.fromhex("4f584f532d53574954434845532066726f6d3d31333839206e6578743d313339302064726f707065643d302073697a653d32380a"
                           "66cd9be10d00000048a10380b8bc01d0020000098a4b861589ab502c")
decoded_plain = xodk.decode_switch_answer(switch_plain)
decoded_pmc = xodk.decode_switch_answer(switch_pmc)
check(decoded_plain is not None and (decoded_plain["from"], decoded_plain["next"], decoded_plain["dropped"], decoded_plain["size"]) == (691, 692, 0, 20)
      and decoded_plain["records"] == [(0x0DB471077F, 0x8003A148, 0xD001BCB8, 2, 0, 0, 8, None, None)]
      and decoded_pmc is not None and (decoded_pmc["from"], decoded_pmc["next"], decoded_pmc["dropped"], decoded_pmc["size"]) == (1389, 1390, 0, 28)
      and decoded_pmc["records"] == [(0x0DE19BCD66, 0x8003A148, 0xD001BCB8, 2, 0, 0, 9, 0x15864B8A, 0x2C50AB89)],
      f"thread switches: the OXOS-SWITCHES datagrams decode ({decoded_plain}, {decoded_pmc})")

switch_server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
switch_server.bind(("127.0.0.1", 0))
switch_server.settimeout(0.05)
switch_stop = threading.Event()


def switch_debugger():
    while not switch_stop.is_set():
        try:
            question, sender = switch_server.recvfrom(256)
        except OSError:
            continue
        if question == b"OXOS-SWITCH start":
            switch_server.sendto(b"OXOS-SWITCH on size=20 ring=0/3276 next=0 taken=0 cycles=35\n", sender)
        elif question == b"OXOS-SWITCH stop":
            switch_server.sendto(b"OXOS-SWITCH off size=20 ring=1/3276 next=1 taken=1 cycles=35\n", sender)
        elif question == b"OXOS-SWITCHES?":
            switch_server.sendto(switch_plain, sender)
        elif question == b"OXOS-SWITCHES? 692":
            switch_server.sendto(b"OXOS-SWITCHES from=692 next=692 dropped=0 size=20\n", sender)


switch_thread = threading.Thread(target=switch_debugger, daemon=True)
switch_thread.start()
recorder = xodk.SwitchRecorder("127.0.0.1", switch_server.getsockname()[1])
switch_line = recorder.start()
for _ in range(200):
    if len(recorder.records) >= 1:
        break
    time.sleep(0.01)
stop_line = recorder.stop()
switch_stop.set()
switch_thread.join(2)
switch_server.close()
check(switch_line is not None and switch_line.split()[1:2] == ["on"] and len(recorder.records) == 1
      and recorder.records[0] == (0x0DB471077F, 0x8003A148, 0xD001BCB8, 2, 0, 0, 8, None, None)
      and recorder.dropped == 0 and recorder.position == 692 and stop_line is not None and stop_line.split()[1:2] == ["off"],
      f"thread switches: start, read on a thread of its own, stop ({switch_line!r}, {stop_line!r}, {recorder.records})")

switch_capture = {
    "format": "xodk-profile", "version": 1, "cyclesPerSecond": 1000 * million, "names": ["", "work", "other"],
    "events": [
        [1, 0, 0x2, 2, 1, 0, 0],
        [2, 10 * million, 0x2, 3, 1, 0, 0],
        [3, 10 * million, 0x3, 2, 2, 0, 0],
        [4, 10 * million + 1000, 0x2, 25, 1, [1000, 900], 0],
        [5, 20 * million, 0x3, 3, 2, 0, 0],
    ],
    "threads": [[0x100, "thread 00000100", 2, 0, 10, 5], [0x2, "main", 2, 8, 50, 20], [0x3, "worker", 5, 8, 20, 3]],
    "switches": [
        [0, 0x100, 0x2, 2, 0, 1000, 100],
        [4 * million, 0x2, 0x3, 1, 0, 1400, 500],
        [6 * million, 0x3, 0x2, 1, 0, 1600, 520],
        [10 * million, 0x2, 0x3, 1, 0, 2000, 900],
        [12 * million, 0x3, 0x100, 5, 6, 2200, 1000],
        [14 * million, 0x100, 0x2, 2, 0, 2200, 1000],
    ],
    "pmc": {"events": ["DCU_LINES_IN", "L2_LINES_IN"], "totals": [1000, 900], "seconds": 0.02},
}
switched_report = xodk.profile_report_data(switch_capture)
switch_data = switched_report.get("switches") or {}
switch_cpu = {entry["thread"]: entry for entry in switch_data.get("cpu", [])}
switch_pairs = [(entry["from"], entry["to"], entry["count"], entry["milliseconds"]) for entry in switch_data.get("preemptions", [])]
switch_ready = {entry["thread"]: entry["milliseconds"] for entry in switch_data.get("ready", [])}
span_counters = switched_report["cpu"].get("counters", {})
check(switch_data.get("count") == 6 and switch_cpu.get("main", {}).get("milliseconds") == 14
      and switch_cpu.get("worker", {}).get("milliseconds") == 4 and switch_cpu.get("idle", {}).get("milliseconds") == 2
      and abs(switch_cpu.get("main", {}).get("share", 0) - 0.7) < 1e-9
      and switch_pairs == [("main", "worker", 2, 4.0), ("worker", "main", 1, 4.0)]
      and switch_ready == {"main": 6, "worker": 4}
      and span_counters.get("spans", {}).get("work", {}).get("total") == [800, 880]
      and span_counters.get("spanPreemptionsSubtracted") == 1,
      f"profile switches: CPU time, preemptions, ready time and preempted span counters ({switch_data}, {span_counters.get('spans')})")
plain_capture = json.loads(json.dumps(switch_capture))
plain_capture.pop("pmc")
plain_capture["switches"] = [entry[:5] for entry in plain_capture["switches"]]
plain_report = xodk.profile_report_data(plain_capture)
check({entry["thread"]: entry["milliseconds"] for entry in plain_report["switches"]["cpu"]} == {"main": 14, "worker": 4, "idle": 2}
      and "counters" not in plain_report["cpu"],
      f"profile switches: records without counter snapshots ({plain_report['switches']['cpu']})")
# OXOS-MEMORY? (contract C6): the exact xemu line from OXOS, key=value tokens parsed as integers.
memory_answer = bytes.fromhex(
    "4f584f532d4d454d4f525920746f74616c3d313633383420667265653d3135373831206b65726e656c3d31303620657874656e73696f6e733d333420"
    "657874656e73696f6e5f72696e67733d352063616368653d313620706f6f6c3d3520737461636b733d373720696d6167653d3430207669727475616c"
    "3d313620636f6e746967756f75733d3430322073797374656d3d3434207469746c655f706167657461626c65733d3120756e6c69737465643d3020"
    "73617665645f646973706c61793d333031")
memory_server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
memory_server.bind(("127.0.0.1", 0))
memory_server.settimeout(2)


def answer_memory():
    try:
        question, sender = memory_server.recvfrom(128)
    except OSError:
        return
    if question == b"OXOS-MEMORY?":
        memory_server.sendto(memory_answer, sender)


memory_thread = threading.Thread(target=answer_memory)
memory_thread.start()
parsed_memory = xodk.debugger_memory("127.0.0.1", memory_server.getsockname()[1], timeout=1.0)
memory_thread.join(3)
memory_server.close()
check(parsed_memory.get("total") == 16384 and parsed_memory.get("free") == 15781 and parsed_memory.get("kernel") == 106
      and parsed_memory.get("extensions") == 34 and parsed_memory.get("extension_rings") == 5
      and parsed_memory.get("saved_display") == 301 and memory_answer.decode().startswith("OXOS-MEMORY total=16384"),
      f"profile memory: OXOS-MEMORY? parsed ({parsed_memory})")

# Memory snapshots and the resource snapshots of one capture: the memory map, its change, the free-block histograms,
# the snapshot diff, and the OXOS-MEMORY? blocks when the debugger gave them.
snapshot_capture = {
    "format": "xodk-profile", "version": 1, "cyclesPerSecond": 1000 * million,
    "names": ["", "OpenGL", "texture", "buffer", "renderbuffer"],
    "events": [
        [1, 0, 7, 15, 1, 2, 1], [2, 0, 7, 16, 2, 100 + 3 * 2 ** 32, 1], [3, 0, 7, 17, 0, [64, 64, 1, 0x8058], 1],
        [4, 0, 7, 16, 3, 200 + 4 * 2 ** 32, 1],
        [5, 10 * million, 7, 15, 1, 3, 2], [6, 10 * million, 7, 16, 2, 150 + 3 * 2 ** 32, 1],
        [7, 10 * million, 7, 16, 3, 50 + 4 * 2 ** 32, 1], [8, 10 * million, 7, 16, 4, 25 + 5 * 2 ** 32, 1],
    ],
    "memorySnapshots": [
        {"time": 1 * million, "snapshot": 1, "frame": 1, "titleImageBytes": 4096, "heapUsedBytes": 1000, "heapFreeBytes": 500,
         "heapLargestFreeBytes": 300, "heapFreeBlocks": 4, "gpuHeapUsedBytes": 200, "gpuHeapReservedBytes": 400,
         "gpuHeapLargestFreeBytes": 150, "gpuHeapAllocations": 2, "gpuHeapRegions": 1, "profilerBytes": 100,
         "freeMemoryBytes": 10000, "totalMemoryBytes": 16384, "heapHistogram": [1, 2, 1, 0, 0, 0, 0, 0],
         "gpuHistogram": [0, 0, 1, 0, 0, 0, 0, 0]},
        {"time": 9 * million, "snapshot": 2, "frame": 10, "titleImageBytes": 4096, "heapUsedBytes": 1200, "heapFreeBytes": 300,
         "heapLargestFreeBytes": 200, "heapFreeBlocks": 3, "gpuHeapUsedBytes": 250, "gpuHeapReservedBytes": 400,
         "gpuHeapLargestFreeBytes": 100, "gpuHeapAllocations": 3, "gpuHeapRegions": 1, "profilerBytes": 100,
         "freeMemoryBytes": 9700, "totalMemoryBytes": 16384, "heapHistogram": [0, 1, 2, 0, 0, 0, 0, 0],
         "gpuHistogram": [0, 1, 0, 0, 0, 0, 0, 0]},
    ],
}
snapshot_report = xodk.profile_report_data(snapshot_capture)
memory_map = snapshot_report["memoryMap"]
blocks = {block["name"]: block["bytes"] for block in memory_map["blocks"]}
check(blocks == {"free": 9700, "title image": 4096, "heap used": 1100, "profiler": 100, "GPU memory": 400,
                 "kernel and extensions": 988}
      and memory_map["at"] == 9.0 and memory_map["resourcesByKind"]["texture"] == {"count": 1, "bytes": 150}
      and memory_map["resourcesByKind"]["renderbuffer"] == {"count": 1, "bytes": 25}
      and memory_map["fragmentation"]["heap"]["histogram"] == [0, 1, 2, 0, 0, 0, 0, 0]
      and memory_map["fragmentation"]["gpu"]["freeBlocks"] == 1
      and memory_map["change"]["details"]["heapUsedBytes"] == 200 and memory_map["change"]["details"]["freeBytes"] == -300
      and memory_map["change"]["blocks"]["free"] == -300,
      f"profile memory map: blocks, details, histograms and the change over the capture ({memory_map})")
diff = snapshot_report["snapshotDiff"]["resources"]
check([(entry["kind"], entry["bytes"]) for entry in diff["added"]] == [("renderbuffer", 25)]
      and diff["removed"] == [] and [(entry["kind"], entry["deltaBytes"]) for entry in diff["grown"]] == [("texture", 50)]
      and diff["grownBytes"] == 50, f"profile snapshot diff: resources added, removed and grown ({diff})")
with_oxos = json.loads(json.dumps(snapshot_capture))
with_oxos["oxosMemory"] = {"total": 4, "free": 1, "kernel": 1, "extensions": 1, "extension_rings": 0, "image": 0,
                           "virtual": 0, "title_pagetables": 0, "contiguous": 1, "unlisted": 0}
oxos_map = xodk.profile_report_data(with_oxos)["memoryMap"]
oxos_blocks = {block["name"]: block["bytes"] for block in oxos_map["blocks"]}
check(oxos_blocks == {"free": 4096, "kernel": 4096, "extensions": 4096, "GPU memory": 4096}
      and oxos_map["kernelAndExtensionsBytes"] == 8192 and oxos_map["oxos"]["total"] == 4,
      f"profile memory map: OXOS-MEMORY? blocks and the kernel and extensions share ({oxos_map})")

# Audio hardware counts and stream marks (X6.5), and allocation churn counts and call sites (X6.1).
audio_capture = json.loads(json.dumps(capture))
for name, value, time_, kind in (("audio voices in use", 3, 5.2 * million, 5), ("audio voices total", 256, 5.2 * million, 5),
                                 ("audio stream buffered ms", 40, 5.2 * million, 5), ("audio dsp load", 120, 5.2 * million, 5),
                                 ("audio stream dry", 1, 6.2 * million, 4)):
    audio_capture["names"].append(name)
    audio_capture["events"].append([60 + len(audio_capture["events"]), time_, 7, kind, len(audio_capture["names"]) - 1, value, 0])
audio_report = xodk.profile_report_data(audio_capture)["audio"]
check(audio_report["voicesInUse"]["max"] == 3 and audio_report["voicesTotal"] == 256
      and audio_report["streamBufferedMilliseconds"]["max"] == 40 and audio_report["dspLoadPermille"]["max"] == 120
      and audio_report["dryMarks"] == 1, f"profile audio: voices, buffered ms, DSP load and dry marks ({audio_report})")
churn_capture = json.loads(json.dumps(lined))
for name, frames_values in (("allocations a frame", [2, 3]), ("frees a frame", [1, 2]),
                            ("allocated bytes a frame", [100, 60]), ("freed bytes a frame", [50, 40])):
    churn_capture["names"].append(name)
    for index, value in enumerate(frames_values):
        churn_capture["events"].append([80 + len(churn_capture["events"]), (14 + index) * million, 7, 5,
                                        len(churn_capture["names"]) - 1, value, 0])
churn_capture["allocations"]["churn"] = [[5, 160, 3, 90, 1]]
churn = xodk.profile_report_data(churn_capture)["allocations"]["churn"]
check(churn["frames"] == 2 and churn["allocations"] == 5 and churn["frees"] == 3 and churn["bytesAllocated"] == 160
      and churn["bytesFreed"] == 90 and abs(churn["perFrame"]["allocations"] - 2.5) < 1e-9
      and churn["bySite"][0]["site"] == "KeepBuffer (main.cpp:120)" and churn["bySite"][0]["allocations"] == 5
      and churn["bySite"][0]["bytes"] == 160 and churn["bySite"][0]["frees"] == 3,
      f"profile allocations: churn counts and call sites ({churn})")

# File calls' positions (FILE_OFFSET), seek distances within a file, throughput and device split (X6.6).
file_capture = json.loads(json.dumps(capture))
for text in ("D:\\open", "D:\\read", "D:\\seek"):
    pass
file_capture["events"].extend([
    [41, 3.0 * million, 7, 18, 9, 0, 0], [42, 3.1 * million, 7, 19, 9, 0, 0], [43, 3.1 * million, 7, 28, 9, 0, 0],
    [44, 4.5 * million, 7, 28, 9, 4096, 1],
    [45, 4.8 * million, 7, 18, 9, 0, 3], [46, 5.0 * million, 7, 19, 9, 65536, 3], [47, 5.0 * million, 7, 28, 9, 65536, 3],
    [48, 5.2 * million, 7, 18, 9, 0, 1], [49, 5.3 * million, 7, 19, 9, 1024, 1], [50, 5.3 * million, 7, 28, 9, 66560, 1],
])
file_report = xodk.profile_report_data(file_capture)["files"]
file_entry = file_report["byPath"]["D:\\data.bin"]
check(file_entry["device"] == "disc" and file_entry["seekDistanceBytes"] == 61440 and file_entry["largestSeekBytes"] == 61440
      and abs(file_entry["readBytesPerSecond"] - 5120 / 0.6 * 1000) < 1e-3
      and file_report["byDevice"]["disc"]["seekDistanceBytes"] == 61440
      and xodk.profile_path_device("D:\\x") == "disc" and xodk.profile_path_device("E:\\x") == "hard disk"
      and xodk.profile_path_device("X:\\x") == "cache" and xodk.profile_path_device("\\Device\\Harddisk0\\Partition4\\x") == "cache",
      f"profile files: positions, seek distance, throughput and devices ({file_entry}, {file_report.get('byDevice')})")
# OXOS-LOGTIMES? (contract C5): the exact console answer from OXOS (10 marks), paged to an empty page, and the pieces
# of text read over OXOS-LOG? at the marked positions in a time window.
logtimes_answer = bytes.fromhex(
    "4f584f532d4c4f4754494d45532066726f6d3d30206e6578743d31302064726f707065643d302073697a653d31320a"
    "0000000054785533010000002f0000000e184937010000006200000002167f410100000094000000c7d98a4101000000"
    "c2000000fe748b4101000000dc0000002eeb8b4101000000f70000009caa17440100000039010000d2d7864501000000"
    "51010000a3ea4b490100000064010000c412dfcd02000000")
log_server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
log_server.bind(("127.0.0.1", 0))
log_server.settimeout(0.05)
log_stop = threading.Event()


def serve_console_log():
    while not log_stop.is_set():
        try:
            question, sender = log_server.recvfrom(256)
        except OSError:
            continue
        if question == b"OXOS-LOGTIMES? 0":
            log_server.sendto(logtimes_answer, sender)
        elif question == b"OXOS-LOGTIMES? 10":
            log_server.sendto(b"OXOS-LOGTIMES from=10 next=10 dropped=0 size=12\n", sender)
        elif question == b"OXOS-LOG? 0":
            text = b"kernel: first line\n"
            log_server.sendto(f"OXOS-LOG from=0 next={len(text)} dropped=0\n".encode() + text, sender)
        elif question == b"OXOS-LOG? 47":
            text = b"kernel: second line\n"
            log_server.sendto(f"OXOS-LOG from=47 next={47 + len(text)} dropped=0\n".encode() + text, sender)


log_thread = threading.Thread(target=serve_console_log, daemon=True)
log_thread.start()
log_marks = xodk.debugger_logtimes("127.0.0.1", log_server.getsockname()[1], timeout=0.5)
console_lines = xodk.debugger_console_log("127.0.0.1", log_server.getsockname()[1],
                                          0x0000000133557854, 0x000000013749180E)
log_stop.set()
log_thread.join(2)
log_server.close()
check(log_marks is not None and len(log_marks) == 10 and log_marks[0] == {"position": 0, "time": 0x133557854}
      and log_marks[1] == {"position": 47, "time": 0x13749180E} and log_marks[-1] == {"position": 356, "time": 0x2CDDF12C4}
      and console_lines == [[0x133557854, "kernel: first line"], [0x13749180E, "kernel: second line"]],
      f"profile log times: OXOS-LOGTIMES marks and the text at their positions ({log_marks}, {console_lines})")
# Pass/fail limits (X1.9): max frame, p99, frames over budget, span average inclusive ms/frame, counter last value.
class CheckLimits:
    def __init__(self, max_frame_ms=None, p99_ms=None, max_over_budget=None, span=None, counter=None):
        self.max_frame_ms, self.p99_ms, self.max_over_budget = max_frame_ms, p99_ms, max_over_budget
        self.span, self.counter = span or [], counter or []


check(xodk.profile_check_failures(report, CheckLimits(10, 10, 0, ["inner=3"], ["n=4"])) == [],
      "profile check: limits that pass give no failures")
check_failures = xodk.profile_check_failures(report, CheckLimits(9, 9, 0, ["inner=2", "missing=1"], ["n=3", "nope=1"]))
check([item["limit"] for item in check_failures] == ["max-frame-ms", "p99-ms", "span", "span", "counter", "counter"]
      and check_failures[0]["actual"] == 10 and check_failures[2]["name"] == "inner" and check_failures[2]["actual"] == 3
      and check_failures[3]["actual"] is None and check_failures[4]["actual"] == 4,
      f"profile check: failed limits as JSON-ready dicts ({check_failures})")
check_file = pathlib.Path(tempfile.mkdtemp(prefix="xodk_check_")) / "check.xprof"
check_file.write_text(json.dumps(capture))
check_result = subprocess.run([sys.executable, "-I", str(TOOL), "profile", "check", str(check_file), "--max-frame-ms", "5"],
                              capture_output=True, text=True, timeout=60)
check(check_result.returncode == 1 and json.loads(check_result.stdout)[0]["limit"] == "max-frame-ms"
      and subprocess.run([sys.executable, "-I", str(TOOL), "profile", "check", str(check_file), "--max-frame-ms", "10"],
                         capture_output=True, text=True, timeout=60).returncode == 0,
      f"profile check: exit status and JSON on standard output ({check_result.returncode}, {check_result.stdout.strip()})")
# Exports (X1.10): Chrome trace events, speedscope sampled profiles and folded stacks.
chrome_export = json.loads(xodk.profile_export_chrome(capture))["traceEvents"]
chrome_meta = {entry["args"]["name"] for entry in chrome_export if entry.get("ph") == "M" and entry.get("name") == "thread_name"}
outer_begin = [entry for entry in chrome_export if entry.get("ph") == "B" and entry.get("name") == "outer" and entry["ts"] == 1000]
outer_end = [entry for entry in chrome_export if entry.get("ph") == "E" and entry.get("name") == "outer" and entry["ts"] == 6000]
swap_begin = [entry for entry in chrome_export if entry.get("ph") == "B" and entry.get("name") == "swap" and entry.get("cat") == "wait"]
count_event = [entry for entry in chrome_export if entry.get("ph") == "C" and entry.get("name") == "n"]
mark_event = [entry for entry in chrome_export if entry.get("ph") == "i" and entry.get("name") == "m"]
check(outer_begin and outer_end and outer_begin[0]["tid"] == outer_end[0]["tid"] and outer_begin[0]["ts"] == 1000
      and outer_end[0]["ts"] == 6000 and len(swap_begin) == 1 and swap_begin[0]["ts"] == 7000
      and count_event and count_event[0]["args"] == {"n": 4} and count_event[0]["ts"] == 10000
      and mark_event and mark_event[0]["ts"] == 10000 and "main thread" in chrome_meta and "thread 00000009" in chrome_meta,
      f"profile export: Chrome trace begin/end spans, waits, counters, marks and thread names ({len(chrome_export)} events)")
speedscope = json.loads(xodk.profile_export_speedscope(lined))
profiles = speedscope["profiles"]
frames_labels = [(frame["name"], frame.get("file"), frame.get("line")) for frame in speedscope["shared"]["frames"]]
check(len(profiles) == 1 and profiles[0]["type"] == "sampled" and profiles[0]["name"] == "main thread"
      and frames_labels == [("main", "main.cpp", 200), ("Work", "main.cpp", 30)]
      and profiles[0]["samples"] == [[0, 1], [0, 1]] and profiles[0]["weights"] == [1.0, 1.0]
      and profiles[0]["endValue"] == 2.0,
      f"profile export: speedscope sampled profiles, root-to-leaf stacks and source lines ({frames_labels}, {profiles})")
folded = xodk.profile_export_folded(lined)
check(folded == "main (main.cpp:200);Work (main.cpp:30) 2\n", f"profile export: folded stacks ({folded!r})")
# Automatic sample depth (X7.5): after the first second, more than 5% scan-cut samples raise depth= to 32 or 64 KB.
depth_sampler = xodk.CpuSampler("127.0.0.1", 1, 1000, 16, scan=8, depth=0, auto_depth=True)
depth_sampler.tsc_khz = 1000  # 1,000 cycles a millisecond: the second is 1,000,000 cycles
depth_sampler.samples = [xodk.SAMPLE.pack(index * 10000, 0x1000, 0, 0, 7, 0, 0, 0, 0x01 if index < 6 else 0) for index in range(101)]
first_depth = depth_sampler.deeper_depth_needed()
depth_sampler.samples = [xodk.SAMPLE.pack(index * 10000, 0x1000, 0, 0, 7, 0, 0, 0, 0x01 if index < 5 else 0) for index in range(101)]
depth_sampler.auto_checked = False
depth_sampler.depth_pending = None
depth_sampler.samples = [xodk.SAMPLE.pack(index * 10000, 0x1000, 0, 0, 7, 0, 0, 0, 0x01 if index < 5 else 0) for index in range(101)]
second_depth = depth_sampler.deeper_depth_needed()
depth_sampler.auto_checked = False
depth_sampler.samples = [xodk.SAMPLE.pack(index * 10000, 0x1000, 0, 0, 7, 0, 0, 0, 0x01 if index < 10 else 0) for index in range(101)]
depth_sampler.depth = 32
third_depth = depth_sampler.deeper_depth_needed()
depth_sampler.socket.close()
check(first_depth == 32 and second_depth is None and third_depth == 64,
      f"automatic sample depth: over 5% cut raises depth to 32 then 64 KB ({first_depth}, {second_depth}, {third_depth})")
# Hardware counter comparisons: frame and per-span counter rows from the report's cpu.counters.
first_counter = json.loads(json.dumps(capture))
first_counter["pmc"] = {"events": ["DCU_LINES_IN", "L2_LINES_IN"], "totals": [10, 20], "seconds": 1.0}
first_counter["events"].append([70, 10 * million, 7, 24, 0, [10, 20], 2])
second_counter = json.loads(json.dumps(first_counter))
second_counter["pmc"]["totals"] = [20, 30]
second_counter["events"][-1][5] = [20, 30]
counter_rows = {row["name"]: (row["a"], row["b"]) for row in xodk.profile_compare_rows(
    xodk.profile_report_data(first_counter), xodk.profile_report_data(second_counter))
    if row["section"] == "hardware counters (per frame)"}
check(counter_rows == {"DCU_LINES_IN": (10, 20), "L2_LINES_IN": (20, 30)},
      f"profile compare: hardware counter rows per frame ({counter_rows})")
# The debugger's features: OXOS-FEATURES? in any token order,,,,,, unknown keys ignored, 1.2.3's OXOS-SAMPLE info fallback,, unknown keys ignored, 1.2.3's OXOS-SAMPLE info fallback,
# and no answer.
def feature_exchange(replies):
    asked = []

    def exchange(question, seconds):
        asked.append(question)
        return replies.get(question)

    return exchange, asked


# The exact datagram an oxos_gdb 1.3.0 answers OXOS-FEATURES? with: 47 bytes, no LF.
datagram = bytes.fromhex("4f584f532d4645415455524553206764623d312e332e302073616d706c653d31207473635f6b687a3d373333333333")
published = xodk.debugger_features("127.0.0.1", 2159, feature_exchange({xodk.FEATURES_QUESTION: datagram})[0])
check(published.version == "1.3.0" and published.values == {"gdb": "1.3.0", "sample": "1", "tsc_khz": "733333"}
      and datagram.decode() == "OXOS-FEATURES gdb=1.3.0 sample=1 tsc_khz=733333" and len(datagram) == 47,
      f"debugger features: the oxos_gdb 1.3.0 datagram ({published.values})")
exchange, asked = feature_exchange({xodk.FEATURES_QUESTION: b"OXOS-FEATURES tsc_khz=733333 sample=1 gdb=1.3.0 crlf=1\r\n"})
new = xodk.debugger_features("127.0.0.1", 2159, exchange)
check(new.version == "1.3.0" and new.supports("sample") and not new.supports("sample", 2) and not new.supports("mem")
      and new.tsc_khz() == 733333 and new.missing("sample", 1, "CPU samples") is None and asked == [xodk.FEATURES_QUESTION],
      f"debugger features: OXOS-FEATURES tokens in any order, unknown keys ignored ({new.values}, {asked})")
later = xodk.DebuggerFeatures(xodk.parse_features_line(
    b"OXOS-FEATURES gdb=1.3.5 sample=2 mem=2 pmc=0 threads=1 switch=1 logtimes=1 memory=1 irqs=1 tsc_khz=733333\n"), version="1.3.5")
missing = later.missing("pmc", 1, "hardware counters", "the debugger")
check(later.supports("sample", 2) and later.supports("mem", 2) and not later.supports("pmc", 1)
      and missing is not None and "oxos_gdb 1.3.2" in missing and "1.3.5" in missing,
      f"debugger features: a compiled-in feature that cannot work here (pmc=0) names the version needed ({missing!r})")
exchange, asked = feature_exchange({b"OXOS-SAMPLE info": b"OXOS-SAMPLE on hz=1000 words=16 mode=title size=32 ring=0 next=0 taken=0 idle=0 "
                                                         b"skipped=0 missed=0 tsc_khz=733333 cycles=0"})
old = xodk.debugger_features("127.0.0.1", 2159, exchange)
check(old.version is None and old.supports("sample", 1) and not old.supports("sample", 2)
      and old.missing("sample", 1, "CPU samples") is None
      and asked == [xodk.FEATURES_QUESTION] * 3 + [b"OXOS-SAMPLE info"],
      f"debugger features: an oxos_gdb 1.2.3 falls back to OXOS-SAMPLE info after three tries ({old.values}, {asked})")
exchange, asked = feature_exchange({})
none = xodk.debugger_features("127.0.0.1", 2159, exchange)
problem = none.missing("sample", 1, "CPU samples", "the debugger at 1.2.3.4:2159")
check(not none.supports("sample") and problem is not None and "oxos_gdb 1.2.3" in problem and "1.2.3.4:2159" in problem
      and asked == [xodk.FEATURES_QUESTION] * 3 + [b"OXOS-SAMPLE info"] * 3,
      f"debugger features: no answer names the version needed ({problem!r})")
check("no answer" in xodk.DebuggerFeatures().describe() and "CPU samples" in old.describe()
      and "hardware counters" not in later.describe() and "memory reads" in later.describe(),
      f"debugger features: doctor's description ({xodk.DebuggerFeatures().describe()!r}, {old.describe()!r}, {later.describe()!r})")

state = {"written": 6, "capacity": 4}
ring = bytearray(4 * xodk.PROFILE_EVENT.size)
for index in range(2, 6):
    sequence = index + 1 if index != 4 else 0
    xodk.PROFILE_EVENT.pack_into(ring, (index % 4) * xodk.PROFILE_EVENT.size, index * 10, sequence, 1, 0, 4, sequence & 0xFF, 0, index)
decoded = [event["value"] for event in xodk.decode_profile_ring(state, bytes(ring))]
check(decoded == [2, 3, 5], f"profile ring: the newest events in order, the one being written dropped ({decoded})")

status = xodk.parse_status_line("oxos_gdb name=a ip=1.2.3.4 port=2159 attached=1 peer=1.2.3.5 waiting=0 held=1 kernel=0.6.8 "
                                "title_id=584F0001 title_name=My%20Title title=\\Device\\Harddisk0\\Partition1\\XODK-DEV\\a b\\default.xbe")
check(status.get("held") == "1" and status.get("peer") == "1.2.3.5" and status.get("title_name") == "My Title"
      and status.get("title", "").endswith("a b\\default.xbe"), "the status line with peer, held and a title path with spaces")

# A copy of the tool on its own (VS Code's extension carried one without isonator.py) still runs its other commands.
with tempfile.TemporaryDirectory() as folder:
    shutil.copy(TOOL, folder)
    alone = subprocess.run([sys.executable, "-I", os.path.join(folder, "xodk.py"), "status", "--help"], capture_output=True, text=True, timeout=60)
    check(alone.returncode == 0, f"the tool runs without isonator.py beside it ({alone.stderr.strip()[-200:]})")

print(f"xodk_tool_host: done, {failures} failed", flush=True)
sys.exit(1 if failures else 0)
