"""Unobstructed native QEMU screenshots. Never open the source VDI for writing."""
from pathlib import Path
import sys
import hashlib
import json
from PIL import Image
from driver import VM, require


def run(image, out):
    area = {}
    with VM(image, out, ram=1120) as u:
        tab = 0
        size = (1280, 800)

        def frame(fit, density):
            w, h = size
            u.move(w - 74, h - 180)
            u.wait(1.1)
            u.send("screendump frame.ppm")
            tmp = out / "frame.ppm"
            name = f"{w}-{fit}-{density}"
            with Image.open(tmp) as im:
                require(im.size == size, "physical size")
                im.save(out / (name + ".png"))
                # No clock, desktop icons, notification, task bar or pointer.
                box = (w * 14 // 100, h * 18 // 100, w * 88 // 100, h * 78 // 100)
                sample = im.crop(box)
                require(len(sample.resize((128, 80)).getcolors(maxcolors=10240)) > 500, "not a flat colour")
                area[name] = dict(box=box, sha256=hashlib.sha256(sample.tobytes()).hexdigest())
            print(name, area[name], flush=True)
            tmp.unlink()
            (out / "areas.json").write_text(json.dumps(area, indent=2))

        def pick(q, *keys, expect=None):
            nonlocal tab
            u.keys("f6")
            u.wait(.6)
            if tab == q:
                u.keys("left", "right")  # reset active row
            else:
                u.keys(*(["right" if q > tab else "left"] * abs(q - tab)))
            tab = q
            m = u.mark()
            u.keys(*keys)
            if expect:
                u.until(expect, m, 10)
            u.wait(.85)
            u.keys("ret")
            u.wait(.4)
            u.keys("alt-f4")
            u.wait(.6)

        def change(coords, w, h):
            nonlocal size
            if coords:
                u.keys("ctrl-alt-d")
                u.wait(.75)
            m = u.mark()
            if coords:
                u.click(*coords)
            else:
                u.keys("ctrl-alt-0")
            u.until(rf"\[desk\] native={w}x{h} logical={w}x{h}", m, 16)
            u.x, u.y = u.x * w // size[0], u.y * h // size[1]
            size = w, h
            u.wait(1)
            if coords:
                u.keys("alt-f4")
                u.wait(.65)

        for w, h, coords in [(1280, 800, None), (1920, 1080, (726, 377)), (2560, 1440, (931, 376))]:
            if coords:
                change(coords, w, h)
            for fit in range(2):
                if fit:
                    pick(2, "f", expect=r"\[wall\].*fit=1")
                for d in [1, 2, 0]:
                    pick(4, "down", "down", "down", str(d + 1), expect=rf"\[style\].*density={d}")
                    frame(fit, 100 + 10 * d)
            pick(2, "f", expect=r"\[wall\].*fit=0")
            if coords:
                change(None, 1280, 800)
        u.power()
    for w in [1280, 1920, 2560]:
        for fit in range(2):
            group = [area[f"{w}-{fit}-{d}"]["sha256"] for d in (100, 110, 120)]
            require(len(set(group)) == 1, "scale-dependent wallpaper " + str(w) + ":" + str(fit))
    require(area["1920-1-120"]["sha256"] != area["1920-0-120"]["sha256"], "fit and crop are the same")
    print("PASS 18 frames, six density-invariant groups")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
