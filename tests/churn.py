#!/usr/bin/env python3
"""20x two real pages. Use the work/test.vdi output of tests/journey.py.
The exercise is offline and uses the on-screen ordinary bookmark and the
installed app, both reading the exact same index. Never launch a private VM.
"""

import argparse, re, statistics, json
from pathlib import Path
from driver import VM, require
from journey import K, checked, snap, inspect, unchanged

SAMPLE = r"\[sample\] (\d+) ms, (\d+) MiB free, .*?processes (\d+) tasks (\d+) fds (\d+)"


def exercise(u, count):
    rows = []
    u.keys("f1")
    u.wait(0.75)
    for i in range(1, count + 1):
        m = u.mark()
        u.keys("ctrl-shift-o")
        u.wait(0.25)
        u.click(349, 269)
        start = u.seconds()
        u.keys("ret")
        u.until(r"finished local win=0 app=-1", m, 40)
        t = u.seconds() - start
        # Do not close the ordinary page until the independent view has saved.
        start = u.seconds()
        m = u.mark()
        u.click(54, 373)
        u.until(r"finished local win=6 app=0", m, 40)
        u.until("app=101 restore acknowledged", m, 20)
        dt = u.seconds() - start
        if i in (1, 10, count):
            snap(u, "independent-" + str(i))
        m = u.mark()
        u.keys("alt-f4")
        u.until("exit .*WebKitNetworkProcess status 0", m)
        u.until("exit .*WebKitWebProcess status 0", m)
        u.keys("f1", "ctrl-w")
        u.wait(0.48)
        r = u.until(SAMPLE, u.mark())
        row = dict(
            cycle=i,
            page_seconds=round(t, 3),
            app_seconds=round(dt, 3),
            guest_ms=int(r[1]),
            free=int(r[2]),
            processes=int(r[3]),
            tasks=int(r[4]),
            fds=int(r[5]),
        )
        rows.append(row)
        print(row, flush=True)
        (u.dir / "cycles.json").write_text(json.dumps(rows, indent=2))
    u.keys("alt-f4")
    u.wait(6)
    snap(u, "after-loops")
    u.power(top=True)
    return rows


def report(d):
    rows = json.loads((d / "cycles.json").read_text())
    raw = (d / "serial.log").read_text(errors="replace")
    resources = [list(map(int, r)) for r in re.findall(SAMPLE, raw)]
    require(
        len(rows) == 20
        and raw.count("app=101 restore acknowledged") >= 20
        and raw.count("finished local win=0 app=-1") >= 20,
        "incomplete trial",
    )
    for field in ("page_seconds", "app_seconds", "free", "processes", "tasks", "fds"):
        x = [v[field] for v in rows]
        print(field, "min/median/max/final", min(x), statistics.median(x), max(x), x[-1])
    print(
        "All samples",
        len(resources),
        "min free, max processes/tasks/fds",
        min(r[1] for r in resources),
        *[max(r[j] for r in resources) for j in (2, 3, 4)],
        "last",
        resources[-1],
    )
    require(
        statistics.median(v["free"] for v in rows[:5])
        - statistics.median(v["free"] for v in rows[-5:])
        < 45,
        "check sustained pressure",
    )
    require(rows[-1]["fds"] <= max(v["fds"] for v in rows[:6]) + 10, "descriptor growth")


def run(src, d, ram, pace):
    orig = inspect(src)[2]
    require(
        len(checked(orig, "Bookmarks")) == 4608
        and b"Beacon\0" in checked(orig, "Sites")
        and json.loads(orig.files[K + b"State-101"]) == [["caption", "FoldJS"]],
        "wrong synthetic input",
    )
    with VM(src, d, ram=ram, pace=pace) as u:
        exercise(u, 20)
    report(d)
    unchanged(src, d / "test.vdi")
    require(
        inspect(d / "test.vdi")[2].files[K + b"State-101"] == orig.files[K + b"State-101"],
        "application data lost",
    )
    print(
        "PASS 20x browser load + app restore + two closes, data survived, no sustained growth above test thresholds"
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("test_input", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.test_input, a.output, a.ram, a.pace)
