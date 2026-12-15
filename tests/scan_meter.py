#!/usr/bin/env python3
"""Correlate X viewport samples and the VBox lab's optional local source meter.

Only for the standard 1280×800 ↔ 1537×873 Inlet fixture. Never changes a VM.
The two paths are independently observed, never assumed simultaneous. Report
matching sample intervals in one CLOCK_MONOTONIC domain. A black or striped
viewport is a failure even when the source and the final PNG are correct.
"""

import argparse
import csv
import json
import math
import statistics
from pathlib import Path


def check(condition, message):
    if not condition:
        raise ValueError(message)


def subspans(rows):
    # 'duration' is not known. Retain bracketing normal observations, too.
    spans = []
    for i, r in enumerate(rows):
        if r["alarm"]:
            if not spans or spans[-1][1] + 1 != i:
                spans.append([i, i])
            spans[-1][1] = i
    return spans


def point(a, b, mean, sd, dy):
    check(
        a <= b and all(map(math.isfinite, (a, b, mean, sd, dy))), "invalid observation"
    )
    return dict(
        t0=a, t1=b, mean=mean, sd=sd, dy=dy, alarm=mean <= 6 or sd <= 3 or dy >= 5
    )


def describe(rows):
    gaps = [(r["t1"] - prev["t1"]) * 1000 for prev, r in zip(rows, rows[1:])]
    check(len(rows) > 250 and min(gaps) >= 0, "missing samples or clock stepped")
    return dict(
        n=len(rows),
        median_gap_ms=round(statistics.median(gaps), 3),
        max_gap_ms=round(max(gaps), 3),
        min_mean=round(min(r["mean"] for r in rows), 4),
        min_sd=round(min(r["sd"] for r in rows), 4),
        max_step=round(max(r["dy"] for r in rows), 4),
        alarms=sum(r["alarm"] for r in rows),
        all_zero=sum(r["sd"] == r["mean"] == 0 for r in rows),
    )


def analyze(d, number, *, include_readings=False):
    raw = json.loads((d / f"wave-{number}.json").read_text())
    check(
        raw["box"] == [152, 138, 992, 598] and not raw["errors"],
        "capture error or wrong viewport",
    )
    initial = tuple(raw["start"])
    target = tuple(raw["end"])
    expected = [initial, target]
    check(set(expected) == {(1280, 800), (1537, 873)}, "wrong fixture")
    t = raw["monotonic"]
    view = [point(a, b, m, s, j) for a, b, m, s, _, j, _ in raw["marks"]]
    device = []
    modes = []
    missing = 0
    with (d / "data" / f"during-{number:02d}.tsv").open() as f:
        for r in csv.DictReader(f, delimiter="\t"):
            n = int(r["n"])
            w = int(r["w"])
            h = int(r["h"])
            if n == 0:
                missing += 1
                continue
            check(
                n == 32340 and int(r["stride"]) == 4 * w,
                "non-packed or wrong sampling grid",
            )
            if not modes or (w, h) != modes[-1]:
                modes.append((w, h))
            mu = int(r["sum"]) / n
            sd = math.sqrt(max(0, int(r["sumsq"]) / n - mu * mu))
            device.append(
                point(
                    int(r["start_us"]) * 1e-6 - t,
                    int(r["end_us"]) * 1e-6 - t,
                    mu,
                    sd,
                    int(r["step"]) / (459 * 50),
                )
            )
    check(
        device
        and device[0]["t1"] <= view[0]["t0"]
        and device[-1]["t0"] >= view[-1]["t1"],
        "unrelated clocks/time windows",
    )
    check(
        list(raw["seen"]) == ["hint", "stage", "ready", "scan", "desk"],
        "incomplete mode switch",
    )
    bands = []
    for lo, hi in subspans(view):
        # Only observations after completion of first anomalous sample, before start
        # of last. Does not prove visibility for every instant between samples.
        left = view[lo]["t1"]
        right = view[hi]["t0"]
        within = [r for r in device if r["t0"] >= left and r["t1"] <= right]
        bands.append(
            dict(
                start_s=left,
                end_s=view[hi]["t1"],
                n=hi - lo + 1,
                prior_end_s=view[lo - 1]["t1"] if lo else None,
                next_end_s=view[hi + 1]["t1"] if hi + 1 < len(view) else None,
                interior_source_count=len(within),
                interior_source_alarms=sum(r["alarm"] for r in within),
            )
        )
    png = raw["refs"]
    stable = json.loads((d / f"offset-{number:02d}.json").read_text())
    check(
        {"prepare", "scan", "desk"} <= {r["kind"] for r in png},
        "incomplete checkpoints",
    )
    check(tuple(png[-1]["size"]) == target, "final PNG has the wrong size")
    vs = describe(view)
    ss = describe(device)
    unavailable = any(r["mean"] <= 6 or r["sd"] <= 3 or r["line"] >= 5 for r in png)
    ok = (
        not (
            missing or vs["alarms"] or ss["alarms"] or unavailable or modes != expected
        )
        and stable["agreement"] >= 0.999
    )
    result = dict(
        id=number,
        observed_sizes=modes,
        expected_sizes=expected,
        viewport=vs,
        source=ss,
        missing_source=missing,
        viewport_episodes=bands,
        png_checkpoints=len(png),
        png_alarm=unavailable,
        final_pixel_agreement=stable["agreement"],
        events_s=raw["seen"],
        passed=ok,
    )
    if include_readings:
        # Only an opt-in offline caller needs the intervals. Keep the default
        # CLI's machine-readable summary compatible with existing runs.
        result["readings"] = {"window": view, "source": device}
    return result


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("session", type=Path)
    p.add_argument("ids", nargs="+", type=int)
    args = p.parse_args()
    results = [analyze(args.session, n) for n in args.ids]
    print(json.dumps(results, indent=2))
    return 0 if all(r["passed"] for r in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
