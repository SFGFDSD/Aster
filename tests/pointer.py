#!/usr/bin/env python3
"""A click is not a visibility test. Check the actual pixels, not a log message.

'frame' takes an unscaled RGB image and the known physical tip position (zero
based); use a guest PNG or the unscaled content of the VM viewport. Separately
check the host cursor plane over the viewport and outside it. 'ps2' drives a
fresh throwaway copy in QEMU: no VMMDev, no network, no host clipboard.
"""

import argparse
from pathlib import Path
from PIL import Image
from driver import VM, require

# Independent golden silhouette. Spaces are the unmodified underlying pixels.
ARROW = (
    "#", "##", "#.#", "#..#", "#...#", "#....#", "#.....#", "#......#",
    "#.......#", "#........#", "#.........#", "#..........#", "#...........#",
    "#.......#####", "#....#..#", "#...##..#", "#..#  #..#", "#.#   #..#",
    "##     #..#", "#      #..#", "        ##",
)
PIXELS = [(i, j, (255 if v == "#" else 16,) * 3)
          for j, row in enumerate(ARROW) for i, v in enumerate(row) if v != " "]


def check(im, x, y):
    im = im.convert("RGB")
    require(0 <= x < im.width and 0 <= y < im.height, "tip outside viewport")
    count = 0
    for i, j, color in PIXELS:
        if x + i < im.width and y + j < im.height:
            actual = im.getpixel((x + i, y + j))
            require(actual == color, f"cursor +{i},+{j}: expected {color}, saw {actual}")
            count += 1
    print(f"PASS {im.size} tip {x},{y}   {count}/{len(PIXELS)} in frame", flush=True)
    return count


def ps2(source, out, pace):
    with VM(source, out, ram=1024, pace=pace) as u:
        require("VMMDev" not in u.text() and "PS/2 keyboard + mouse" in u.text(), "not PS/2")
        baseline = Image.open(out / "desktop.png").convert("RGB")
        check(baseline, 640, 400)
        for i, point in enumerate([(551, 368), (442, 231), (0, 0), (1277, 795), (55, 139)]):
            u.move(*point)
            u.shot(f"at-{i}")
            im = Image.open(out / f"at-{i}.png").convert("RGB")
            check(im, *point)
            if i == 1:
                patch = (551, 368, 564, 389)
                require(im.crop(patch).tobytes() == baseline.crop(patch).tobytes(), "trail")
        mark = u.mark()
        u.click()
        u.until(r"\[input\] 55,139 btn=1 ", mark)
        u.until(r"\[input\] 55,139 btn=0 ", mark)
        u.wait(1)
        u.shot("opened")
        check(Image.open(out / "opened.png"), 55, 139)
        u.power()


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="mode", required=True)
    f = sub.add_parser("frame")
    f.add_argument("image", type=Path)
    f.add_argument("x", type=int)
    f.add_argument("y", type=int)
    q = sub.add_parser("ps2")
    q.add_argument("clean", type=Path)
    q.add_argument("out", type=Path)
    q.add_argument("--pace", type=float, default=1)
    args = p.parse_args()
    if args.mode == "frame":
        check(Image.open(args.image), args.x, args.y)
    else:
        ps2(args.clean, args.out, args.pace)
