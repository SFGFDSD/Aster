#!/usr/bin/env python3
"""Recalculate selected reported results offline, including the stop conditions.
No browser or drive is needed. A coherent report is NOT a passing machine.
"""

import csv
import hashlib
import re
from collections import Counter, defaultdict
from decimal import Decimal as D
from pathlib import Path
from statistics import median

DOC = Path(__file__).resolve().parents[1] / "docs"


def need(value, msg):
    if not value:
        raise ValueError(msg)


def read(name):
    with (DOC / (name + ".tsv")).open(encoding="utf8", newline="") as stream:
        file = csv.DictReader(stream, delimiter="\t")
        values = list(file)
        need(
            values and len(set(file.fieldnames)) == len(file.fieldnames),
            name + ": header",
        )
        for row in values:
            need(None not in row and None not in row.values(), name + ": shape")
            for key, value in row.items():
                if key.lower().endswith("sha256"):
                    need(re.fullmatch("[a-f0-9]{64}", value), name + ": digest")
    return values


def group(data, field):
    result = defaultdict(list)
    for row in data:
        result[row[field]].append(row)
    return dict(result)


def select(data, key):
    out = {r[key]: r for r in data}
    need(len(out) == len(data), "duplicates in " + key)
    return out


def stats(rows, key):
    t = sorted(D(r[key]) for r in rows)
    return (len(t), median(t), t[(95 * len(t) - 1) // 100], t[-1])


def check_events():
    # These are two different runs. Never align one run's front-end timing
    # against the other run's window capture, even for matching leg numbers.
    paint = select(read("PAINT"), "id")
    groups = group(read("EXPOSURE"), "id")
    need(list(groups) == list(paint) == ["54", "63", "84", "85"], "timed resize ids")
    need(len({r["gui_sha256"] for r in paint.values()}) == 1, "not the same log")
    within_black_reads = []
    for tag, events in groups.items():
        r = paint[tag]
        need(
            D(r["all_prefix_span_ns"]) < 2_000_000
            and 0 <= int(r["event_prefix_gap_ns"]) <= int(r["all_prefix_span_ns"])
            and 0 < int(r["bracket_max_ns"]) <= 647,
            "clock evidence",
        )
        labels = group(events, "kind")
        need(
            set(labels) == {"image", "paint", "fallback", "window", "source"},
            "exposure rows",
        )
        times = [D(i["end_ms"]) for i in events]
        need(
            times == sorted(times) and times[0] == 0 and times[-1] <= 160,
            "wrong time range",
        )
        for k in ("window", "source"):
            samples = labels[k]
            indices = [int(item["ordinal"]) for item in samples]
            need(
                indices == list(range(indices[0], indices[-1] + 1)),
                "missing reading in excerpt",
            )
            for item in samples:
                alarm = (
                    D(item["mean"]) <= 6
                    or D(item["sd"]) <= 3
                    or D(item["line_step"]) >= 5
                )
                need(
                    D(item["begin_ms"]) <= D(item["end_ms"])
                    and alarm == bool(int(item["alarm"])),
                    "thresholds",
                )
                if alarm:
                    need(
                        k == "window" and D(item["mean"]) == D(item["sd"]) == 0,
                        "unexpected alarm",
                    )
        fb = labels["fallback"]
        need(
            len(fb) == 1
            and fb[0]["ordinal"] == r["fallback_line"]
            and fb[0]["rect_xywh"] == "0,0," + r["target"].replace("x", ","),
            "wrong fallback",
        )
        first = labels["paint"][0]
        image = labels["image"][0]
        # The second entry can also come before the first image. Match by
        # line number rather than taking the second paint unconditionally.
        after = next(
            t for t in labels["paint"] if int(t["ordinal"]) > int(image["ordinal"])
        )
        for role, m in (
            ("paint", first),
            ("touching", image),
            ("covering", image),
            ("next_paint", after),
        ):
            need(
                r[role + "_line"] == m["ordinal"]
                and r[role + "_ms"] == m["begin_ms"] == m["end_ms"],
                "event matching",
            )
        samples = [
            (D(k["begin_ms"]), D(k["end_ms"]))
            for k in labels["window"]
            if k["alarm"] == "1"
        ]
        need(
            len(samples) == int(r["black_n"])
            and int(r["sampled_pass"]) == int(not samples),
            "all black samples must remain visible",
        )
        need(
            int(r["source_alarm"]) == int(r["source_unavailable"]) == 0
            and D(r["stable_rgb_agreement"]) == 1,
            "source/steady readout",
        )
        if samples:
            need(
                samples[0][0] == D(r["first_black_begin_ms"])
                and samples[-1][1] == D(r["last_black_end_ms"]),
                "black span",
            )
            interior = sum(
                samples[0][1] <= D(t["begin_ms"]) <= D(t["end_ms"]) <= samples[-1][0]
                for t in labels["source"]
            )
            need(interior == int(r["interior_sources"]), "complete interior intervals")
            within_black_reads.extend(
                sum(
                    a <= D(t["begin_ms"]) <= D(t["end_ms"]) <= b
                    for t in labels["source"]
                )
                for a, b in samples
            )
        for column, left, right in (
            ("paint_to_copy_n", first, image),
            ("copy_to_repaint_n", image, after),
            ("paint_to_repaint_n", first, after),
        ):
            n = sum(
                D(left["end_ms"]) <= a <= b <= D(right["end_ms"]) for a, b in samples
            )
            need(n == int(r[column]), "wrong blackout classification")

    need(within_black_reads == [2, 0, 0, 1, 2], "overlapping observations")

    def total(col):
        return sum(int(r[col]) for r in paint.values())

    values = [
        total(k)
        for k in (
            "viewport_n",
            "source_n",
            "black_n",
            "paint_to_copy_n",
            "copy_to_repaint_n",
            "paint_to_repaint_n",
            "interior_sources",
        )
    ]
    need(
        values == [7058, 22635, 5, 2, 2, 4, 6] and total("sampled_pass") == 1,
        "wavelog totals",
    )
    print(
        "wavelog: black readings",
        values[2],
        "of",
        values[0],
        "; before/after image and straddling:",
        values[3],
        values[4],
        values[2] - values[5],
    )


def check_cost():
    tasks = group([r for r in read("COST") if r["role"] == "web"], "run")
    for key, first, last, faults in [
        ("pace3", "203.13", "740.99", 103726),
        ("pace4", "122.07", "103.26", 13897),
    ]:
        rows = select(tasks[key], "visits")

        def cpu(span):
            value = rows[span]
            return round(D(value["cpu_us"]) / 1000 / D(value["completions"]), 2)

        need(
            cpu("2-21") == D(first)
            and cpu("81-100") == D(last)
            and int(rows["2-100"]["page_faults"]) == faults,
            "diagnostic counters",
        )
        print(
            key, "web CPU, first/last segment ms per in-window completion:", first, last
        )


def check_retest(machines):
    # Compare the exact raw RGB regions listed in the manifest, not file hashes
    # of different complete images. A stable clock is not required across runs.
    trials = group(read("WINDOWS"), "after")
    text = "dark100 dark110 dark120 light100 light110 light120 large han range cut undo reused"
    note = "work/origin work/idle-1 work/idle-2 work/idle-3 cold/cold-note"
    expected = {
        "keys-rim1": ("keys-pier2", note, "305,106,975,649"),
        "back-rim1": ("back-pier2", note, "305,106,975,649"),
        "desk-rim1": ("fullink3", text, "0,0,1280,728"),
        "finalink": ("fullink3", text, "0,0,1280,728"),
        "duo5": ("duo4", "filled night before-reload desktop on", "125,216,1154,603"),
    }
    need(trials.keys() == expected.keys(), "window comparisons")
    for after, (before, keys, default_box) in expected.items():
        sequence = trials[after]
        need([v["frame"] for v in sequence] == keys.split(), "retest frame order")
        for item in sequence:
            area = "398,111,1067,650" if item["frame"] == "on" else default_box
            need(
                item["before"] == before
                and item["same"] == "1"
                and item["before_sha256"] == item["after_sha256"]
                and item["box_rgb"] == area
                and all(
                    re.fullmatch("[0-9a-f]{64}", item[k])
                    for k in ("before_png", "after_png")
                ),
                "retest RGB",
            )
    print(
        "Equal RGB region digests:",
        sum(map(len, trials.values())),
        "pairs, including",
        len(trials["finalink"]),
        "text and",
        len(trials["duo5"]),
        "web retests",
    )
    actual = {k: v for k, v in machines.items() if v["build"] == "dial1"}
    roots = {"midnight1": 1, "wavelog": 1, "finalink": 23, "duo5": 39, "duo5cold": 59}
    need(actual.keys() == roots.keys(), "merged input set")
    for key, machine in actual.items():
        need(
            machine["clean_input"] == str(int(key != "duo5cold"))
            and machine["engine"] == ("IEM" if key == "wavelog" else "TCG")
            and int(machine["S5_generation"]) == roots[key],
            "merged build",
        )


def check_inputs(machines):
    # Check each named handoff, not the order in which directories were scanned.
    links = [
        ("long-buoy1", "long-buoy1/restart"),
        ("history1", "history1/restart"),
        ("history2", "history2/restart"),
        ("longread1/run", "longread1/cold"),
        ("proofclip", "proofcold"),
        ("combos-ink1/0", "combos-ink1/1"),
        ("ordinary-shore2/0", "ordinary-shore2/1"),
        ("profile_matrix-pier2/0", "profile_matrix-pier2/1"),
        ("reflow-ink1/live", "reflow-ink1/cold"),
        ("inside-shore2/live", "inside-shore2/cold"),
    ]
    links.extend((p, p + "cold") for p in ("read1", "duo1", "duo2", "duo4", "duo5"))
    links.append(("letters-shore2/work", "letters-shore2/cold"))
    for test in ("keys", "back", "probe"):
        for build in ("pier2", "rim1"):
            session = test + "-" + build
            links.append((session + "/work", session + "/cold"))
    # These three are synthetic preloaded fixtures, not prior shutdowns.
    seeded = {"field_focus-ink1/live", "inside-shore2/live", "reflow-ink1/live"}
    other = {k for k, v in machines.items() if v["clean_input"] == "0"}
    need(other == seeded | {y for x, y in links} and len(other) == 25, "derived inputs")
    for before, after in links:
        x, y = machines[before], machines[after]
        need(
            x["output_sha256"] == y["input_sha256"]
            and x["build"] == y["build"]
            and x["engine"] == y["engine"],
            after + ": disk chain",
        )
    print(
        "Verified shutdown handoffs:", len(links), "; preloaded fixtures:", len(seeded)
    )


def check_web(site):
    # Exact shared export for the two runs, plus selected behavioural checks.
    need(
        hashlib.sha256((DOC / "WEB.tsv").read_bytes()).hexdigest()
        == "fe40cf40e9afb45af2bfd00e1c26d39b25fae6845daaaa1fba03c2fd789e3c0c",
        "paired web export",
    )
    visits = group(site, "boot")
    hot, cold = [select(visits[k], "checkpoint") for k in ("first", "cold")]

    def state(row):
        return tuple(row[k] for k in ("port", "paths", "marker", "ad", "fontsize"))

    def requests(row):
        return int(row["paths"]), int(row["GETs"])

    def style(row):
        return row["marker"], row["fontsize"], row["ad"]

    need(
        [requests(hot[k]) for k in ("filled", "desktop", "paused-ad")]
        == [(9, 9), (4, 6), (9, 13)],
        "path and request totals",
    )
    need(
        len(
            {
                hot[k]["ticket"]
                for k in ("filled", "light", "night", "mutate", "before-reload")
            }
        )
        == 1
        and hot["before-reload"]["typed"] == "1"
        and hot["desktop"]["form"] == "0",
        "form before reload",
    )
    need(
        [hot[k]["video"] for k in ("desktop", "video", "restored")]
        == ["contain", "scale-down", "contain"],
        "video mode",
    )
    first = ("8765", "4", "1", "none", "18px")
    second = ("8766", "9", "0", "block", "18px")
    need(
        [state(hot[k]) for k in ("return-origin", "link-to-a", "link-to-b")]
        == [second, first, second]
        and state(cold["initial"]) == first
        and state(cold["exception"]) == second,
        "site and cold preferences",
    )
    need(
        [cold[k]["marker"] for k in ("private", "paused-private", "new-private")]
        == ["1", "0", "1"],
        "private reset",
    )
    need(
        all(
            style(cold[k]) == ("0", "16px", "block")
            and cold[k]["UA_header"] == "default"
            for k in ("app", "reopened-app")
        )
        and cold["after-app"]["UA_header"] == "custom",
        "application isolation",
    )
    need(
        [
            style(cold["bundle-" + k])
            for k in ("off", "removed", "reinstalled", "enabled")
        ]
        == [("1", "16px", "none")] * 3 + [("1", "18px", "none")],
        "reversible style",
    )


def check_p95(keys, more):
    # Nearest-rank P95 within each 30-key block. Do not hide a repeat loss
    # behind the aggregate or merge the differently instrumented third pair.
    def groups(data):
        blocks = group(data, "group")
        need(
            set(blocks) == {"idle-1", "idle-2", "idle-3"}
            and all(len(z) == 30 for z in blocks.values()),
            "30-key blocks",
        )
        return [stats(blocks[key], "observed_ms")[2] for key in sorted(blocks)]

    losses = []
    for a in ("keys", "back", "probe"):
        rows = more if a == "probe" else keys
        x, y = [groups(rows[a + "-" + k]) for k in ("pier2", "rim1")]
        losses.append(
            {
                i
                for i, (old, new) in enumerate(zip(x, y, strict=True), 1)
                if new > old * D("1.10")
            }
        )
        print(a, "block 2 P95:", x[1], "->", y[1])
    need(losses[0] & losses[1] == {2} and 2 not in losses[2], "P95 recheck")


def run():
    builds = select(read("BUILDS"), "name")
    machines = select(read("MEASUREMENTS"), "experiment")
    image = builds["dial1"]
    need(
        (DOC / "IMAGE.sha256").read_text().splitlines()
        == [image["vdi_sha256"] + "  Aster.vdi", image["vbox_sha256"] + "  Aster.vbox"],
        "reference identity",
    )
    need(
        (DOC / "SYSTEM.id").read_text().strip() == image["fixed_area_sha256"],
        "fixed region",
    )
    for name, row in machines.items():
        fresh = builds[row["build"]]["vdi_sha256"] == row["input_sha256"]
        need(
            row["clean_input"] == str(int(fresh)) and row["end"] == "S5",
            name + ": mislabeled",
        )
    check_retest(machines)
    abort = read("INTERRUPTED")
    for r in abort:
        need(r["end"] == "no_S5" and r["experiment"] not in machines, r["experiment"])
    need(
        len(builds) == 15
        and len(machines) == 87
        and Counter(v["engine"] for v in machines.values()) == {"IEM": 8, "TCG": 79},
        "recorded boots",
    )
    need(
        select(abort, "experiment").keys() == {"duo3", "pace1", "passages-pier2"}
        and all(r["input_sha256"] == builds[r["build"]]["vdi_sha256"] for r in abort),
        "interrupted trials",
    )
    need(
        {v["build"] for v in machines.values()} == set(builds) - {"meter1"},
        "normally shut down builds",
    )
    check_inputs(machines)
    print(
        "Reference pairs:",
        len(builds),
        "S5 rows:",
        len(machines),
        "interrupted (not S5):",
        len(abort),
    )
    walls = defaultdict(list)
    for row in read("PROJECTION"):
        walls[row["screen"], row["fit"]].append(row)
    need(len(walls) == 8, "projection count")
    for (mode, fit), data in walls.items():
        densities = [int(v["density"]) for v in data]
        expected = [100, 110, 120]
        if (mode, fit) == ("1537x873", "0"):
            expected.insert(0, 100)
        need(
            sorted(densities) == expected
            and len({(v["visible_halfopen_rect"], v["rgb_sha256"]) for v in data}) == 1,
            mode + ": sample drift",
        )
    clocks = read("MIDNIGHT")
    need(len(clocks) == 258, "clock samples")
    for j, row in enumerate(clocks):
        need(
            int(row["sample"]) == j + 1
            and {v for k, v in row.items() if k.endswith("_state")}
            == ({"before"} if j < 147 else {"after"}),
            "mixed clocks",
        )
    print("Wallpaper groups:", len(walls), "clock samples:", len(clocks))
    site = read("WEB")
    need(Counter(r["boot"] for r in site) == {"first": 23, "cold": 15}, "site counts")
    check_web(site)
    for item in site:
        need(
            len({item[k] for k in ("base", "zh", "img", "frame", "hit")}) == 1,
            "partial fixture",
        )
        need(
            all(item[k] == "1" for k in ("keep", "look", "allow")),
            "normal request missing",
        )
        need(
            item["bridge"] == "0"
            and item["api"] == "undefined"
            and item["chrome"] == "undefined",
            "unexpected channel",
        )
    icons = group(read("ICONS"), "experiment")
    old, new = [icons["badges-" + k] for k in ("rim1", "buoy1")]
    need(len(old) == len(new) == 10, "badge count")
    for i, (a, b) in enumerate(zip(old, new, strict=True), 1):
        need(
            a["patch_sha256"] == b["patch_sha256"] and a["box_rgb"] == b["box_rgb"],
            "mismatched icon patch",
        )
        for v in [a, b]:
            need(
                int(v["pixels"]) == (0 if i == 6 else 255)
                and int(v["private"]) == int(i in (8, 9)),
                "icon or privacy flag",
            )
    expected = [15, 49, 50, 51, 75, 100, 149, 150, 151, 300]
    nav = group(read("NAVIGATION"), "trial")
    for t in ("history1", "history2", "long-buoy1"):
        need(
            [int(x["n"]) for x in nav[t]] == expected
            and all(x["VDI"] == machines[t]["input_sha256"] for x in nav[t]),
            t + ": checkpoints",
        )
    visits = read("RESPONSE")
    need(len(visits) == 992, "timed intervals")
    tests = group(visits, "experiment")
    col = "key_to_beacon_ms"
    for t, rows in tests.items():
        need(
            [int(r["n"]) for r in rows]
            == list(range(2, 301 if t == "long-buoy1" else 101)),
            t + ": gaps",
        )
        need(
            all(
                abs(D(r["key_to_get_ms"]) + D(r["get_to_beacon_ms"]) - D(r[col]))
                <= D(".01")
                for r in rows
            ),
            "beacon clock",
        )
    print(
        "Web steps:",
        len(site),
        "HTTP intervals:",
        len(visits),
        "ms: n, median, P95, maximum",
    )
    pairs = []
    for t, a, b in [("rim1", "534.475", "795.01"), ("buoy1", "217.455", "300.05")]:
        rows = tests["same-" + t] + tests["recheck-" + t]
        pairs.append(rows)
        v = stats(rows, col)
        need(v[:3] == (198, D(a), D(b)), t + ": reload summary")
        print(t, *v)
    need(
        sum(D(x[col]) > D(y[col]) for x, y in zip(*pairs, strict=True)) == 196,
        "paired visits",
    )
    print("long-buoy1", *stats(tests["long-buoy1"], col))
    pages = read("PASSAGES")
    live = [x for x in pages if x["phase"] == "live"]
    need(len(live) == 20 and pages[-1]["phase"] == "cold", "edited cycles")
    for i, step in enumerate([*live, pages[-1]]):
        need(step["verified_index"] == step["local_index"] == str(i), "stored sequence")
    need(sum(D(r["cycle_s"]) for r in live) == D("285.965"), "cycle total")
    print("cycles (s)", *stats(live, "cycle_s"))
    keys = group([r for r in read("KEYS") if r["operation"] == "key"], "experiment")
    more = group(read("POLL"), "trial")
    check_p95(keys, more)
    for name, t in [("pier2", "108.47"), ("rim1", "108.66")]:
        v = stats(keys["keys-" + name] + keys["back-" + name], "observed_ms")
        need(v[0] == 180 and v[2] == D(t), "typed P95")
        print(
            name,
            "letters (ms)",
            *v,
            "; extra observation",
            *stats(more["probe-" + name], "observed_ms"),
        )
    clips = group(read("PLAYBACK"), "trial")
    for k, n, distinct in [("track360", 61, 30), ("track480", 21, 5)]:
        need(
            len(clips[k]) == n
            and len(set(x["mask_sha256"] for x in clips[k])) == distinct,
            "sampled playback",
        )
    check_cost()
    check_events()
    legs = read("SIGNAL")
    log = select(read("FRONTEND"), "id")
    readings = group(read("READINGS"), "id")
    need(len(log) == len(legs) == 4, "resize legs")
    need(
        [
            sum(int(r[k]) for r in legs)
            for k in ("black_samples", "viewport_n", "source_alarms", "source_n")
        ]
        == [6, 7062, 0, 22357],
        "wave2 totals",
    )
    for x in legs:
        i = x["id"]
        zeros = sum(
            j["stream"] == "GUI" and j["alarm"] == "1" and D(j["mean"]) == 0
            for j in readings[i]
        )
        need(
            int(x["black_samples"]) == zeros == int(log[i]["black_n"]) > 0,
            "missing blackout",
        )
        need(
            x["gui_trace_SHA256"] == log[i]["gui_trace_SHA256"], "wrong GUI observation"
        )
    print(
        "Report consistent. STOP-SHIP: black samples",
        sum(int(x["black_samples"]) for x in legs),
        "of",
        sum(int(x["viewport_n"]) for x in legs),
        "in wave2. Not a release approval.",
    )


if __name__ == "__main__":
    run()
