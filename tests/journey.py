#!/usr/bin/env python3
"""The user's A/B/C route, driven on an isolated production guest. No JS helpers.
Use a clean VDI; the output directory cannot already exist. Requires PIL and QEMU.
The recording is for the 1280x800 default theme and PS/2 gain. Inspect the shots.
"""

from pathlib import Path
import argparse
import sys
import subprocess
import struct
import zlib
import json
import zipfile
import io
from driver import VM, sha, require
from desktop import letters
from transfer import DOCS, inspect
from sample import create, STAMP

R = Path(__file__).resolve().parents[1]
K = DOCS + b".aster/"
NAME = "灯廊"


def setup(image, d):
    d.mkdir(mode=0o700)
    f = create(d / "host")
    original = sha(image)
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, d / "input", f], check=True
    )
    require((d / "input/OK").exists() and original == sha(image), "input VM")
    return d / "input/Aster-0.12.0-dev.1.vdi"


def snap(u, key, delay=0.55):
    u.wait(delay)
    u.shot(key)


def webpage(u, mark, owner=0):
    u.until(r"\[WebKit \d+ ms\] finished local win=" + str(owner) + r" app=", mark, 45)
    u.wait(0.9)


def save_book(u, title, folder):
    u.keys("ctrl-d")
    u.type(title)
    u.keys("tab", "tab")
    u.type(folder)
    u.keys("ret")
    u.wait(0.8)


