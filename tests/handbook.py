#!/usr/bin/env python3
"""T16 on already checked, extracted preview archives. From a trusted Source
checkout only. Refuse any different disk or script. Use isolated,
local paths with no other writers and a completely new output directory.
Runs TCG, not VirtualBox. No in-place writes to source media, no network.
"""

from pathlib import Path
import argparse
import sys
import subprocess
import json
import hashlib
from PIL import Image
from echo import run as echo
from driver import VM, require, sha
from desktop import letters
from journey import R, snap, exercise
from transfer import inspect, DOCS
from package import check_pair, DOCS as KIT_DOCS, HELPERS
from check_exchange import sample


def start(img, d, ram, pace):
    first = DOCS + b"first.md"
    with VM(img, d / "first", ram=ram, pace=pace) as u:
        u.keys("f2")
        snap(u, "files")
        u.keys("alt-f4", "f6")
        snap(u, "settings")
        u.keys("alt-f4")
        u.keys("f3")
        u.wait(0.7)
        u.type("first.md")
        u.keys("tab")
        letters(u)
        u.keys("ctrl-s")
        snap(u, "first-save", 0.92)
        u.keys("alt-f4")
        u.wait(0.7)
        u.power()
    src = d / "first/test.vdi"
    s = inspect(src)[2]
    require(s.files.get(first) == "FoldJS".encode(), "starter note missing")
    with VM(src, d / "second", ram=ram, pace=pace) as u:
        u.keys("f2")
        u.wait(0.8)
        u.keys("ctrl-f")
        u.type("first.md")
        u.keys("ret")
        u.wait(0.86)
        u.keys("down", "ret")
        snap(u, "read-note", 1)
        u.keys("alt-f4")
        u.wait(0.7)
        u.power()
    t = inspect(d / "second/test.vdi")[2]
    require((t.files[first], t.attrs[first]) == (s.files[first], s.attrs[first]), "first note mutated")
    print("PASS first.md, direct English, identity and mtime after S5")


def echo_frames(root):
    # Numeric check of the rendered card, not the entry field, for the supplied
    # single-page fixture at default scale only. Still inspect both pictures.
    def card(p):
        with Image.open(p) as im:
            require(im.size == (1280, 800), "expected default display")
            return im.convert("RGB").crop((301, 413, 1025, 546)).tobytes()

    before = card(root / "write/before.png")
    source = card(root / "write/result.png")
    restored = card(root / "cold/result.png")
    require(sum(a != b for a, b in zip(before, source)) > 500, "no visible change on save")
    require(source == restored, "rendered record changed on cold start; inspect screenshots")
    print(
        "PASS changed and re-read the same visible card, RGB SHA256",
        hashlib.sha256(source).hexdigest(),
    )


def execute(vm, transfer, d, ram, pace):
    vm, transfer, d = [x.resolve() for x in (vm, transfer, d)]
    d.mkdir(mode=0o700)
    check_pair(vm)
    for folder, tools in [
        (vm, HELPERS),
        (transfer, HELPERS + " transfer.py vm.py check_exchange.py"),
    ]:
        for group, names in [("tools", tools), ("docs", KIT_DOCS), ("third-party", "README.md")]:
            for name in names.split():
                f = folder / group / name
                require(
                    not f.is_symlink() and f.is_file() and sha(f) == sha(R / group / name),
                    "different packaged file: " + str(f),
                )

    for n in ("Pair.html", "Window.html"):
        require(
            not (transfer / n).is_symlink() and sha(transfer / n) == sha(R / "examples" / n),
            "unexpected test page: " + n,
        )
    page = transfer / "IndexedDB.html"
    require(
        not page.is_symlink() and sha(page) == sha(R / "examples/IndexedDB.html"),
        "different IndexedDB sample",
    )

    # Run the trusted copies whose byte equality we just verified. No
    # arbitrary code on the target disk or in the data folders is executed.
    def cmd(t, *args, rc=0):
        result = subprocess.run([sys.executable, "-B", R / "tools" / t, *args])
        require(result.returncode == rc, "unexpected status from " + t)

    img = vm / "Aster.vdi"
    sid = transfer / "docs/SYSTEM.id"
    cmd("verify.py", "--profile", "--vm", vm / "Aster.vbox", "--clean", "--system", sid, img)
    print("PASS pinned VM pair and shared docs, examples and helper equivalence", flush=True)
    start(img, d, ram, pace)
    j = d / "journey"
    j.mkdir()
    require(
        sha(transfer / "sample.json") == "b2b8f4491dc3841de8cc13af71f6a3d5017c4e944d70ba181f9d2d94330ccfd7",
        "not the pinned sample manifest",
    )
    sample(transfer, j / "host")
    kit = R / "tools/transfer.py"
    cmd("transfer.py", "import", img, j / "plan", j / "host/灯廊", "--system", sid, "--plan")
    cmd("transfer.py", "import", img, j / "input", j / "host/灯廊", "--system", sid)

    def read(p):
        return json.loads(p.read_bytes())

    before = read(j / "plan/plan.json")
    after = read(j / "input/manifest.json")
    require(
        before["entries"][1:] == after["entries"][1:]
        and len(after["entries"]) == 15
        and before["estimated_allocation"] == after["estimated_allocation"] == 73728
        and (j / "input/OK").is_file(),
        "lamp import plan",
    )
    # The new Inbox container takes the actual transfer time, independent of
    # its children. Validate each of the 14 input timestamps, not that clock.
    require(all(r["mtime_utc"] == 1709222399 for r in after["entries"][1:]), "wrong member mtime")
    a = j / "input/Aster-0.12.0-dev.1.vdi"
    cmd("verify.py", "--system", sid, "--vm", a.with_suffix(".vbox"), a)
    exercise(a, j, ram, pace, kit)
    cmd("check_exchange.py", "verify", j / "sent")
    cmd("check_exchange.py", "verify", j / "sent", "--compare", j / "input/manifest.json", rc=3)

    # Also run the actual new-install export/verify pair with the broader
    # scope. A valid manifest must not require metadata from an older release.
    whole = j / "whole"
    cmd("transfer.py", "export", j / "reset/test.vdi", whole, "--system", sid, "--all")
    cmd("check_exchange.py", "verify", whole)
    m = read(whole / "manifest.json")
    require(
        m["input_sha256"] == sha(j / "reset/test.vdi")
        and m["system_sha256"] == sid.read_text().strip()
        and m["source_intact"] is True
        and m["recovered"] is False
        and len(m["entries"]) > 14
        and (whole / "Personal.zip").is_file(),
        "whole-volume verification did not use the stopped test disk",
    )
    print("PASS whole-volume export and verifier on the reset test copy")
    print("PASS lamps: all 14 import and return members independently matched")
    echo(img, d / "echo", ram, pace)
    echo_frames(d / "echo")
    require(sha(page) == sha(R / "examples/IndexedDB.html"), "sample changed")
    check_pair(vm)
    print("PASS T16 TCG: source hashes unchanged. Check host screenshots. No hardware approval implied.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("vm", type=Path)
    p.add_argument("transfer", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    execute(a.vm, a.transfer, a.out, a.ram, a.pace)
