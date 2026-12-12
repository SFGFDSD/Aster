#!/usr/bin/env python3
"""Offline T08. Verify Ctrl+L Chinese text reaches a different native field via
the guest clipboard, not a network query. Live file/browser Alt+Tab, F11/Esc,
paging, backspace and composition cancellation. File payloads checked after S5.
"""

from pathlib import Path
import argparse
from PIL import Image, ImageChops, ImageStat
from driver import VM, require, sha
from journey import snap, setup, webpage, DOCS, inspect


def delta(d, a, b, box):
    def crop(name):
        with Image.open(d / (name + ".png")) as im:
            return im.crop(box).convert("L")

    return ImageStat.Stat(ImageChops.difference(crop(a), crop(b))).mean[0]


def actions(u):
    u.keys("f2")
    u.wait(0.7)
    u.click(243, 289)
    u.click(440, 268)
    snap(u, "files")
    m = u.mark()
    u.click(439, 450)
    snap(u, "consent")
    u.keys("ret")
    webpage(u, m)
    u.move(220, 330)
    snap(u, "window", 1.5)
    u.keys("alt-tab")
    snap(u, "return-files", 0.85)
    u.keys("alt-tab")
    snap(u, "return-browser", 1.1)
    u.keys("f11")
    snap(u, "all-screen", 2)
    u.keys("esc")
    snap(u, "back", 1.7)
    u.keys("ctrl-l", "ctrl-spc")
    u.type("wodezuopix")
    u.keys("backspace", "n")
    snap(u, "address-ime")
    u.keys("1")
    snap(u, "address-committed")
    u.keys("ctrl-a", "ctrl-c")
    u.type("ni")
    snap(u, "uncommitted")
    # Switch with a pre-edit string; neither 'ni' nor its first candidate
    # should appear in the new editor. Language selection itself is global.
    u.keys("f3")
    snap(u, "no-composition")
    u.keys("ctrl-spc")
    u.type("from-address.txt")
    u.keys("tab", "ctrl-v")
    u.type("-")
    u.keys("ctrl-spc")
    u.type("shu")
    snap(u, "page-one")
    u.keys("equal")
    snap(u, "page-two")
    u.keys("minus")
    snap(u, "page-again")
    u.keys("esc")
    u.type("rawx")
    u.keys("backspace", "ret", "ctrl-spc", "ctrl-s")
    snap(u, "paste", 1.1)
    u.keys("ctrl-shift-s")
    u.wait(0.6)
    u.keys("ctrl-a")
    u.type("second.txt")
    snap(u, "save-as")
    u.keys("ret")
    snap(u, "second", 1)
    u.keys("alt-f4", "f1", "alt-f4")
    u.wait(1.3)
    u.keys("alt-f4")
    u.wait(0.9)
    u.power()


def run(img, d, ram, pace):
    h = sha(img)
    src = setup(img, d)
    w = d / "work"
    with VM(src, w, ram=ram, pace=pace) as u:
        actions(u)
    old = inspect(src)[2]
    s = inspect(w / "test.vdi")[2]
    for k in old.files:
        require(old.files[k] == s.files[k] and old.attrs[k] == s.attrs[k], "input tree changed")
    a = DOCS + b"from-address.txt"
    b = DOCS + b"second.txt"
    require(
        s.files.get(a) == s.files.get(b) == "我的作品-raw".encode() and s.attrs[a][1] != s.attrs[b][1],
        "address copy, composition or Save As",
    )
    print("PASS Chinese Ctrl+L -> clipboard -> note; cancel, raw Return; Save As has new ID")
    box = (110, 69, 1172, 672)
    diffs = [
        delta(w, "window", pic, box)
        for pic in ["return-files", "return-browser", "all-screen", "back"]
    ]
    print("Mean absolute luma change: Alt+Tab, return, F11, Esc", diffs)
    require(
        diffs[0] > 10 and diffs[1] < 3 and diffs[2] > 7 and diffs[3] < 3,
        "wrong active window or F11 restoration",
    )
    a, b = [delta(w, "page-one", pic, (192, 398, 709, 441)) for pic in ["page-two", "page-again"]]
    print("Candidate #2 and back vs #1", a, b)
    require(a > 1 and b < 0.4, "candidate page did not change or did not return")
    require(sha(img) == h, "input changed")
    print("PASS Alt+Tab, F11/Esc, candidate paging and unchanged project data")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
