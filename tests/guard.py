#!/usr/bin/env python3
"""T03/T04/T05: no-op edits preserve time; don't lock the user in an unsavable note.
Only the throwaway full volume constructed here is booted. Inspect the screenshots
as well: a failed save is not a successful one even if power-off later succeeds.
"""

from pathlib import Path
import argparse, re
from driver import VM, require, sha
from journey import snap
from retention import prepare, STAMP
from transfer import inspect, publish, DOCS, CAP


def setup(image, d):
    disk = prepare(image, d)
    _, base, s, _, _ = inspect(disk)
    key = DOCS + b"Filler/0000"
    boundary = DOCS + b"limit.txt"
    s.attrs[boundary] = s.attrs.pop(key)
    del s.files[key]
    s.files[boundary] = (b"0123456789abcde\n" * 4096)[:-1]
    require(len(s.files[boundary]) == 65535 and len(s.files) == CAP, "bad capacity fixture")
    publish(disk, base, s)
    return disk


def read(u, name, before):
    u.keys("f2")
    u.wait(0.78)
    u.keys("ctrl-f", "ctrl-a")
    u.type(name)
    u.keys("ret")
    u.wait(3)
    u.keys("down", "ret")
    snap(u, before, 1.4)


def exercise(u):
    read(u, "old.txt", "source")
    # A newly booted guest has an empty clipboard. Paste on a selection.
    u.keys("ctrl-a", "ctrl-v")
    snap(u, "empty-clipboard", 0.55)
    u.keys("end", "x", "ctrl-z", "ctrl-s")
    snap(u, "identical", 0.3)
    u.keys("alt-f4", "alt-f4")
    u.wait(0.54)
    read(u, "limit.txt", "exact-size")
    u.keys("x")
    snap(u, "overflow", 0.4)
    u.keys("ctrl-s", "alt-f4", "alt-f4")
    u.wait(0.9)
    u.keys("f3")
    u.wait(0.65)
    u.type("nospare.txt")
    u.keys("tab")
    u.type("discard this test only")
    u.keys("ctrl-s")
    snap(u, "full", 0.47)
    u.power()
    snap(u, "stayed", 1.2)
    require("S5 request" not in u.text(), "unsaved edits did not block S5")
    for i, key in enumerate(["esc", "ret"]):
        u.click(490, 284, 2)
        snap(u, f"options-{i}", 0.26)
        m = u.mark()
        u.click(561, 440)
        require(re.search(r"btn=1 win=\d+ a=189 k=0", u.text()[m:]), "missing discard command")
        snap(u, f"confirm-{i}", 0.44)
        u.keys(key)
        snap(u, "kept" if i == 0 else "closed", 0.68)
    u.power()


def run(image, d, ram, pace):
    h = sha(image)
    src = setup(image, d)
    orig = inspect(src)[2]
    require(orig.attrs[DOCS + b"old.txt"][0] == STAMP, "missing timestamp")
    for label in ["work", "cold"]:
        with VM(src, d / label, ram=ram, pace=pace) as u:
            if label == "work":
                exercise(u)
            else:
                read(u, "old.txt", "original")
                u.keys("alt-f4")
                u.wait(0.6)
                u.power()
        src = d / label / "test.vdi"
        now = inspect(src)[2]
        require(
            now.files == orig.files and now.attrs == orig.attrs, "data, mtime or identity changed"
        )
        print(
            "PASS",
            label,
            "4096 entries, all bytes, timestamps and IDs intact. old.txt:",
            now.attrs[DOCS + b"old.txt"],
            "limit.txt:",
            now.attrs[DOCS + b"limit.txt"],
            flush=True,
        )
    require(sha(image) == h, "reference changed")
    print(
        "PASS empty paste + undo, 65535-byte ceiling, full-volume shutdown held, Esc and explicit abandon"
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