def work(u):
    u.keys("f2")
    u.wait(0.7)
    u.click(243, 289)
    snap(u, "inbox")
    u.click(440, 268)
    snap(u, "project")
    u.click(431, 268)
    snap(u, "natural")
    u.drag(1041, 261, 590, 343, "band-right")
    snap(u, "selected-3")
    u.drag(492, 286, 509, 342, "band-gap")
    snap(u, "selected-2")
    u.drag(1044, 275, 580, 353, "band-discard", cancel=True)
    snap(u, "selection-after-esc")
    u.click(1021, 193)
    snap(u, "icons")
    u.click(1060, 193)
    snap(u, "columns")
    u.click(985, 193)
    u.wait(0.35)
    u.drag(603, 235, 655, 235)
    u.drag(852, 235, 956, 235)
    snap(u, "reordered")
    u.keys("backspace")
    snap(u, "project-wider")
    m = u.mark()
    u.click(439, 450)
    snap(u, "consent")
    u.keys("ret")
    webpage(u, m)
    u.shot("original-01")
    save_book(u, "Gallery", "Works")
    u.click(1162, 105)
    u.shot("browser-menu")
    u.click(1096, 479)
    snap(u, "register")
    u.keys("ctrl-a")
    u.type("Beacon")
    u.click(608, 427)
    u.keys("ret")
    snap(u, "registered", 1.2)
    u.keys("f2")
    u.wait(0.5)
    u.click(438, 450, 2)
    u.shot("html-menu")
    u.click(510, 454)
    snap(u, "source")
    u.keys("ctrl-f")
    u.type("01")
    u.keys("tab")
    u.type("41")
    u.shot("replace")
    u.keys("ret", "ctrl-s")
    snap(u, "edited", 0.95)
    u.keys("alt-f4", "f1")
    u.wait(0.55)
    m = u.mark()
    u.keys("f5")
    webpage(u, m)
    u.shot("reloaded-41")
    u.keys("f2")
    u.wait(0.5)
    m = u.mark()
    u.click(437, 520)
    u.wait(0.7)
    u.keys("ret")
    webpage(u, m)
    u.shot("second")
    save_book(u, "Page2", "Detail")
    u.keys("ctrl-shift-o")
    snap(u, "two-bookmarks")
    u.keys("esc", "ctrl-tab")
    snap(u, "two-tabs")
    m = u.mark()
    u.click(54, 319)
    webpage(u, m, 6)
    u.shot("app-browser")
    u.click(325, 468)
    u.keys("ctrl-a")
    letters(u, proof="web-letters")
    m = u.mark()
    u.click(578, 469)
    u.until("app=101 saved 22 bytes", m, 15)
    snap(u, "web-saved")
    u.keys("f1", "alt-f4")
    snap(u, "app-without-browser", 1)
    u.keys("ctrl-l")
    snap(u, "app-origin")
    u.keys("esc")
    u.click(664, 468)
    snap(u, "app-next", 1.3)
    m = u.mark()
    u.keys("alt-f4")
    u.until("exit .*WebKitWebProcess status 0", m, 22)
    u.wait(1.1)
    # Move the whole tree. File bytes and mtimes must survive; permissions follow its ID.
    u.keys("f2", "backspace")
    u.wait(0.7)
    u.click(1041, 485)
    u.keys("down", "ctrl-x")
    u.click(250, 219)
    u.keys("ctrl-v")
    snap(u, "on-desktop", 1)
    u.click(1049, 392)
    u.keys("down", "ctrl-c")
    u.click(246, 326)
    u.keys("ctrl-v")
    snap(u, "copy", 0.3)
    snap(u, "outbox", 3.8)
    u.click(246, 219)
    u.wait(0.4)
    u.click(1043, 440)
    u.keys("down", "ctrl-shift-e")
    u.type("Roundtrip.zip")
    u.keys("ret")
    snap(u, "archive", 2.3)
    u.keys("ctrl-f")
    u.type("Roundtrip.zip")
    u.keys("ret")
    u.wait(0.7)
    u.keys("down", "ctrl-shift-u")
    snap(u, "unpack", 0.24)
    u.wait(4)
    u.click(247, 219)
    snap(u, "unpacked")
    u.keys("alt-f4")
    snap(u, "desktop-objects")
    u.drag(55, 416, 344, 413)
    snap(u, "repositioned")
    u.keys("f6")
    snap(u, "settings")
    # D (light, top bar), with the Cobalt wallpaper selected explicitly.
    # A theme is now a draft until Apply/Return, not a cyclic preference.
    m=u.mark()
    u.keys("4")
    u.until(r"\[style\] draft=1 preset=3 .*bar=3 ",m,10)
    snap(u, "day", 1.07)
    u.keys("right", "right")
    m=u.mark()
    u.keys("4")
    u.until(r"\[style\] draft=1 preset=3 .*wallpaper=2 bar=3 ",m,10)
    u.wait(1)
    u.keys("ret")
    snap(u, "rail", 1.05)
    u.click(288, 313)
    u.click(988, 205)
    u.click(740, 293)
    snap(u, "time")
    u.click(296, 353)
    snap(u, "storage")
    u.click(741, 564)
    snap(u, "volume-info")
    u.keys("esc", "alt-f4")
    snap(u, "before-off")
    u.power(top=True)


def checked(s, name):
    a = s.files[K + name.encode()]
    require(zlib.crc32(a[:-4]) == int.from_bytes(a[-4:], "little"), "bad CRC " + name)
    return a[:-4]


