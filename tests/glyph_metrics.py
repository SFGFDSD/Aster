#!/usr/bin/env python3
"""Raw guest framebuffer comparison for typescreen.py (1280x800).
Run: python3 tests/glyph_metrics.py OLD_OUTPUT NEW_OUTPUT NEW_RESULTS
No scaling, conversion to a different font, display sharpening or overlay.
The score describes local edge transitions on THIS specimen, not visual acuity.
Larger native text is a separate check, not a same-size WebKit comparison.
"""

import json, sys, csv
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
    return {
        "x": score(1),
        "y": score(w),
        "equivalent_area_px": round(sum(field), 1),
        "mask_px": sum(q > 0.07 for q in field),
    }


def main(old, new, out):
    out.mkdir()
    samples = []
    for version, root in [("0.10.1", old), ("0.12.0-dev.1", new)]:
        for name, z in SPEC:
            dark = name.startswith("dark")
            base, ink = (
                ((41, 239) if dark else (247, 39)) if root == old else ((25, 245) if dark else (245, 30))
            )
            with Image.open(root / (name + ".png")) as f:
                assert f.size == (1280, 800)
                for surface, offset in [("WebKit", 0), ("Notes", 640)]:
                    y = round((105 if offset or dark else 260) * z)
                    x = offset + round(19 * z)
                    w = int(373 * z)
                    h = 49 if name == "large" and offset else round(46 * z)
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
