#!/usr/bin/env python3
"""All ten built-ins, same 1280x800 framebuffer at 100 and 120%.
Runs on a new VM copy. No desktop fixture, image decoding or system API on host
is substituted for the in-guest renderer. An optional host media folder serves
solely as an independent comparison for native 1280x800 sources.
"""

from pathlib import Path
import sys
import re
import hashlib
import json
from PIL import Image
from driver import VM, require

PAPERS = ("Tide", "Inlet-1x", "Pearl", "Cobalt", "Sirocco", "Moss", "Bits", "Map", "Pop", "Orbit")
BOX = (174, 160, 1124, 628)


def pixels(im):
    return hashlib.sha256(im.convert("RGB").crop(BOX).tobytes()).hexdigest()


def run(image, out, media=None):
    result = {}
    with VM(image, out, ram=992) as u:
        tab = 0
        u.move(1192, 646)

        def pick(dest, *keys):
            nonlocal tab
            u.keys("f6")
            u.wait(0.66)
            if dest != tab:
                u.keys(*(["right" if dest > tab else "left"] * abs(dest - tab)))
            tab = dest
            m = u.mark()
            u.keys(*keys)
            return m

        def close():
            u.keys("ret")
            u.wait(0.44)
            u.keys("alt-f4")
            u.wait(1.23)

        def density(d):
            m = pick(4, "down", "down", "down", str(d + 1))
            u.until(rf"\[style\].*density={d}", m, 16)
            u.wait(0.8)
            close()

        for level in (100, 120):
            if level == 120:
                density(2)
            for i, n in enumerate(PAPERS):
                m = pick(2, str(i + 1) if i < 9 else "shift-1")
                regex = rf"\[wall\] {n}\.png decoded=(\d+x\d+) projection=1280x800 native=1280x800 fit=0 read=1 ms=(\d+)"
                u.until(regex, m, 15)
                u.wait(0.43)
                t = re.search(regex, u.text()[m:])
                d, ms = t.groups()
                close()
                name = f"{n}-{level}"
                u.shot(name)
                with Image.open(out / (name + ".png")) as im:
                    digest = pixels(im)
                record = dict(
                    name=n, scale=level, decoded=d, box=BOX, region=digest, read_project_ms=int(ms)
                )
                if media:
                    with Image.open(media / (n + ".png")) as src:
                        require("%dx%d" % src.size == d, "wrong level " + name)
                        if src.size == (1280, 800):
                            record["native_match"] = digest == pixels(src)
                print(n, level, d, ms, digest, flush=True)
                result[name] = record
                (out / "papers.json").write_text(json.dumps(result, indent=2))
        density(0)
        m = pick(2, "2")
        u.until(r"\[wall\] Inlet-1x", m, 12)
        close()
        u.shot("restored")
        u.power()
    require(len(set(row["region"] for row in result.values())) == len(PAPERS), "not ten unique backgrounds")
    for n in PAPERS:
        require(result[n + "-100"]["region"] == result[n + "-120"]["region"], "changed pixels: " + n)
    require(all(row.get("native_match", True) for row in result.values()), "1:1 source vs framebuffer")
    print("PASS ten papers, two densities, central rectangle only")


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
