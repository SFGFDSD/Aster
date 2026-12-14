#!/usr/bin/env python3
"""T02/T12/T13: dev.1/dev.2 -> 0.10.1, isolated test fixture only.
Use the synthetic write/test.vdi from the previous release's echo.py.
NEVER point this guest-driving test at an actual personal disk.
"""

import argparse, json, subprocess, sys
from pathlib import Path
from driver import VM, require, sha
from journey import inspect, snap, DOCS, K, R
from replica import launch
from transfer import DEV1, DEV2, FOLD, tree_info


def run(source, image, out, ram, pace):
    h = [sha(x) for x in (source, image)]
    out.mkdir(mode=0o700)
    _, _, old, system, _ = inspect(source)
    op = "upgrade-dev2" if system == DEV2 else "upgrade-dev1"
    marker = "FoldJS 718" if system == DEV2 else "我的作品 718"
    root = K + b"IDB-101/"
    key = DOCS + b"Inbox/IndexedDB.html"
    require(
        system in (DEV1, DEV2)
        and old.files.get(key) == (R / "examples/IndexedDB.html").read_bytes()
        and any(k.startswith(root) and k.endswith(b"/IndexedDB.sqlite3") for k in old.files)
        and any(
            marker.encode("utf-16le") in (v or b"") or marker.encode() in (v or b"")
            for k, v in old.files.items()
            if k.startswith(root)
        ),
        "use the matching synthetic 0.9 echo.py write disk",
    )

    def transfer(*args, refuse=False):
        res = subprocess.run(
            [sys.executable, R / "tools/transfer.py", *args], capture_output=True, text=True
        )
        require((res.returncode != 0) == refuse, str(res))
        print((res.stderr if refuse else res.stdout).strip().splitlines()[-1], flush=True)

    transfer("rebuild", source, image, out / "wrong", refuse=True)
    transfer(op, source, image, out / "recover", "--recover", refuse=True)
    transfer(op, source, source, out / "used", refuse=True)
    other = "upgrade-dev1" if system == DEV2 else "upgrade-dev2"
    transfer(other, source, image, out / "other", refuse=True)
    transfer(op, source, image, out / "plan", "--plan")
    transfer(op, source, image, out / "new")
    transfer(op, source, image, out / "new", refuse=True)
    require(
        not any((out / x).exists() for x in ("wrong", "recover", "used", "other")),
        "unexpected output",
    )
    require(not list((out / "plan").glob("*.vdi")), "plan wrote a disk")
    p = out / "new/Aster-0.10.1.vdi"
    _, _, t, system, _ = inspect(p)
    require(
        system == FOLD
        and (out / "new/OK").is_file()
        and t.files == old.files
        and t.attrs == old.attrs
        and t.nextid == old.nextid,
        "0.9 tree or metadata changed",
    )
    require(
        tree_info(t) == json.loads((out / "plan/plan.json").read_text())["entries"],
        "manifest changed",
    )
    print(
        "PASS old data preserved:",
        len(t.files),
        "entries, same files, mtime, identities and next ID",
    )
    transfer(op, p, image, out / "already-upgraded", refuse=True)
    with VM(p, out / "read", ram=ram, pace=pace) as u:
        launch(u, 318, 6, "opening")
        snap(u, "result", 2.4)
        # The old input preference must not capture letters in a native field.
        u.keys("f3")
        u.wait(0.8)
        u.type("letters.txt")
        u.keys("tab")
        u.type("wodezuopin ABC 123")
        u.keys("ctrl-s")
        snap(u, "letters", 1.5)
        u.power()
    s = inspect(out / "read/test.vdi")[2]
    require(
        s.files.get(DOCS + b"letters.txt") == b"wodezuopin ABC 123"
        and s.attrs[key] == old.attrs[key]
        and s.files[key] == old.files[key],
        "text typed incorrectly or source changed",
    )
    require([sha(x) for x in (source, image)] == h, "an input changed")
    print(
        "PASS S5, literal input and preserved original disks. Compare read/result.png to the original result.png in the database output area."
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "image", "out"):
        p.add_argument(name, type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.source, a.image, a.out, a.ram, a.pace)
