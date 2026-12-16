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
                   ["draws", "per frame", 1], ["draws", "CPU per draw", 2000], ["CPU self time", "Work", 100], ["files", "total time", 0.5],
                   ["files", "bytes read", 4]]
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
# The debugger's features: OXOS-FEATURES? in any token order, unknown keys ignored, 1.2.3's OXOS-SAMPLE info fallback,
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
