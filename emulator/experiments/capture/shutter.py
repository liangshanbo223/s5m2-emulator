#!/usr/bin/env python3
"""Record the guest's half/full shutter contacts while in V3.7 photo standby."""

import argparse
from pathlib import Path
import re
import runpy
import socket
import time


def record(stream, output, hold):
    observer = Path(__file__).resolve().parents[2] / "tools/observe-camera.py"
    qmp = runpy.run_path(str(observer))["qmp"]

    def memory(address, count):
        return qmp(stream, "human-monitor-command",
                   **{"command-line": f"xp /{count}wx 0x{address:x}"}).strip()

    def key(name, down):
        qmp(stream, "input-send-event", events=[{
            "type": "key", "data": {"key": {"type": "qcode", "data": name}, "down": down}
        }])

    def scan(expected):
        deadline = time.monotonic() + 9
        while time.monotonic() < deadline:
            scanword = re.search(r"0x([0-9a-f]+)", memory(0x416d240f0, 1))
            if scanword and (int(scanword[1], 16) & 3) == expected:
                print("guest shutter", expected, flush=True)
                return
            time.sleep(0.03)
        raise RuntimeError(f"key scan did not reach {expected}")

    def snapshot(stage):
        print(stage, "logical key", memory(0x416d24040, 1),
              memory(0x4212d9f30, 8), memory(0x417d19f48, 12), flush=True)
        qmp(stream, "screendump", filename=str(output / f"{stage}.ppm"))

    qmp(stream, "qmp_capabilities")
    scan(0)
    snapshot("before")
    key("spc", True)
    try:
        scan(1)
        time.sleep(hold)
        snapshot("half")
        key("f", True)
        try:
            scan(3)
            time.sleep(hold)
            snapshot("full")
        finally:
            key("f", False)
        scan(1)
    finally:
        key("spc", False)
    scan(0)
    time.sleep(7.5)
    snapshot("after")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("socket", type=Path)
    parser.add_argument("output", type=Path, help="new directory for four PPM screenshots")
    parser.add_argument("--hold", type=float, default=2.5, help="seconds per shutter stage")
    args = parser.parse_args()
    if args.hold < 0:
        parser.error("--hold must be non-negative")
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(8)
        sock.connect(str(args.socket))
        args.output.mkdir(parents=True)
        with sock.makefile("rwb", buffering=0) as stream:
            stream.readline()
            record(stream, args.output.resolve(), args.hold)
