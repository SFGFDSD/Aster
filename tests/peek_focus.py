#!/usr/bin/env python3
"""Corner hover, then keyboard only. Keep F12 distinct from a transient peek."""

import hashlib
import sys
from pathlib import Path
from PIL import Image
from driver import VM, require
from journey import DOCS, inspect


def run(image, out):
    with VM(image, out, ram=992) as u:

        def snap(name, delay=0.72):
            u.wait(delay)
            u.shot(name)
            with Image.open(out / (name + ".png")) as im:
                return hashlib.sha256(
                    im.crop((357, 171, 606, 316)).tobytes()
                ).hexdigest()

        u.move(160, 345)
        plain = snap("empty")
        u.keys("f3")
        u.wait(0.72)
        u.type("corner.txt")
        u.keys("tab")
        u.type("kept")
        note = snap("note")
        require(note != plain, "note not drawn")
        u.move(1279, 799)
        require(snap("peek", 1.1) == plain, "no temporary peek")
        m = u.mark()
        u.keys("f6")
        u.until(r"keyboard ended pointer preview", m, 6)
        first = snap("settings", 1.3)
        require(
            first not in (plain, note) and snap("still-visible", 2.2) == first,
            "hidden settings",
        )
        u.keys("alt-f4")
        u.wait(0.8)
        u.move(1194, 625)
        u.move(1272, 772)
        require(snap("peek-again", 0.98) == plain, "preview cannot be re-armed")
        m = u.mark()
        u.type("x")
        u.until("keyboard ended pointer preview", m, 6)
        require(snap("typing") not in (plain, first), "text window still hidden")
        u.keys("ctrl-s")
        u.wait(0.7)
        u.move(162, 346)
        u.keys("f12")
        require(snap("minimized") == plain, "F12")
        u.keys("f12")
        require(snap("restored") != plain, "F12 restore")
        u.keys("alt-f4")
        u.wait(0.66)
        u.power()
    data = inspect(out / "test.vdi")[2].files
    require(data.get(DOCS + b"corner.txt") == b"keptx", "lost the typed character")
    print("PASS keyboard over peek, stable settings, text, F12 and saved bytes")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
