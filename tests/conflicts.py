#!/usr/bin/env python3
"""T04/T06/T07. Drive all four collision responses, trash, delayed restore and
removal of a separate shortcut on a test-only VM without networking."""

from pathlib import Path
import argparse
import sys
import subprocess
import os
from driver import VM, sha, require
from journey import R, inspect, DOCS, snap

NAMES = ["alpha", "cancel", "keep", "replace", "skip"]
KEY = DOCS + b"Inbox/alpha/shared.txt"
BIN = DOCS + b"Trash/shared.txt"
LINK = DOCS + b"Desktop/shared.txt.alink"
STAMP = 1709222399


def fixture(image, d):
    d.mkdir(mode=0o700)
    inputs = []
    for i, n in enumerate(NAMES):
        p = d / n
        p.mkdir()
        f = p / "shared.txt"
        f.write_bytes(("payload-" + n).encode())
        os.utime(f, (STAMP - i, STAMP - i))
        os.utime(p, (STAMP - i, STAMP - i))
        inputs.append(p)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, d / "input", *inputs], check=True
    )
    return d / "input/Aster-0.12.0-dev.1.vdi"


def first(u):
    u.keys("f2")
    u.wait(0.8)
    u.click(250, 288)
    snap(u, "folders")
    u.click(437, 268)
    u.wait(0.65)
    u.click(447, 268, 2)
    snap(u, "create-link")
    u.click(549, 415)
    snap(u, "sent-link")
    u.keys("ctrl-a", "ctrl-c")
    for i, (n, choice) in enumerate([("cancel", 3), ("keep", 0), ("replace", 2), ("skip", 1)], 1):
        u.click(250, 288)
        u.wait(0.45)
        u.click(439, 268 + 36 * i)
        u.wait(0.5)
        u.move(607, 300)
        u.keys("ctrl-v")
        snap(u, n + "-prompt")
        u.click(693, 323 + 31 * choice)
        snap(u, n, 1.55)
    u.click(250, 288)
    u.wait(0.5)
    u.click(437, 268)
    u.wait(0.6)
    u.keys("ctrl-a", "delete")
    snap(u, "confirm-trash")
    u.keys("ret")
    snap(u, "empty-source", 1.15)
    u.click(250, 359)
    snap(u, "in-trash")
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def second(u):
    u.keys("f2")
    u.wait(0.8)
    u.click(250, 359)
    snap(u, "cold-trash")
    u.click(447, 268, 2)
    snap(u, "restore-menu")
    u.click(534, 548)
    snap(u, "restored", 1.3)
    u.keys("alt-f4")
    snap(u, "desktop-link")
    u.click(54, 319)
    snap(u, "check-path", 0.85)
    u.keys("esc")
    snap(u, "cancel-open")
    u.click(54, 319)
    snap(u, "verify-path")
    u.keys("ret")
    snap(u, "open-target", 1.25)
    u.keys("alt-f4", "f2")
    u.wait(0.86)
    u.click(249, 218)
    snap(u, "just-link")
    u.keys("ctrl-a", "delete")
    snap(u, "remove-link")
    u.keys("ret")
    snap(u, "removed", 1.2)
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def common(a, s):
    more = DOCS + b"Inbox/keep/shared (2).txt"
    replaced = DOCS + b"Inbox/replace/shared.txt"
    for n in ("cancel", "skip", "keep"):
        k = DOCS + ("Inbox/" + n + "/shared.txt").encode()
        require(a.files[k] == s.files.get(k) and a.attrs[k] == s.attrs[k], "old item changed " + n)
    for k in (replaced, more):
        require(
            s.files.get(k) == a.files[KEY]
            and s.attrs[k][0] == STAMP
            and s.attrs[k][1] not in (a.attrs[KEY][1], a.attrs[replaced][1]),
            "copy did not receive expected content, ID and mtime: " + str(k),
        )
    userfiles = {k for k, v in s.files.items() if v is not None and k.startswith(DOCS + b"Inbox/")}
    require(
        userfiles - {KEY} == ({k for k, v in a.files.items() if v is not None} - {KEY}) | {more},
        "unexpected conflict result",
    )
    print(
        "PASS cancelled/skipped/kept originals; renamed and replaced copies have the exact new content, date and fresh IDs"
    )


def run(img, d, ram, pace):
    h = sha(img)
    src = fixture(img, d)
    old = inspect(src)[2]
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        first(u)
    t = d / "work/test.vdi"
    s = inspect(t)[2]
    common(old, s)
    require(
        KEY not in s.files
        and s.files.get(BIN) == old.files[KEY]
        and s.attrs[BIN] == old.attrs[KEY]
        and s.files[LINK].startswith(b"ASTLINK1"),
        "trash or link",
    )
    print("PASS alpha in trash with original ID, bytes, date. Link still exists.")
    with VM(t, d / "cold", ram=ram, pace=pace) as u:
        second(u)
    z = inspect(d / "cold/test.vdi")[2]
    common(old, z)
    dest = BIN + b".alink"
    require(
        BIN not in z.files
        and z.files.get(KEY) == old.files[KEY]
        and z.attrs[KEY] == old.attrs[KEY]
        and LINK not in z.files
        and z.files.get(dest) == s.files[LINK]
        and z.attrs[dest] == s.attrs[LINK],
        "restore from trash or separate shortcut removal",
    )
    require(h == sha(img), "input changed")
    print(
        "PASS target restored after S5; only the shortcut was removed. Review open-target separately."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
