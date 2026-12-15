#!/usr/bin/env python3
"""Disposable guest. Drive RTC over a local year boundary; compare two clocks and dates.

Test the guest *pixels*, not the host clock. No debug hook, no setting the host
RTC, no network. Check the saved frames to read the four endpoint labels.
"""

from hashlib import sha256
import json
from pathlib import Path
import re
import sys
import time
from PIL import Image

from driver import VM, require

BOX = {
    "desk_time": (966, 27, 1251, 78),
    "desk_date": (966, 78, 1251, 114),
    "bar_time": (1144, 748, 1260, 773),
    "bar_date": (1144, 773, 1260, 799),
}


def grab(u):
    t0 = time.monotonic()
    u.send("screendump sample.ppm")
    t1 = time.monotonic()
    p = u.dir / "sample.ppm"
    with Image.open(p) as im:
        require(im.size == (1280, 800), "unexpected mode")
        src = im.convert("RGB")
    p.unlink()
    return src, dict(
        start=t0,
        end=t1,
        patches={k: sha256(src.crop(b).tobytes()).hexdigest() for k, b in BOX.items()},
    )


def run(image, folder):
    rows = []
    with VM(image, folder, ram=992, wall="2026-12-31T15:59:38") as u:
        # The VM supplies UTC. The shell uses China standard time.
        rtc = re.search(r"RTC 2026-12-31 15:59:(\d+) UTC", u.text())
        require(rtc and 38 <= int(rtc[1]) <= 41, "wrong starting UTC")
        for _ in range(295):
            frame, row = grab(u)
            if not rows:
                start = row["start"]
                frame.save(folder / "before.png")
            row.update(
                start=round(row["start"] - start, 6), end=round(row["end"] - start, 6)
            )
            rows.append(row)
            if len(rows) >= 2 and rows[-2]["patches"] != row["patches"]:
                frame.save(folder / f"change-{len(rows)}.png")
            if row["end"] >= 32:
                break
            time.sleep(0.112)
        frame.save(folder / "after.png")
        (folder / "rollover.json").write_text(
            json.dumps(dict(box=BOX, samples=rows), indent=2) + "\n"
        )
        u.power()
    first, last = [rows[i]["patches"] for i in (0, -1)]
    require(
        len(rows) >= 100 and all(first[k] != last[k] for k in BOX),
        "missing full change",
    )
    n = next(i for i, t in enumerate(rows) if t["patches"] != first)
    require(3 < n < len(rows) - 4, "too few samples at endpoints")
    require(
        all(t["patches"] == last for t in rows[n:]),
        "mixed clocks or extra drawing; inspect",
    )
    print(
        "PASS single transition of four patches; inspect endpoints",
        len(rows),
        n,
        rows[n]["end"],
    )


if __name__ == "__main__":
    require(len(sys.argv) == 3, "usage: rollover.py UNUSED_DISK NEW_DIR")
    run(*map(Path, sys.argv[1:]))
