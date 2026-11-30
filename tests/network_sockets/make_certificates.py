#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 XODK contributors

"""Makes the test certificates of tests/network_sockets with the openssl command: a test certificate authority, server
certificates it signs (RSA-2048 and ECDSA P-256, for the name xodk-test.example and the address 10.0.2.2, which is the PC
as xemu's network shows it), one that has expired, one for another name, and one signed by an authority the console
does not trust. They are test keys, for this test only. Run it again to make new ones; the test reads them from
certificates/ (the servers) and from its disc (test_ca.pem)."""

import argparse
import pathlib
import subprocess
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE / "certificates"
NAME = "xodk-test.example"
ADDRESS = "10.0.2.2"


def run(*arguments):
    subprocess.run(["openssl", *arguments], check=True, capture_output=True, timeout=120)


def make_key(path, kind):
    if kind == "rsa":
        run("genpkey", "-algorithm", "RSA", "-pkeyopt", "rsa_keygen_bits:2048", "-out", str(path))
    else:
        run("genpkey", "-algorithm", "EC", "-pkeyopt", "ec_paramgen_curve:P-256", "-out", str(path))


def make_authority(stem, subject):
    make_key(OUT / f"{stem}.key", "ec")
    run("req", "-x509", "-new", "-key", str(OUT / f"{stem}.key"), "-sha256", "-days", "7300", "-subj", subject,
        "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign",
        "-out", str(OUT / f"{stem}.pem"))


def make_server(stem, kind, authority, names, start, end):
    """A server certificate for names (DNS:... or IP:...), valid from start to end (openssl ca's YYYYMMDDHHMMSSZ)."""
    make_key(OUT / f"{stem}.key", kind)
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        (folder / "index.txt").write_text("")
        (folder / "serial").write_text("1000\n")
        (folder / "ca.cnf").write_text(
            "[ca]\ndefault_ca = test\n[test]\n"
            f"dir = {folder}\ndatabase = $dir/index.txt\nserial = $dir/serial\nnew_certs_dir = $dir\n"
            "default_md = sha256\npolicy = anything\nunique_subject = no\ncopy_extensions = copy\n"
            "[anything]\ncommonName = supplied\n")
        run("req", "-new", "-key", str(OUT / f"{stem}.key"), "-subj", f"/CN={names[0].split(':', 1)[1]}",
            "-addext", "subjectAltName=" + ",".join(names), "-addext", "extendedKeyUsage=serverAuth",
            "-out", str(folder / "request.csr"))
        run("ca", "-batch", "-config", str(folder / "ca.cnf"), "-cert", str(OUT / f"{authority}.pem"),
            "-keyfile", str(OUT / f"{authority}.key"), "-startdate", start, "-enddate", end,
            "-in", str(folder / "request.csr"), "-out", str(OUT / f"{stem}.pem"), "-notext")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--address", action="append", default=[],
                        help="another address the servers' certificates are for, e.g. the PC's LAN address for a console run")
    arguments = parser.parse_args()
    OUT.mkdir(exist_ok=True)
    make_authority("test_ca", "/CN=XODK test authority")
    make_authority("other_ca", "/CN=An authority the console does not trust")
    names = [f"DNS:{NAME}", f"IP:{ADDRESS}", *(f"IP:{address}" for address in arguments.address)]
    make_server("server_rsa", "rsa", "test_ca", names, "20260101000000Z", "20460101000000Z")
    make_server("server_ecdsa", "ec", "test_ca", names, "20260101000000Z", "20460101000000Z")
    make_server("server_expired", "ec", "test_ca", names, "20240101000000Z", "20250101000000Z")
    make_server("server_other_name", "ec", "test_ca", ["DNS:somewhere-else.example"], "20260101000000Z", "20460101000000Z")
    make_server("server_untrusted", "ec", "other_ca", names, "20260101000000Z", "20460101000000Z")
    print(f"certificates in {OUT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
