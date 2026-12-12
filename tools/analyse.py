#!/usr/bin/env python3
"""Analyse the COM1 media log and a closed QEMU WAV. Does not infer smoothness.
Only measures evidence already produced by the guest and sound device.
"""

import argparse, hashlib, json, re, wave, math
from pathlib import Path
import numpy as np


def audio(file):
    with file.open("rb") as f:
        sha = hashlib.file_digest(f, "sha256").hexdigest()
    with wave.open(str(file), "rb") as f:
        hz = f.getframerate()
        channels = f.getnchannels()
        bits = f.getsampwidth() * 8
        if (channels, bits) != (2, 16):
            raise ValueError("Need S16LE stereo PCM")
        frames = active = samples = distinct = 0
        peak = np.zeros(2)
        sumsq = np.zeros(2)
        blocks = []
        while data := f.readframes(hz):
            buf = np.frombuffer(data, dtype="<i2").reshape(-1, 2).astype(float)
            frames += len(buf)
            peak = np.maximum(peak, np.abs(buf).max(axis=0))
            distinct += np.count_nonzero(buf[:, 0] != buf[:, 1])
            active += np.count_nonzero(np.any(buf != 0, axis=1))
            samples += np.count_nonzero(buf)
            sumsq += np.sum(buf * buf, axis=0)
            blocks.append(round(math.sqrt(float(np.mean(buf * buf)))))
    print("WAV", file.name, "sha256", sha)
    print(f"  {hz} Hz, {channels} channels, {bits} bit, {frames} frames, {frames / hz:.3f} s total")
    print("  nonzero samples", samples, "frames with L != R", distinct)
    print("  peak", peak.astype(int).tolist(), "RMS", (sumsq / max(1, frames)) ** 0.5)
    print(
        f"  frames with either channel nonzero: {active}, equivalent to {active / hz:.3f} s (not necessarily contiguous)"
    )
    print("  1 s RMS (last block can be shorter):", ",".join(map(str, blocks)))


def log(file):
    lines = file.read_text(errors="replace").splitlines()
    media = []
    pcm = 0
    last = None
    for line in lines:
        if m := re.search(r"^\[AC97\] frames=(\d+) nonzero=(\d+)", line):
            last = m.groups()
        if m := re.search(r"\bPCM (\d+)", line):
            pcm = max(pcm, int(m[1]))
        if m := re.match(r"^\[media (\d+) ms\] (\[.*\])", line):
            for item in json.loads(m[2]):
                media.append((int(m[1]), item))
    print("COM1", file.name)
    for line in lines:
        if re.search(
            r"^(?:Aster /|\[Aster\]|CPU state:|VBE linear|\[WebKit |\[pointer |\[\d+ ms\] IPv4 |exception |signal |!! ASTER|Prism (?:restored|commit)|\[WebKit\] WebProcess terminated)",
            line,
        ):
            print(" ", line)
    if media:
        prev = None
        print(
            "  video: guest ms | state | media seconds | ready | muted | volume | reported frames/dropped"
        )
        for n, (ms, d) in enumerate(media):
            key = (d.get("paused"), d.get("ready"), int((d.get("time") or 0) / 5), d.get("error"))
            if prev != key or n == len(media) - 1:
                print(
                    " ",
                    ms,
                    "paused" if key[0] else "not-paused",
                    d.get("time"),
                    key[1],
                    d.get("muted"),
                    d.get("volume"),
                    f"{d.get('frames')}/{d.get('dropped')}",
                )
            prev = key
        print("  peak sampled media time", max(d.get("time") or 0 for ms, d in media))
    print("  last periodic AC97 frames/nonzero:", last, "highest sampled PCM frames:", pcm)
    print("  Media time may include seeks and jumps. Counters may reset across rebuffers.")


def images(files):
    from PIL import Image, ImageChops, ImageStat

    prev = None
    print("Image checks: mean luminance; mean absolute difference to previous crop")
    for path in files:
        with Image.open(path) as im:
            if im.size != (1280, 800):
                raise ValueError("This test crop requires a 1280x800 desktop")
            area = im.convert("L").crop((318, 424, 635, 545))
        print(
            " ",
            path.name,
            round(ImageStat.Stat(area).mean[0], 2),
            round(ImageStat.Stat(ImageChops.difference(area, prev)).mean[0], 2) if prev else "-",
        )
        prev = area


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--log", type=Path)
    p.add_argument("--wav", type=Path)
    p.add_argument("--images", type=Path, nargs="+")
    a = p.parse_args()
    if a.log:
        log(a.log)
    if a.wav:
        audio(a.wav)
    if a.images:
        images(a.images)
