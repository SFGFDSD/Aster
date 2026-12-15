#!/usr/bin/env python3
"""Read an isolated, completed GUI timing lab. Never attach to a VM.

Look for the ordering of resize selection, entry into the Qt paint handler,
receipt of new image bytes and independently sampled black pixels. The paint
handler logs BEFORE it takes a lock. Neither it nor a log timestamp proves
that a particular buffer reached the display. Output relative intervals only.
Use the same capture setup and thresholds as scan_meter.py.

The optional timeline emits all fully covering event rectangles and samples
ending 0–160 ms from the fallback log, including the case with no alarm. It is
an excerpt, not a pass criterion. Either mode tests the *entire* capture.
"""

import argparse
import csv
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import NamedTuple
from scan_meter import analyze, check
from resize_events import FALLBACK, HINT, ticks

STAMP = re.compile(r"^\s*(\d{6,21})\s+(\d+:\d\d:\d\d\.\d{6})\s+")
SCREEN = re.compile(
    r"UIFrameBufferPrivate::(handlePaintEvent|NotifyUpdateImage): Origin=(-?\d+)x(-?\d+), Size=(\d+)x(\d+)(.*)$"
)


class Mark(NamedTuple):
    line: int
    ns: int
    stamp: int
    kind: str
    box: tuple


def calibration(d):
    # Independent library callers in this same test namespace, before launching
    # and after closing the front end. Necessary, not sufficient, for comparing
    # the raw IPRT nano prefix with the host observation clock.
    groups = []
    for phase in ["start", "end"]:
        a, b, rc = json.loads((d / f"{phase}-wall.json").read_bytes())
        check(rc == 0 and b > a, "bracket probe failed")
        values = []
        for line in (d / f"{phase}-brackets.txt").read_text().splitlines():
            start, reported, stop = map(int, line.split())
            check(a <= start <= reported <= stop <= b, "different observed clock bases")
            values.append(stop - start)
        check(len(values) == 128, "bracket count")
        groups.append((a, b, min(values), max(values)))
    launch, finish = json.loads((d / "gui-range.json").read_bytes())
    check(groups[0][1] <= launch < finish <= groups[1][0], "wrong process bracket")
    return launch, finish, max(g[3] for g in groups)


def marks(path):
    lines = path.read_text(errors="replace").splitlines()
    check(
        "VirtualBox GUI (separate)" in lines[0] and "7.2.22" in lines[0],
        "unexpected runtime",
    )
    check(
        not any("log group has been muted" in line.lower() for line in lines),
        "muted diagnostics",
    )
    events = []
    for j, line in enumerate(lines, 1):
        fb = FALLBACK.search(line)
        h = HINT.search(line)
        v = SCREEN.search(line)
        if not any([h, fb, v]):
            continue
        m = STAMP.match(line)
        check(m, f"missing absolute and program ticks at line {j}")
        ns = int(m[1])
        rel = ticks(m[2])
        if fb or h:
            w, y = map(int, (fb or h)[1].split("x"))
            kind = "fallback" if fb else "hint"
            box = (0, 0, w, y)
        else:
            if v[1] == "NotifyUpdateImage":
                if not v[6].endswith("Sending to async-handler"):
                    continue
                kind = "image"
            else:
                kind = "paint"
            box = tuple(map(int, v.group(2, 3, 4, 5)))
        events.append(Mark(j, ns, rel, kind, box))
    return events


def index(events):
    results = []
    sent = []
    for item in events:
        if item.kind == "hint":
            sent.append(item)
        if item.kind == "fallback" and sent:
            check(
                item.box == sent[-1].box and sent[-1].ns <= item.ns,
                "size or order mismatch",
            )
            results.append((sent[-1], item))
            sent = []
    check(not sent, "hint without a completed resize")
    return results


def covers(box, region):
    x, y, w, h = box
    left, t, r, b = region
    return x <= left and y <= t and x + w >= r and y + h >= b


def touches(box, region):
    x, y, w, h = box
    left, t, r, b = region
    return x < r and y < b and x + w > left and y + h > t


def ms(a):
    return round(a / 1.0e6, 4)


# All transitions get the same excerpt, independently of the alarm times.
END_NS = 160_000_000
COLUMNS = "id kind ordinal begin_ms end_ms mean sd line_step alarm rect_xywh".split()


def timeline(tag, fb, events, region, capture, base):
    times = []
    for event in [fb, *events]:
        if event.ns - fb.ns > END_NS:
            break
        if covers(event.box, region):
            stamp = event.ns - fb.ns
            times.append(
                [
                    tag,
                    event.kind,
                    event.line,
                    stamp,
                    stamp,
                    "-",
                    "-",
                    "-",
                    "-",
                    ",".join(map(str, event.box)),
                ]
            )
    for k, entries in capture.items():
        for n, sample in enumerate(entries, 1):
            begin, end = [
                base + round(sample[field] * 1.0e9) - fb.ns for field in ("t0", "t1")
            ]
            if 0 <= end <= END_NS:
                times.append(
                    [
                        tag,
                        k,
                        n,
                        begin,
                        end,
                        *(round(sample[key], 4) for key in ("mean", "sd", "dy")),
                        int(sample["alarm"]),
                        "-",
                    ]
                )
    for row in sorted(times, key=lambda row: (row[4], row[3])):
        row[3:5] = [ms(t) for t in row[3:5]]
        yield row


