#!/usr/bin/env python3
"""T02/T03/T05: actual desktop recovery on two simulated bad media, then
restore the earlier generation to a separate VM. Never change supplied media.
The double-failure copy and all payloads are made by this test in a new dir.
"""

from pathlib import Path
import argparse
import shutil
import subprocess
import sys
import json
from driver import VM, sha, require
from journey import R, DOCS, inspect, snap
from transfer import Disk, SLOT, publish

NOTE = DOCS + b"known.txt"
STAMP = 1709222399


def prepare(image, d):
    tag, base, s, fp, _ = inspect(image, empty_ok=True)
    require(
        tag == b"ASTERFS3"
        and not s.files
        and s.generation == 0
        and fp == (R / "docs/SYSTEM.id").read_text().strip(),
        "need empty reference disk",
    )
    d.mkdir(mode=0o700)

    def add(k, data=None):
        s.files[k] = data
        s.attrs[k] = (STAMP, s.nextid)
        s.nextid += 1

    for name in (".aster", "Desktop", "Downloads", "Trash", "Inbox", "Outbox"):
        add(DOCS + name.encode())
    add(NOTE, b"Version A")
    path = DOCS
    for i in range(45):
        path += ("d%02d" % i).encode()
        add(path)
        path += b"/"
    for i in (0, 1, 4095, 4096, 4097):
        add(path + str(i).encode() + b".bin", bytes([i % 253]) * i)
    sibling = d / "degraded.vdi"
    shutil.copyfile(image, sibling)
    older = publish(sibling, base, s)
    s = inspect(sibling)[2]
    s.files[NOTE] = b"Version B"
    s.attrs[NOTE] = (STAMP + 10, s.attrs[NOTE][1])
    newer = publish(sibling, base, s)
    both = d / "damaged.vdi"

    def flip(copy, bank):
        with copy.open("r+b") as f:
            disk = Disk(f)
            idx, r = divmod((base + bank * SLOT) * 512, disk.unit)
            require(disk.blocks[idx] < len(disk.blocks), "missing root")
            at = disk.offset + disk.blocks[idx] * disk.unit + r + 36
            f.seek(at)
            b = f.read(1)
            f.seek(at)
            f.write(bytes([b[0] ^ 1]))
            print("Fixture: corrupt root checksum", copy.name, bank, "at", at)

    flip(sibling, newer.bank)
    shutil.copyfile(sibling, both)
    flip(both, older.bank)
    require(
        older.files[NOTE] == b"Version A"
        and newer.files[NOTE] == b"Version B"
        and older.generation == 1
        and newer.generation == 2,
        "two generations",
    )
    return older


def cli(*args, rc=0, tool="transfer"):
    p = subprocess.run(
        [sys.executable, "-B", R / "tools" / (tool + ".py"), *args], capture_output=True, text=True
    )
    print(tool, "rc", p.returncode, (p.stdout + p.stderr).strip()[-250:], flush=True)
    require(p.returncode == rc, "unexpected exit status: " + tool)


def boot(src, d, ram, pace, kind):
    h = sha(src)
    with VM(src, d, ram=ram, pace=pace) as u:
        if kind == "degraded":
            require("Prism fallback mounted read-only" in u.text(), "no fallback")
        elif kind == "damaged":
            require("Prism locked read-only" in u.text(), "no stop-write")
        u.keys("f6")
        u.wait(0.85)
        u.click(286, 351)
        snap(u, "health", 1)
        u.keys("alt-f4", "f2")
        snap(u, "documents", 0.85)
        u.keys("ctrl-shift-n")
        u.wait(0.5)
        u.keys("ctrl-a")
        u.type("new-folder")
        snap(u, "mkdir")
        u.keys("ret")
        snap(u, "result", 0.4)
        if kind == "damaged":
            u.click(397, 192)
            snap(u, "recovery-link", 0.79)
            u.keys("alt-f4")
            u.wait(0.67)
        else:
            u.keys("ctrl-f")
            u.type("known.txt")
            u.keys("ret")
            u.wait(0.9)
            u.keys("down", "ret")
            snap(u, "version", 1.1)
            if kind == "degraded":
                u.keys("ctrl-a", "ctrl-c", "x", "ctrl-s")
                snap(u, "read-only", 0.47)
        u.keys("alt-f4")
        u.wait(0.72)
        u.power()
    p = d / "test.vdi"
    log = (d / "serial.log").read_text(errors="replace")
    if kind != "rebuilt":
        require("Prism commit" not in log, "unexpected commit")
        require(sha(p) == h, "container written on protected boot")
        print("PASS no byte changed on protected disk", kind, h, flush=True)
    return p


def run(image, d, ram, pace):
    h = sha(image)
    older = prepare(image, d)
    sid = R / "docs/SYSTEM.id"
    a = d / "degraded.vdi"
    b = d / "damaged.vdi"
    for p, kind, rc in [(a, "degraded", 2), (b, "damaged", 1)]:
        cli(p, "--system", sid, tool="verify", rc=rc)
        boot(p, d / kind, ram, pace, kind)
    opts = ["--source-system", sid, "--system", sid]
    dest = d / "fresh"
    cli("rebuild", a, image, d / "denied", *opts, rc=1)
    cli("rebuild", b, image, d / "lost", *opts, "--recover", rc=1)
    require(
        not any((d / n / "OK").exists() for n in ["denied", "lost"]), "unrecoverable marked safe"
    )
    cli("rebuild", a, image, d / "plan", *opts, "--recover", "--plan")
    cli("rebuild", a, image, dest, *opts, "--recover")
    plan = json.loads((d / "plan/plan.json").read_bytes())
    report = json.loads((dest / "manifest.json").read_bytes())
    require(
        plan["entries"] == report["entries"]
        and plan["recovered"]
        and plan["estimated_allocation"] == 24576
        and len(plan["entries"]) == 57,
        "wrong plan",
    )
    p = dest / "Aster-0.12.0-dev.1.vdi"
    s = inspect(p)[2]
    require(s.files == older.files and s.attrs == older.attrs, "recovery differs")
    t = inspect(boot(p, d / "restored", ram, pace, "rebuilt"))[2]
    require(
        DOCS + b"new-folder" in t.files and t.files[DOCS + b"new-folder"] is None,
        "new volume not writable",
    )
    for k, data in older.files.items():
        require(
            t.files.get(k) == data and k in t.files and t.attrs[k] == older.attrs[k],
            "contents or metadata changed: " + str(k),
        )
    require(sha(image) == h, "reference changed")
    print(
        "PASS recovered A: 45 levels, allocation edge cases and all identities retained. mkdir allowed only on rebuilt disk."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
