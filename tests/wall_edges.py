#!/usr/bin/env python3
"""Check corresponding 1280x800 guest RGB regions: old100 old120 new100 new120.
No interpolation of images. Linear interpolation identifies crossings between
neighbouring samples. Only describes 17 horizontal lines on the left moon arc.
"""

from pathlib import Path
import hashlib
import sys
import json
import statistics
from PIL import Image
from driver import require

BOXES = {"sail": (760, 428, 862, 564), "moon": (937, 170, 1019, 257), "ridge": (1040, 260, 1260, 414)}


def edge(im):
    widths = []
    for y in range(211, 228):
        signal = [
            sum(v * w for v, w in zip(im.getpixel((x, y)), (0.2126, 0.7152, 0.0722)))
            for x in range(948, 962)
        ]
        lo, hi = statistics.mean(signal[:4]), statistics.mean(signal[-2:])
        require(hi - lo > 15, "moon not visible at reference location")
        rel = [(v - lo) / (hi - lo) for v in signal]

        def point(k):
            i = next(i for i, v in enumerate(rel) if v >= k)
            require(i > 0 and rel[i] > rel[i - 1], "invalid edge")
            return i - 1 + (k - rel[i - 1]) / (rel[i] - rel[i - 1])

        widths.append(point(0.90) - point(0.10))
    return dict(median=round(statistics.median(widths), 5), samples=[round(v, 5) for v in widths])


def frame(p):
    with Image.open(p) as im:
        rgb = im.convert("RGB")
        require(rgb.size == (1280, 800), "wrong resolution")
        return dict(
            png=hashlib.sha256(p.read_bytes()).hexdigest(),
            regions={n: hashlib.sha256(rgb.crop(b).tobytes()).hexdigest() for n, b in BOXES.items()},
            arc=edge(rgb),
        )


if __name__ == "__main__":
    require(len(sys.argv) == 5, "need four PNG files, old100 old120 new100 new120")
    old, scaled, new, also = [frame(Path(p)) for p in sys.argv[1:]]
    require(new["regions"] == also["regions"], "background depends on UI scale")
    require(old["regions"] != scaled["regions"], "incorrect reference")
    print(json.dumps(dict(boxes=BOXES, old100=old, old120=scaled, new100=new, new120=also), indent=2))
