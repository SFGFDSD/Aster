#!/usr/bin/env python3
"""Offline 0.10.0 -> 0.10.1 test with two unbooted distribution VDIs only.
Create the old note / light theme by PS/2. Check the plan and output tree,
then exercise the v905 reader and v906 writer. No personal input or host link.
"""
import argparse
import json
import struct
import subprocess
import sys
from pathlib import Path
from driver import VM, sha, require
from journey import DOCS, K, R, checked, inspect
from transfer import FOLD, FOLD_100, tree_info
from carry import BASES


def run(first, clean, out, pace):
    ids = [sha(x) for x in (first, clean)]
    tag, _, base, fingerprint, _ = inspect(clean, empty_ok=True)
    require(ids[0] == BASES["0.10.0"] and fingerprint == FOLD and not base.generation
            and tag == b"ASTERFS3", "use two fresh distributions")
    out.mkdir(mode=0o700)
    with VM(first, out / "old", ram=1024, pace=pace) as u:
        u.keys("f3")
        u.wait(0.7)
        u.type("keep.txt")
        u.keys("tab")
        u.type("Fold 101")
        u.keys("ctrl-s")
        u.wait(1)
        u.keys("alt-f4", "f6")
        u.wait(1)
        u.click(556, 434)  # light
        u.wait(0.9)
        u.shot("old-theme")
        u.power()
    src = out / "old/test.vdi"
    orig = sha(src)
    _, _, state, fingerprint, _ = inspect(src)
    name = DOCS + b"keep.txt"
    prefs = checked(state, "Prefs")
    require(state.files.get(name) == b"Fold 101" and fingerprint == FOLD_100
            and struct.unpack_from("<ii", prefs) == (905, 1), "old fixture")

    def bridge(method, old, new, dest, *flags, reject=False):
        p = subprocess.run([sys.executable, R / "tools/transfer.py", method, old, new,
                            out / dest, *flags], text=True, capture_output=True)
        require((p.returncode != 0) == reject, p.stderr[-500:] or "unexpected success")
        print(method, dest, (p.stderr if reject else p.stdout).strip().splitlines()[-1], flush=True)

    op = "upgrade-0.10.0"
    bridge("rebuild", src, clean, "wrong-id", reject=True)
    bridge(op, src, first, "wrong-target", reject=True)
    bridge(op, first, clean, "empty", reject=True)
    bridge(op, src, clean, "override", "--recover", reject=True)
    bridge("upgrade-dev2", src, clean, "wrong-source", reject=True)
    flags = ("--system", R / "docs/SYSTEM.id")
    bridge(op, src, clean, "preflight", *flags, "--plan")
    bridge(op, src, clean, "new", *flags)
    bridge(op, src, clean, "new", *flags, reject=True)
    vm = out / "new/Aster-0.10.1.vdi"
    target = sha(vm)
    bridge(op, src, vm, "used", reject=True)
    require((out / "new/OK").is_file() and not list((out / "preflight").glob("*.vdi"))
            and not any((out / d).exists() for d in ("wrong-id", "wrong-target", "empty", "used",
                                                     "override", "wrong-source")), "unexpected output")
    _, _, newer, fingerprint, _ = inspect(vm)
    require(fingerprint == FOLD and state.files == newer.files and state.attrs == newer.attrs
            and state.nextid == newer.nextid, "migration changed personal records or identity")
    for f in ("preflight/plan.json", "new/manifest.json"):
        require(json.loads((out / f).read_bytes())["entries"] == tree_info(newer), "plan drift")
    with VM(vm, out / "read", ram=1024, pace=pace) as u:
        u.keys("f6")
        u.wait(1)
        u.shot("migrated-theme")
        u.click(998, 434)  # new accent, preserving the old light theme
        u.wait(1)
        u.keys("ctrl-alt-d")
        u.wait(0.9)
        u.shot("no-host")
        u.power()
    now = inspect(out / "read/test.vdi")[2]
    data = checked(now, "Prefs")
    require(len(data) == len(prefs) == 1232 and struct.unpack_from("<ii", data) == (906, 1)
            and data[8:12] != prefs[8:12] and data[12:] == prefs[12:]
            and struct.unpack_from("<i", data, 76)[0] == 0, "preference migration error")
    require(now.files[name] == state.files[name] and now.attrs[name] == state.attrs[name]
            and not any(k.startswith(K + b"Prefs-invalid") for k in now.files), "note or preferences lost")
    require([sha(first), sha(clean), sha(src), sha(vm)] == [*ids, orig, target], "modified input")
    print("PASS plan, checked file contents/IDs/times, old theme, consent off, v905 -> v906, inputs intact")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("old", "new", "out"):
        p.add_argument(name, type=Path)
    p.add_argument("--pace", type=float, default=1)
    args = p.parse_args()
    run(args.old, args.new, args.out, args.pace)
