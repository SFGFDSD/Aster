#!/usr/bin/env python3
"""Passive fixed-window TestTube sampling in tube_guest.py; optional offline frame alignment.

After the first signal of play, inject no playback input at all. Seek-test and
window runs are separate; no widening to a more favourable time range. Neither
the page signal nor the decoder's counters alone mean an image was displayed.
Usage after closing the guest: tube_window.py TRUSTED_LOCAL_SITE RUN_DIR
"""

from pathlib import Path
import hashlib
import json
import statistics
import sys
import time

import numpy as np
from PIL import Image
from driver import require
from tube_frames import measure, signature

FIXTURES = {("lofi", "avc", "360"): (60, "avc-360.mp4", 24), ("alps", "mp4", "480"): (20, "mobile.mp4", 25)}


def observe(u, t0, choice):
    duration = FIXTURES[choice][0]
    start = time.monotonic()
    trace = []
    for n in range(duration + 1):
        time.sleep(max(0, start + n - time.monotonic()))
        stem = "watch-%02d" % n
        begin = time.monotonic()
        u.shot(stem)
        trace.append([stem, round(begin - t0, 5), round(time.monotonic() - t0, 5)])
    return trace


def stamp(folder, meta, trace, rows):
    """Measure real captured pixels. No source comparison during the guest run."""
    slug = meta["clip"]
    span = FIXTURES[(slug, meta["mode"], meta["quality"])][0]
    require(len(trace) == span + 1, "partial window")
    obs = [r for r in rows if r[2] == slug and trace[0][1] <= r[-1] <= trace[-1][2]]
    require(all(r[13] == [16, 68, 734, 413] for r in obs), "check player geometry")
    records = []
    last = None
    for name, begin, end in trace:
        with Image.open(folder / (name + ".png")) as image:
            require(image.size == (1280, 800), "wrong desktop geometry")
            # Use exactly tube_frames' mask, not the clock, scrubber or whole web page.
            pixels = signature(image.crop((109, 197, 843, 610)))
        digest = hashlib.sha256(pixels.astype(np.uint8).tobytes()).hexdigest()
        prior = None if last is None else round(float(np.abs(pixels - last).mean()), 6)
        records.append(dict(name=name, begin=begin, end=end, rgb=digest, change=prior))
        last = pixels
    with (folder / "window.json").open("x") as f:
        json.dump(records, f, indent=2)
    identical = 0
    head = 0
    for idx, row in enumerate(records):
        if row["rgb"] != records[head]["rgb"]:
            head = idx
        identical = max(identical, row["begin"] - records[head]["end"])
    changes = [r["change"] for r in records[1:]]
    times = [round(b[1] - a[1], 5) for a, b in zip(trace, trace[1:])]
    meta["window"] = dict(
        target_s=span,
        total_s=round(trace[-1][2] - trace[0][1], 5),
        images=len(trace),
        unique_masks=len({r["rgb"] for r in records}),
        exact_repeats=changes.count(0),
        median_interval_s=statistics.median(times),
        max_interval_s=max(times),
        longest_equal_samples_span_s=round(identical, 4),
        changes_gt_one=sum(d > 1 for d in changes),
        fixture_reports=len(obs),
        reports_other=sum(r[2] != slug and trace[0][1] <= r[-1] <= trace[-1][2] for r in rows),
        last_time=max((r[3] for r in obs), default=None),
        max_frames=max((r[9] for r in obs), default=None),
        max_drops=max((r[10] for r in obs), default=None),
        ended=any(r[0] == "ended" for r in obs),
        errors=sum(r[11] != 0 for r in obs),
    )
    print("OBSERVATION ONLY; not a playback pass", meta, flush=True)
    with (folder / "result.json").open("x") as f:
        json.dump(meta, f, indent=2)


def align(root, folder):
    meta = json.loads((folder / "result.json").read_text())
    clip = meta["clip"]
    duration, file, fps = FIXTURES[(clip, meta["mode"], meta["quality"])]
    seq = json.loads((folder / "window.json").read_text())
    require(len(seq) == duration + 1, "missing sequence")
    seen = {}
    for r in seq:
        seen.setdefault(r["rgb"], r["name"])
    best = measure(root, folder, meta["player_area"], clip, file, fps, list(seen.values()))
    mapping = best["comparisons"]
    require(set(mapping) == set(seen.values()), "missing frame or reference")
    # Don't promote a nearest frame to a PTS estimate. Add the time of each observed capture.
    projected = []
    for r in seq:
        name = seen[r["rgb"]]
        candidate = dict(mapping[name])
        candidate.pop("previous_capture_mae")
        projected.append(dict(**r, **candidate))
    best["comparisons"] = projected
    with (folder / "matches.json").open("x") as f:
        json.dump(best, f, indent=1)
    print(
        best["source"],
        len(seq),
        "screens; different masks",
        len(seen),
        "nearest frame indices",
        len({x["best_frame"] for x in projected}),
        "better than poster",
        sum(x["best_mae"] < x["poster_mae"] for x in projected),
    )


if __name__ == "__main__":
    align(*map(Path, sys.argv[1:]))
