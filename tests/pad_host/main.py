#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""The xodk tool's virtual pad on the build machine (tools/xodk/xodk.py pad, xemu pad-server), without uinput or xemu:
the commands and scripts as parsed, the input events each control makes (a recording device in place of /dev/uinput),
SDL's GUID and xemu.toml's binding, the timing of holds and scripts, and `xodk pad` against a pad server on a unix socket
in a temporary xemu folder."""
import json
import os
import pathlib
import socket
import subprocess
import sys
import tempfile
import threading
import time
import tomllib

TOOL = pathlib.Path(__file__).resolve().parents[2] / "tools" / "xodk" / "xodk.py"
sys.path.insert(0, str(TOOL.parent))
import xodk  # noqa: E402

failures = 0


def check(condition, what):
    global failures
    print(f"pad_host: {'PASS' if condition else 'FAIL'} {what}", flush=True)
    failures += 0 if condition else 1


def raises(words):
    try:
        xodk.parse_pad_command(words)
    except ValueError as error:
        return str(error)
    return None


class RecordingPad:
    """Stands in for the uinput pad: keeps each batch of events with the time it came."""

    def __init__(self):
        self.batches = []
        self.plugged = True

    def send(self, changes):
        self.batches.append((time.monotonic(), list(changes)))

    def plug(self):
        self.plugged = True

    def unplug(self):
        self.plugged = False


# --- Commands and scripts

def test_commands():
    check(xodk.parse_pad_command(["press", "a"]) == [("send", "set A 1"), ("wait", xodk.DEFAULT_PRESS_SECONDS), ("send", "set A 0")],
          f"press A holds {xodk.DEFAULT_PRESS_SECONDS} s")
    check(xodk.parse_pad_command(["PRESS", "Black", "0.5"])[1] == ("wait", 0.5), "press BLACK 0.5, names in any case")
    check(xodk.parse_pad_command(["hold", "START", "2"]) == [("send", "set START 1"), ("wait", 2.0), ("send", "set START 0")], "hold START 2")
    check(raises(["hold", "START"]) is not None, "hold needs its seconds")
    check(xodk.parse_pad_command(["down", "left_thumb"]) == [("send", "set LEFT_THUMB 1")], "down LEFT_THUMB")
    check(xodk.parse_pad_command(["up", "RIGHT_THUMB"]) == [("send", "set RIGHT_THUMB 0")], "up RIGHT_THUMB")
    check(xodk.parse_pad_command(["stick", "LEFT", "1", "0"]) == [("send", "set STICK_LEFT_X 1"), ("send", "set STICK_LEFT_Y 0")],
          "stick LEFT 1 0 stays")
    check(xodk.parse_pad_command(["stick", "right", "-0.5", "1", "0.25"])[2:] ==
          [("wait", 0.25), ("send", "set STICK_RIGHT_X 0"), ("send", "set STICK_RIGHT_Y 0")], "stick RIGHT -0.5 1 0.25 comes back to the centre")
    check(xodk.parse_pad_command(["trigger", "RIGHT", "0.75"]) == [("send", "set TRIGGER_RIGHT 0.75")], "trigger RIGHT 0.75")
    check(xodk.parse_pad_command(["trigger", "LEFT", "1", "1"])[-1] == ("send", "set TRIGGER_LEFT 0"), "trigger LEFT 1 1 lets go")
    check(xodk.parse_pad_command(["dpad", "up"]) == [("send", "set UP 1"), ("wait", xodk.DEFAULT_PRESS_SECONDS), ("send", "set UP 0")], "dpad UP")
    check(xodk.parse_pad_command(["release"]) == [("send", "release")], "release")
    check(xodk.parse_pad_command(["state"]) == [("send", "state")], "state")
    for words, why in ((["press", "LB"], "a 360 pad's name"), (["press", "GUIDE"], "the guide button (no Xbox pad has one)"),
                       (["stick", "MIDDLE", "0", "0"], "a third stick"), (["stick", "LEFT", "1.5", "0"], "a stick beyond 1"),
                       (["trigger", "LEFT", "-0.1"], "a trigger below 0"), (["dpad", "NORTH"], "a d-pad direction"),
                       (["press", "A", "-1"], "negative seconds"), (["press", "A", "nan"], "seconds that are not a number"),
                       (["jump"], "an unknown command"), (["release", "now"], "release with an argument")):
        check(raises(words) is not None, f"refuses {why}: {raises(words)}")


def test_scripts():
    script = "# a comment\n\npress A\nwait 0.5   # half a second\nstick LEFT 0 1 0.2\n  release\n"
    steps = xodk.parse_pad_script(script)
    check(steps == [("send", "set A 1"), ("wait", xodk.DEFAULT_PRESS_SECONDS), ("send", "set A 0"), ("wait", 0.5), ("send", "set STICK_LEFT_X 0"),
                    ("send", "set STICK_LEFT_Y 1"), ("wait", 0.2), ("send", "set STICK_LEFT_X 0"), ("send", "set STICK_LEFT_Y 0"),
                    ("send", "release")], "a script: comments, blank lines, waits")
    for text, why in (("press A\nfly\n", "line 2"), ("play other.pad\n", "line 1")):
        try:
            xodk.parse_pad_script(text)
            check(False, f"a wrong script names {why}")
        except ValueError as error:
            check(str(error).startswith(why), f"a wrong script names {why}: {error}")
    drive = pathlib.Path(__file__).resolve().parents[1] / "pad_input" / "drive.pad"
    check(len(xodk.parse_pad_script(drive.read_text())) > 20, "tests/pad_input/drive.pad parses")


def test_timing():
    # A clock that moves only when the steps wait, and by 0.01 s each request: the waits end on the script's own time.
    now = [0.0]
    sent = []

    def request(line):
        sent.append((round(now[0], 3), line))
        now[0] += 0.01
        return ""

    def sleep(seconds):
        now[0] += seconds

    steps = xodk.parse_pad_script("press A 0.5\nwait 1\npress B\n")
    xodk.run_pad_steps(steps, request, clock=lambda: now[0], sleep=sleep)
    check([time for time, _ in sent] == [0.0, 0.5, 1.5, 1.5 + xodk.DEFAULT_PRESS_SECONDS], f"waits end on the script's time, the requests' own time not added: {sent}")


# --- Events

def test_events():
    device = RecordingPad()
    state = xodk.PadState(device)

    def events(line):
        device.batches.clear()
        answer = state.apply(line.split())
        return answer, device.batches[0][1] if device.batches else []

    check(events("set A 1") == ("ok", [(xodk.EV_KEY, 0x130, 1)]), "A is BTN_SOUTH")
    check(events("set BLACK 1")[1] == [(xodk.EV_KEY, 0x137, 1)], "BLACK is the 360 pad's right shoulder (xemu's black)")
    check(events("set WHITE 1")[1] == [(xodk.EV_KEY, 0x136, 1)], "WHITE is the 360 pad's left shoulder (xemu's white)")
    check(events("set BACK 1")[1] == [(xodk.EV_KEY, 0x13A, 1)] and events("set START 1")[1] == [(xodk.EV_KEY, 0x13B, 1)], "BACK and START")
    check(events("set STICK_LEFT_X 1")[1] == [(xodk.EV_ABS, 0x00, 32767)], "left stick right is ABS_X 32767")
    check(events("set STICK_LEFT_Y 1")[1] == [(xodk.EV_ABS, 0x01, -32767)], "left stick up is ABS_Y -32767 (evdev's y grows down)")
    check(events("set STICK_RIGHT_X -0.5")[1] == [(xodk.EV_ABS, 0x03, -16384)], "right stick half left is ABS_RX -16384")
    check(events("set TRIGGER_LEFT 0.5")[1] == [(xodk.EV_ABS, 0x02, 128)], "left trigger half way is ABS_Z 128")
    check(events("set TRIGGER_RIGHT 1")[1] == [(xodk.EV_ABS, 0x05, 255)], "right trigger fully is ABS_RZ 255")
    check(events("set UP 1")[1] == [(xodk.EV_ABS, 0x10, 0), (xodk.EV_ABS, 0x11, -1)], "d-pad up is the hat's y -1")
    check(events("set LEFT 1")[1] == [(xodk.EV_ABS, 0x10, -1), (xodk.EV_ABS, 0x11, -1)], "d-pad up and left together")
    answer = state.apply(["state"])
    held = json.loads(answer[3:])
    check(set(held["buttons"]) == {"A", "BLACK", "WHITE", "START", "BACK"} and set(held["dpad"]) == {"UP", "LEFT"} and held["axes"]["STICK_LEFT_Y"] == 1.0,
          f"state lists what is held: {answer}")
    answer, changes = events("release")
    neutral = {(kind, code): value for kind, code, value in changes}
    check(answer == "ok" and all(value == 0 for value in neutral.values()) and len(neutral) == 8 + 10 + 2 - 2,
          "release sets every button, axis and the hat back to neutral")
    check(state.apply(["state"]) == 'ok {"buttons": [], "dpad": [], "axes": {}, "plugged": true}', "nothing held after release")
    check(state.apply(["unplug"]) == "ok" and state.apply(["state"]).endswith('"plugged": false}') and state.apply(["plug"]) == "ok"
          and state.apply(["state"]).endswith('"plugged": true}'), "unplug and plug")
    check(state.apply(["set", "A", "x"]).startswith("error") and state.apply(["set", "GUIDE", "1"]).startswith("error"),
          "the server refuses a value that is not a number and a control it does not have")


def test_binding():
    check(xodk.sdl_joystick_guid("123456789", bus=3, vendor=0x045E, product=0x028E, version=0x0110) == "03003dbb5e0400008e02000010010000",
          "SDL's GUID: bus, CRC-16 (0xBB3D for 123456789), vendor, product, version")
    first = xodk.sdl_joystick_guid(xodk.pad_name(pathlib.Path("/a/xemu")))
    second = xodk.sdl_joystick_guid(xodk.pad_name(pathlib.Path("/b/xemu")))
    check(first != second and len(xodk.pad_name(pathlib.Path("/a/xemu"))) < 80, "each xemu folder's pad has its own name and GUID")
    table = tomllib.loads(xodk.xemu_pad_binding(first))
    bindings = table["input"]["bindings"]
    settings = table["input"]
    check(settings["auto_bind"] is False and settings["background_input_capture"] is True and bindings["port1"] == first and bindings["port2"] == "",
          "xemu.toml: port 1 is the pad alone, auto_bind off, input taken without focus")


# --- The pad server and `xodk pad`

def test_server():
    folder = pathlib.Path(tempfile.mkdtemp(prefix="pad_host_"))
    run = folder / "run"
    run.mkdir()
    device = RecordingPad()
    stopping = threading.Event()
    server = threading.Thread(target=xodk.serve_pad, args=(run / xodk.PAD_SOCKET, xodk.PadState(device), lambda: not stopping.is_set(), 0.1),
                              daemon=True)
    server.start()
    deadline = time.monotonic() + 5
    while not (run / xodk.PAD_SOCKET).exists() and time.monotonic() < deadline:
        time.sleep(0.01)

    def pad(*words):
        result = subprocess.run([sys.executable, "-I", str(TOOL), "pad", "--xemu", str(folder), *words], capture_output=True, text=True, timeout=30)
        return result.returncode, (result.stdout + result.stderr).strip()

    try:
        code, _ = pad("press", "A", "0.3")
        pressed = [when for when, changes in device.batches if changes == [(xodk.EV_KEY, 0x130, 1)]]
        released = [when for when, changes in device.batches if changes == [(xodk.EV_KEY, 0x130, 0)]]
        held = released[0] - pressed[0] if pressed and released else 0
        check(code == 0 and 0.28 <= held <= 0.4, f"xodk pad press A 0.3 holds it {held:.3f} s")
        code, _ = pad("stick", "LEFT", "1", "0")
        code, output = pad("state")
        check(code == 0 and json.loads(output)["axes"] == {"STICK_LEFT_X": 1.0}, f"xodk pad state after stick LEFT 1 0: {output}")
        script = folder / "script.pad"
        script.write_text("down X\nwait 0.4\nup X\ndpad DOWN 0.2\n")
        device.batches.clear()
        started = time.monotonic()
        code, _ = pad("play", str(script))
        times = [when - started for when, _ in device.batches]
        check(code == 0 and len(times) == 4 and 0.38 <= times[1] - times[0] <= 0.5 and 0.18 <= times[3] - times[2] <= 0.3,
              f"xodk pad play: the waits as written ({', '.join(f'{time:.2f}' for time in times)} s)")
        code, output = pad("release")
        code, output = pad("state")
        check(json.loads(output) == {"buttons": [], "dpad": [], "axes": {}, "plugged": True}, "xodk pad release")
        code, output = pad("press", "TURBO")
        check(code != 0 and "TURBO" in output, f"xodk pad refuses an unknown button: {output}")
    finally:
        stopping.set()
        server.join(5)
    check(not (run / xodk.PAD_SOCKET).exists(), "the server removes its socket when it stops")
    code, output = pad("press", "A")
    check(code != 0 and ("xemu start" in output or "uinput" in output), f"without a pad server xodk pad says how to start one: {output}")
    subprocess.run(["rm", "-rf", str(folder)], timeout=30)


def main():
    test_commands()
    test_scripts()
    test_timing()
    test_events()
    test_binding()
    test_server()
    print(f"pad_host: done, {'all passed' if failures == 0 else f'{failures} failed'}", flush=True)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
