#!/usr/bin/env python3
"""Pause, seek and restart Orbit through the real desktop on a clean copy.

Only PS/2 actions and F9 diagnostics. Inspect AC97 output, player state and
captured pixels separately; no scripting in the player, cycle simulation,
cutting the recording, or substituting this run for an end-to-end comparison.
Requires the same host environment as orbit_frames.py and orbit_qemu.py.
"""

from pathlib import Path
import argparse, json, re, sys
import numpy as np
from PIL import Image
from driver import VM, require
from orbit_frames import decode
from orbit_qemu import listen, RATE


def movie(u, timeline):
    def observe(mark, name, pattern):
        match = u.until(r'\[media (\d+) ms\] (\[\{"w":480,"h":270,' + pattern + r'.*}\])', mark, 60)
        t = json.loads(match[2])[0]
        require(not t["error"] and t["duration"] == 16, "unexpected local player")
        seen = u.seconds()
        u.shot(name)
        item = dict(
            name=name, host_observed_s=round(seen, 3), host_frame_s=round(u.seconds(), 3),
            guest_ms=int(match[1]), player=t,
        )
        timeline.append(item)
        print(name, item["guest_ms"], t["time"], t["paused"], flush=True)
        return t["time"]

    moving = r'[^\n]*"time":[1-9][.0-9]*,"duration":16,"paused":false'
    still = r'[^\n]*"time":[1-9][.0-9]*,"duration":16,"paused":true,[^\n]*"seeking":false'
    m = u.mark()
    u.keys("f4")
    observe(m, "ready", r'[^\n]*"ready":4')
    u.click(640, 402)
    u.until(r'\[AC97\] frames=\d+ nonzero=[1-9]', m, 45)
    observe(m, "playing", moving)
    u.wait(1)
    m = u.mark()
    u.click(640, 402)
    observe(m, "held", still)
    observe(u.mark(), "held-again", still)
    m = u.mark()
    u.keys("right")
    observe(m, "seek", still)
    m = u.mark()
    u.click(640, 402)
    observe(m, "resumed", moving)
    observe(m, "end", r'[^\n]*"time":16,"duration":16,"paused":true')
    u.keys("alt-f4")
    u.wait(0.9)
    u.power()


def review(image, out, timeline):
    frames = decode(image)
    for sample in timeline:
        with Image.open(out / (sample["name"] + ".png")) as im:
            require(im.size == (1280, 800), "expected default desktop")
            view = np.asarray(im.convert("L").crop((400, 268, 880, 538)), dtype=np.int16)
        score = np.concatenate(
            [np.abs(block - view).mean(axis=(1, 2)) for block in np.split(frames, 18)]
        )
        first, second = np.argsort(score)[:2]
        sample["closest_gray"] = dict(
            index=int(first), mad=round(float(score[first]), 4),
            runner=int(second), runner_mad=round(float(score[second]), 4),
        )
        print(sample["name"], "nearest picture", int(first), f"at {first/18:.3f}s, MAD {score[first]:.4f}")

    sound = listen(out / "orbit.wav")
    signal = np.flatnonzero(sound.any(axis=1))
    require(len(signal) > 5 * RATE, "missing stereo output")
    gaps = np.diff(signal) - 1
    i = int(np.argmax(gaps))
    pause = [int(signal[i]) + 1, int(signal[i + 1])]
    early = sound[signal[0]:pause[0]]
    late = sound[pause[1]:signal[-1] + 1]
    log = (out / "serial.log").read_text(errors="replace")
    starts = [int(s) for s in re.findall(r"\[AC97\] .* starts=(\d+)", log)]
    details = dict(
        samples=timeline, rate=RATE, longest_internal_silence=pause,
        frames_before=len(early), frames_after=len(late), dma_starts_reported=starts,
    )
    with (out / "transport.json").open("x", encoding="utf8") as f:
        json.dump(details, f, indent=2)
        f.write("\n")
    print("S16 stereo before / paused zero run / after (frames)", len(early), int(gaps[i]), len(late))
    _, active, a, b, step, again, end = [v["player"]["time"] for v in timeline]
    require(0 < active <= a < 12 and abs(a - b) < 0.05, "no stable pause")
    require(timeline[3]["guest_ms"] - timeline[2]["guest_ms"] >= 2000, "pause samples too close")
    require(abs(step - b - 2) < 0.25 and step < again < end == 16, "seek or resume failed")
    left, right, skip = [s["closest_gray"] for s in timeline[2:5]]
    require(left["index"] == right["index"] < skip["index"], "ambiguous pause/seek pixels")
    require(int(gaps[i]) > 2 * RATE and min(len(early), len(late)) > RATE, "missing pause in PCM")
    require(len(np.flatnonzero(gaps > RATE)) == 1 and max(starts) >= 2, "expected one long pause")
    for clip in (early, late):
        require(np.all(clip.std(axis=0) > 10), "silent channel")
    print("PASS paused samples, visible forward seek, resumed audio and player end.")
    print("Independent observations. Not a shared clock, lip-sync bound or physical speaker test.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=1064)
    a = p.parse_args()
    timeline = []
    with VM(a.image, a.out, audio=True, ram=a.ram) as ui:
        movie(ui, timeline)
    review(a.image, a.out, timeline)
