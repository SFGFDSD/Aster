#!/usr/bin/env python3
"""Cold exercise of migration, old state import and real restart, offline.
The default input is an independently serialized legacy test fixture. Optional
--old expects a powered off, standalone 0.8 TEST disk containing nonsecret
notes one.txt='first' and two.txt='second'. Never use a working/private VM.
"""

from pathlib import Path
import sys, json, argparse, subprocess
from driver import VM, require, sha
from desktop import board
from journey import snap, checked
from transfer import inspect, DOCS, tree_info
from migration import fixture

R = Path(__file__).resolve().parents[1]


def execute(*args):
    subprocess.run([sys.executable, R / "tools/transfer.py", *args], check=True)


def procedure(old, img, w, base08=None):
    h = sha(old)
    clean = sha(img)
    print("Old", h, "Clean", clean, flush=True)
    opts = ["--system", img.parent / "SYSTEM.id"]
    if base08 is not None:
        opts += ["--source-system", base08]
        subprocess.run([sys.executable, R / "tools/verify.py", "--system", base08, old], check=True)
    execute("migrate", old, img, w / "plan", "--plan", *opts)
    execute("migrate", old, img, w / "converted", *opts)
    before = json.loads((w / "plan/plan.json").read_bytes())
    after = json.loads((w / "converted/manifest.json").read_bytes())
    product = w / "converted/Aster-0.10.0.vdi"
    s = inspect(old)[2]
    v = inspect(product)[2]
    require(
        after["source_generation"] == s.generation
        and after["source_payload_checked"]
        and before["entries"] == after["entries"] == tree_info(v),
        "migration plan",
    )
    for name, val in s.files.items():
        require(
            name in v.files and val == v.files[name] and s.attrs[name][0] == v.attrs[name][0],
            "lost old payload or date",
        )
    require(h == sha(old) and clean == sha(img), "modified source VM")
    print(
        "PASS plan, whole input checksums, bytes and timestamps",
        len(before["entries"]),
        "items",
        flush=True,
    )
    return product


def inspect_synthetic(path, prior):
    v = inspect(path)[2]
    s = inspect(prior)[2]
    for p, data in s.files.items():
        require(
            p in v.files and v.files[p] == data and v.attrs[p] == s.attrs[p],
            "migration changed a legacy file: " + repr(p),
        )
    bookmarks = checked(v, "Bookmarks")
    require(len(bookmarks) == 2304 and b"https://example.org/\0" in bookmarks, "bookmark migration")
    require(
        json.loads(v.files[DOCS + b".Board.json"]) == [{"title": "我的作品", "stage": 1}],
        "board import",
    )
    print(
        "PASS one checked bookmark, Board, empty folder, Chinese paths, all bytes and times after reboot and S5"
    )
    return bookmarks


def legacy(u):
    u.wait(1)
    u.click(1213, 773)
    snap(u, "leapday")
    u.click(1183, 384)
    snap(u, "january")
    u.click(1183, 384)
    snap(u, "december")
    u.click(1111, 699)
    snap(u, "today")
    u.keys("esc")
    u.keys("f1", "ctrl-shift-o")
    snap(u, "bookmark")
    u.keys("alt-f4", "f6")
    u.wait(0.7)
    u.click(290, 332)
    snap(u, "volume-43")
    u.keys("alt-f4")
    board(u, False)
    u.click(44, 774)
    u.click(384, 709)
    snap(u, "reboot")
    m = u.mark()
    u.keys("ret")
    u.until("reset request, forced=0", m)
    u.until("desktop ready", m, 95)
    u.x, u.y = 640, 400
    u.wait(1)
    u.keys("f9", "f1", "ctrl-shift-o")
    snap(u, "after-restart")
    u.keys("alt-f4")
    u.power()


def run(img, d, real, ram, pace):
    d.mkdir(mode=0o700)
    old = d / "v1.raw"
    fixture(old)
    src = procedure(old, img, d)
    with VM(src, d / "synthetic", ram=ram, wall="2024-02-29T04:00:00", pace=pace, restart=True) as u:
        legacy(u)
    a = d / "synthetic/test.vdi"
    bm = inspect_synthetic(a, src)
    ss = (d / "synthetic/serial.log").read_text(errors="replace")
    require(
        ss.count("kernel entry") == 2 and ss.count("desktop ready") == 2,
        "cold reset did not finish boot",
    )
    with VM(a, d / "repeat", ram=ram, wall="2024-12-31T16:00:00", pace=pace) as u:
        u.wait(0.8)
        u.click(1204, 773)
        snap(u, "midnight")
        u.keys("esc", "f1", "ctrl-shift-o")
        snap(u, "still-one")
        u.keys("alt-f4")
        board(u, False)
        u.power()
    require(bm == inspect_synthetic(d / "repeat/test.vdi", src), "bookmark duplication")
    if real:
        q = d / "actual"
        q.mkdir()
        trusted = R / "docs/BASE08.id"
        oldsha = sha(real)
        s = inspect(real)[2]
        require(
            s.files == {DOCS + b"one.txt": b"first", DOCS + b"two.txt": b"second"},
            "wrong test fixture",
        )
        src = procedure(real, img, q, trusted)
        with VM(src, q / "work", ram=ram, pace=pace) as u:
            u.keys("f2")
            snap(u, "two-notes")
            u.keys("ctrl-f")
            u.type("two.txt")
            u.keys("ret")
            u.wait(0.7)
            u.keys("down", "ret")
            snap(u, "second")
            u.keys("alt-f4")
            u.power()
        after = inspect(q / "work/test.vdi")[2]
        for p, data in s.files.items():
            require(after.files[p] == data and after.attrs[p][0] == s.attrs[p][0], "actual note lost")
        require(sha(real) == oldsha, "old VM changed")
        print("PASS real S5 return, 0.8 fixture unchanged", oldsha)


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--old", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    args = ap.parse_args()
    run(args.image, args.output, args.old, args.ram, args.pace)
