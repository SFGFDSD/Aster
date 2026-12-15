#!/usr/bin/env python3
"""Raw guest framebuffer comparison for typescreen.py (1280x800).
Run: python3 tests/glyph_metrics.py OLD_OUTPUT NEW_OUTPUT NEW_RESULTS
No scaling, conversion to a different font, display sharpening or overlay.
The measurements describe local edge transitions, not visual acuity.
Use the standard outputs of the v0.11.0 and v0.12.0-dev.1 test cases.
The default line size changes from 15 to 17 px. For fixed-size tests see ink_ab.py.
Larger native text is a separate check, not a same-size WebKit comparison.
"""

import json
import sys
import csv
from pathlib import Path
from PIL import Image

SPEC = [("dark100", 1), ("dark110", 1.1), ("dark120", 1.2), ("light100", 1), ("large", 1)]


def describe(im, base, ink):
    w, h = im.size
    assert im.mode == "RGB" and im.getpixel((1, 1))[1] == base
    field = [max(0.0, min(1.0, (i - base) / (ink - base))) for i in im.getchannel(1).tobytes()]

    # Scores are weighted averages of step magnitudes: sum(|d|²)/sum(|d|).
    def score(step):
        d = [
            abs(v - field[i - step]) for i, v in enumerate(field) if i >= step and (step == w or i % w != 0)
        ]
        return round(sum(a * a for a in d) / sum(d), 5)

    assert all(q < 0.01 for q in field[:w] + field[-w:]), "cut a row of pixels"
    # Measure the actual occupied rows; keep all antialiasing counts in the
    # area integral. A caret or a third row would contaminate the sample.
    bands = []
    for row in range(h):
        if max(field[row * w : (row + 1) * w]) < 0.07:
            continue
        if not bands or row != bands[-1][1] + 1:
            bands.append([row, row])
        else:
            bands[-1][1] = row
    assert len(bands) == 2 and bands[0][0] > 0 and bands[1][1] < h - 1, bands
    assert all(max(field[(row + 1) * w - 4 : (row + 1) * w]) < 0.07 for row in range(h))
    return {
        "first_height": bands[0][1] + 1 - bands[0][0],
        "second_height": bands[1][1] + 1 - bands[1][0],
        "line_gap": bands[1][0] - bands[0][1] - 1,
        "x": score(1),
        "y": score(w),
        "equivalent_area_px": round(sum(field), 1),
        "mask_px": sum(q > 0.07 for q in field),
    }


def main(old, new, out):
    out.mkdir()
    samples = []
    for version, root in [("0.11.0", old), ("0.12.0-dev.1", new)]:
        for name, z in SPEC:
            dark = name.startswith("dark")
            base, ink = (25, 245) if dark else (245, 30)
            with Image.open(root / (name + ".png")) as f:
                assert f.size == (1280, 800)
                for surface, offset in [("WebKit", 0), ("Notes", 640)]:
                    y = round((105 if offset or dark else 260) * z)
                    x = offset + round(19 * z)
                    w = round(415 * z)
                    # At least one full row of blank background at each edge.
                    # First two physical lines only, matched by text, not cropped
                    # arbitrarily to the line pitch of the older system.
                    h = round((46 if root == old else 54) * z)
                    if offset and name == "large":
                        h += 5
                    box = (x, y, x + w, y + h)
                    raw = f.convert("RGB").crop(box)
                    entry = {
                        "version": version,
                        "test": name,
                        "surface": surface,
                        "crop": box,
                        "bg_G": base,
                        "fg_G": ink,
                        **describe(raw, base, ink),
                    }
                    print(version, name, surface, entry["x"], entry["y"], entry["equivalent_area_px"])
                    samples.append(entry)
                    raw.save(out / (version + "-" + name + "-" + surface + ".png"))
    (out / "metrics.json").write_text(json.dumps(samples, indent=1))
    with (out / "metrics.csv").open("w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=samples[0])
        w.writeheader()
        w.writerows(samples)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
