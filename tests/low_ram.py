#!/usr/bin/env python3
"""Low-memory mode gate and fallback. Synthetic guest only, no memory hog.

Give the VM just enough RAM to start; never alter its kernel or lie about free
pages. Trigger the native warning, then try the small preset and return to
1280x800. A static framebuffer without any later input checks does not pass.
Tested coordinate system: std VGA, UI 100%, factory configuration.
"""

import argparse
import hashlib
import json
import re
import time
from pathlib import Path

from PIL import Image, ImageChops, ImageStat
from driver import VM, require


def check(image, dest, ram):
    records = []
    home = (1280, 800)
    small = (1360, 768)
    with VM(image, dest, ram=ram) as u:

        def capture(name, keep=False):
            u.send("screendump sample.ppm")
            p = dest / "sample.ppm"
            with Image.open(p) as frame:
                cropped = frame.crop((80, 96, 880, 688)).convert("L")
                st = ImageStat.Stat(cropped)
                jump = ImageStat.Stat(
                    ImageChops.difference(
                        cropped.crop((0, 0, 800, 591)), cropped.crop((0, 1, 800, 592))
                    )
                ).mean[0]
                region = frame.crop((751, 440, 883, 573)).convert("RGB")
                row = dict(
                    phase=name,
                    size=frame.size,
                    s=u.seconds(),
                    mean=round(st.mean[0], 3),
                    sd=round(st.stddev[0], 3),
                    step=round(jump, 4),
                    crop=hashlib.sha256(region.tobytes()).hexdigest(),
                )
                records.append(row)
                clear = st.mean[0] >= 4 and st.stddev[0] >= 2 and jump < 10
                if keep or not clear:
                    frame.save(dest / (name + ".png"))
                if not clear:
                    (dest / "HOLD").touch()
                    (dest / "frames.json").write_text(json.dumps(records, indent=2))
                    raise AssertionError("captured empty or striped output")
            p.unlink()
            return row

        def sample(name, seconds):
            end = time.monotonic() + seconds
            group = [capture(name, True)]
            while time.monotonic() < end:
                u.wait(0.068)
                group.append(capture(name))
            return group

        u.wait(2.0)
        before = capture("before", True)
        u.keys("ctrl-alt-d")
        u.wait(1.2)
        u.shot("presets")
        start = u.mark()
        u.click(931, 376)
        denied = sample("denied", 3.6)
        log = u.text()[start:]
        require(
            "[scan] applied" not in log and all(r["size"] == home for r in denied),
            "unexpected hardware change",
        )
        require(
            "931,376 btn=1" in log and log.count("k=5") >= 2, "not the large preset"
        )
        start = u.mark()
        u.click(931, 330)
        mild = sample("smaller", 3.7)
        smalllog = u.text()[start:]
        size = mild[-1]["size"]
        require(size in (small, home), "unexpected mode")
        w, h = size
        u.x, u.y = u.x * w // 1280, u.y * h // 800
        u.keys("alt-f4")
        u.wait(1.1)
        capture("small-desktop", True)
        u.keys("ctrl-alt-0")
        back = sample("back", 2.7)
        require(back[-1]["size"] == home, "did not return home")
        u.x, u.y = u.x * 1280 // w, u.y * 800 // h
        u.wait(2.2)
        after = capture("restored", True)
        u.keys("f6")
        u.wait(0.95)
        settings = capture("settings", True)
        u.keys("alt-f4")
        u.wait(1.1)
        (dest / "frames.json").write_text(json.dumps(records, indent=2))
        u.power()
    samples = re.findall(
        r"\[sample\] (\d+) ms, (\d+) MiB free",
        (dest / "serial.log").read_text(errors="replace"),
    )
    result = dict(
        supplied=ram,
        samples=len(records),
        reported_free_MiB=[int(free) for _, free in samples],
        denied_samples=len(denied),
        small=size,
        kept_low_layer="Inlet-1x.png decoded=1280x800 projection=1360x850 native=1360x768"
        in smalllog,
        same_sail=before["crop"] == after["crop"],
        kbd=settings["crop"] != after["crop"],
        worst_jump=max(r["step"] for r in records),
        min_sd=min(r["sd"] for r in records),
    )
    (dest / "pressure.json").write_text(json.dumps(result, indent=2))
    print(result)
    require(
        size == small
        and "[stage] preparing 1360x768" in smalllog
        and result["kept_low_layer"],
        "did not exercise 1x",
    )
    require(result["same_sail"] and result["kbd"], "stale display or wallpaper")
    print(
        "PASS real low-memory refusal + reduced layer + return + F6; inspect the warning frame manually"
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("dest", type=Path)
    ap.add_argument("--ram", type=int, choices=range(244, 257), default=248)
    a = ap.parse_args()
    check(a.image, a.dest, a.ram)
