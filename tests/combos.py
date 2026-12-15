#!/usr/bin/env python3
"""Fresh-install style persistence, including cancel, leaving the page, save
slots versus Apply, cold reload, and scoped reset. Keyboard + pointer only.
The other preferences must not be part of a saved style. No real data.
"""

import argparse
import struct
from pathlib import Path
from driver import VM, require, sha
from journey import inspect, checked, snap

PREF = "version light accent round wall top military dbl volume show_ext hidden thumb view grid snap peek speed scroll invert share_text days search restore zoom scale compact fit engine history density bar block download hide0 hide1 hide2 cw0 cw1 cw2 cw3 co0 co1 co2 co3 sort reverse quick recent openhtml clock reduce sticky look pack rail launcher opacity tight labels fixedwall note_all fixedpack".split()
SLOT = "version look accent round wall pack rail launcher opacity tight labels fixedwall fixedpack fit scale density clock".split()


def values(snap, file, fields, n):
    b = checked(snap, file)
    require(len(b) == n + 4 * len(fields), file + " layout")
    result = dict(zip(fields, struct.unpack_from("<%di" % len(fields), b)))
    print(
        file,
        {
            k: result[k]
            for k in result
            if k in ("version", "look", "wall", "rail", "launcher", "pack", "round", "engine", "note_all")
        },
    )
    return result


def run(image, out, ram, pace):
    h = sha(image)
    src = image
    out.mkdir()
    for turn in range(2):
        dest = out / str(turn)
        with VM(src, dest, ram=ram, pace=pace) as u:

            def hit(x, y, shot, control=None):
                m = u.mark()
                u.click(x, y)
                snap(u, shot, 0.75)
                if control is not None:
                    u.until(r"btn=1 .* k=%d\b" % control, m, 6)

            def preview(key, n):
                m = u.mark()
                u.keys(key)
                u.until(r"\[style\] draft=1 preset=%d " % n, m, 7)
                u.wait(0.7)

            def cancel(method, n):
                m = u.mark()
                method()
                u.until(r"\[style\] draft=0 preset=%d " % n, m, 7)
                u.wait(0.65)

            u.keys("f6")
            snap(u, "first", 2.0)
            if turn == 0:
                hit(280, 394, "search")
                u.keys("3")
                snap(u, "baidu")
                hit(280, 270, "double")
                u.keys("2")
                snap(u, "all")
                hit(294, 193, "initial-look")
                u.keys("left")
                u.wait(0.55)
                hit(1003, 315, "store1", 290)
                u.keys("right")
                preview("9", 8)
                u.keys("left")
                u.wait(0.55)
                hit(1002, 430, "store2", 291)
                u.keys("right")
                preview("8", 7)
                u.keys("left")
                u.wait(0.55)
                hit(1004, 553, "store3", 292)
                hit(1002, 315, "confirm-replace", 290)
                u.keys("esc")
                u.wait(0.45)
                # Saving a slot must never change the system startup settings.
                cancel(lambda: hit(283, 393, "leave"), 1)
                hit(279, 191, "back")
                preview("2", 8)
                u.keys("ret")
                snap(u, "applied", 1)
                preview("3", 7)
                cancel(lambda: u.keys("esc"), 8)
                u.shot("aborted")
                preview("1", 1)
                cancel(lambda: u.keys("alt-f4"), 8)
                u.keys("f6")
                snap(u, "reopen", 0.9)
                u.keys("alt-f4")
                u.wait(0.7)
            else:
                u.keys("left")
                snap(u, "slots")
                preview("3", 7)
                snap(u, "loaded3")
                preview("1", 1)
                snap(u, "loaded1")
                cancel(lambda: u.keys("esc"), 8)
                hit(923, 139, "scope-reset")
                u.keys("ret")
                snap(u, "default", 1.36)
                hit(281, 390, "engine-still-baidu")
                hit(281, 270, "still-whole")
                u.keys("alt-f4")
                u.wait(0.61)
            u.power()
        src = dest / "test.vdi"
        s = inspect(src)[2]
        p = values(s, "Prefs", PREF, 1024)
        slots = [values(s, "Style-%d" % i, SLOT, 512) for i in (1, 2, 3)]
        require(
            p["version"] == 1201 and p["engine"] == 2 and p["note_all"] == 1 and not p["share_text"],
            "different application preferences",
        )
        require(
            [v["look"] for v in slots] == [1, 8, 7] and [v["pack"] for v in slots] == [1, 8, 7],
            "wrong slot or accidental overwrite",
        )
        require([v["rail"] for v in slots] == [1, 1, 5], "wrong shelf")
        expected = slots[0 if turn else 1]
        require(all(p[k] == expected[k] for k in SLOT[1:]), "unexpected applied style")
    require(h == sha(image), "original changed")
    print("PASS 3 slots, cancellation via Esc/page/close/overwrite, cold start, B-only reset")


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("image", type=Path)
    a.add_argument("out", type=Path)
    a.add_argument("--ram", type=int, default=1024)
    a.add_argument("--pace", type=float, default=1)
    run(**vars(a.parse_args()))
