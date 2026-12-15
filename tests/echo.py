#!/usr/bin/env python3
"""T12/T13. PS/2 and cold boot of the offline IndexedDB.html example in Transfer.
Use an isolated clean disk and a NEW output folder; no network or scripting.
"""

from pathlib import Path
import argparse
import subprocess
import sys
from desktop import letters
from driver import VM, require, sha
from journey import DOCS, K, R, inspect, snap
from replica import launch


def run(image, out, ram, pace):
    h = sha(image)
    out.mkdir(mode=0o700)
    html = R / "examples/IndexedDB.html"
    subprocess.run(
        [sys.executable, R / "tools/transfer.py", "import", image, out / "input", html], check=True
    )
    p = out / "input/Aster-0.12.0-dev.1.vdi"
    key = DOCS + b"Inbox/IndexedDB.html"
    s = inspect(p)[2]
    for step in ("write", "cold"):
        with VM(p, out / step, ram=ram, pace=pace) as u:
            if step == "write":
                u.keys("f2")
                u.wait(0.81)
                u.click(250, 288)
                u.wait(0.74)
                u.click(440, 268, 2)
                m = u.mark()
                u.click(498, 384)
                u.until("btn=1 win=1 a=155", m, 5)
                snap(u, "install", 0.89)
                u.keys("ret")
                u.wait(1.53)
                u.keys("alt-f4")
                u.wait(0.88)
            launch(u, 318, 6, "opening")
            snap(u, "before", 2)
            if step == "write":
                u.click(490, 318)
                letters(u, proof="literal")
                u.type(" 718")
                snap(u, "entered", 1)
                u.keys("ret")
            snap(u, "result", 2.45)
            u.power()
        p = out / step / "test.vdi"
        t = inspect(p)[2]
        require(
            t.files[key] == s.files[key] == html.read_bytes() and t.attrs[key] == s.attrs[key],
            "source changed",
        )
        require(K + b"State-101" not in t.files, "unexpected localStorage checkpoint")
        root = K + b"IDB-101/v1/aster-page_app101_0/"
        db = [k for k in t.files if k.startswith(root) and k.endswith(b"/IndexedDB.sqlite3")]
        require(len(db) == 1, "no app database")
        raw = t.files[db[0]] + t.files.get(db[0] + b"-wal", b"")
        require(
            any("FoldJS 718".encode(enc) in raw for enc in ("latin-1", "utf-16le")),
            "missing synthetic text in native IDB files",
        )
        print(
            "PASS",
            step,
            "source bytes, mtime and ID unchanged; no text snapshot; marker in database or WAL",
        )
    require(h == sha(image), "reference changed")
    print(
        "Review both result.png frames for the same text, random ID and UTC field. Bytes alone do not prove the read."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
