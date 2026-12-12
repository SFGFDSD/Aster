#!/usr/bin/env python3
"""Optional F8 measurement, never part of offline tests. NAT; no account.
--play only attempts the known play control for the observed 480x360 / 220 s
item after a visual guard. No seek, reload, URL rewriting, API, or media copy.
Keep this test's third-party frames and WAV private. Review, don't republish.
"""

from pathlib import Path
import argparse, sys, json, re, subprocess
from PIL import Image
from driver import VM, require
from desktop import R
from transfer import inspect


def states(log):
    return [
        (int(m), v)
        for m, x in re.findall(r"^\[media (\d+) ms\] (\[.*\])", log, re.M)
        for v in json.loads(x)
    ]


def control(d):
    # A/B guard against clicking a blank page, changed site layout or unrelated link.
    with Image.open(d / "pre-play.png") as im:
        page = im.convert("L")
        button = page.crop((136, 639, 155, 658))
        black = page.crop((119, 634, 277, 670))
        return (
            sum(button.histogram()[181:]) > 90
            and sum(black.histogram()[:84]) > 4350
            and all(page.getpixel(pair) > 155 for pair in ((140, 643), (140, 654), (148, 648)))
            and all(page.getpixel(pair) < 95 for pair in ((152, 641), (152, 656), (131, 648)))
        )


def initial_guard(t, expected_ms):
    # Three exact, separately selectable metadata readings; never infer position
    # from buffered time. Check once before the pointer move and again after it.
    return (
        t["paused"]
        and t["time"] == 0
        and not t["seeking"]
        and not t["error"]
        and t["ready"] >= 1
        and (t["w"], t["h"], t["duration"]) == (480, 360, expected_ms / 1000)
    )


def run(image, d, play, ram, pace, initial, observe=42):
    s = inspect(image, empty_ok=True)[2]
    require(not s.files and not s.generation, "only clean VM")
    d.mkdir(mode=0o700)
    w = d / "work"
    intervention = False
    with VM(image, w, net=True, audio=True, ram=ram, pace=pace) as u:
        u.until("IPv4 10.0.2.15")
        u.keys("f8")
        start = u.seconds()
        u.wait(1.4)
        u.shot("opened")
        while u.seconds() - start < 145 * pace:
            log = u.text()
            rows = states(log)
            if "WebProcess terminated" in log:
                break
            if "finished www.bilibili.com" in log and rows and rows[-1][1]["w"]:
                break
            u.wait(1)
        u.shot("site")
        rows = states(u.text())
        if rows:
            t = rows[-1][1]
            print("Pre-play", t, flush=True)
            # The same page has three initial values observed in separate
            # archived trials. In automatic mode lock one before moving the
            # pointer. Reject a transition to another, unknown values or a seek.
            if initial == 0:
                initial = next((v for v in (219166, 219196, 220000) if initial_guard(t, v)), 0)
            print("Locked initial duration, ms:", initial, flush=True)
            if play and initial and initial_guard(t, initial):
                u.move(143, 648)
                u.wait(2.8)
                u.shot("pre-play")
                if control(w) and initial_guard(states(u.text())[-1][1], initial):
                    print("PS/2 play click only at", u.seconds(), "s", flush=True)
                    u.click()
                    intervention = True
                else:
                    print("Play control not verified; no click")
        print(
            "Observation window, host seconds (excluding scaling and capture cost)",
            observe,
            flush=True,
        )
        for j in range(1, observe // 6 + 1):
            u.wait(6)
            u.shot("point-" + str(j))
            if "WebProcess terminated" in u.text():
                break
        u.keys("alt-f4")
        u.wait(3.5)
        u.power()
    log = (w / "serial.log").read_text(errors="replace")
    rows = states(log)
    subprocess.run(
        [sys.executable, R / "tools/analyse.py", "--log", w / "serial.log", "--wav", w / "orbit.wav"],
        check=True,
    )
    print("Intervention: PS/2 play=", intervention, "seek=False; samples:", len(rows))
    good = [
        (ms, a)
        for ms, a in rows
        if a.get("time") and a["w"] and a["h"] and not a["paused"] and not a["seeking"]
    ]
    if len(good) < 2:
        sys.exit("NO continuous-play evidence. Check network and client logs.")
    ms, v = good[0]
    end, b = good[-1]
    stats = dict(
        start=v,
        finish=b,
        media_delta_s=b["time"] - v["time"],
        guest_delta_s=(end - ms) / 1000,
        play_click=intervention,
    )
    (w / "media.json").write_text(json.dumps(stats, indent=2))
    print("OBSERVATION ONLY", stats)
    if stats["media_delta_s"] < 3 or b["frames"] <= v["frames"]:
        sys.exit("Video frames did not keep advancing")
    print("Visual motion and audible output require separate review.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    ap.add_argument("--online", action="store_true", required=True)
    ap.add_argument("--play", action="store_true")
    ap.add_argument(
        "--initial-ms",
        type=int,
        choices=[0, 220000, 219196, 219166],
        default=0,
        help="match a precise metadata value; 0 locks the first of three exact known values",
    )
    ap.add_argument(
        "--observe",
        type=int,
        choices=[42, 120],
        default=42,
        help="seconds of continued observation after the play test, no more clicks",
    )
    a = ap.parse_args()
    run(a.image, a.output, a.play, a.ram, a.pace, a.initial_ms, a.observe)
