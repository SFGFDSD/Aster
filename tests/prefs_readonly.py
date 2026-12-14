#!/usr/bin/env python3
"""Exercise an unsuccessful appearance save on a disposable image.
Boot 1 writes real prefs and a slot. A separate test clone has the last root
invalidated, so it MUST mount the previous generation without write access.
No live, user-provided or referenced disk is modified. Expected result: the
new style is cancelled, and the old, readable volume remains byte-identical.
"""

import argparse, hashlib, json, shutil
from pathlib import Path
from driver import VM, sha, require
from journey import checked, snap, inspect
from transfer import Disk, SLOT
from combos import values, PREF, SLOT as STYLE


def switch(u, n):
    m = u.mark()
    u.keys(str(n + 1))
    u.until(r"\[style\] draft=1 preset=%d " % n, m, 8)
    u.wait(0.94)


def run(image, out, ram, pace):
    h = sha(image)
    out.mkdir()
    _, _, empty, _, bad = inspect(image, empty_ok=True)
    require(not empty.files and not empty.generation and not bad, "need a fresh image")
    with VM(image, out / "write", ram=ram, pace=pace) as u:
        u.keys("f6")
        u.wait(2.1)
        switch(u, 8)
        u.keys("ret")
        snap(u, "saved", 1)
        u.keys("left")
        u.wait(0.6)
        u.click(1003, 315)
        snap(u, "slot", 0.94)
        u.click(280, 270)
        u.wait(0.64)
        for x, step in [(960, 3), (600, 1), (780, 2)]:
            m = u.mark()
            u.click(x, 535)
            snap(u, "wheel-" + str(step))
            u.until(r"btn=1 win=4 a=\d+ k=%d\b" % (step + 1), m, 4)
        # Two preference saves, so both roots contain the wheel choice.
        u.keys("2")
        u.wait(0.7)
        u.keys("1")
        u.wait(0.7)
        u.keys("alt-f4")
        u.wait(0.74)
        u.power()
    src = out / "write/test.vdi"
    _, base, s, _, bad = inspect(src)
    p = values(s, "Prefs", PREF, 1024)
    require(p["scroll"] == 2 and p["look"] == 8 and p["volume"] == 64 and not bad, "pref values")
    slot = values(s, "Style-1", STYLE, 512)
    require(slot["look"] == 8, "saved slot")
    require(s.checked and s.generation >= 3, "not enough generations")
    path = out / "fault.vdi"
    shutil.copyfile(src, path)
    with path.open("r+b") as stream:
        d = Disk(stream)
        i, j = divmod((base + s.bank * SLOT) * 512, d.unit)
        require(d.blocks[i] < len(d.blocks), "root page")
        off = d.offset + d.blocks[i] * d.unit + j + 36
        stream.seek(off)
        v = stream.read(1)
        stream.seek(off)
        stream.write(bytes([v[0] ^ 1]))
    _, _, old, _, bad = inspect(path, accept=True)
    require(bad and old.generation == s.generation - 1, "expected protected fallback")
    p = values(old, "Prefs", PREF, 1024)
    require(p["look"] == 8 and p["scroll"] == 2, "wrong fallback")
    require(checked(old, "Style-1") == checked(s, "Style-1"), "wrong previous slot")
    digest = sha(path)
    with VM(path, out / "protected", ram=ram, pace=pace) as u:
        require("Prism fallback mounted read-only" in u.text(), "not protected")
        u.keys("f6")
        snap(u, "before", 2.1)
        switch(u, 1)
        u.shot("preview")
        u.keys("left")
        u.wait(0.51)
        u.click(1003, 315)
        snap(u, "replace")
        u.keys("ret")
        snap(u, "failed-slot", 0.64)
        u.keys("right")
        u.wait(0.63)
        m = u.mark()
        u.keys("ret")
        u.until(r"\[style\] draft=0 preset=8 ", m, 8)
        snap(u, "cancelled", 0.75)
        u.keys("alt-f4")
        u.wait(0.77)
        u.power()
    after = out / "protected/test.vdi"
    require(sha(after) == sha(path) == digest and sha(image) == h, "read-only media changed")
    require(
        "Prism commit" not in (out / "protected/serial.log").read_text(errors="replace"),
        "unexpected commit",
    )
    (out / "results.json").write_text(
        json.dumps(
            dict(
                input=h,
                protected=digest,
                generation=old.generation,
                style=slot["look"],
                wheel=p["scroll"],
                rollback=True,
            ),
            indent=2,
        )
    )
    path.unlink()
    print("PASS wheel 3/1/2, saved slot, protected overwrite, rollback to I, two S5, SHA-256 identical")


if __name__ == "__main__":
    a = argparse.ArgumentParser()
    a.add_argument("image", type=Path)
    a.add_argument("out", type=Path)
    a.add_argument("--ram", type=int, default=1024)
    a.add_argument("--pace", type=float, default=1)
    run(**vars(a.parse_args()))