def inspect_work(input, output, removed=False):
    a = inspect(input)[2]
    s = inspect(output)[2]
    orig = DOCS + ("Inbox/" + NAME).encode()
    dst = DOCS + ("Desktop/" + NAME).encode()
    idx = dst + b"/index.html"
    require(not any(n.startswith(orig) for n in s.files), "source still in Inbox")
    require(
        s.attrs[idx][0] > STAMP and s.attrs[idx][1] == a.attrs[orig + b"/index.html"][1],
        "edit changed identity or not saved",
    )
    require(abs(s.attrs[dst][0] - s.attrs[idx][0]) < 3, "updated directory entry missing")
    print("changed mtime", STAMP, "->", s.attrs[idx][0], "retained id", s.attrs[idx][1])
    n = 0
    for prefix in ("Desktop/", "Outbox/", "Desktop/Roundtrip/"):
        root = DOCS + (prefix + NAME).encode()
        count = 0
        for p, val in a.files.items():
            if not p.startswith(orig):
                continue
            tail = p[len(orig) :]
            to = root + tail
            changed = tail == b"/index.html"
            require(
                to in s.files
                and s.files[to]
                == (val.replace(b"GALLERY     01", b"GALLERY     41") if changed else val),
                "tree member " + repr(to),
            )
            require(
                s.attrs[to][0]
                == (s.attrs[dst][0] if not tail else s.attrs[idx][0] if changed else STAMP),
                "timestamp " + repr(to),
            )
            if prefix == "Desktop/":
                require(s.attrs[to][1] == a.attrs[p][1], "id " + repr(to))
            count += 1
        require(count == 14, "expected root+13 members")
        print("PASS", prefix, count, "directory entries with mtime")
        n += count
    with zipfile.ZipFile(io.BytesIO(s.files[DOCS + b"Desktop/Roundtrip.zip"])) as z:
        require(len(z.namelist()) == 14 and z.testzip() is None, "ZIP CRC")
        for zi in z.infolist():
            p = DOCS + b"Desktop/" + zi.filename.rstrip("/").encode()
            require(
                zi.is_dir() == (s.files[p] is None) and z.read(zi) == (s.files[p] or b""),
                "ZIP payload",
            )
            require(struct.unpack_from("<HHBI", zi.extra) == (0x5455, 5, 1, s.attrs[p][0]), "ZIP UTC")
    m = checked(s, "Bookmarks")
    r = checked(s, "Sites")
    prefs = struct.unpack("<52i", checked(s, "Prefs")[:208])
    print(
        "bookmarks",
        len(m) // 2304,
        "app",
        struct.unpack_from("<ii", r),
        "prefs",
        prefs[:9],
        prefs[36:44],
    )
    require(len(m) == 4608 and b"Gallery\0" in m and b"Page2\0" in m and b"Detail\0" in m, "bookmarks")
    if not removed:
        require(
            struct.unpack_from("<ii", r) == (1, 101)
            and struct.unpack_from("<Q", r, 32)[0] == s.attrs[idx][1] + 8193,
            "app publication",
        )
        require(json.loads(s.files[K + b"State-101"]) == [["caption", "FoldJS"]], "web content")
        require(
            prefs[1] == 1
            and prefs[4:7] == (2, 1, 1)
            and prefs[8] in (34, 35, 36)
            and prefs[36:44] == (290, 156, 96, 93, 0, 1, 3, 2),
            "preference values",
        )
    else:
        require(
            not struct.unpack_from("<i", r)[0]
            and K + b"State-101" not in s.files
            and not prefs[1]
            and not prefs[5],
            "expected uninstall + preference reset",
        )
    print("PASS original tree, two copies, archive, bookmarks, preferences, application", flush=True)


def reboot(u):
    u.wait(1.2)
    u.shot("after-s5")
    m = u.mark()
    u.click(54, 373)
    u.until("restore acknowledged", m, 30)
    snap(u, "restored-app")
    u.keys("f1", "ctrl-shift-o")
    snap(u, "restored-bookmarks")
    m = u.mark()
    u.click(349, 269)
    snap(u, "moved-bookmark")
    u.keys("ret")
    webpage(u, m)
    u.shot("restored-41")
    u.keys("alt-f4", "alt-f4")
    u.wait(2.5)
    u.keys("f2")
    snap(u, "restored-columns")
    u.keys("alt-f4")
    u.power(top=True)


