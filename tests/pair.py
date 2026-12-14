#!/usr/bin/env python3
"""File chooser acceptance. Isolated PS/2 input, two real file downloads,
no network or in-guest back doors. Optional third-party local page is NOT shipped.
"""

import argparse, sys, subprocess, zlib, json
from PIL import Image, ImageChops, ImageStat
from pathlib import Path
from driver import VM, sha, require
from journey import inspect, DOCS, snap, webpage, R
from sample import create

ORIGINAL = "4d2a532fa34d553db73878bd77b262a53f8ec29943c48538405b88ec5746d303"
MANY = b"mode=many\ncount=2\n2.jpg 11581 ebddba7e\n10.jpg 11848 888773b2\n"
ONE = b"mode=one\ncount=1\n10.jpg 11848 888773b2\n"


def verify_reader(test, photos):
    """Compare a 814 x 424 region of real pixels to all three candidates.
    Only the pinned offline page in the default 1280 x 800 VM uses this scale.
    An icon, two placeholders, or one photo repeated cannot satisfy the check.
    """
    report = {}
    for step in (2, 10):
        with Image.open(test / f"item-{step}.png") as png:
            require(png.size == (1280, 800), "wrong mode for this reader")
            actual = png.convert("RGB").crop((235, 203, 1049, 627))
        errors = {}
        for n in (1, 2, 10):
            with Image.open(photos / f"{n}.jpg") as jpg:
                sample = (
                    jpg.convert("RGB")
                    .resize((900, 563), Image.Resampling.BILINEAR)
                    .crop((42, 27, 856, 451))
                )
            delta = ImageChops.difference(actual, sample)
            errors[n] = round(sum(ImageStat.Stat(delta).mean) / 3, 4)
        report[step] = errors
        print("Viewer", step, "mean absolute RGB error, 0–255:", errors)
    (test / "comparison.json").write_text(json.dumps(report, indent=2) + "\n")
    for step, errors in report.items():
        require(
            errors[step] < 4 and all(v > 10 for n, v in errors.items() if n != step),
            "reader did not show both expected pictures; inspect frames",
        )


