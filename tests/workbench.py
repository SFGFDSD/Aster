#!/usr/bin/env python3
"""End-to-end checks of the production ZIP, input & search UI on QEMU.
Creates only fresh test files. Use a clean 0.10 VDI. No host directories are mounted.
"""

import argparse
import sys
import subprocess
import os
import struct
import io
import zipfile
from pathlib import Path
from driver import VM, require, sha
from desktop import letters
from transfer import inspect, DOCS
from sample import STAMP

R = Path(__file__).resolve().parents[1]
IN = DOCS + b"Inbox/"
DATA = bytes(range(256)) * 16 + b"!"
NAME = "FoldJS.txt"


def fixture(d):
    d.mkdir()
    many = d / "lot"
    many.mkdir()
    for j in range(1000):
        (many / ("item%04d.txt" % j)).write_bytes(struct.pack("<I", j))
    (d / "entry.txt").write_bytes("原文".encode())
    (d / "large.txt").write_bytes(b"x" * 65535 + b"END beyond 64KiB")
    (d / "sample.bin").write_bytes(DATA)

    def zipfile0(name, entries):
        with zipfile.ZipFile(d / (name + ".zip"), "x") as z:
            for key, val in entries:
                zi = zipfile.ZipInfo(key, (2024, 2, 29, 23, 59, 58))
                z.writestr(zi, val)

    zipfile0("spring", [("中文/", b""), ("中文/空 目录/", b""), ("中文/字节.bin", DATA)])
    # DOS timestamps here are intentionally years apart from the UTC record.
    # Omit the first file's UTC metadata from the central directory only.
    with zipfile.ZipFile(d / "clock.zip", "x") as z:
        for nm, extra in [
            ("local.txt", struct.pack("<HHBI", 0x5455, 5, 1, STAMP)),
            (
                "ntfs.txt",
                struct.pack(
                    "<HHIHHQQQ", 10, 32, 0, 1, 24, (STAMP + 11644473600) * 10_000_000 + 4321, 0, 0
                ),
            ),
        ]:
            zi = zipfile.ZipInfo(nm, (2000, 1, 1, 0, 0, 0))
            zi.extra = extra
            z.writestr(zi, b"UTC")
    c = d / "clock.zip"
    raw = c.read_bytes()
    i = raw.index(struct.pack("<HHBI", 0x5455, 5, 1, STAMP), raw.index(b"PK\x01\x02"))
    c.write_bytes(raw[:i] + b"xx" + raw[i + 2 :])
    zipfile0("broken", [("first.txt", b"first"), ("invalid.bin", DATA)])
    f = d / "broken.zip"
    b = f.read_bytes()
    i = b.index(DATA)
    f.write_bytes(b[:i] + b"!" + b[i + 1 :])
    zipfile0("longrun", [("pack/p%03d.bin" % i, DATA) for i in range(180)])
    zipfile0("unsafe", [("../never.txt", b"This must never be extracted")])
    for p in [*d.rglob("*"), d]:
        os.utime(p, (STAMP, STAMP))


def prepare(src, out):
    out.mkdir(mode=0o700)
    d = out / "fixture"
    fixture(d)
    digest = sha(src)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", src, out / "input", *sorted(d.iterdir())],
        check=True,
    )
    require(digest == sha(src) and (out / "input/OK").exists(), "input SHA or report")
    return out / "input/Aster-0.12.0-dev.1.vdi"


def select(u, term, key=None):
    u.keys("ctrl-f", "ctrl-a")
    u.type(term)
    u.keys("ret")
    u.wait(1.5)
    u.keys("down")
    if key:
        u.shot(key)


