#!/usr/bin/env python3
"""Offline attribution of independent-window resize events; no monitoring or host setup.

Use a completed isolated scan_meter experiment and its own VBoxUI.log. Report
only sizes, line numbers, intervals and hashes. The VBoxUI origin need NOT
match CLOCK_MONOTONIC. Never infer a paint latency from clock subtraction.

python3 tests/resize_events.py /path/to/run 54 63 84 85
"""

import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import sys


HINT = re.compile(
    r"UIMachineView::sltPerformGuestResize: Sending guest size-hint to screen 0 as (\d+x\d+)$"
)
FALLBACK = re.compile(
    r"UIFrameBufferPrivate::performResize: Size=(\d+x\d+), Using fallback buffer since no source bitmap is provided$"
)


def need(cond, why):
    if not cond:
        raise ValueError(why)


def ticks(txt):
    h, m, s, us = re.fullmatch(r"(\d+):(\d\d):(\d\d)\.(\d{6})", txt).groups()
    return ((int(h) * 60 + int(m)) * 60 + int(s)) * 1000000 + int(us)


def series(path, ids):
    raw = (path / "data/Logs/VBoxUI.log").read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    text = raw.decode(errors="replace").splitlines()
    need("VirtualBox GUI (separate)" in text[0], "wrong front end")
    # Boot and teardown may also ask for an empty fallback bitmap. Pair only the
    # final sent size in each burst before a resize. Never select by black time.
    hints = []
    pending = []
    for num, line in enumerate(text, 1):
        sent = HINT.search(line)
        choice = FALLBACK.search(line)
        if sent:
            pending.append((sent[1], num, ticks(line.split()[0])))
        if choice and pending:
            target, sent_num, sent_us = pending[-1]
            need(choice[1] == target, "unexpected resize")
            completed = ticks(line.split()[0])
            need(completed >= sent_us, "inverted log time")
            hints.append((*pending[-1], num, completed, ",".join(t[0] for t in pending)))
            pending = []
    need(
        not pending and len(hints) == len(ids) and len(set(ids)) == len(ids),
        "need all resize ids in chronological order",
    )
    prior_fb = prior_black = None
    results = []
    for tag, (sz, sent_num, sent_us, number, fb_us, burst) in zip(ids, hints):
        w = (path / f"wave-{tag}.json").read_bytes()
        item = json.loads(w)
        need(sz == "%dx%d" % tuple(item["end"]), "size mismatch")
        fields = item["fields"]
        black = [m[fields.index("t")] for m in item["marks"] if not m[fields.index("nonzero")]]
        t0 = item["monotonic"]
        first = t0 + min(black) if black else None
        gui_ms = x_ms = diff = "-"
        if prior_fb is not None:
            gui_ms = (fb_us - prior_fb) / 1000
            need(gui_ms > 0, "nonmonotonic event log")
            if first is not None and prior_black is not None:
                x_ms = round((first - prior_black) * 1000, 3)
                need(x_ms > 0, "nonmonotonic observations")
                diff = round(x_ms - gui_ms, 3)
        results.append(
            [
                tag,
                sz,
                sent_num,
                number,
                sent_us,
                fb_us,
                (fb_us - sent_us) / 1000,
                len(black),
                gui_ms,
                x_ms,
                diff,
                burst,
                digest,
                hashlib.sha256(w).hexdigest(),
            ]
        )
        prior_fb, prior_black = fb_us, first
    return results


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run", type=Path)
    p.add_argument("id", type=int, nargs="+")
    args = p.parse_args()
    rows = series(args.run, args.id)
    t = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    t.writerow(
        (
            "id target hint_line fallback_line gui_hint_us gui_fallback_us hint_to_fallback_ms black_n interval_fallback_ms interval_first_black_ms interval_difference_ms sent_sizes ui_log_SHA256 gui_trace_SHA256"
        ).split()
    )
    t.writerows(rows)


if __name__ == "__main__":
    main()
