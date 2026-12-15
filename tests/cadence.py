#!/usr/bin/env python3
"""Compare completed navigation_load.py 'long' runs, not raw browser latency.
Per-visit spacing includes driver delays, 100 ms polling and occasional samples.
Use medians to reduce the effect of scheduled checkpoint holds; report all
checkpoint-free observations separately as well as broadly comparable windows.
No navigation data, cookie values, query strings, or key text are exported.
"""

from pathlib import Path
import json
import statistics
import sys
import re
from driver import require


def stats(values):
    v = sorted(values)
    return dict(
        n=len(v), median=round(statistics.median(v), 3), p95=v[(95 * len(v) - 1) // 100], max=v[-1]
    )


def load(root):
    serial = (root / "serial.log").read_text(errors="replace")
    require("S5 request, forced=0" in serial, "not clean")
    log = (root / "actions.log").read_text()
    shots = json.loads((root / "numbers.json").read_text())
    checkpoints = {r["n"] for r in shots}
    press = [float(x) for x in re.findall(r"([\d.]+) key ret\n", log)][:300]
    commit, end = (
        [int(x) for x in re.findall(r"\[WebKit (\d+) ms\] " + k + " 10.0.2.2 win=0 app=-1", serial)]
        for k in ("commit", "finished")
    )
    require(len(press) == len(commit) == len(end) == 300, "missing or extra navigation")
    require(all(a <= b for a, b in zip(commit, end)), "bad pairing")
    spans = [round(1000 * (b - a)) for a, b in zip(press, press[1:])]
    clean = [v for n, v in enumerate(spans, 1) if n not in checkpoints and n > 1]
    require(len(clean) == 289, "wrong checkpoint count")
    return dict(
        input=json.loads((root / "test.json").read_text())["input"],
        press_1_to_300_ms=round(1000 * (press[-1] - press[0])),
        enter_gap_ms=dict(
            first20=stats(spans[:20]),
            last20=stats(spans[-20:]),
            without_samples=stats(clean),
            first20_clean=stats(clean[:20]),
        ),
        commit_to_finish_guest_ms=stats([b - a for a, b in zip(commit, end)]),
        clean_s5=serial.count("S5 request, forced=0"),
        samples=shots,
        metadata=json.loads((root / "audit.json").read_text()),
    )


if __name__ == "__main__":
    folders = list(map(Path, sys.argv[1:]))
    print(json.dumps({x.name: load(x) for x in folders}, indent=2))