def actions(u):
    u.keys("f2")
    u.wait(0.5)
    u.click(248, 290)
    u.wait(0.7)
    u.shot("inbox")
    select(u, "item0999", "search-1000")
    u.keys("alt-ret")
    u.wait(0.48)
    u.shot("properties")
    u.keys("esc")
    for name in ["broken", "unsafe", "longrun", "spring", "spring", "clock"]:
        select(u, name + ".zip")
        u.keys("ctrl-shift-u")
        if name == "longrun":
            u.shot("interrupt")
            u.keys("esc")
            u.wait(0.7)
            u.shot("cancelled")
        else:
            u.wait(0.75)
            u.shot(name + "-" + str(u.mark()))
    for term in ["sample.bin", "large.txt"]:
        select(u, term)
        u.keys("ret")
        u.wait(0.45)
        u.keys("x", "ctrl-s")
        u.shot(term.split(".")[0] + "-protect")
        u.keys("alt-f4")
        u.wait(0.65)
    select(u, "entry.txt", "before-rename")
    u.keys("ctrl-f2")
    letters(u, proof="rename-letters")
    u.type(".txt")
    u.shot("rename")
    u.keys("ret")
    u.wait(0.8)
    u.keys("ctrl-f", "ctrl-a")
    letters(u, proof="search-letters")
    u.keys("ret")
    u.wait(1.6)
    u.keys("down")
    u.shot("found")
    u.keys("ctrl-shift-e")
    u.type("mirror")
    u.keys("ret")
    u.wait(0.8)
    u.shot("deflate")
    select(u, "mirror.zip")
    u.keys("ctrl-shift-u")
    u.wait(1)
    u.shot("inflate")
    u.click(239, 288)
    u.wait(0.75)
    u.shot("result")
    u.power()


def check_files(src, img):
    a = inspect(src)[2]
    s = inspect(img)[2]
    x = s.files
    k = IN + NAME.encode()
    old = IN + b"entry.txt"
    print("published", s.generation, "entries", len(x), "after", a.generation, len(a.files))
    for name, value in a.files.items():
        target = k if name == old else name
        require(x.get(target) == value and target in x, "changed or missing " + repr(target))
        if name != IN[:-1]:
            require(a.attrs[name] == s.attrs[target], "wrong mtime/id " + repr(target))
    require(
        old not in x
        and not any(
            b"never.txt" in n
            or n.startswith(
                (IN + b"longrun/", IN + b"broken/", IN + b"unsafe/", DOCS + b".aster/unpack-")
            )
            for n in x
        ),
        "unexpected access or partial unzip",
    )
    for p in ["spring", "spring (2)"]:
        for name, val in [("中文", None), ("中文/空 目录", None), ("中文/字节.bin", DATA)]:
            path = IN + (p + "/" + name).encode()
            require(
                path in x and x[path] == val and s.attrs[path][0] == STAMP - 1,
                "DOS time (+08:00) or CRC " + repr(path),
            )
    for key in ["local.txt", "ntfs.txt"]:
        p = IN + b"clock/" + key.encode()
        require(x[p] == b"UTC" and s.attrs[p][0] == STAMP, "UTC time not preferred " + key)
    copy = IN + b"mirror/" + NAME.encode()
    require(x[copy] == x[k] and s.attrs[copy][0] == STAMP, "guest unzip")
    with zipfile.ZipFile(io.BytesIO(x[IN + b"mirror.zip"])) as z:
        info = z.getinfo(NAME)
        require(
            z.read(info) == x[k] and struct.unpack_from("<HHBI", info.extra) == (0x5455, 5, 1, STAMP),
            "guest ZIP time or data",
        )
    require(
        set(x)
        - set(a.files)
        - {
            k,
            copy,
            IN + b"mirror",
            IN + b"mirror.zip",
            IN + b"clock",
            IN + b"clock/local.txt",
            IN + b"clock/ntfs.txt",
        }
        == {n for n in x if n.startswith((IN + b"spring/", IN + b"spring (2)/", DOCS + b".aster/"))}
        | {
            IN + b"spring",
            IN + b"spring (2)",
            DOCS + b".aster",
            DOCS + b"Downloads",
            DOCS + b"Outbox",
            DOCS + b"Trash",
            DOCS + b"Desktop",
        },
        "unexpected extra members",
    )
    print(
        "PASS 1000 originals, Ctrl+F2, 64 KiB guard, binary, UTC central/local, NTFS subsecond, DOS, new destination on second extraction, no broken/unsafe/cancelled members"
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path)
    ap.add_argument("dest", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    image = prepare(a.source, a.dest)
    with VM(image, a.dest / "work", ram=a.ram, pace=a.pace) as u:
        actions(u)
    check_files(image, a.dest / "work/test.vdi")
