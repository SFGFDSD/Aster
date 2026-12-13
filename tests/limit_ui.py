#!/usr/bin/env python3
"""T04/T05/T08/T09: settings search, then slower PS/2 test at exactly 65,535 UTF-8 bytes. Check the alert
separately from the on-disk bytes and date. Only a disposable test directory.
"""

from pathlib import Path
import argparse, shutil
from driver import VM, require, sha
from journey import snap
from focus import delta
from desktop import letters
from transfer import inspect, DOCS, publish

NAME = DOCS + b"limit.txt"
BODY = (b"0123456789abcde\n" * 4096)[:-1]


def run(image, d, ram, pace):
    h = sha(image)
    tag, base, s, _, _ = inspect(image, empty_ok=True)
    require(
        tag == b"ASTERFS3" and not s.files and not s.generation and len(BODY) == 65535,
        "empty VDI only",
    )
    d.mkdir(mode=0o700)
    src = d / "fixture.vdi"
    shutil.copyfile(image, src)
    s.files[NAME] = BODY
    s.attrs[NAME] = (1709222399, s.nextid)
    s.nextid += 1
    publish(src, base, s)
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        u.keys("f6")
        u.wait(1.25)
        for query, group in [("sound", 3), ("downloads", 5)]:
            u.click(289, 142)
            u.keys("ctrl-a")
            letters(u, query, "settings-" + query)
            snap(u, "match-" + query)
            start = u.mark()
            u.click(279, 198)
            u.until(r"btn=1 win=4 a=201 k=" + str(group), start, 5)
            snap(u, "page-" + query)
        u.click(289, 142)
        u.keys("ctrl-a")
        u.type("zzz")
        snap(u, "no-match")
        u.keys("ctrl-a", "backspace", "alt-f4")
        u.wait(0.68)
        u.keys("f2")
        u.wait(0.78)
        u.keys("ctrl-f")
        u.type("limit.txt")
        u.keys("ret")
        u.wait(1)
        u.keys("down", "ret")
        snap(u, "ready", 4.9)
        u.keys("x")
        changes = []
        for j in range(7):
            key = "warning-" + str(j)
            snap(u, key, 0.46)
            changes.append(delta(u.dir, "ready", key, (402, 687, 880, 724)))
        print(
            "Alert region MAD at successive screen dumps",
            [round(x, 3) for x in changes],
            flush=True,
        )
        u.keys("ctrl-s")
        snap(u, "after", 2.5)
        u.keys("alt-f4")
        u.wait(1)
        u.power()
    t = inspect(d / "work/test.vdi")[2]
    require(
        sha(image) == h and t.files[NAME] == BODY and t.attrs[NAME] == s.attrs[NAME],
        "contents or metadata changed",
    )
    require(DOCS + b".aster/Draft" not in t.files, "rejected keystroke created a pending draft")
    require(max(changes) > 1, "no warning observed")
    print(
        "PASS 65535 original bytes, mtime, ID and no draft. Read the actual alert before reporting."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
