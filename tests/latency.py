#!/usr/bin/env python3
"""Opt-in diagnostic. --series records 3 batches of 30 letters without media. Upper observations on an unloaded host, not a
real-time benchmark. Time from QEMU HMP PS/2 injection until an independent
screen dump sees a changed glyph in the body; Ctrl+S to COM1 commit line.
No instrumented kernel, WebKit hook or monitor memory access. Screenshots
and polling take time, so timings include overhead, not isolated guest time.
"""

from pathlib import Path
import argparse, json, re, statistics, time
from PIL import Image, ImageChops
from driver import VM, require, sha
from journey import DOCS, inspect, snap

CROP = (340, 217, 809, 260)


def read(u, box=CROP):
    u.send("screendump body.ppm")
    p = u.dir / "body.ppm"
    with Image.open(p) as im:
        require(im.size == (1280, 800), "wrong mode")
        luma = im.crop(box).convert("L")
    p.unlink()
    return luma


def type_one(u, k, box=CROP):
    old = read(u, box)
    u.message("PS/2 key " + k)
    t = time.monotonic()
    u.send("sendkey " + k + " 60")
    count = 0
    while time.monotonic() - t < 2.8 * u.pace:
        # Ignore blinking caret (one thin vertical strip), which cannot
        # have the width or total variation of an additional glyph.
        diff = ImageChops.difference(old, read(u, box)).point(lambda x: 255 if x >= 46 else 0)
        b = diff.getbbox()
        cnt = diff.histogram()[-1]
        count += 1
        if b and b[2] - b[0] >= 6 and cnt >= 20:
            elapsed = round(1000 * (time.monotonic() - t), 2)
            u.message("body changed " + str(elapsed) + " ms")
            u.wait(0.165)
            return [k, elapsed, count, cnt]
        time.sleep(0.008)
    raise TimeoutError("no glyph after " + k)


def save(u):
    start = u.mark()
    u.message("PS/2 key ctrl-s")
    t = time.monotonic()
    u.send("sendkey ctrl-s 65")
    while time.monotonic() - t < 6 * u.pace:
        m = re.search(r"Prism commit (\d+), (\d+) records, (\d+) bytes, (\d+) new blocks", u.text()[start:])
        if m:
            elapsed = round(1000 * (time.monotonic() - t), 2)
            u.message("observed commit " + str(elapsed) + " ms")
            u.wait(0.25)
            return [elapsed, *map(int, m.groups())]
        time.sleep(0.005)
    raise TimeoutError("no commit")


def run(image, d, ram, pace, series=False):
    before = sha(image)
    s = inspect(image, empty_ok=True)[2]
    require(not s.files and not s.generation, "clean image only")
    d.mkdir(mode=0o700)
    text = "x"
    rows = {}
    with VM(image, d / "work", ram=ram, pace=pace, audio=not series) as u:
        u.keys("f3")
        u.wait(0.72)
        u.type("timing.txt")
        u.keys("tab")
        u.type(text)
        snap(u, "origin")
        batches = ("idle-1", "idle-2", "idle-3") if series else ("idle", "orbit")
        for batch, tag in enumerate(batches):
            if series and batch:
                u.keys("ret")
                u.wait(0.4)
                text += "\n"
            if tag == "orbit":
                mark = u.mark()
                u.keys("f4")
                u.until(r'"w":480,"h":270,[^\n]*"ready":4', mark, 100)
                u.wait(0.5)
                u.click(640, 402)
                u.until(r"\[AC97\] frames=[0-9]+ nonzero=[1-9]", mark, 45)
                u.until(r'"time":[1-9][0-9]*\.[0-9]+,[^\n]*"paused":false', mark, 40)
                snap(u, "active", 0.12)
                u.keys("f3")
                snap(u, "resumed", 0.55)
            keys = []
            commits = []
            for j in range(3):
                for key in "mnopquvwxy" if series else "mnop":
                    box = (340, 217 + batch * 28, 809, 255 + batch * 28) if series else CROP
                    keys.append(type_one(u, key, box))
                    text += key
                commits.append(save(u))
            snap(u, tag)
            stats = {}
            rows[tag] = dict(keys=keys, commits=commits, stats=stats)
            for name, timings in [("keys", [x[1] for x in keys]), ("saves", [x[0] for x in commits])]:
                stats[name] = dict(
                    count=len(timings),
                    median_ms=statistics.median(timings),
                    p95_ms=sorted(timings)[(95 * len(timings) - 1) // 100],
                    max_ms=max(timings),
                )
                print(
                    tag,
                    name,
                    "count / min / median / max, ms",
                    len(timings),
                    min(timings),
                    statistics.median(timings),
                    max(timings),
                    flush=True,
                )
            (d / "latency.json").write_text(json.dumps(rows, indent=2) + "\n")
        if not series:
            u.keys("alt-f4")
            u.wait(0.7)
            snap(u, "video-return")
        u.keys("alt-f4")
        u.wait(1)
        u.power()
    (d / "latency.json").write_text(json.dumps(rows, indent=2) + "\n")
    src = d / "work/test.vdi"
    t = inspect(src)[2]
    target = DOCS + b"timing.txt"
    require(t.files[target] == text.encode(), "typed bytes mismatch")
    require(all(x[-1] == 1 for row in rows.values() for x in row["commits"]), "unexpected COW count")
    with VM(src, d / "cold", ram=ram, pace=pace) as u:
        u.keys("f2")
        u.wait(0.75)
        u.keys("ctrl-f")
        u.type("timing.txt")
        u.keys("ret")
        u.wait(0.85)
        u.keys("down", "ret")
        snap(u, "cold-note")
        u.keys("alt-f4")
        u.wait(0.75)
        u.power()
    v = inspect(d / "cold/test.vdi")[2]
    require(
        v.files[target] == text.encode() and t.attrs[target] == v.attrs[target] and sha(image) == before,
        "changed",
    )
    print(
        "PASS PS/2 bytes through cold reboot, one new data block per observed commit. Not pure fsync timing; verify the actual media window separately."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    p.add_argument("--series", action="store_true")
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace, a.series)
