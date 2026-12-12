#!/usr/bin/env python3
"""T03/T05. A full directory (not a full block pool), failed shutdown,
releasing charged trash, retry, cold reopen. Uses a NEW fixture only.
"""

from pathlib import Path
import argparse, shutil
from driver import VM, require, sha
from journey import snap
from transfer import inspect, DOCS, publish, CAP

STAMP = 1709222399


def prepare(img, d):
    d.mkdir(mode=0o700)
    tag, base, s, _, _ = inspect(img, empty_ok=True)
    require(tag == b"ASTERFS3" and not s.files and not s.generation, "clean VDI only")

    def add(n, v=None):
        k = DOCS + n.encode()
        s.files[k] = v
        s.attrs[k] = (STAMP, s.nextid)
        s.nextid += 1

    for name in [".aster", "Desktop", "Downloads", "Inbox", "Outbox", "Trash", "Filler"]:
        add(name)
    add("old.txt", b"original")
    add("Trash/refuse.bin", b"X" * 4097)
    for i in range(CAP - len(s.files)):
        add("Filler/%04d" % i, b"")
    require(len(s.files) == CAP, "incomplete fixture")
    goal = d / "full.vdi"
    shutil.copyfile(img, goal)
    publish(goal, base, s)
    return goal


def exercise(u):
    u.keys("f3")
    u.wait(0.5)
    u.type("retry.txt")
    u.keys("tab")
    u.type("unsaved")
    u.keys("ctrl-s")
    snap(u, "full", 0.32)
    m = u.mark()
    u.power()
    snap(u, "blocked", 1.2)
    require("S5 request" not in u.text()[m:], "powered off with dirty note")
    # Remove just the 4097 B throwaway; need a spare entry, not more bytes.
    u.keys("f2")
    u.wait(0.6)
    u.click(247, 357)
    snap(u, "charged")
    u.keys("down", "delete")
    snap(u, "destructive")
    u.keys("ret")
    snap(u, "freed", 1)
    u.keys("alt-f4", "f3")
    u.wait(0.5)
    m = u.mark()
    u.keys("ctrl-s")
    u.until("Prism commit", m, 12)
    snap(u, "retry", 0.3)
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def check(d, img):
    orig = inspect(img)[2]
    after = inspect(d / "test.vdi")[2]
    require(DOCS + b"Trash/refuse.bin" not in after.files, "not removed")
    for k, v in orig.files.items():
        if k in [DOCS + b"Trash", DOCS + b"Trash/refuse.bin", DOCS + b".aster"]:
            continue
        require(
            k in after.files and after.files[k] == v and after.attrs[k] == orig.attrs[k],
            "lost existing data or time: " + repr(k),
        )
    require(
        after.files.get(DOCS + b"retry.txt") == b"unsaved" and len(after.files) == CAP, "missing retry"
    )
    print(
        "PASS entry full, power paused, trash removed, dirty note retried,",
        len(after.files),
        "records; old.txt intact",
    )


def run(img, d, ram, pace):
    h = sha(img)
    src = prepare(img, d)
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        exercise(u)
    check(d / "work", src)
    with VM(d / "work/test.vdi", d / "cold", ram=ram, pace=pace) as u:
        u.keys("f2")
        u.wait(0.7)
        u.keys("ctrl-f")
        u.type("old.txt")
        u.keys("ret")
        u.wait(3)
        u.keys("down", "ret")
        snap(u, "original", 1)
        u.keys("alt-f4")
        u.power()
    check(d / "cold", src)
    require(h == sha(img), "input changed")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.output, a.ram, a.pace)
