#!/usr/bin/env python3
"""T08/09/14. Non-default controls, cold double-click, page resets and tab ceiling.
Drive only real keyboard/mouse events. Compare the paths visible in three images;
verify every file, hidden-entry bit, changed option, scratch note and source ID.
Use a new directory, a clean 0.10 VDI and default pointer speed. Review frames.
"""

from pathlib import Path
import argparse, struct
from PIL import Image, ImageChops, ImageStat
from driver import VM, require, sha
from journey import setup, inspect, snap, checked, DOCS
from desktop import letters


def settings(u):
    u.keys("f6")
    u.wait(0.8)
    for _ in range(2):
        u.click(997, 479)  # 12 -> 18 -> 0
    u.click(551, 604)  # larger labels
    snap(u, "square")
    u.click(272, 242)
    u.click(954, 421)  # reduced motion
    for y in (489, 526, 563):
        u.click(640, y)
    snap(u, "hide-files")
    u.click(272, 286)
    u.click(992, 205)
    u.click(992, 413)
    snap(u, "double-and-source")
    u.click(266, 414)
    u.click(992, 203)
    u.click(992, 372)
    u.click(992, 498)
    snap(u, "browser-defaults")
    u.keys("alt-f4")
    u.wait(0.7)
    u.click(55, 772)
    snap(u, "hidden")
    u.keys("esc")
    u.keys("f2")
    snap(u, "f2-direct")
    u.keys("alt-f4")
    u.keys("f1")
    snap(u, "home")
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def compare(u):
    def crop(name):
        with Image.open(u.dir / (name + ".png")) as im:
            return im.convert("RGB").crop((218, 85, 1020, 169))

    def err(a, b):
        return sum(ImageStat.Stat(ImageChops.difference(crop(a), crop(b))).mean) / 3

    same = err("inbox", "first-click")
    changed = err("inbox", "double-click")
    print("Title and path pixels: first click, double click", same, changed)
    require(same < 0.14 and changed > same + 0.22, "click and open were not distinct")


def cold(u):
    u.keys("f2")
    u.wait(0.75)
    u.click(248, 290)
    snap(u, "inbox", 1)
    u.click(448, 266)
    snap(u, "first-click", 1)
    u.message("two PS/2 clicks, 180 ms apart")
    for b in (1, 0, 1, 0):
        u.send("mouse_button " + str(b))
        u.wait(0.09)
    snap(u, "double-click", 1)
    compare(u)
    u.keys("alt-f4", "f6")
    u.wait(0.65)
    for page, y in [("windows", 244), ("files", 285)]:
        u.click(269, y)
        snap(u, page + "-cold")
        u.click(922, 143)
        snap(u, "reset-" + page)
        u.keys("ret")
        snap(u, "restored-" + page, 0.9)
    u.keys("alt-f4")
    u.wait(0.75)
    u.keys("f2")
    u.wait(0.75)
    u.click(241, 287)
    u.click(450, 268)
    snap(u, "single-open")
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def ceiling(u):
    # Start a dirty editor before opening two real browser windows. The
    # 15th request must not replace a tab or touch the native window.
    u.keys("f3")
    u.wait(0.7)
    u.type("ceiling.txt")
    u.keys("tab")
    letters(u)
    u.keys("f1")
    u.wait(0.7)
    u.keys("ctrl-n")
    snap(u, "second-browser", 0.9)
    u.keys(*(["ctrl-t"] * 12))
    snap(u, "fourteen")
    u.keys("ctrl-t")
    snap(u, "fifteenth", 0.34)
    u.keys("ctrl-w", "ctrl-t")
    snap(u, "reuse", 0.6)
    u.keys("alt-f4", "alt-f4", "f3")
    snap(u, "editor")
    u.keys("ctrl-s")
    snap(u, "note-saved", 0.9)
    u.keys("alt-f4")
    u.wait(0.7)
    u.power()


def read(d, original, stage):
    s = inspect(d / "test.vdi")[2]
    for name, v in original.files.items():
        require(s.files[name] == v and s.attrs[name] == original.attrs[name], "sample changed")
    prefs = struct.unpack("<52i", checked(s, "Prefs")[:208])
    print(
        stage,
        "round, double, label, search, bookmarks, download, hide, editor, reduce:",
        prefs[3],
        prefs[7],
        prefs[24],
        prefs[27],
        prefs[30],
        prefs[32],
        prefs[33:36],
        prefs[48],
        prefs[50],
    )
    require(
        prefs[3] == 0 and prefs[24] == 1 and prefs[27] == 1 and prefs[30] == 1 and prefs[32] == 1,
        "unrelated options",
    )
    if stage == "work":
        require(
            prefs[7] == prefs[48] == prefs[50] == 1 and prefs[33:36] == (2, 30, 10),
            "settings not active",
        )
    else:
        require(
            prefs[7] == prefs[48] == prefs[50] == 0 and prefs[33:36] == (0, 28, 8),
            "incorrect group reset",
        )
    if stage == "ceiling":
        require(s.files.get(DOCS + b"ceiling.txt") == "FoldJS".encode(), "dirty note lost")
    print("PASS option payloads and original identities, times, bytes", stage)


def run(image, d, ram, pace):
    h = sha(image)
    src = setup(image, d)
    orig = inspect(src)[2]
    for name, act, rtc in [
        ("work", settings, "2024-02-29T04:00:00"),
        ("cold", cold, "2024-02-29T16:00:00"),
        ("ceiling", ceiling, "utc"),
    ]:
        folder = d / name
        with VM(src, folder, ram=ram, pace=pace, wall=rtc) as u:
            act(u)
        read(folder, orig, name)
        src = folder / "test.vdi"
    require(sha(image) == h, "input image changed")
    print("PASS S5 and data; review desktop, noon/midnight labels and 15th tab message separately")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
