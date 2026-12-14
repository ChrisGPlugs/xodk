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
import socket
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

# The profiler's report from a capture: frames, nested spans (self time without the child's), a wait, the GPU's passes,
# counters and marks; and the ring read in written order, a slot being written (wrong sequence) dropped.
million = 1000000  # cycles a millisecond in the capture below (1e9 a second)
capture = {"format": "xodk-profile", "version": 1, "cyclesPerSecond": 1000 * million, "names": ["", "outer", "inner", "swap", "pass", "n", "m"],
           "events": [[1, 0, 7, 1, 0, 1000 * million, 0], [2, 0, 7, 6, 0, 1, 0],
                      [3, 1 * million, 7, 2, 1, 0, 0], [4, 2 * million, 7, 2, 2, 0, 0], [5, 5 * million, 7, 3, 2, 0, 0],
                      [6, 6 * million, 7, 3, 1, 0, 0], [7, 7 * million, 7, 7, 3, 0, 0], [8, 9 * million, 7, 8, 3, 0, 0],
                      [9, 10 * million, 7, 5, 5, 4, 0], [10, 10 * million, 7, 4, 6, 0, 0], [11, 10 * million, 7, 6, 0, 2, 0],
                      [12, 11 * million, 7, 9, 0, 4 * million, 1], [13, 11 * million, 7, 10, 4, 3 * million, 1]]}
report = xodk.profile_report_data(capture)
outer, inner = report["spans"]["outer"], report["spans"]["inner"]
check(report["frames"]["count"] == 1 and abs(report["frames"]["averageMilliseconds"] - 10.0) < 1e-6, f"profile report: one frame of 10 ms ({report['frames']})")
check(abs(outer["milliseconds"] - 5.0) < 1e-6 and abs(outer["selfMilliseconds"] - 2.0) < 1e-6 and abs(inner["milliseconds"] - 3.0) < 1e-6,
      f"profile report: a span's self time leaves its child's out ({outer}, {inner})")
check(abs(report["waits"]["swap"]["milliseconds"] - 2.0) < 1e-6 and report["gpu"]["frames"] == 1
      and abs(report["gpu"]["passes"]["pass"]["averageMilliseconds"] - 3.0) < 1e-6, f"profile report: waits and the GPU ({report['waits']}, {report['gpu']})")
check(report["counters"]["n"]["last"] == 4 and report["marks"]["m"] == 1, "profile report: counters and marks")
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
import shutil
import subprocess
with tempfile.TemporaryDirectory() as folder:
    shutil.copy(TOOL, folder)
    alone = subprocess.run([sys.executable, "-I", os.path.join(folder, "xodk.py"), "status", "--help"], capture_output=True, text=True, timeout=60)
    check(alone.returncode == 0, f"the tool runs without isonator.py beside it ({alone.stderr.strip()[-200:]})")

print(f"xodk_tool_host: done, {failures} failed", flush=True)
sys.exit(1 if failures else 0)
