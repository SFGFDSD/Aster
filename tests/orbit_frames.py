#!/usr/bin/env python3
"""T15: compare only the trusted local Orbit sample, not a remote video.
Match each independent framebuffer crop to all 288 decoded source frames.
No assumptions about the playback position except the display rectangle.
Paths: reference VDI, desktop/write, media_source. Never runs a VM.
"""

from pathlib import Path
import argparse, hashlib, sys, subprocess, re
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from orbit_qemu import read_film, check, FILM_HASH


def decode(img):
    media = read_film(img)
    check(hashlib.sha256(media).hexdigest() == FILM_HASH, "wrong Orbit")
    print("Reference SHA256", FILM_HASH)
    command = "ffmpeg -nostdin -v error -threads 1 -protocol_whitelist pipe -f mov -i pipe:0 -map 0:v:0 -an -pix_fmt gray -f rawvideo pipe:1".split()
    raw = subprocess.run(command, input=media, capture_output=True, check=True, timeout=45).stdout
    check(len(raw) == 288 * 480 * 270, "unexpected source")
    print("Gray frames SHA256", hashlib.sha256(raw).hexdigest())
    return np.frombuffer(raw, np.uint8).reshape(288, 270, 480)


def match(frames, path, box, sequence):
    text = (path / "actions.log").read_text(encoding="utf8")
    observed = {
        name: float(t)
        for t, name in re.findall(r"^\s*([.0-9]+) frame ([a-z0-9-]+)\s*$", text, re.M)
    }
    prev = -1
    hits = []
    ok = True
    print("Crop", box, "(right and bottom exclusive), restored to 480x270")
    print("capture\thost_s\tbest_index\tsec+frame\tgray_MAD\trunner_index\trunner_MAD")
    for key in sequence:
        check(key in observed and observed[key] > prev, "unexpected shot order")
        prev = observed[key]
        with Image.open(path / (key + ".png")) as im:
            check(im.size == (1280, 800) and im.format == "PNG", "expected default screenshot")
            crop = im.convert("L").crop(box)
            if crop.size != (480, 270):
                crop = crop.resize((480, 270), Image.Resampling.BILINEAR)
            luma = np.asarray(crop, dtype=np.int16)
        # Evaluate in small batches; exclude neither the controls nor text.
        scores = np.concatenate(
            [np.abs(block - luma).mean(axis=(1, 2)) for block in np.split(frames, 18)]
        )
        a, b = np.argsort(scores)[:2]
        print(
            f"{key}\t{prev:.3f}\t{a}\t{a // 18:02}+{a % 18:02}\t{scores[a]:.5f}\t{b}\t{scores[b]:.5f}"
        )
        hits.append(int(a))
        ok &= bool(scores[a] < 8 and scores[a] < scores[b])
    check(
        ok and len(hits) >= 4 and all(y > x for x, y in zip(hits, hits[1:])),
        "inspect ambiguous or stationary sample(s)",
    )
    print(
        "PASS distinct increasing best matches. Not a continuity, full frame rate or A/V sync test."
    )


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("clean_image", type=Path)
    p.add_argument("desktop_write", type=Path)
    p.add_argument("dual", type=Path)
    a = p.parse_args()
    frames = decode(a.clean_image)
    match(
        frames,
        a.desktop_write,
        (400, 268, 880, 538),
        ["orbit-ready", "orbit-1", "orbit-2", "orbit-3", "orbit-ended"],
    )
    samples = sorted(p.stem for p in a.dual.glob("sample-[1-9].png"))
    match(frames, a.dual, (340, 183, 940, 520), ["ready", *samples])


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.SubprocessError) as e:
        sys.exit("Stopped: " + str(e))
