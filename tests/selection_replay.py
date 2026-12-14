#!/usr/bin/env python3
"""Check a fresh, byte-for-byte copy of selection.py's synthetic import.

Use the input/ directory created by this version of selection.py, not work/, a
personal VDI, or an old snapshot. This never remounts the old test drive or
alters the input. --start-only does not exercise the browser. No network.
"""

import argparse
import json
from pathlib import Path
from driver import VM, require, sha
from selection import PAGE, exercise
from journey import R, DOCS, inspect


SOURCE = DOCS + b"Inbox/select.html"
WANT = (
    "BlueWind 中文 / 42\n0123456789\nEnglish OK\n2345\n5678\n0123456789\n"
    "Eng\n 中文 /Test wodezuopin!\n1234\nAbc\n1234"
).encode("utf-8")


def check(folder):
    require(folder.is_dir() and not folder.is_symlink(), "use selection.py input/")
    image = folder / "Aster-0.12.0-dev.1.vdi"
    manifest = folder / "manifest.json"
    require((folder / "OK").is_file(), "incomplete import")
    hashes = (folder / "SHA256SUMS").read_text(encoding="utf-8").splitlines()
    for f in (image, manifest):
        require(f.is_file() and not f.is_symlink(), f.name)
        require(sha(f) + "  " + f.name in hashes, "changed input: " + f.name)
    m = json.loads(manifest.read_bytes())
    base = (R / "docs/IMAGE.sha256").read_text().split()[0]
    sid = (R / "docs/SYSTEM.id").read_text().strip()
    require(m["operation"] == "import" and m["source_intact"] and not m["recovered"], "not a plain import")
    require(m["input_sha256"] == m["base_sha256"] == base, "not based on the release VDI")
    _, _, tree, system, err = inspect(image)
    require(not err and sid == system == m["system_sha256"], "unexpected system or invalid volume")
    require(m["generation"] == tree.generation == 1, "not the unbooted fixture")
    require(tree.files == {DOCS + b"Inbox": None, SOURCE: PAGE.encode("utf-8")}, "wrong synthetic files")
    return image, system


def run(folder, dest, short):
    image, sid = check(folder)
    digest = sha(image)
    with VM(image, dest, ram=1064, pace=1) as u:
        s = u.text()
        require("Prism restored generation 1, 2 entries, 1 blocks" in s, "not the expected root")
        require("Prism commit 2, 7 records, 866 bytes, 0 new blocks" in s, "initial commit missing")
        if short:
            u.power()
        else:
            exercise(u)
    log = (dest / "serial.log").read_text(errors="replace")
    require("read-only" not in log and "Prism rejected" not in log, "unexpected protection on startup")
    _, _, tree, actual, err = inspect(dest / "test.vdi")
    require(not err and sid == actual and tree.generation >= 2, "readback failed")
    require(tree.files.get(SOURCE) == PAGE.encode("utf-8"), "input page changed")
    if short:
        require(DOCS + b"drag.txt" not in tree.files, "unexpected editor output")
    else:
        require(tree.files.get(DOCS + b"drag.txt") == WANT, "selection text mismatch")
    require(sha(image) == digest, "original changed")
    print("PASS same imported disk, startup commit, normal shutdown and cold disk readback.")
    print("Startup only." if short else "Full selection exercise and exact drag.txt bytes confirmed.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("input", type=Path)
    ap.add_argument("out", type=Path)
    ap.add_argument("--start-only", action="store_true")
    a = ap.parse_args()
    run(a.input, a.out, a.start_only)
