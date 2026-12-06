#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors
"""Cuts a console's power right after tests/files_power_cut saved its files, then checks after the next boot that the
files saved through xodk::runtime::files (state.ini, state.json, state.zip holding both) hold the round's token whole; control.txt, written
without a flush, is reported for comparison. The console runs XODK Dash (its FTP server uploads the title and starts it
with SITE LAUNCH); the power is switched with the commands given (a smart plug, a modchip's tool, ...).

    python3 -I tests/files_power_cut/run_power_cut.py build/xbox/default.xbe --ftp CONSOLE --pc-address PC \\
        --power-off "COMMAND" --power-on "COMMAND" [--rounds 5] [--folder E:\\XODK\\files_power_cut]

Every wait has a timeout. Exit status 0 when every round kept every saved file."""

import argparse
import ftplib
import io
import json
import secrets
import shlex
import socket
import zipfile
import subprocess
import sys
import time

LINE_COUNT = 600  # as main.cpp writes


def ftp_path(drive_path):
    """E:\\XODK\\files_power_cut as the dash's FTP server names it: /E/XODK/files_power_cut."""
    drive, _, rest = drive_path.partition(":")
    return "/" + drive.upper() + "".join("/" + part for part in rest.split("\\") if part)


def connect(host, timeout):
    """The dash's FTP server once it answers, or None after timeout seconds."""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            ftp = ftplib.FTP()
            ftp.connect(host, 21, timeout=10)
            ftp.login()
            return ftp
        except (OSError, ftplib.Error):
            time.sleep(2)
    return None


def read_file(ftp, path):
    """A file's bytes, or None when it cannot be read."""
    data = io.BytesIO()
    try:
        ftp.retrbinary(f"RETR {path}", data.write)
    except ftplib.Error:
        return None
    return data.getvalue()


def line_text(token, number):
    return f"{token} line {number} of {LINE_COUNT}"


def check_ini(data, token):
    if data is None:
        return "missing"
    text = data.decode("utf-8", "replace")
    found = sum(1 for number in range(LINE_COUNT) if f"line{number} = {line_text(token, number)}" in text)
    has_token = f"token = {token}" in text
    return "whole" if has_token and found == LINE_COUNT else f"torn or old (token {'there' if has_token else 'missing'}, {found} of {LINE_COUNT} lines)"


def check_json(data, token):
    if data is None:
        return "missing"
    try:
        document = json.loads(data)
    except ValueError as error:
        return f"not JSON ({error})"
    lines = document.get("lines", [])
    whole = document.get("token") == token and lines == [line_text(token, number) for number in range(LINE_COUNT)]
    return "whole" if whole else f"old or torn (token {document.get('token')!r}, {len(lines)} lines)"


def check_control(data, token):
    if data is None:
        return "missing"
    found = data.decode("utf-8", "replace").count(f"{token} line ")
    return "whole" if found == LINE_COUNT else f"{found} of {LINE_COUNT} lines ({len(data)} bytes)"


def check_zip(data, token):
    if data is None:
        return "missing"
    try:
        archive = zipfile.ZipFile(io.BytesIO(data))
        if archive.testzip() is not None:
            return "a bad checksum"
        ini = archive.read("saved/state.ini").decode("utf-8", "replace")
        return "whole" if f"token = {token}" in ini and "empty/" in archive.namelist() else "old"
    except (zipfile.BadZipFile, KeyError) as error:
        return f"not readable ({error})"


def temporary_name(name):
    """The temporary file safe_save::MakeTemporaryPath names for a file name: xodk_ and its FNV-1a hash, .tmp."""
    value = 2166136261
    for byte in name.encode():
        value = ((value ^ byte) * 16777619) & 0xFFFFFFFF
    return f"xodk_{value:08x}.tmp"


def run_power(command, timeout=60):
    subprocess.run(shlex.split(command), check=True, timeout=timeout, stdout=subprocess.DEVNULL)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("xbe", help="the test's default.xbe")
    parser.add_argument("--ftp", required=True, help="the console's address (XODK Dash's FTP server)")
    parser.add_argument("--pc-address", required=True, help="this PC's address as the console reaches it")
    parser.add_argument("--power-off", required=True, help="a command that cuts the console's power at once")
    parser.add_argument("--power-on", required=True, help="a command that switches the console on")
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--folder", default="E:\\XODK\\files_power_cut")
    parser.add_argument("--boot-timeout", type=float, default=180)
    arguments = parser.parse_args()

    folder = ftp_path(arguments.folder)
    listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    listener.bind(("", 0))
    port = listener.getsockname()[1]
    kept = 0
    for number in range(1, arguments.rounds + 1):
        ftp = connect(arguments.ftp, arguments.boot_timeout)
        if ftp is None:
            print(f"round {number}: the console's FTP server does not answer", flush=True)
            return 1
        with ftp:
            try:
                ftp.mkd(ftp_path(arguments.folder.rsplit("\\", 1)[0]))
            except ftplib.Error:
                pass
            try:
                ftp.mkd(folder)
            except ftplib.Error:
                pass
            with open(arguments.xbe, "rb") as xbe:
                ftp.storbinary(f"STOR {folder}/default.xbe", xbe)
            token = f"r{number}-{secrets.token_hex(6)}"
            round_text = f"token = {token}\r\npc_address = {arguments.pc_address}\r\npc_port = {port}\r\n"
            ftp.storbinary(f"STOR {folder}/round.ini", io.BytesIO(round_text.encode()))
            ftp.sendcmd(f"SITE LAUNCH {folder}")
        listener.settimeout(120)
        try:
            line = listener.recvfrom(512)[0].decode("utf-8", "replace")
        except socket.timeout:
            print(f"round {number}: the title never said it saved", flush=True)
            return 1
        run_power(arguments.power_off)
        print(f"round {number}: power cut after \"{line}\"", flush=True)
        while True:  # the title's repeats
            listener.settimeout(0.5)
            try:
                listener.recvfrom(512)
            except socket.timeout:
                break
        time.sleep(5)
        run_power(arguments.power_on)
        ftp = connect(arguments.ftp, arguments.boot_timeout)
        if ftp is None:
            print(f"round {number}: the console's FTP server does not answer after the power cut", flush=True)
            return 1
        with ftp:
            ini = check_ini(read_file(ftp, f"{folder}/state.ini"), token)
            json_state = check_json(read_file(ftp, f"{folder}/state.json"), token)
            archive = check_zip(read_file(ftp, f"{folder}/state.zip"), token)
            control = check_control(read_file(ftp, f"{folder}/control.txt"), token)
            leftovers = [name for name in map(temporary_name, ("state.ini", "state.json", "state.zip")) if read_file(ftp, f"{folder}/{name}") is not None]
        good = ini == "whole" and json_state == "whole" and archive == "whole" and "failed 0" in line
        kept += 1 if good else 0
        print(f"round {number}: {'PASS' if good else 'FAIL'} state.ini {ini}, state.json {json_state}, state.zip {archive}; control.txt (no flush) {control}"
              + (f"; left over: {', '.join(leftovers)}" if leftovers else ""), flush=True)
    print(f"\n{kept} of {arguments.rounds} rounds kept every saved file", flush=True)
    return 0 if kept == arguments.rounds else 1


if __name__ == "__main__":
    sys.exit(main())
