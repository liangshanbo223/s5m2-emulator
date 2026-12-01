#!/usr/bin/env python3
"""Summarize V3.7 firmware events in each sg-phase plugin trace."""

import argparse
from collections import Counter, defaultdict
from pathlib import Path
import re
from statistics import median


POS = "11d7f3070"
NEG = "11d7f32f0"
POINTS = (POS, NEG, "11d7ecf24", "11d7948d8", "11d7f1518")


def summarize(path):
    counts = Counter()
    callers = Counter()
    states = {POS: Counter(), NEG: Counter()}
    intervals = defaultdict(list)
    previous = None
    with path.open(errors="replace") as log:
        for line in log:
            # Serial output can share the same line as the plugin record.
            _, marker, line = line.partition("NATIVE ")
            if not marker:
                continue
            record = dict(re.findall(r"(\w+)=([\da-f]+)", line))
            pc = record["pc"]
            counts[pc] += 1
            if pc == "11da159d0" and record["x0"] == "2" and record["x1"] == "800000":
                callers[record["lr"]] += 1
            if pc in states:
                states[pc][record["vd"]] += 1
                event = "p" if pc == POS else "n"
                now = int(record["at"])
                if previous and event != previous[0]:
                    intervals[previous[0] + event].append(now - previous[1])
                previous = event, now

    print(path, "pos,neg,SenVd,TDNR,range", *(counts[pc] for pc in POINTS))
    print(" front flag23 callers", callers)
    print(" states by edge", [(pc, dict(hist)) for pc, hist in states.items()])
    print(" host median us", [(key, median(intervals[key]))
                              for key in ("pn", "np") if intervals[key]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path)
    for log in parser.parse_args().logs:
        summarize(log)
