#!/usr/bin/env python3
"""Twelve actual previews, star hit boxes, six launchers, page and search,
all five appearance subpages and a cancel on the default 1280x800 desktop.
Please inspect the captured frames as well as the diagnostic assertions.
"""

from driver import VM, require
from pathlib import Path
import re, sys, json

BARS = [0, 1, 2, 3, 4, 4, 3, 5, 1, 4, 2, 5]
LAYOUT = [0, 1, 2, 0, 3, 4, 5, 2, 1, 4, 3, 5]
STAR = [(27, 18), (30, 770), (30, 29), (30, 27), (190, 763), (88, 29)]


def run(img, where):
    d = Path(where)
    samples = []
    with VM(Path(img), where, ram=1072) as u:

        def snap(name, delay=0.45):
            u.wait(delay)
            u.shot(name)

        def click(x, y, delay=0.58):
            u.click(x, y)
            u.wait(delay)

        def start(bar, key):
            m = u.mark()
            click(*STAR[bar])
            u.until(r"btn=1 win=-1 a=7 k=0", m, 6)
            snap("launcher-" + key)

        start(1, "B")
        u.keys("esc", "f6")
        snap("B", 2.3)
        for i in [0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 1]:
            key = chr(i + 65)
            m = u.mark()
            click(505 + 207 * (i % 3), 265 + 101 * (i // 3), 0.76)
            u.until(r"\[style\].*preset=%d .*bar=%d launcher=%d " % (i, BARS[i], LAYOUT[i]), m, 8)
            metric = u.until(r"\[atlas\] preset=%d .*" % i, m, 7).group()
            print(metric, flush=True)
            samples.append(metric)
            u.shot("theme-" + key)
            if i in (0, 2, 3, 4, 5, 6, 7, 11):
                start(BARS[i], key)
                if i in (2, 4, 5, 11):
                    u.keys("pgdn")
                    snap("page-" + key)
                    u.keys("pgup")
                    u.wait(0.3)
                if i in (0, 2, 4, 5, 6):
                    u.type("notes")
                    u.keys("down")
                    snap("search-" + key)
                u.keys("esc")
                u.wait(0.55)
        for i in range(1, 6):
            m = u.mark()
            click(471 + 104 * i, 189)
            u.until(" k=" + str(800 + i), m, 5)
            snap("picker-" + str(i))
        u.keys("esc")
        u.wait(0.65)
        u.keys("alt-f4")
        u.wait(0.86)
        u.keys("ctrl-esc")
        u.wait(0.68)
        u.type("notes")
        snap("search-B")
        u.keys("ret")
        snap("via-keyboard", 0.95)
        u.keys("alt-f4")
        u.wait(1)
        u.power()
    (d / "present.json").write_text(json.dumps(samples, indent=1))
    require(len(samples) == 12, "presets")


if __name__ == "__main__":
    run(*sys.argv[1:3])
