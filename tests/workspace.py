#!/usr/bin/env python3
"""T06/T08. All eight border owners, narrow-column scroll, Esc, two folder
windows, Ctrl+drag in a single personal volume, snap previews, Peek, F12.
The assertions verify input dispatch, the restored frame and the *whole* tree.
Review the photographs of the virtual display to check geometry and clipping.
"""

from pathlib import Path
import argparse, re
from PIL import Image, ImageChops, ImageStat
from driver import VM, require, sha
from journey import setup, snap, inspect, NAME, DOCS


def diff(d, a, b):
    def frame(k):
        with Image.open(d / (k + ".png")) as im:
            return im.convert("RGB").crop((94, 102, 1198, 555))

    return sum(ImageStat.Stat(ImageChops.difference(frame(a), frame(b))).mean) / 3


def resize(u):
    u.keys("f2")
    snap(u, "frame")
    # Bring all four edges in 16 px; expand 8 px per corner to return to start.
    for x, y, a, b, k in [
        (184, 355, 200, 355, 1),
        (1096, 356, 1080, 356, 2),
        (603, 82, 603, 98, 4),
        (603, 664, 603, 648, 8),
        (200, 98, 192, 90, 5),
        (1080, 90, 1088, 82, 6),
        (192, 648, 184, 656, 9),
        (1088, 656, 1096, 664, 10),
    ]:
        m = u.mark()
        u.drag(x, y, a, b, "edge-" + str(k))
        u.until(r"btn=1 win=1 a=3 k=" + str(k) + r"$", m, 4)
    snap(u, "frame-again")
    require(diff(u.dir, "frame", "frame-again") < 1.4, "unbalanced geometry")
    u.click(240, 288)
    u.click(440, 267)
    u.click(438, 267)
    u.drag(1095, 412, 783, 412)
    snap(u, "narrow")
    m = u.mark()
    u.drag(425, 614, 740, 614)
    u.until("btn=1 win=1 a=105 k=0", m, 4)
    snap(u, "scrolled")
    m = u.mark()
    u.drag(590, 285, 420, 256, "scrolled-gap", cancel=True)
    u.until("btn=1 win=1 a=101", m, 4)
    snap(u, "after-escape")
    u.drag(783, 416, 1095, 416)
    u.click(243, 289)
    snap(u, "inbox")


def split(u):
    u.keys("ctrl-n")
    snap(u, "second")
    u.click(264, 347)
    u.drag(544, 128, 1278, 355, "preview-right")
    u.drag(344, 104, 2, 337, "preview-left")
    snap(u, "two-windows")
    u.move(1274, 775)
    snap(u, "peek", 1.1)
    u.move(602, 690)
    snap(u, "after-peek", 0.7)
    gone = diff(u.dir, "two-windows", "peek")
    back = diff(u.dir, "two-windows", "after-peek")
    print("Peek and restored frame, mean absolute RGB differences", gone, back)
    require(gone > 7 and back < 2.5, "peek or restore")
    u.keys("f12")
    snap(u, "f12")
    u.keys("f12")
    snap(u, "after-f12")
    require(
        diff(u.dir, "two-windows", "f12") > 7 and diff(u.dir, "two-windows", "after-f12") < 2.5, "F12"
    )
    u.drag(255, 186, 989, 319, "cancel-preview", cancel=True)
    snap(u, "drop-cancelled")
    u.move(254, 188)
    u.message("hold Ctrl for copy")
    u.send("sendkey ctrl 2400")
    u.wait(0.14)
    m = u.mark()
    u.button(1)
    u.move(903, 356)
    u.shot("copy-cursor")
    u.button(0)
    u.until(r"btn=1 win=1 a=102 k=0", m, 5)
    u.until(r"btn=0 win=6 a=101", m, 5)
    snap(u, "copied", 4)
    u.keys("alt-tab")
    snap(u, "other-focus")
    u.drag(934, 20, 1278, 2, "corner")
    snap(u, "quarter")
    u.keys("alt-f4", "alt-f4")
    u.wait(0.6)
    u.power()


def check(src, d):
    before = inspect(src)[2]
    after = inspect(d / "test.vdi")[2]
    a = DOCS + ("Inbox/" + NAME).encode()
    b = DOCS + ("Outbox/" + NAME).encode()
    keys = {k for k in before.files if k == a or k.startswith(a + b"/")}
    copied = {b + k[len(a) :] for k in keys}
    require(
        len(keys) == 14 and copied == {k for k in after.files if k.startswith(DOCS + b"Outbox/")},
        "unexpected items",
    )
    for k in keys:
        t = b + k[len(a) :]
        require(
            after.attrs[k] == before.attrs[k] and after.files[t] == after.files[k] == before.files[k],
            "content or source changed",
        )
        require(
            after.attrs[t][0] == before.attrs[k][0] and after.attrs[t][1] != after.attrs[k][1],
            "copy date or object ID",
        )
    log = (d / "serial.log").read_text(errors="replace")
    require(not re.search("WebKitWebProcess", log), "desktop invoked browser")
    print(
        "PASS all eight resize hit regions, Peek and F12, cross-window Ctrl+drag; 14 source entries and 14 new identities with same bytes and mtimes. WebKit not started."
    )


def run(image, d, ram, pace):
    h = sha(image)
    src = setup(image, d)
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        resize(u)
        split(u)
    check(src, d / "work")
    require(sha(image) == h, "original changed")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
