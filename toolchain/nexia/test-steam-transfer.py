#!/usr/bin/env python3
"""Exercise Steam connection failover and synthetic encrypted downloads on loopback."""

import argparse
from collections import Counter
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import random
import re
import subprocess
import tarfile
from tempfile import TemporaryDirectory
import threading
import time
import zipfile


ROOT = Path(__file__).resolve().parents[2]


def build_msvc(work, archive):
    with archive.open("rb") as source:
        if hashlib.file_digest(source, "sha256").hexdigest() != "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23":
            raise ValueError("Unexpected zlib source archive")
    with tarfile.open(archive) as tar:
        tar.extractall(work, filter="data")
    zlib = work / "zlib-1.3.1"
    vendor = ROOT / "corpus/downloader/vendor"
    # Run against the native Windows cryptographic provider and Winsock using
    # the same CM client and pinned zlib CRC as the staged add-on.
    channel = work / "cm-channel.exe"
    subprocess.run([
        "cl.exe", "/nologo", "/O1", "/EHsc", "/MT", "/utf-8", "/std:c++20",
        f"/I{ROOT / 'corpus/downloader'}", f"/I{zlib}",
        ROOT / "toolchain/test_gh_steam_cm_channel.cpp", zlib / "crc32.c", f"/Fe:{channel}",
    ], check=True, cwd=work)
    subprocess.run([channel], cwd=work, check=True, timeout=35)
    sources = [*(zlib / f"{name}.c" for name in ("adler32", "crc32", "inflate", "inftrees", "inffast", "zutil")),
               vendor / "LzmaDec.c", vendor / "zstddeclib.c"]
    subprocess.run(["cl.exe", "/nologo", "/c", "/O1", "/MT", f"/I{zlib}", *sources], check=True, cwd=work)
    decoder_objects = [work / source.with_suffix(".obj").name for source in sources]
    exe = work / "transfer.exe"
    subprocess.run([
        "cl.exe", "/nologo", "/O1", "/EHsc", "/MT", "/utf-8", "/std:c++20",
        f"/I{ROOT / 'corpus/downloader'}", f"/I{zlib}",
        ROOT / "toolchain/test_gh_steam_transfer.cpp", *decoder_objects, f"/Fe:{exe}",
    ], check=True, cwd=work)
    # This separate executable compiles the provider itself and exercises its
    # private credential transitions using synthetic files and a loopback peer.
    # Test-only entry points are never exported by the packaged add-on.
    rejection = work / "session-rejection.exe"
    qr = ROOT / "corpus/vendor/qrcodegen"
    subprocess.run([
        "cl.exe", "/nologo", "/O1", "/EHsc", "/MT", "/utf-8", "/std:c++20",
        f"/I{ROOT / 'corpus/downloader'}", f"/I{vendor}", f"/I{zlib}", f"/I{qr}",
        ROOT / "toolchain/test_gh_steam_rejection.cpp", qr / "qrcodegen.c",
        *decoder_objects,
        f"/Fe:{rejection}",
    ], check=True, cwd=work)
    subprocess.run([rejection, work / "synthetic-signin"], check=True, cwd=work, timeout=30)
    readiness = work / "qr-ready.exe"
    subprocess.run([
        "cl.exe", "/nologo", "/O1", "/EHsc", "/MT", "/utf-8", "/std:c++20", "/DGH_NEXIA_CONSOLE_THEME",
        f"/I{ROOT / 'corpus/downloader'}", f"/I{vendor}", f"/I{zlib}", f"/I{qr}",
        ROOT / "toolchain/test_steam_qr_ready.cpp", qr / "qrcodegen.c", *decoder_objects,
        f"/Fe:{readiness}",
    ], check=True, cwd=work)
    subprocess.run([readiness], check=True, cwd=work, timeout=100)
    return exe


def run(work, command):
    data = random.Random(1024)
    for i in (0, 1, 2, 3, "large"):
        raw = b"L" * (9 * 1024 * 1024) if i == "large" else data.randbytes(1024 * 1024)
        (work / f"{i}.raw").write_bytes(raw)
        with zipfile.ZipFile(work / f"{i}.zip", "w", compression=zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("data.bin", raw)

    requests = Counter()
    second_served = threading.Event()
    games = {name: threading.Event() for name in ("game-a", "game-b")}
    lock = threading.Lock()

    class Origin(BaseHTTPRequestHandler):
        def do_GET(self):
            match = re.fullmatch(r"/(fresh|resume|bad|repair|cancel|after-cancel|small|large|game-a|game-b)/([0-3])", self.path)
            if not match:
                self.send_error(404)
                return
            scenario, index = match.groups()
            with lock:
                requests[(scenario, index)] += 1
            if scenario in games:
                games[scenario].set()
                other = "game-b" if scenario == "game-a" else "game-a"
                if not games[other].wait(5):
                    self.send_error(503, "the other game never overlapped")
                    return
            if scenario == "fresh" and index == "0" and not second_served.wait(5):
                self.send_error(503, "second chunk never overlapped")
                return
            if scenario == "cancel":
                time.sleep(0.25)
            source = "2" if (scenario, index) == ("bad", "1") else index
            body = (work / (source + ".chunk")).read_bytes()
            self.send_response(200)
            # The repair fixture also exercises EOF-delimited HTTP/1.0 responses.
            if scenario != "repair":
                self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            try:
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError):
                if scenario != "cancel":
                    raise
            if (scenario, index) == ("fresh", "1"):
                second_served.set()

        def log_message(self, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", 0), Origin) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            subprocess.run([*command, str(server.server_port)], check=True, cwd=work, timeout=90)
        finally:
            server.shutdown()
            worker.join()
    if requests["fresh", "0"] != 1 or requests["fresh", "1"] != 1:
        raise RuntimeError("expected overlapping WinHTTP chunk GETs on the loopback origin")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    options = parser.add_mutually_exclusive_group(required=True)
    options.add_argument("--build-msvc", type=Path, metavar="PINNED_ZLIB_TARBALL")
    options.add_argument("--exe", type=Path, help="an already-compiled Windows test")
    parser.add_argument("--wine", type=Path, help="run the Windows test with Wine on Linux")
    args = parser.parse_args()
    with TemporaryDirectory(prefix="nexia-transfer-") as tmp:
        work = Path(tmp)
        test = build_msvc(work, args.build_msvc.resolve()) if args.build_msvc else args.exe.resolve()
        run(work, [args.wine.resolve(), test] if args.wine else [test])
