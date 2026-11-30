#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors

"""Runs a network test title in xemu with the PC's servers (host_servers.py): starts them, boots the disc with OXOS's
tools/run.py and its debug serial port, prints the serial log, stops when the title prints its last "done" line (or at
--timeout), then stops xemu and the servers by their process IDs. xemu runs offscreen (--window shows it), in a work
folder of its own (OXOS's run.py), so runs can go side by side:

    python3 -I run_in_xemu.py BIOS DISC.iso --log run.txt

--network nat (xemu's nat network, the default), none (no network card) or silent (a network without a DHCP server:
xemu's udp backend to a port nobody serves). --done is the line that ends the run (default: the second run's done line;
with no network, the first's)."""

import argparse
import os
import pathlib
import select
import signal
import socket
import subprocess
import sys
import tempfile
import time

HERE = pathlib.Path(__file__).resolve().parent
OXOS = pathlib.Path(os.environ.get("XODK_TEST_OXOS", HERE.parents[2] / "OXOS"))  # an OXOS checkout beside XODK's, or XODK_TEST_OXOS
RUN_PY = OXOS / "tools" / "run.py"


def free_udp_pair():
    """A UDP port free with the one above it (xemu's udp backend binds PORT + 1 and sends to PORT)."""
    for _ in range(50):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as first:
            first.bind(("127.0.0.1", 0))
            port = first.getsockname()[1]
            try:
                with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as second:
                    second.bind(("127.0.0.1", port + 1))
                    return port
            except OSError:
                continue
    raise RuntimeError("no two free UDP ports in a row")


def stop(process, name):
    if process is None or process.poll() is not None:
        return
    process.send_signal(signal.SIGTERM)
    try:
        process.wait(20)
    except subprocess.TimeoutExpired:
        print(f"[{name} did not stop; killing pid {process.pid}]", flush=True)
        process.kill()
        process.wait(10)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("bios")
    parser.add_argument("iso")
    parser.add_argument("--network", choices=["nat", "none", "silent"], default="nat")
    parser.add_argument("--done", help="the serial line (a part of it) that ends the run")
    parser.add_argument("--timeout", type=float, default=600)
    parser.add_argument("--log", help="also write the serial log here")
    parser.add_argument("--no-servers", action="store_true", help="do not start host_servers.py")
    parser.add_argument("--window", action="store_true", help="show xemu's window (by default it runs offscreen)")
    arguments = parser.parse_args()
    done = arguments.done or ("done (second run)" if arguments.network == "nat" else "done (first run)")

    servers = None
    servers_log = tempfile.NamedTemporaryFile("w+", prefix="host_servers_", suffix=".txt", delete=False)
    if arguments.network == "nat" and not arguments.no_servers:
        servers = subprocess.Popen([sys.executable, "-I", str(HERE / "host_servers.py")], stdout=servers_log, stderr=subprocess.STDOUT)
        for _ in range(100):
            if "ready" in pathlib.Path(servers_log.name).read_text() or servers.poll() is not None:
                break
            time.sleep(0.1)
        if "ready" not in pathlib.Path(servers_log.name).read_text():
            print(f"host_servers.py did not start: {pathlib.Path(servers_log.name).read_text()}", flush=True)
            stop(servers, "host_servers.py")
            return 2
    command = [sys.executable, "-I", str(RUN_PY), arguments.bios, "--iso", arguments.iso, "--serial"]
    if arguments.network == "none":
        command.append("--no-net")
    elif arguments.network == "silent":
        # A UDP port nobody serves, free on this PC (and the one above it, which xemu binds).
        silent_port = free_udp_pair()
        command += ["--net-udp", str(silent_port)]
    # No window on the desktop unless --window: SDL's offscreen driver.
    environment = dict(os.environ)
    if not arguments.window:
        environment["SDL_VIDEODRIVER"] = "offscreen"
    xemu = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, start_new_session=True, env=environment)
    log = open(arguments.log, "w") if arguments.log else None
    started = time.monotonic()
    finished = False
    partial = ""
    try:
        while time.monotonic() - started < arguments.timeout and xemu.poll() is None:
            readable, _, _ = select.select([xemu.stdout], [], [], 0.2)
            if not readable:
                continue
            chunk = os.read(xemu.stdout.fileno(), 65536).decode("latin1")
            if not chunk:
                break
            sys.stdout.write(chunk)
            sys.stdout.flush()
            if log:
                log.write(chunk)
                log.flush()
            *lines, partial = (partial + chunk).split("\n")
            if any(done in line for line in lines):
                finished = True
                time.sleep(2)
                break
    finally:
        stop(xemu, "run.py")
        if servers is not None:
            stop(servers, "host_servers.py")
            for line in pathlib.Path(servers_log.name).read_text().splitlines():
                print(f"[server] {line}")
        os.unlink(servers_log.name)
        if log:
            log.close()
    print(f"\n[{'finished' if finished else 'TIMED OUT'} after {time.monotonic() - started:.0f} s]", flush=True)
    return 0 if finished else 1


if __name__ == "__main__":
    sys.exit(main())
