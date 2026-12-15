#!/usr/bin/env python3
"""Binary preview is selectable but not writable. Combining marks, CRLF and
non-ASCII selections must not be split in a real PrismFS text document.
Only use an isolated clean guest and a new folder.
"""

import argparse
import subprocess
import sys
from pathlib import Path
from driver import VM, require, sha
from journey import R, DOCS, snap, inspect


def open_file(u, name):
    u.keys("f2")
    u.wait(0.85)
    u.keys("ctrl-shift-f", "ctrl-a")
    u.type(name)
    u.keys("ret")
    u.wait(2.1)
    u.keys("down", "ret")
    snap(u, name.split(".")[0], 1.04)


def run(image, out, ram, pace):
    out.mkdir(mode=0o700)
    h = sha(image)
    raw = out / "peek.txt"
    raw.write_bytes(b"AB\x00CD\xff")
    txt = out / "accent.txt"
    sample = "A\u0301北京\r\nΩ".encode()
    txt.write_bytes(sample)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", raw, txt],
        check=True,
    )
    src = out / "input/Aster-0.12.0-dev.1.vdi"
    base = inspect(src)[2]
    with VM(src, out / "work", ram=ram, pace=pace) as u:
        open_file(u, raw.name)
        u.keys("ctrl-home", *(["shift-right"] * 6))
        snap(u, "range")
        u.click(390, 237, 2)
        snap(u, "read-menu")
        u.click(442, 260)
        u.wait(0.55)
        u.keys("ctrl-x", "ctrl-v", "delete", "backspace", "x", "ctrl-s")
        snap(u, "protected")
        u.keys("alt-f4")
        u.wait(0.65)
        u.keys("f3")
        u.wait(0.82)
        u.type("pasted.txt")
        u.keys("tab", "ctrl-v", "ctrl-s")
        snap(u, "pasted", 0.9)
        u.keys("alt-f4")
        u.wait(0.83)
        open_file(u, txt.name)
        u.keys("ctrl-home", "shift-right")
        snap(u, "accent-pair")
        u.keys("ctrl-c", "ctrl-end", "ret", "ctrl-v")
        snap(u, "added")
        u.keys("backspace", "ctrl-z", "ctrl-home", "right", "shift-right", "shift-right")
        snap(u, "chinese")
        u.keys("ctrl-c", "ctrl-end", "ctrl-v", "ctrl-s")
        snap(u, "saved", 1.2)
        u.power()
    s = inspect(out / "work/test.vdi")[2]
    k = DOCS + b"Inbox/peek.txt"
    t = DOCS + b"Inbox/accent.txt"
    v = DOCS + b"pasted.txt"
    print("received", s.files.get(v), s.files.get(t))
    require(
        s.files[k] == base.files[k] == raw.read_bytes() and s.attrs[k] == base.attrs[k],
        "modified raw preview",
    )
    require(s.files.get(v) == b"OFFSET", "failed to copy read-only preview")
    require(
        s.files.get(t) == sample + "\nA\u0301北京".encode(),
        "split grapheme, changed CRLF or wrong selection",
    )
    require(sha(image) == h, "original changed")
    print("PASS read-only copy, combining mark, undo, Chinese Shift selection and exact CRLF bytes")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
