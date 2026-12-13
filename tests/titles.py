#!/usr/bin/env python3
"""T04/08/12/13. Keep a regular page and a referenced app alive, change a
new heading on disk via direct PS/2 input, and refresh each. Then open
two file windows over both pages. No DOM injection or guest file backdoor.
"""

import argparse
from pathlib import Path
from driver import VM, sha, require
from journey import DOCS, NAME, setup, webpage, snap, letters, inspect
from focus import delta

ROOT = DOCS + b"Inbox/" + NAME.encode()
PAGE = ROOT + b"/index.html"
TEXT = "FoldJS".encode()


def first(u):
    u.keys("f2")
    u.wait(0.76)
    u.click(243, 289)
    u.wait(0.6)
    u.click(440, 268)
    snap(u, "project")
    # Register the actual directory without copying it to the app library.
    u.click(438, 450, 2)
    u.click(505, 516)
    u.keys("ctrl-a")
    u.type("Lantern")
    u.click(635, 508)
    snap(u, "reference")
    u.keys("ret")
    u.wait(1.35)
    m = u.mark()
    u.click(439, 450)
    u.wait(0.84)
    u.keys("ret")
    webpage(u, m)
    snap(u, "regular")
    m = u.mark()
    u.click(54, 319)
    webpage(u, m, 6)
    snap(u, "app")
    u.keys("f2")
    u.wait(0.6)
    u.click(438, 450, 2)
    u.click(510, 454)
    snap(u, "old-heading")
    u.keys("ctrl-f")
    u.type("</h1>")
    u.keys("tab")
    u.type(" - ")
    letters(u, proof="replace-letters")
    u.type("</h1>")
    snap(u, "replace")
    u.keys("ret", "ctrl-s")
    snap(u, "saved", 0.96)
    u.keys("alt-f4", "f1")
    u.wait(0.75)
    m = u.mark()
    u.keys("f5")
    webpage(u, m)
    snap(u, "regular-reload")
    u.click(54, 319)
    u.wait(0.61)
    m = u.mark()
    u.keys("f5")
    webpage(u, m, 6)
    snap(u, "app-reload", 1.25)
    u.keys("f2", "ctrl-n")
    snap(u, "four-windows", 0.9)
    u.drag(544, 128, 1278, 355, "right-preview")
    u.drag(344, 104, 2, 337, "left-preview")
    snap(u, "two-folders")
    u.keys("alt-tab")
    snap(u, "next-focus")
    u.keys("alt-f4", "alt-f4", "f1", "alt-f4")
    snap(u, "app-alone", 1.7)
    u.keys("alt-f4")
    u.wait(2)
    u.power()


def check(image, baseline):
    s = inspect(image)[2]
    for p, src in baseline.files.items():
        if p == PAGE:
            src = src.replace(b"</h1>", b" - " + TEXT + b"</h1>", 1)
            require(src.count(TEXT) == 1, "expected one new heading")
        require(p in s.files and s.files[p] == src, "unexpected bytes at " + repr(p))
        old, oid = baseline.attrs[p]
        stamp, ident = s.attrs[p]
        require(oid == ident, "ID changed")
        if p == PAGE:
            require(stamp > old, "stale HTML time")
            print("index.html", oid, old, "->", stamp, len(src), "bytes")
        elif p != ROOT:
            require(stamp == old, "unrelated date changed")
    require(
        not any(k.startswith(ROOT + b"/") and k not in baseline.files for k in s.files),
        "unexpected file",
    )
    return s.attrs[PAGE]


def run(image, d, ram, pace):
    digest = sha(image)
    src = setup(image, d)
    original = inspect(src)[2]
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        first(u)
    edited = d / "work/test.vdi"
    stamp = check(edited, original)
    for label in ["regular", "app"]:
        # Right of the original h1; no input caret and no clock in this box.
        score = delta(d / "work", label, label + "-reload", (441, 148, 875, 252))
        print("title area mean absolute difference", label, round(score, 4))
        require(score > 1, "no visible heading change: " + label)
    with VM(edited, d / "cold", ram=ram, pace=pace) as u:
        m = u.mark()
        u.click(54, 319)
        webpage(u, m, 6)
        snap(u, "reopened", 1.1)
        u.keys("alt-f4")
        u.wait(2.4)
        u.power()
    require(
        stamp == check(d / "cold/test.vdi", original) and sha(image) == digest,
        "identity or input changed",
    )
    print(
        "PASS native edited HTML, both reloads, cold launch, original ID and all sibling data. Check headers and task rail in screenshots."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