def report(d, ids, *, excerpts=None):
    finish = json.loads((d / "finish.json").read_bytes())
    check(finish["s5"] and finish["fresh"] and not finish["gui"], "unfinished session")
    check(finish["initial"] == finish["clean"], "wrong initial disk")
    launch, terminated, pad = calibration(d)
    log = d / "data/Logs/VBoxUI.log"
    events = marks(log)
    pair = index(events)
    check(
        len(ids) == len(pair) == len(set(ids)) and len(ids) > 0,
        "need all resize ids in order",
    )
    check(
        all(launch <= e.ns <= terminated for e in events),
        "log origin outside the invocation",
    )
    check(
        all(a.ns <= b.ns for a, b in zip(events, events[1:])), "non-monotonic event log"
    )
    phase = [e.ns - 1000 * e.stamp for e in events]
    drift = max(phase) - min(phase)
    check(drift < 2_000_000, "prefix time drift > 2ms; do not join clocks")
    rows = []
    for tag, (hint, fb) in zip(ids, pair, strict=True):
        a = analyze(d, tag, include_readings=excerpts is not None)
        w = json.loads((d / f"wave-{tag}.json").read_bytes())
        check(
            w["fields"] == ["start", "t", "mean", "sd", "nonzero", "dyG", "digest"],
            "unsupported X sample layout",
        )
        check(w["offset"] == [96, 143], "unexpected window placement")
        box = w["box"]
        base = round(w["monotonic"] * 1.0e9)
        mode = w["end"]
        check(tuple(mode) == fb.box[2:], "mode mismatch")

        def at(t):
            return base + round(t * 1.0e9)

        check(
            at(w["marks"][0][0]) < hint.ns <= fb.ns < at(w["marks"][-1][1]),
            "logger mismatch",
        )
        limit = at(w["marks"][-1][1])
        z = [t for t in events if fb.line < t.line and t.ns <= limit]
        check(
            not any(t.kind in ("hint", "fallback") for t in z),
            "overlapping transitions",
        )
        if excerpts is not None:
            check(limit >= fb.ns + END_NS, "short trace")
            excerpts.extend(timeline(tag, fb, z, box, a["readings"], base))
        updates = [e for e in z if e.kind == "image" and touches(e.box, box)]
        paints = [e for e in z if e.kind == "paint" and covers(e.box, box)]
        check(updates and paints, "missing events")
        first = updates[0]
        image = next((t for t in updates if covers(t.box, box)), None)
        check(image, "no full-area image update in the trace")
        rep = next((t for t in paints if t.line > image.line), None)
        check(rep, "no full-area paint entry following the update")
        black = [
            (at(m[0]), at(m[1])) for m in w["marks"] if m[4] == 0 and m[2] == m[3] == 0
        ]
        check(len(black) == a["viewport"]["all_zero"], "black sample count")

        def delta(stamp):
            return ms(stamp - fb.ns)

        def rel(ev):
            return [ev.line, delta(ev.ns)]

        mid = [(x, y) for x, y in black if paints[0].ns <= x and y <= first.ns]
        # Count complete X reads, not just a coincidence between two
        # instantaneous timestamps. No selected event implies a present.
        after_copy = sum(image.ns <= begin and end <= rep.ns for begin, end in black)
        between_paints = sum(
            paints[0].ns <= begin and end <= rep.ns for begin, end in black
        )
        interior = sum(h["interior_source_count"] for h in a["viewport_episodes"])
        slip = max(
            abs((v.ns - fb.ns) - (v.stamp - fb.stamp) * 1000)
            for v in [paints[0], first, image, rep]
        )
        check(slip <= drift, "timer error")
        rows.append(
            [
                tag,
                "%dx%d" % tuple(mode),
                hint.line,
                fb.line,
                *rel(paints[0]),
                *rel(first),
                *rel(image),
                *rel(rep),
                len(black),
                delta(black[0][0]) if black else "-",
                delta(black[-1][1]) if black else "-",
                len(mid),
                after_copy,
                between_paints,
                interior,
                a["viewport"]["max_gap_ms"],
                a["source"]["max_gap_ms"],
                a["viewport"]["n"],
                a["source"]["n"],
                a["source"]["alarms"],
                a["missing_source"],
                a["final_pixel_agreement"],
                int(a["passed"]),
                pad,
                drift,
                slip,
                hashlib.sha256(log.read_bytes()).hexdigest(),
                hashlib.sha256((d / f"wave-{tag}.json").read_bytes()).hexdigest(),
                hashlib.sha256((d / f"data/during-{tag}.tsv").read_bytes()).hexdigest(),
            ]
        )
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument(
        "--timeline",
        action="store_true",
        help="complete-region events plus source and window observations in the first 160 ms",
    )
    p.add_argument("session", type=Path)
    p.add_argument("id", nargs="+", type=int)
    args = p.parse_args()
    columns = "id target hint_line fallback_line paint_line paint_ms touching_line touching_ms covering_line covering_ms next_paint_line next_paint_ms black_n first_black_begin_ms last_black_end_ms paint_to_copy_n copy_to_repaint_n paint_to_repaint_n interior_sources x_gap_max_ms src_gap_max_ms viewport_n source_n source_alarm source_unavailable stable_rgb_agreement sampled_pass bracket_max_ns all_prefix_span_ns event_prefix_gap_ns gui_sha256 host_sha256 source_sha256".split()
    spans = [] if args.timeline else None
    rows = report(args.session, args.id, excerpts=spans)
    check(all(len(t) == len(columns) for t in rows), "column count")
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    if args.timeline:
        check(
            spans and all(len(t) == len(COLUMNS) for t in spans),
            "empty or malformed excerpt",
        )
        writer.writerow(COLUMNS)
        writer.writerows(spans)
    else:
        writer.writerow(columns)
        writer.writerows(rows)
    return 0 if all(t[columns.index("sampled_pass")] for t in rows) else 1


if __name__ == "__main__":
    raise SystemExit(main())