def run(image, out, case, fixtures=None, page=None, pace=1, ram=1040, button=False):
    digest = sha(image)
    out.mkdir(mode=0o700)
    app = case == "app"
    real = case == "web"
    if fixtures:
        photos = fixtures / "图 片"
    else:
        photos = create(out / "sample") / "图 片"
    single = page if real else R / "examples/Pair.html"
    require(
        single
        and sha(single)
        == (
            ORIGINAL if real else "9b0f9c57d7726e2af44e25d9d03e59c9d9df96f0045b399fd3dcf630d033a270"
        ),
        "page bytes differ",
    )
    for n, size, crc in [(1, 13008, 0x0331F0C4), (2, 11581, 0xEBDDBA7E), (10, 11848, 0x888773B2)]:
        b = (photos / f"{n}.jpg").read_bytes()
        require((len(b), zlib.crc32(b)) == (size, crc), "fixture mismatch")
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", single, photos],
        check=True,
    )
    (p,) = (out / "input").glob("*.vdi")
    before = inspect(p)[2]
    test = out / "run"
    with VM(p, test, ram=ram, pace=pace) as u:
        u.keys("f2")
        u.wait(0.76)
        u.click(245, 289)
        snap(u, "inbox")
        if app:
            u.click(440, 304, 2)
            snap(u, "menu")
            u.click(501, 420)
            snap(u, "install")
            u.keys("ret")
            u.wait(1.65)
            u.keys("alt-f4")
            snap(u, "shortcut", 0.95)
        m = u.mark()
        if app:
            u.click(54, 318)
        else:
            u.click(437, 304)
            snap(u, "consent")
            u.keys("ret")
        webpage(u, m, 6 if app else 0)
        snap(u, "opening", 3 if real else 1)
        if real:
            # loadFinished precedes the site's asynchronous desktop init.
            # Wait until the two columns of desktop icons are painted before
            # clicking Upload. No injected JS or requests to the network.
            for _ in range(24):
                snap(u, "ready", 1.75)
                with Image.open(test / "ready.png") as png:
                    if all(sum(png.crop(box).convert("L").histogram()[142:]) > 260
                           for box in [(115,154,201,400),(209,154,289,400)]):
                        break
            else:
                raise TimeoutError("the desktop never became ready")

        def picker(many=True):
            m = u.mark()
            if real:
                u.click(555, 316, 2)
                snap(u, "upload")
                u.click(628, 440)
            else:
                u.click((310 if many else 436) + (23 if app else 0), 319 - (23 if app else 0))
            u.until(r"\[picker\] open win=\d+ multiple=" + str(int(many)), m, 12)
            u.wait(0.51)

        off = 0 if app else 23

        def open_photos():
            u.click(246 + off, 288 + off)
            u.wait(0.38)
            u.click(440 + off, 268 + off)
            u.wait(0.48)

        if not real:
            picker()
            snap(u, "first")
            m = u.mark()
            u.keys("alt-f4" if app else "esc")
            u.until("picker. cancelled count=0", m, 8)
            snap(u, "cancel")
        picker()
        open_photos()
        u.drag(492 + off, 286 + off, 509 + off, 342 + off, "band")
        u.move(1053, 525)
        snap(u, "selected")
        m = u.mark()
        if button:
            u.click(1006 + off, 639 + off)
        else:
            u.keys("ret")
        snap(u, "receipt", 1.9 if real else 1.25)
        u.until(r"\[picker\] submitted count=2", m, 8)
        if real:
            # Wait until the uploaded placeholders have become thumbnails;
            # ask the page itself to Open via its icon's own context menu.
            u.wait(3.16)
            u.click(248, 450, 2)
            u.keys("home")
            snap(u, "picture-menu", 0.9)
            u.keys("ret")
            u.move(606, 427)
            snap(u, "item-2", 2.8)
            u.keys("right")
            snap(u, "item-10", 1.5)
        else:

            def export():
                u.click(552 + (23 if app else 0), 319 - (23 if app else 0))
                u.wait(1.21)

            export()
            picker(False)
            open_photos()
            snap(u, "one")
            u.click(445 + off, 340 + off)
            u.move(1053, 525)
            snap(u, "control", 1.17)
            u.until(r"\[picker\] submitted count=1", m, 8)
            export()
            snap(u, "saved")
            u.keys("f2")
            u.wait(0.74)
            u.click(245, 255)
            snap(u, "downloads", 1.24)
        u.power()
    state = inspect(test / "test.vdi")[2]
    for k, v in before.files.items():
        if k.startswith(DOCS + b"Inbox/"):
            require(
                state.files[k] == v and state.attrs[k] == before.attrs[k],
                "source changed " + repr(k),
            )
    if real:
        verify_reader(test, photos)
    else:
        got = {
            k[len(DOCS + b"Downloads/") :].decode(): v
            for k, v in state.files.items()
            if k.startswith(DOCS + b"Downloads/")
        }
        print(got)
        require(got == {"Pair.txt": MANY, "1-Pair.txt": ONE}, "wrong receipt bytes")
        for name, b in got.items():
            (out / name).write_bytes(b)
    require(sha(image) == digest, "source VM")
    print("PASS originals, attributes,", case, "generation", state.generation)


if __name__ == "__main__":
    a = argparse.ArgumentParser(description=__doc__)
    for name in ("image", "out"):
        a.add_argument(name, type=Path)
    a.add_argument("case", choices=["tab", "app", "web"])
    a.add_argument("--fixtures", type=Path)
    a.add_argument("--page", type=Path)
    a.add_argument("--button", action="store_true", help="use Confirm instead of Enter")
    a.add_argument("--pace", type=float, default=1)
    a.add_argument("--ram", type=int, default=1040)
    run(**vars(a.parse_args()))
