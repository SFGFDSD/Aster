#!/usr/bin/env python3
"""A multiselect session is not a promise to return the surviving rows.
Move one of two photos while the dialog is open, check S5 bytes, undo in a
cold guest, close the requesting window, then obtain a new, ordered receipt.
PS/2 only, on isolated disks; never directly edit the files on a running disk.
"""

from pathlib import Path
import argparse, sys, subprocess
from driver import VM, sha, require
from journey import DOCS, inspect, snap, webpage, R
from pair import MANY, create

INBOX = DOCS + b"Inbox/"
PHOTOS = INBOX + "图 片/".encode()


def open_page(u):
    m = u.mark()
    u.click(441, 305)
    u.wait(0.7)
    u.keys("ret")
    webpage(u, m)
    u.wait(0.86)


def choose(u, label):
    m = u.mark()
    u.click(314, 317)
    u.until(r"\[picker\] open win=0 multiple=1", m, 10)
    u.wait(0.64)
    u.click(267, 312)
    u.wait(0.44)
    u.click(452, 292)
    u.wait(0.46)
    u.click(453, 324)
    u.click(454, 363)
    snap(u, label)
    require("submitted" not in u.text()[m:], "premature handoff")
    return m


def source(u):
    u.keys("f2")
    u.wait(0.72)
    u.click(245, 287)
    u.wait(0.7)


def cut(u):
    u.click(1010, 492)
    u.move(440, 303)
    u.send("sendkey ctrl 650")
    u.wait(0.1)
    u.button(1)
    u.button(0)
    u.wait(0.3)
    u.keys("ctrl-x")
    u.wait(0.51)


def paste(u):
    m = u.mark()
    u.keys("ctrl-v")
    u.until("Prism commit", m, 12)
    u.wait(0.95)


def run(image, out, pace):
    original = sha(image)
    out.mkdir(mode=0o700)
    photos = create(out / "sample") / "图 片"
    subprocess.run(
        [
            sys.executable,
            R / "tools/transfer.py",
            "import",
            image,
            out / "input",
            R / "examples/Pair.html",
            photos,
        ],
        check=True,
    )
    (p,) = (out / "input").glob("*.vdi")
    before = inspect(p)[2]
    with VM(p, out / "move", ram=1056, pace=pace) as u:
        source(u)
        open_page(u)
        m = choose(u, "both")
        u.keys("f2")
        u.wait(0.8)
        u.click(436, 269)
        u.wait(0.64)
        cut(u)
        snap(u, "cut")
        u.keys("backspace")
        u.wait(0.65)
        paste(u)
        snap(u, "moved")
        u.keys("alt-tab")
        snap(u, "invalid")
        u.keys("ret")
        snap(u, "not-submitted")
        require("submitted" not in u.text()[m:], "sent a shortened or stale selection")
        u.keys("esc")
        u.until("cancelled count=0", m, 6)
        snap(u, "no-receipt")
        u.power()
    moved = out / "move/test.vdi"
    mid = inspect(moved)[2]
    a, b = PHOTOS + b"2.jpg", INBOX + b"2.jpg"
    require(
        a not in mid.files and mid.files[b] == before.files[a] and mid.attrs[b] == before.attrs[a],
        "file not moved intact",
    )
    require(not any(k.startswith(DOCS + b"Downloads/") for k in mid.files), "unexpected download")
    print(
        "PASS moved 2.jpg to Inbox while two files selected: same bytes, mtime and ID, no submission",
        flush=True,
    )
    with VM(moved, out / "return", ram=1056, pace=pace) as u:
        source(u)
        snap(u, "cold")
        cut(u)
        u.click(435, 269)
        u.wait(0.7)
        paste(u)
        snap(u, "put-back")
        u.keys("backspace")
        u.wait(0.63)
        open_page(u)
        m = choose(u, "armed")
        u.click(1161, 62)
        u.until("cancelled count=0", m, 10)
        snap(u, "closed", 1.13)
        require(
            "submitted" not in u.text()[m:] and u.text()[m:].count("cancelled count=0") == 1,
            "owner close",
        )
        u.keys("f2")
        u.wait(0.67)
        open_page(u)
        m = choose(u, "reopened")
        u.keys("ret")
        u.until("submitted count=2", m, 8)
        snap(u, "receipt", 1.43)
        u.click(550, 318)
        u.until("received=61 expected=61", m, 9)
        u.wait(1.3)
        u.power()
    end = inspect(out / "return/test.vdi")[2]
    require(
        b not in end.files and end.files.get(DOCS + b"Downloads/Pair.txt") == MANY,
        "wrong order or missing files",
    )
    for k, v in before.files.items():
        if k.startswith(INBOX) and v is not None:
            require(end.files[k] == v and end.attrs[k] == before.attrs[k], "original changed")
    log = (out / "return/serial.log").read_text(errors="replace")
    require(
        sha(image) == original
        and log.count("[picker] submitted") == 1
        and log.count("[picker] open") == 2,
        "wrong count or input changed",
    )
    print(
        "PASS cold undo, close owner with armed selection, fresh request, 61 byte ordered receipt, unchanged source files"
    )


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__)
    for key in ("image", "out"):
        a.add_argument(key, type=Path)
    a.add_argument("--pace", type=float, default=1)
    run(**vars(a.parse_args()))
