#!/usr/bin/env python3
"""Offline native DISPI + live WebKit/layout test. QEMU std VGA requires X%8==0.
This tests manual modes, not VirtualBox size hints or host clipboard service.
"""

import sys, subprocess, argparse
from pathlib import Path
from PIL import Image
from driver import VM, sha, require
from journey import DOCS, inspect, webpage, snap, R


def run(image, out, pace):
    before = sha(image)
    out.mkdir(mode=0o700)
    page = R / "examples/Window.html"
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", page], check=True
    )
    (disk,) = (out / "input").glob("*.vdi")
    test = out / "live"
    with VM(disk, test, ram=1064, pace=pace) as u:
        size = (1280, 800)

        def shot(name, delay=1.6):
            u.wait(delay)
            u.send("screendump frame.ppm")
            p = test / "frame.ppm"
            with Image.open(p) as im:
                print("frame", name, im.size, flush=True)
                require(im.size == size, "unexpected framebuffer")
                im.save(test / (name + ".png"))
            p.unlink()

        def change(coords, w, h, name, pct=100):
            nonlocal size
            m = u.mark()
            if coords:
                u.click(*coords)
            else:
                u.keys("ctrl-alt-0")
            u.until(
                r"\[desk\] native="
                + str(w)
                + "x"
                + str(h)
                + " logical="
                + str(w * 100 // pct)
                + "x"
                + str(h * 100 // pct),
                m,
                14,
            )
            u.x = u.x * w // size[0]
            u.y = u.y * h // size[1]
            size = w, h
            shot(name, 1.54)

        u.keys("f2")
        u.wait(0.7)
        u.click(250, 287)
        u.wait(0.7)
        m = u.mark()
        u.click(437, 269)
        u.wait(0.68)
        u.keys("ret")
        webpage(u, m)
        shot("first")
        u.click(1117, 63)
        shot("max")
        u.keys("ctrl-alt-d")
        shot("settings", 0.7)
        change((931, 376), 2560, 1440, "wide")
        u.keys("alt-f4")
        shot("max-at-2k")
        u.keys("f11")
        shot("full-at-2k", 2.1)
        change(None, 1280, 800, "full-reset")
        u.wait(1.3)
        m = u.mark()
        u.click(134, 378)
        shot("reported")
        u.until(r"download.*received=", m, 7)
        u.keys("f11", "f2")
        shot("files")
        u.drag(557, 106, 1277, 390, "snap-preview")
        shot("docked")
        u.keys("ctrl-alt-d")
        u.wait(0.7)
        change((726, 377), 1920, 1080, "right-wide")
        u.keys("alt-f4")
        shot("split")
        change(None, 1280, 800, "right-reset")
        u.keys("f6")
        shot("look", 0.7)
        u.keys('right','right','right','right','down','down','down','2');u.wait(.95);u.keys('ret')
        shot("scale-110")
        u.keys("ctrl-alt-d")
        shot("small-settings", 0.82)
        change((570, 367), 1024, 768, "small")
        change(None, 1280, 800, "again-110", 110)
        u.keys("f6")
        shot("look-110", 0.6)
        u.keys('left','right','down','down','down','3');u.wait(.95);u.keys('ret')
        shot("scale-120")
        u.keys("ctrl-alt-d")
        shot("settings-120", 0.6)
        change((770, 366), 1920, 1080, "wide-120", 120)
        change(None, 1280, 800, "again-120", 120)
        u.keys("f12")
        u.wait(0.6)
        u.click(53, 768)
        u.click(563, 695)
        shot("power-scale", 0.8)
        u.keys("ret")
    after = inspect(test / "test.vdi")[2]
    require(
        sha(image) == before and after.files[DOCS + b"Inbox/Window.html"] == page.read_bytes(),
        "originals changed",
    )
    rows = after.files[DOCS + b"Downloads/Viewport.txt"]
    print(rows)
    (out / "Viewport.txt").write_bytes(rows)
    for pair in [b"2560x1440   2560x1440", b"1280x800   1280x800"]:
        require(pair in rows.splitlines(), "WebKit viewport + screen size not reflected")
    with VM(test / "test.vdi", out / "cold", ram=1064, pace=pace) as u:
        u.until(r"desktop ready 1066x666")
        u.keys("ctrl-alt-d")
        snap(u, "small-settings", 0.86)
        u.keys("f6")
        u.wait(0.59)
        u.keys('right','right','right','right','down','down','down','1');u.wait(.94);u.keys('ret')
        snap(u, "default")
        u.power()
    require(sha(image) == before, "source disk changed")
    print("PASS native modes, live viewport + screen, scaling separate, cold start")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--pace", type=float, default=1)
    run(**vars(p.parse_args()))
