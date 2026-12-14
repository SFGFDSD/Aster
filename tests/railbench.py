#!/usr/bin/env python3
"""Occupied task rails on a synthetic, logically fresh profile. The setup step
seeds all 24 registered local single-file links in a throwaway copy. It is NOT
an installer test. After setup all interaction goes through PS/2; compare the
visible windows in the captures, not just F9 logs, and verify the CRC on disk.
"""

from pathlib import Path
import argparse, struct, zlib, shutil
from driver import VM, require, sha
from journey import DOCS, K, checked, inspect, snap, webpage
from transfer import publish


def fixture(image, d):
    before = sha(image)
    _, base, s, _, bad = inspect(image, empty_ok=True)
    require(not s.generation and not bad, "must be an unpublished reference")

    def add(name, data=None):
        require(name not in s.files, "no overwrite")
        s.files[name] = data
        s.attrs[name] = (1797033600, s.nextid)
        s.nextid += 1
        return s.nextid - 1 + 8193

    add(K[:-1])
    inbox = DOCS + b"Inbox"
    parent = add(inbox)
    records = bytearray(24 * 2680 + 8)
    struct.pack_into("<I", records, 24 * 2680, 124)
    for j in range(24):
        label = "Sky%02d" % (j + 1)
        path = inbox + b"/" + label.encode() + b".html"
        obj = add(
            path,
            (
                "<!doctype html><meta charset=utf-8><title>"
                + label
                + "</title><style>body{margin:5vw;color:white;background:#175099;font:22px sans-serif}h2{font-size:60px}</style><h2>"
                + label
                + "</h2>离线应用 · 24 个入口　／　测试页"
            ).encode(),
        )
        struct.pack_into(
            "<4i4iQ100s2050s482sQ",
            records,
            j * 2680,
            1,
            101 + j,
            14 + (not j),
            10 if not j else j % 16,
            0,
            0,
            0,
            0,
            obj,
            label.encode(),
            b"file://" + path,
            inbox,
            parent,
        )
    add(K + b"Sites", bytes(records) + struct.pack("<I", zlib.crc32(records)))
    src = d / "seed.vdi"
    require(not src.exists(), "new fixture")
    shutil.copyfile(image, src)
    publish(src, base, s)
    require(
        sha(image) == before and checked(inspect(src)[2], "Sites") == records, "source or fixture changed"
    )
    return src, records


# star, first application, task page, number of pages, sound, clock, top of work area
LOC = [
    ((26, 18), (257, 760), (1233, 760), 2, (1083, 17), (1201, 17), 36),
    ((32, 772), (537, 770), (945, 771), 3, (1081, 770), (1192, 770), 0),
    ((31, 29), (31, 354), (30, 616), 3, (30, 748), (30, 785), 0),
    ((31, 28), (537, 28), (945, 29), 3, (1080, 29), (1192, 29), 54),
    ((42, 760), (586, 761), (987, 761), 3, (1076, 761), (1191, 761), 0),
    ((88, 29), (85, 398), (85, 617), 4, (85, 728), (80, 771), 0),
]


def run(image, out, ram, pace):
    out.mkdir()
    h = sha(image)
    src, before = fixture(image, out)
    with VM(src, out / "live", ram=ram, pace=pace) as u:

        def tap(at, a, k=None, key=None, btn=1):
            m = u.mark()
            u.click(*at, button=btn)
            u.wait(0.34)
            if key:
                u.shot(key)
            actual = u.until(r"btn=%d win=(-?\d+) a=(\d+) k=(-?\d+)" % btn, m, 5)
            require(
                int(actual[2]) == a and (k is None or k == int(actual[3])),
                "unexpected hit at %s: %s, wanted a=%d k=%s" % (at, actual[0], a, k),
            )

        def twice(x, y):
            u.move(x, y)
            for p in [1, 0, 1, 0]:
                u.send("mouse_button " + str(p))
                u.wait(0.072)
            u.wait(0.68)

        m = u.mark()
        tap(LOC[1][1], 23, 0, "launching")
        webpage(u, m, 6)
        snap(u, "app")
        u.drag(502, 84, 3, 389, "snap-left")
        snap(u, "left")
        u.keys("f3")
        u.wait(1.1)
        u.drag(604, 137, 1277, 403, "snap-right")
        snap(u, "pair")
        # After unpinning, a running app moves to the end, even behind the overflow.
        tap((537, 770), 9, 6, "unpin", 2)
        tap((605, 681), 28, 0, "unpinned")
        tap((945, 770), 38, 1)
        tap((945, 770), 38, 1, "last")
        tap((793, 771), 9, 6, "repin", 2)
        tap((873, 681), 28, 0, "pinned")
        tap((945, 770), 38, 1)
        for i in [0, 2, 3, 4, 5, 1]:
            star, app, page, number, quick, clock, top = LOC[i]
            label = "rail-" + str(i)
            print("rail", i, flush=True)
            u.keys("f6")
            u.wait(1.2)
            if not i:
                u.keys("right", "right", "right")
                u.wait(0.4)
            m = u.mark()
            u.keys(str(i + 1))
            u.wait(0.8)
            u.keys("ctrl-" + str(i + 1))
            u.wait(0.75)
            u.shot(label + "-settings")
            u.until(r"\[style\].*bar=%d launcher=%d " % (i, i), m, 7)
            u.keys("ret", "alt-f4")
            snap(u, label + "-split", 1.05)
            tap(star, 7, 0, label + "-shelf")
            u.type("sky01")
            u.keys("down")
            snap(u, label + "-result")
            u.keys("ret")
            u.wait(0.69)
            tap(app, 9, 6, label + "-min")
            tap(app, 9, 6, label + "-back")
            twice(398, top + 21)
            u.shot(label + "-max")
            twice(398, top + 21)
            u.shot(label + "-restored")
            for j in range(number):
                tap(page, 38, 1, label + "-page-" + str((j + 1) % number))
            tap(quick, 17, 0, label + "-quick")
            u.keys("esc")
            u.wait(0.32)
            tap(clock, 10, 0, label + "-calendar")
            u.keys("esc")
            u.wait(0.3)
        u.power()
    tree = inspect(out / "live/test.vdi")[2]
    records = checked(tree, "Sites")
    for n in range(24):
        i = n * 2680
        require(
            before[i : i + 16] == records[i : i + 16]
            and before[i + 32 : i + 2680] == records[i + 32 : i + 2680],
            "identity or flags",
        )
    require(h == sha(image), "source changed")
    print("PASS 6 rail layouts, 24 registry records; inspect captured frames for actual geometry")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("image", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--ram", type=int, default=1090)
    ap.add_argument("--pace", type=float, default=1)
    run(**vars(ap.parse_args()))