def reset(u):
    # Separate S5 so that a successful cold read is not confused with a reset.
    u.keys("f6")
    u.wait(0.65)
    u.click(291, 487)
    snap(u, "application-list")
    u.click(623, 290)
    snap(u, "options")
    u.click(692, 375)
    snap(u, "clear-prompt")
    u.keys("ret")
    snap(u, "no-snapshot")
    u.click(1012, 295)
    snap(u, "uninstall-prompt")
    u.keys("ret")
    snap(u, "no-app")
    u.click(283, 526)
    snap(u, "about")
    u.click(639, 467)
    snap(u, "reset-prompt")
    u.keys("ret")
    snap(u, "default-theme", 1.2)
    u.keys("alt-f4")
    snap(u, "source-kept")
    u.keys("f1", "ctrl-shift-o")
    snap(u, "bookmarks-kept")
    u.keys("alt-f4")
    u.power()


def unchanged(x, y):
    a = inspect(x)[2]
    b = inspect(y)[2]
    for n, v in a.files.items():
        if n.startswith(DOCS + b"Desktop/") or n.startswith(DOCS + b"Outbox/"):
            require(
                n in b.files and b.files[n] == v and a.attrs[n] == b.attrs[n],
                "post-boot change " + repr(n),
            )
    print("PASS pre-existing guest data and metadata preserved")


def read_export(d):
    p = d / "sent"
    manifest = json.loads((p / "manifest.json").read_bytes())
    rows = manifest["entries"]
    original = d / "work/test.vdi"
    s = inspect(original)[2]
    require(
        manifest["input_sha256"] == sha(original) and len(rows) == 14 and (p / "OK").is_file(),
        "missing export receipt",
    )
    expected = {
        k[len(DOCS + b"Outbox/") :].decode() for k in s.files if k.startswith(DOCS + b"Outbox/")
    }
    with zipfile.ZipFile(p / "Outbox.zip") as z:
        require(
            len(z.infolist()) == len(expected)
            and {r["member"] for r in rows} == expected
            and z.testzip() is None,
            "export completeness",
        )
        for rec in rows:
            rel = rec["member"]
            name = DOCS + b"Outbox/" + rel.encode("utf8")
            payload = s.files[name]
            zi = z.getinfo(rel + ("/" if payload is None else ""))
            require(
                zi.is_dir() == (payload is None) and z.read(zi) == (payload or b""),
                "returned file " + rel,
            )
            stamp, oid = s.attrs[name]
            require(
                (rec["mtime_utc"], rec["id"]) == (stamp, oid)
                and struct.unpack_from("<HHBI", zi.extra) == (0x5455, 5, 1, stamp),
                "returned metadata " + rel,
            )
    print(
        "PASS Outbox.zip: all 14 entries, including empty directory, payloads, UTC and manifest IDs",
        flush=True,
    )


def run(image, d, ram, pace):
    src = setup(image, d)
    exercise(src, d, ram, pace, R / "tools/transfer.py")


def exercise(src, d, ram, pace, exchange):
    # T16 reuses the exact same actions and all assertions with the extracted kit.
    with VM(src, d / "work", ram=ram, pace=pace) as u:
        work(u)
    current = d / "work/test.vdi"
    inspect_work(src, current)
    subprocess.run([sys.executable, exchange, "export", current, d / "sent"], check=True)
    read_export(d)
    with VM(current, d / "cold", ram=ram, pace=pace) as u:
        reboot(u)
    cold = d / "cold/test.vdi"
    inspect_work(src, cold)
    unchanged(current, cold)
    origlayout = checked(inspect(current)[2], "Positions")
    require(
        any(origlayout) and origlayout == checked(inspect(cold)[2], "Positions"),
        "desktop layout not preserved",
    )
    with VM(cold, d / "reset", ram=ram, pace=pace) as u:
        reset(u)
    last = d / "reset/test.vdi"
    inspect_work(src, last, True)
    unchanged(cold, last)
    print(
        "PASS journey: three real shutdowns, layout, app storage, edit, move, export, ZIP, cold and reset"
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("image", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--ram", type=int, default=2048)
    ap.add_argument("--pace", type=float, default=1)
    a = ap.parse_args()
    run(a.image, a.output, a.ram, a.pace)
