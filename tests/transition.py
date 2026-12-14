#!/usr/bin/env python3
"""Sample physical scan-out during DISPI changes (not just the settled image).
A sampled black screen fails the run. Sampling cannot rule out shorter events.
QEMU std VGA only; an actual VBox WM drag needs a separate GUI test.
"""

from pathlib import Path
import sys
import json
import time
from PIL import Image, ImageStat, ImageChops
from driver import VM, require


def run(image, out):
    rows = []
    with VM(image, out, ram=992) as u:
        physical = (1280, 800)

        def capture(idx, elapsed, t):
            u.send("screendump sample.ppm")
            p = out / "sample.ppm"
            with Image.open(p) as frame:
                area = frame.crop((80, 96, 880, 688))
                gray = area.convert("L")
                avg = ImageStat.Stat(gray)
                # This area includes displays of the settings panel. Bound both
                # blanking and excessive row jumps, not just a nonzero mean.
                dy = ImageStat.Stat(
                    ImageChops.difference(
                        gray.crop((0, 0, 800, 591)), gray.crop((0, 1, 800, 592))
                    )
                ).mean[0]
                now = round(1000 * (time.monotonic() - t))
                row = dict(
                    ms=elapsed,
                    end_ms=now,
                    mean_row_jump=round(dy, 4),
                    size=frame.size,
                    mean=round(avg.mean[0], 4),
                    sd=round(avg.stddev[0], 4),
                )
                if avg.mean[0] < 4 or avg.stddev[0] < 2 or dy >= 10:
                    frame.save(out / f"failure-{idx}.png")
                    raise AssertionError(f"unexpected empty or broken output: {row}")
            p.unlink()
            return row

        def mode(coords, w, h):
            nonlocal physical
            idx = len(rows)
            if coords:
                u.keys("ctrl-alt-d")
                u.wait(0.9)
                u.move(*coords)
                u.button(1)
            m = u.mark()
            t = time.monotonic()
            u.send("mouse_button 0" if coords else "sendkey ctrl-alt-0 65")
            u.mouse_down = 0
            samples = []
            z = f"{w}x{h}"
            end = None
            ready = None
            while True:
                ms = round(1000 * (time.monotonic() - t))
                require(ms < 15000, "mode change or render timeout")
                samples.append(capture(idx, ms, t))
                log = u.text()[m:]
                if end is None and "[desk] native=" + z in log:
                    ready, end = samples[-1]["end_ms"], samples[-1]["end_ms"] + 820
                if end and ms > end:
                    break
                time.sleep(0.024)
            marks = [
                log.index(x)
                for x in (
                    f"[stage] preparing {z},",
                    f"[stage] {z} read_ms=",
                    f"[scan] applied {z} ",
                    f"[desk] native={z} ",
                )
            ]
            require(marks == sorted(marks), "wrong commit order")
            require(
                all(s["size"] in (physical, (w, h)) for s in samples),
                "wrong dimensions",
            )
            require(samples[-1]["size"] == (w, h), "surface not ready")
            rows.append(
                dict(
                    source=physical, dest=[w, h], ready_sample_ms=ready, samples=samples
                )
            )
            (out / "transitions.json").write_text(json.dumps(rows, indent=1))
            print(
                physical,
                "->",
                z,
                len(samples),
                "non-empty samples, ready by ms:",
                ready,
                flush=True,
            )
            u.x = u.x * w // physical[0]
            u.y = u.y * h // physical[1]
            physical = (w, h)
            if coords:
                u.keys("alt-f4")
                u.wait(0.7)

        for coords, w, h in [
            ((726, 377), 1920, 1080),
            ((931, 376), 2560, 1440),
            ((526, 330), 1024, 768),
            ((931, 330), 1360, 768),
        ]:
            mode(coords, w, h)
            mode(None, 1280, 800)
        u.power()
    print(
        "PASS sampled transitions, directions",
        len(rows),
        "frames",
        sum(len(r["samples"]) for r in rows),
    )


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
