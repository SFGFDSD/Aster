#!/usr/bin/env python3
"""WebKit edit commands against Window.html, using Notes as the other endpoint.

TCG, no NIC, no clipboard wire or JS injection. Use only an unbooted Aster
0.12.0-dev.1 reference VDI. Screenshots are separate from the exact S5 readback.
Use selection.py as well for real keystrokes and a non-editable selection.
"""

from pathlib import Path
import argparse
import subprocess
import sys
from PIL import Image
from driver import VM, sha, require
from journey import DOCS, inspect, webpage, snap, R


ORIGINAL = "Fold 窗沿\n测试中文"
ADDED = ORIGINAL + "\na20"


def command(u, row, label):
    # The point is inside the first line even when the whole field is selected.
    m = u.mark()
    u.click(193, 346, 2)
    u.until(r"\[context\] browser fallback win=0 flags=", m, 12)
    snap(u, label + "-menu")
    u.click(244, 367 + row * 31)
    u.move(672, 425)
    snap(u, label, 1.0)


def exercise(u):
    u.keys("f2")
    u.wait(0.75)
    u.click(246, 289)
    snap(u, "inbox")
    u.click(437, 268)
    snap(u, "source", 0.87)
    u.keys("ctrl-a", "ctrl-c", "alt-f4")
    u.wait(0.86)
    m = u.mark()
    u.click(437, 304)
    snap(u, "consent")
    u.keys("ret")
    webpage(u, m)
    u.click(241, 361)
    u.move(672, 425)
    snap(u, "empty", 1.13)
    command(u, 2, "paste")
    u.keys("ret", "a", "2", "0", "ctrl-a")
    snap(u, "selected", 0.82)
    command(u, 0, "copy")
    u.keys("f3")
    u.wait(0.92)
    u.type("round.txt")
    u.keys("tab", "ctrl-v", "ret", "ctrl-s")
    snap(u, "first")
    # Replace the clipboard by the same text plus one extra line ending.
    # If Cut leaves the clipboard unchanged, the final byte count is wrong.
    u.keys("ctrl-a", "ctrl-c", "alt-tab")
    u.wait(0.88)
    u.keys("ctrl-a")
    snap(u, "again")
    command(u, 1, "cut")
    u.keys("alt-tab")
    u.wait(0.82)
    u.keys("ctrl-end", "ctrl-v", "ctrl-s")
    snap(u, "readback", 0.89)
    u.power()


def run(image, out, pace):
    digest = sha(image)
    out.mkdir(mode=0o700)
    source = out / "A.txt"
    source.write_bytes(ORIGINAL.encode("utf-8"))
    page = R / "examples/Window.html"
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", source, page],
        check=True,
    )
    (disk,) = (out / "input").glob("*.vdi")
    test = out / "work"
    with VM(disk, test, ram=1064, pace=pace) as u:
        exercise(u)
    state = inspect(test / "test.vdi")[2]
    for path in (source, page):
        require(state.files[DOCS + b"Inbox/" + path.name.encode()] == path.read_bytes(), path.name)
    got = state.files.get(DOCS + b"round.txt")
    print("Bytes saved in Notes:", repr(got))
    require(got == (ADDED + "\n" + ADDED).encode("utf-8"), "missing or extra clipboard data")

    def rows(frame):
        with Image.open(test / (frame + ".png")) as im:
            require(im.size == (1280, 800), "unexpected resolution")
            rgb = im.convert("RGB")
            require(rgb.getpixel((558, 438)) == (35, 56, 76), "wrong field")
            # Exclude the caret on the left and the mask near the pointer.
            return rgb.crop((180, 333, 352, 423)).tobytes()

    require(rows("paste") != rows("empty") == rows("cut"), "unchanged Paste or missing Cut")
    require(sha(image) == digest, "source image changed")
    print("PASS Window.html menu Paste, Copy and Cut; both results in one saved note after S5.")
    print("No VirtualBox host service or real website involved.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.pace)
