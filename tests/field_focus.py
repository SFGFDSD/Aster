#!/usr/bin/env python3
"""Keyboard star focus, rename and Notes. Synthetic input only, no network.
Double clicks are two real PS/2 sequences. Check the committed bytes after S5;
the screenshots of the selection and caret remain available for inspection.
"""

import sys
import subprocess
from pathlib import Path as P
from driver import VM, require, sha
from journey import snap, inspect, DOCS, R


def twice(u, x, y):
    u.move(x, y)
    u.message("double press")
    for n in (1, 0, 1, 0):
        u.send("mouse_button " + str(n))
        u.wait(0.078)
    u.wait(0.61)


TEXT = "中文片段，另一个\ncafe\u0301 blue\nword / night"


def run(image, out):
    p = P(image)
    d = P(out)
    d.mkdir()
    before = sha(p)
    source = d / "fields.txt"
    source.write_bytes(TEXT.encode())
    subprocess.run([sys.executable, R / "tools/transfer.py", "import", p, d / "input", source], check=True)
    seed = d / "input/Aster-0.12.0-dev.1.vdi"
    with VM(seed, d / "live", ram=1160) as u:
        u.move(31, 772)
        snap(u, "hover", 3.45)
        m = u.mark()
        u.keys("ctrl-alt-s")
        u.until(r"\[shell\] star focused", m, 4)
        snap(u, "focus")
        u.keys("ret")
        u.until(r"\[shell\] star activated", m, 5)
        u.wait(0.91)
        u.type("notes")
        u.keys("down")
        snap(u, "search")
        u.keys("ret")
        u.wait(0.92)
        u.type("first-name.txt")
        snap(u, "name")
        twice(u, 451, 190)
        snap(u, "replace-name")
        m = u.mark()
        u.keys("ctrl-alt-s")
        u.until(r"\[shell\] star focused", m, 6)
        snap(u, "focus-over-selection")
        u.keys("esc")
        u.until(r"\[shell\] star cancelled", m, 4)
        u.wait(0.5)
        u.type("words.txt")
        u.keys("tab")
        u.type("alpha beta gamma")
        snap(u, "text")
        twice(u, 405, 234)
        snap(u, "word")
        u.type("cat")
        u.keys("ctrl-s")
        snap(u, "saved")
        u.keys("ctrl-z")
        snap(u, "undo")
        u.keys("ctrl-y")
        snap(u, "redo")
        u.drag(346, 235, 380, 235)
        snap(u, "drag")
        u.keys("shift-right")
        snap(u, "shift")
        u.click(353, 235, 2)
        snap(u, "right")
        u.keys("esc")
        u.wait(0.43)
        twice(u, 615, 140)
        snap(u, "maximize")
        twice(u, 550, 23)
        snap(u, "restore")
        u.keys("alt-f4")
        u.wait(0.93)
        u.keys("f2")
        u.wait(0.81)
        u.click(250, 288)
        u.wait(0.73)
        u.click(440, 268)
        snap(u, "mixed", 1.05)
        twice(u, 359, 234)
        snap(u, "han")
        u.type("sea")
        snap(u, "han-change")
        twice(u, 361, 255)
        snap(u, "accent")
        u.type("hill")
        snap(u, "accent-change")
        u.keys("ctrl-z", "ctrl-y", "ctrl-s")
        snap(u, "committed", 0.94)
        u.keys("f6")
        u.wait(1.1)
        u.click(268, 271)
        snap(u, "input")
        u.click(978, 452)
        snap(u, "option")
        u.keys("alt-f4")
        u.wait(0.8)
        twice(u, 366, 234)
        snap(u, "all")
        u.type("x")
        snap(u, "whole")
        u.keys("ctrl-z", "ctrl-s")
        snap(u, "restored")
        u.keys("alt-f4", "alt-f4")
        u.wait(0.98)
        u.power()
    data = inspect(d / "live/test.vdi")[2].files
    require(
        data.get(DOCS + b"words.txt") == b"alpha cat gamma",
        "launch, rename, focus return, word or undo failed",
    )
    require(
        data.get(DOCS + b"Inbox/fields.txt") == "sea，另一个\nhill blue\nword / night".encode(),
        "expected two intact replacements and undo",
    )
    require(sha(p) == before and source.read_bytes() == TEXT.encode(), "input changed")
    print(
        "PASS star, field replacement, Notes Latin/Han/combining mark, undo and intact output bytes; inspect screenshots"
    )


if __name__ == "__main__":
    run(*sys.argv[1:])
