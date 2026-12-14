#!/usr/bin/env python3
"""Compare *captured guest* pixels with a fixed TestTube source, not with
another player. This is an additional, deliberately conservative check: the
center spinner, pointer, edges and transport bar are excluded. A best match by
itself does NOT establish a frame count, exact PTS, hardware support or fluency.
Usage: python3 tests/tube_frames.py /trusted/TestTube DIR_FROM_tube_guest NEW.json
"""

import json, subprocess, sys
from pathlib import Path
import numpy as np
from PIL import Image

W, H = 160, 90
Y, X = np.ogrid[:H, :W]
MASK = (X > 7) & (X < 152) & (Y > 9) & (Y < 73) & ((X - 80) ** 2 + (Y - 45) ** 2 > 20**2)


def signature(im):
    return np.asarray(im.convert("RGB").resize((W, H), Image.Resampling.BOX), np.int16)[MASK]


def measure(root, folder, area, slug, file, fps, names):
    x, y, w, h = area
    # Player viewport at 1280x800 in the default (non-fullscreen) shell.
    x += 93
    y += 129
    if (x, y, w, h) != (109, 197, 734, 413):
        raise ValueError("check the guest geometry before cropping")
    keys = [n for n in names if (folder / (n + ".png")).is_file()]
    signatures = []
    for n in keys:
        with Image.open(folder / (n + ".png")) as im:
            if im.size != (1280, 800):
                raise ValueError("unexpected desktop")
            signatures.append(signature(im.crop((x, y, x + w, y + h))))
    images = np.array(signatures)

    def error(a):
        return np.mean(np.abs(images - a), axis=(1, 2))

    with Image.open(root / "images" / (slug + ".jpg")) as im:
        poster = error(signature(im))
    ref = root / "media" / slug / file
    cmd = [
        "ffmpeg",
        "-v",
        "error",
        "-nostdin",
        "-threads",
        "1",
        "-filter_threads",
        "1",
        "-i",
        str(ref),
        "-an",
        "-sn",
        "-vf",
        f"scale={W}:{H}:flags=area",
        "-pix_fmt",
        "rgb24",
        "-f",
        "rawvideo",
        "-",
    ]
    scores = []
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as src:
        while raw := src.stdout.read(W * H * 3):
            rgb = np.frombuffer(raw, dtype=np.uint8).reshape(H, W, 3)
            scores.append(error(rgb[MASK]))
        if src.wait() != 0 or not scores:
            raise RuntimeError("no reference received")
    scores = np.asarray(scores)

    def d(v):
        return round(float(v), 4)

    result = {
        "source": slug + "/" + file,
        "frames_in_reference": len(scores),
        "mask_pixels": int(MASK.sum()),
        "comparisons": {},
    }
    prior = images[0]
    for k, n in enumerate(keys):
        row = scores[:, k]
        i = int(row.argmin())
        result["comparisons"][n] = {
            "best_frame": i,
            "nearest_s": d(i / fps),
            "best_mae": d(row[i]),
            "poster_mae": d(poster[k]),
            "median_mae": d(np.median(row)),
            "previous_capture_mae": d(np.abs(images[k] - prior).mean()),
        }
        prior = images[k]
    return result


def main(site, folder, output):
    site, folder, output = map(Path, (site, folder, output))
    info = json.loads((folder / "result.json").read_text())
    area = info["player_area"]
    results = []
    frames = ["first", "player", "later", "seek", "after", "near-end", "end"]
    if info["clip"] == "lofi" and info["mode"] == "avc" and info["quality"] == "360":
        results.append(measure(site, folder, area, "lofi", "avc-360.mp4", 24, frames))
        if "vinyl" in str(info.get("second")):
            results.append(
                measure(
                    site,
                    folder,
                    area,
                    "vinyl",
                    "mobile.mp4",
                    24,
                    ["auto", "next", "next2", "motion0", "motion1", "motion2", "motion3"],
                )
            )
    elif info["clip"] == "alps":
        results.append(measure(site, folder, area, "alps", "mobile.mp4", 25, frames))
    else:
        raise ValueError("unsupported reference")
    with output.open("x") as f:
        json.dump(results, f, indent=2)
    for r in results:
        print(
            r["source"],
            [
                (k, q["nearest_s"], q["best_mae"], q["poster_mae"], q["previous_capture_mae"])
                for k, q in r["comparisons"].items()
            ],
        )


if __name__ == "__main__":
    main(*sys.argv[1:])
