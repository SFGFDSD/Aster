#!/usr/bin/env python3
"""T01/T10. Two controlled pages, reordered tabs, mouse wheel, mute UI,
middle close, restore and a round trip through the Aster TSV file picker.
TCG only. The site emits no audio: this does NOT check per-tab audio output.
"""

from pathlib import Path
import argparse
from driver import VM, require, sha
from downloads import HOME, visit, fixture
from focus import delta
from journey import inspect, DOCS, checked, snap, save_book

NEXT = HOME + "next"


def more(u, row):
    u.click(1060, 161)
    if row == 0:
        snap(u, "exchange-menu")
    u.click(1110, 184 + 31 * row)
    u.wait(0.6)


def run(image, d, ram, pace):
    original = sha(image)
    s = inspect(image, empty_ok=True)[2]
    require(not s.files and not s.generation, "new, empty disk only")
    d.mkdir(mode=0o700)
    with fixture(d / "http.log"), VM(image, d / "work", ram=ram, net=True, pace=pace) as u:
        u.until("IPv4 10.0.2.15")
        u.keys("f6")
        u.wait(0.8)
        u.click(266, 415)
        u.click(1000, 285)
        u.keys("alt-f4", "f1")
        u.wait(0.8)
        visit(u)
        save_book(u, "Zulu", "Lab")
        visit(u, NEXT, fresh=True)
        save_book(u, "Able", "Lab")
        snap(u, "second")
        u.click(416, 64, 2)
        snap(u, "mute-menu")
        m = u.mark()
        u.click(478, 149)
        u.until("btn=1 win=0 a=322 k=1", m, 8)
        snap(u, "muted")
        u.drag(416, 64, 226, 64)
        snap(u, "swapped")
        m = u.mark()
        u.click(226, 64)
        u.until("btn=1 win=0 a=302 k=1", m, 8)
        u.click(226, 64, 2)
        snap(u, "unmute-menu")
        u.click(289, 149)
        u.move(225, 64)
        snap(u, "before-wheel")
        u.wheel(1)
        snap(u, "after-wheel", 0.8)
        m = u.mark()
        u.click(416, 64, 4)
        u.until("btn=4 win=0 a=302 k=0", m, 8)
        snap(u, "one")
        m = u.mark()
        u.keys("ctrl-shift-t")
        u.until("finished 10.0.2.2 win=0", m, 42)
        snap(u, "restored", 1)
        diffs = [
            delta(u.dir, "before-wheel", key, (141, 175, 954, 499))
            for key in ("after-wheel", "one", "restored")
        ]
        print("center luma MAD vs second page: wheel, close, restore", diffs, flush=True)
        u.keys("ctrl-shift-o")
        snap(u, "before-sort")
        more(u, 0)
        snap(u, "sorted")
        more(u, 3)
        snap(u, "exported")
        for i in range(2):
            u.click(1144, 219)
            u.keys("ret")
            snap(u, "deleted-" + str(i + 1))
        for i in range(2):
            more(u, 2)
            u.wait(0.85)
            u.click(245, 324)
            snap(u, "pick-" + str(i + 1))
            u.click(441, 266)
            snap(u, "imported-" + str(i + 1), 0.85)
        u.keys("esc")
        u.wait(0.8)
        u.power()
    src = d / "work/test.vdi"
    a = inspect(src)[2]
    expected = ("# Aster Bookmarks 1\n" + NEXT + "\tAble\tLab\n" + HOME + "\tZulu\tLab\n").encode()
    files = {
        k: v
        for k, v in a.files.items()
        if k.startswith(DOCS + b"Outbox/Bookmarks-") and k.endswith(b".tsv")
    }
    require(list(files.values()) == [expected], "sorted export not exact")
    books, session = checked(a, "Bookmarks"), checked(a, "Session")
    require(len(books) == len(session) == 4608, "duplicate or lost bookmark/tab")
    for j, (url, title) in enumerate([(NEXT, "Able"), (HOME, "Zulu")]):
        section = slice(j * 2304, (j + 1) * 2304)
        addr = url.encode() + b"\0"
        require(
            addr in session[section]
            and addr in books[section]
            and title.encode() + b"\0" in books[section]
            and b"Lab\0" in books[section],
            "wrong records or order",
        )
    with VM(src, d / "cold", ram=ram, pace=pace) as u:
        u.keys("f1")
        snap(u, "order", 1.3)
        u.keys("ctrl-shift-o")
        snap(u, "two", 0.8)
        u.power()
    b = inspect(d / "cold/test.vdi")[2]
    require(
        sha(image) == original
        and checked(b, "Bookmarks") == books
        and all(a.attrs[k] == b.attrs[k] and b.files[k] == v for k, v in files.items()),
        "cold or input data changed",
    )
    require(diffs[0] > 2 and diffs[1] < 0.5 and diffs[2] > 2, "unexpected page after action")
    print(
        "PASS tab order, wheel, middle close, reopen, TSV export, order and duplicate handling after S5. Check the menu labels separately."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
