#!/usr/bin/env python3
"""T03. Terminate only a disposable QEMU process AFTER an autosave, not S5.
Test an unrelated file opened before the pending draft and a separately
corrupted application record inside an otherwise consistent throwaway volume.
This is neither an emulated disk short write nor a physical power cut.
"""

import argparse, shutil
from pathlib import Path
from driver import VM, require, sha
from desktop import letters
from journey import checked, snap, K
from transfer import DOCS, inspect, publish

DOC = DOCS + b"proof.txt"
NEW = DOCS + b"field.md"
PENDING = K + b"Draft"
BODY = "FoldJS".encode()


class DraftReady(Exception):
    pass


def stop(u):
    u.keys("f3")
    u.wait(0.55)
    u.type("field.md")
    u.keys("tab")
    letters(u, proof="note-letters")
    u.keys("x", "ctrl-z", "ctrl-y", "ctrl-z")
    u.wait(4)
    u.shot("autosaved")
    u.message("TEST ONLY: terminate emulator after checkpoint; no guest S5")
    raise DraftReady()


def open_first(u, key):
    u.keys("f2")
    u.wait(0.75)
    u.keys("ctrl-f")
    u.type("proof.txt")
    u.keys("ret")
    u.wait(0.95)
    u.keys("down", "ret")
    snap(u, key, 0.82)


def run(image, d, ram, pace):
    h = sha(image)
    d.mkdir(mode=0o700)
    tag, base, s, _, _ = inspect(image, empty_ok=True)
    require(tag == b"ASTERFS3" and not s.files and not s.generation, "clean input only")
    s.files[DOC] = b"original"
    s.attrs[DOC] = (1709222399, s.nextid)
    s.nextid += 1
    base_copy = d / "fixture.vdi"
    shutil.copyfile(image, base_copy)
    publish(base_copy, base, s)
    b = sha(base_copy)

    def check(folder):
        t = inspect(d / folder / "test.vdi")[2]
        require(
            t.files[DOC] == b"original" and t.attrs[DOC] == s.attrs[DOC], "ordinary document changed"
        )
        return t

    def vm(src, folder):
        return VM(src, d / folder, ram=ram, pace=pace)

    try:
        with vm(base_copy, "stop") as u:
            stop(u)
    except DraftReady:
        pass
    raw = (d / "stop/serial.log").read_text(errors="replace")
    require(
        "S5 request" not in raw and "Prism commit" in raw and sha(base_copy) == b, "wrong interruption"
    )
    before = check("stop")
    draft = checked(before, "Draft")
    require(
        draft.startswith(b"field.md\0")
        and draft[1024:].startswith(BODY + b"\0")
        and NEW not in before.files,
        "draft autosave, undo or redo",
    )
    print(
        "PASS deliberate process termination after valid draft; no S5. Editor file does not yet exist."
    )
    with vm(d / "stop/test.vdi", "recover") as u:
        open_first(u, "restore-before-unrelated")
        u.keys("ctrl-s")
        snap(u, "committed", 0.7)
        u.keys("alt-f4", "alt-f4")
        u.power()
    t = check("recover")
    require(t.files.get(NEW) == BODY and PENDING not in t.files, "restoration failed")
    print("PASS early draft, UTF-8, ordinary unrelated file and dates, no stale draft after save")
    # Alter only the editor-level CRC in a further new copy. Keep both
    # filesystem generations valid: the application must detect this itself.
    broken = bytearray(before.files[PENDING])
    broken[-1] ^= 1
    before.files[PENDING] = bytes(broken)
    src = d / "record-error.vdi"
    shutil.copyfile(d / "stop/test.vdi", src)
    publish(src, base, before)
    with vm(src, "preserve") as u:
        open_first(u, "invalid-backup")
        u.keys("alt-f4", "alt-f4")
        u.power()
    bad = check("preserve")
    require(
        PENDING not in bad.files
        and NEW not in bad.files
        and [v for k, v in bad.files.items() if k.startswith(PENDING + b"-invalid-")] == [broken],
        "damaged draft not preserved intact",
    )
    require(sha(image) == h, "input changed")
    print("PASS application-level bad draft quarantined verbatim on independent copy")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("out", type=Path)
    p.add_argument("--ram", type=int, default=2048)
    p.add_argument("--pace", type=float, default=1)
    a = p.parse_args()
    run(a.image, a.out, a.ram, a.pace)
