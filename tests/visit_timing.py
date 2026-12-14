#!/usr/bin/env python3
"""Read the *single-tab* trials made with navigation_load.py on this version.

The observer uses one host clock for key, HTTP arrival and onload callback
arrival. The three COM1 notifications use the guest clock. Never subtract
one clock from the other, or substitute a beacon for a render measurement.
No network requests, browser logs, full URLs, cookies, or user text are output.
"""

from pathlib import Path
import json
import re
import sys
from cadence import stats
from driver import require


def analyze(folder):
    records = json.loads((folder / "onload.json").read_bytes())
    samples = json.loads((folder / "numbers.json").read_bytes())
    which = samples[0]["stage"]
    n = 300 if which == "long" else 100
    require(which in ("history", "long", "same", "off"), "not a single-tab run")
    require(
        [t["n"] for t in records] == list(range(2, n + 1)), "missing or extra beacons"
    )
    log = (folder / "serial.log").read_text(errors="replace")
    require("S5 request, forced=0" in log, "missing S5")
    starts = [int(t) for t in re.findall(r"^\[nav\] started at=(\d+)$", log, re.M)]
    commit, end = (
        [
            int(t)
            for t in re.findall(
                r"^\[WebKit (\d+) ms\] " + event + r" 10\.0\.2\.2 win=0 app=-1$",
                log,
                re.M,
            )
        ]
        for event in ("commit", "finished")
    )
    require(len(commit) == len(end) == n, "wrong document count")
    require(len(starts) == n, "mismatched guest starts")
    require(all(a <= b <= c for a, b, c in zip(starts, commit, end)), "inverted event")
    require(all(a <= b for a, b in zip(end, starts[1:])), "overlapped load")
    for j, t in enumerate(records, 1):
        a, b, c = (
            t[key]
            for key in ("key_to_get_ms", "get_to_onload_beacon_ms", "key_to_beacon_ms")
        )
        require(min(a, b, c) >= 0 and abs(a + b - c) < 0.02, "bad timestamps")
        t["guest_start_to_commit_ms"] = commit[j] - starts[j]
        t["guest_commit_to_finish_ms"] = end[j] - commit[j]

    def span(sub):
        return {key: stats([t[key] for t in sub]) for key in records[0] if key != "n"}

    return dict(
        mode=which,
        input_sha256=json.loads((folder / "test.json").read_bytes())["input"],
        all_after_first=span(records),
        first20=span(records[:20]),
        last20=span(records[-20:]),
        host_key_echo_ms=[t["observed_ms"] for t in samples if t["stage"] == which],
    )


if __name__ == "__main__":
    require(len(sys.argv) >= 2, "use: python3 tests/visit_timing.py DIR [DIR ...]")
    print(json.dumps([analyze(Path(d)) for d in sys.argv[1:]], indent=2))
