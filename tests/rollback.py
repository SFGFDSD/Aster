#!/usr/bin/env python3
"""Optional T02/T16, on a disposable 0.8 copy only. Create synthetic one.txt,
two.txt with --create (exact clean 0.8 required), or reopen that two-note VM
after upgrade, without connecting a 0.10 disk. The 0.8 kernel predates the S5
COM1 line: require actual emulator exit after the PS/2 confirmation instead.
"""

from pathlib import Path
import argparse
from driver import VM, require, sha
from journey import inspect, R, DOCS, snap

FILES = {DOCS + b"one.txt": b"first", DOCS + b"two.txt": b"second"}


def run(image, d, create, ram, pace):
    h = sha(image)
    tag, _, s, f, bad = inspect(image, empty_ok=create)
    require(
        tag == b"ASTERFS2" and not bad and f == (R / "docs/BASE08.id").read_text("ascii").strip(),
        "use only the expected standalone 0.8 lab fixture",
    )
    if create:
        require(
            not s.files
            and not s.generation
            and h == "f52ea6d1031cbbbd65ebb5f333d9c94f8ecf7a00469f1fecce12b650083a7d02",
            "not unbooted reference media",
        )
    else:
        require(s.files == FILES and s.checked, "need the throwaway two-note specimen")
    vm = VM(image, d, ram=ram, pace=pace)
    u = vm.__enter__()
    try:
        if create:
            for name, v in [("one", "first"), ("two", "second")]:
                u.keys("f3")
                u.wait(0.6)
                u.keys("ctrl-a")
                u.type(name)
                u.keys("tab")
                u.type(v)
                start = u.mark()
                u.keys("ctrl-s")
                u.until("Prism commit", start, 10)
                snap(u, "wrote-" + name)
                u.keys("alt-f4")
                u.wait(0.7)
        u.keys("f2")
        snap(u, "old-files", 1.2)
        u.click(605, 327)
        snap(u, "old-document", 0.85)
        u.keys("f6")
        snap(u, "old-settings", 0.68)
        u.click(1168, 436)
        snap(u, "old-power", 0.8)
        require(vm.vm.poll() is None, "not running before confirmation")
        u.keys("ret")
        require(vm.vm.wait(30 * pace) == 0, "old emulator exit")
        require(
            "desktop ready 1280x800" in u.text()
            and not any(m in u.text() for m in ["!! ASTER", "PANIC", "exception "]),
            "guest error",
        )
        print("PASS 0.8 UI confirmation and clean QEMU exit. 0.8 does not emit a COM1 S5 record.")
    finally:
        vm.cleanup()
    _, _, after, fp, _ = inspect(d / "test.vdi")
    require(
        fp == f and after.checked and after.files == FILES and sha(image) == h,
        "old bytes or input changed",
    )
    if not create:
        require(
            after.attrs == s.attrs and after.generation == s.generation, "rollback changed old state"
        )
    print(
        "PASS two legacy documents, source", h, "unmodified. Published generation:", after.generation
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--create", action="store_true")
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.create, a.ram, a.pace)
