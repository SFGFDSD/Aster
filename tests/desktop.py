#!/usr/bin/env python3
"""Offline T01/T08/T15. Use only a clean Aster 0.12.0-dev.1 VDI. Drives guest PS/2.
Logs, screenshots and disposable VDI copies are made in a NEW results folder.
"""

from pathlib import Path
import argparse
import json
import sys
import wave
import re
from PIL import Image, ImageChops, ImageStat
from driver import VM, require, sha

R = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(R / "tools"))
from transfer import inspect, DOCS  # noqa: E402 - local tools path must come first


def letters(u, word="FoldJS", proof=None):
    u.keys("ctrl-spc")
    u.type(word)
    if proof:
        u.wait(0.35)
        u.shot(proof)


def board(u, first):
    start = u.mark()
    u.keys("ctrl-b")
    u.until(r"finished local win=5", start, 70)
    u.wait(1)
    if first:
        u.shot("board-empty")
        u.type("Fold")
        u.wait(0.5)
        m = u.mark()
        u.keys("ret")
        u.wait(0.85)
        u.shot("board-written")
        u.until("Prism commit", m, 8)
    else:
        u.shot("board-cold")
    u.keys("alt-f4")
    u.wait(0.65)


def movie(u):
    start = u.mark()
    u.keys("f4")
    u.until(r'"w":480,"h":270,[^\n]*"ready":4', start, 100)
    u.wait(0.4)
    u.shot("orbit-ready")
    u.click(640, 402)
    u.until(r"\[AC97\] frames=[0-9]+ nonzero=[1-9]", start, 45)
    u.until(r'"time":[1-9][0-9]*\.[0-9]+,[^\n]*"paused":false', start, 40)
    u.shot("orbit-1")
    u.wait(3)
    u.shot("orbit-2")
    u.wait(4)
    u.shot("orbit-3")
    u.until(r'"time":16,"duration":16,"paused":true,[^\n]*"error":0', start, 120)
    u.shot("orbit-ended")
    u.keys("alt-f4")
    u.wait(0.7)


def soundcheck(d):
    with wave.open(str(d / "orbit.wav"), "rb") as w:
        require((w.getnchannels(), w.getsampwidth()) == (2, 2), "need S16 stereo PCM")
        require(any(w.readframes(w.getnframes())), "silent WAV")
    s = (d / "serial.log").read_text(errors="replace")
    data = [
        (int(t), a)
        for t, v in re.findall(r"\[media (\d+) ms\] (\[.*\])", s)
        for a in json.loads(v)
        if a["w"] == 480 and a["h"] == 270
    ]
    playing = [(t, v) for t, v in data if not v["paused"] and v["time"] > 0]
    require(len(playing) > 1, "no moving samples")
    images = [
        Image.open(d / ("orbit-" + str(n) + ".png")).convert("L").crop((462, 366, 806, 482))
        for n in (1, 2, 3)
    ]
    diffs = [
        round(ImageStat.Stat(ImageChops.difference(a, b)).mean[0], 3)
        for a, b in zip(images, images[1:])
    ]
    require(min(diffs) > 1, "stationary crops")
    require(data[-1][1]["time"] == 16 and data[-1][1]["frames"] > 8, "last video state")
    print(
        "Orbit: center-crop MADs",
        diffs,
        "first moving/last media sample ms",
        playing[0][0],
        data[-1][0],
        "last",
        data[-1][1],
        flush=True,
    )


def personal(p):
    s = inspect(p)[2]
    name = DOCS + b"fold.md"
    task = DOCS + b".Board.json"
    require(s.files.get(name) == "FoldJS".encode(), "changed note")
    require(json.loads(s.files[task]) == [{"title": "Fold", "stage": 0}], "incorrect board task")
    return [(s.files[x], s.attrs[x]) for x in [name, task]]


def run(image, out, media, ram, pace):
    out.mkdir(mode=0o700)
    old = sha(image)
    tag, _, s, f, _ = inspect(image, empty_ok=True)
    require(tag == b"ASTERFS3" and not s.files and not s.generation, "use a clean 0.12.0-dev.1 disk")
    print("SYSTEM", f, flush=True)
    with VM(image, out / "write", audio=media, ram=ram, pace=pace) as u:
        u.keys("f3")
        u.wait(0.4)
        u.type("fold.md")
        u.keys("tab")
        letters(u, proof="direct-note")
        u.keys("a", "ctrl-z", "ctrl-y", "ctrl-z", "ctrl-s")
        u.wait(0.9)
        u.shot("note")
        u.keys("alt-f4")
        u.wait(0.6)
        board(u, True)
        u.keys("f7")
        u.wait(0.7)
        u.wheel(-1)
        u.shot("photo")
        u.keys("alt-f4")
        u.wait(0.6)
        if media:
            movie(u)
        u.power()
    saved = personal(out / "write/test.vdi")
    if media:
        soundcheck(out / "write")
    with VM(out / "write/test.vdi", out / "cold", ram=ram, pace=pace) as u:
        u.keys("f2")
        u.wait(0.8)
        u.shot("cold-files")
        u.keys("ctrl-f")
        u.type("fold.md")
        u.keys("ret")
        u.wait(0.65)
        u.shot("cold-search")
        u.keys("down", "ret")
        u.wait(0.7)
        u.shot("cold-note")
        u.keys("alt-f4")
        board(u, False)
        u.power()
    require(personal(out / "cold/test.vdi") == saved, "read changed bytes, ID or mtime")
    with VM(image, out / "clean", ram=ram, pace=pace) as u:
        u.keys("f6")
        u.wait(0.7)
        u.shot("settings")
        u.keys("alt-f4", "f2")
        u.wait(0.7)
        u.shot("offline")
        u.power()
    require(sha(image) == old, "input changed")
    print(
        "PASS three S5 requests / cold note & Board bytes, ids and times. Inspect frames separately."
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--media", action="store_true")
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.output, a.media, a.ram, a.pace)
