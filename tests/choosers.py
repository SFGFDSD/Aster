#!/usr/bin/env python3
"""Non-upload file dialogs remain single-target operations. PS/2 + S5."""

from pathlib import Path
import argparse, sys, subprocess, struct
from driver import VM, sha, require
from journey import R, snap, webpage, inspect, DOCS, checked
from sample import create
from tabs import more


def run(image, out, pace):
    h = sha(image)
    out.mkdir(mode=0o700)
    pics = create(out / "demo") / "图 片"
    marks = out / "Stars.tsv"
    other = out / "Other.tsv"
    marks.write_bytes(b"# Aster Bookmarks 1\nhttps://example.invalid/lamp\tEvening lamp\tDeck\n")
    other.write_bytes(b"# Aster Bookmarks 1\nhttps://example.invalid/other\tDo not import\tDeck\n")
    subprocess.run(
        [
            sys.executable,
            R / "tools/transfer.py",
            "import",
            image,
            out / "input",
            pics,
            other,
            marks,
            R / "examples/Pair.html",
            R / "examples/Window.html",
        ],
        check=True,
    )
    (d,) = (out / "input").glob("*.vdi")
    before = inspect(d)[2]
    with VM(d, out / "run", ram=1056, pace=pace) as u:

        def inbox(label):
            u.wait(0.85)
            u.click(246, 288)
            snap(u, label)

        u.keys("f6")
        snap(u, "wall-settings", 1.24)
        u.click(922, 520)
        inbox("wall-picker")
        u.click(436, 269)
        snap(u, "photos")
        u.click(441, 340)
        snap(u, "wall", 1.1)
        u.keys("alt-f4", "f1")
        u.wait(0.76)
        u.keys("ctrl-shift-o")
        snap(u, "library")
        more(u, 2)
        inbox("import-picker")
        u.click(438, 375)
        snap(u, "one-book", 1)
        u.keys("esc")
        u.wait(0.51)
        u.keys("ctrl-o")
        inbox("open-picker")
        m = u.mark()
        u.click(437, 413)
        webpage(u, m)
        snap(u, "just-window", 1.23)
        require(
            u.text()[m:].count("finished local win=0") == 1 and "[picker]" not in u.text(),
            "not a single local load",
        )
        u.power()
    state = inspect(out / "run/test.vdi")[2]
    prefs = checked(state, "Prefs")
    wall = DOCS + "Inbox/图 片/10.jpg".encode()
    require(
        struct.unpack_from("<i", prefs, 16)[0] == 6 and prefs[208:].split(b"\0")[0] == wall,
        "wrong wallpaper",
    )
    marks = checked(state, "Bookmarks")
    require(
        len(marks) == 2304
        and b"Evening lamp\0" in marks
        and b"https://example.invalid/lamp\0" in marks
        and b"Do not import" not in marks,
        "wrong book",
    )
    for k, v in before.files.items():
        if k.startswith(DOCS + b"Inbox/"):
            require(state.files[k] == v and state.attrs[k] == before.attrs[k], "input changed")
    require(sha(image) == h, "image changed")
    print(
        "PASS ordinary file dialogs: one JPEG wallpaper, one TSV, one local document. Inspect just-window.png for the page name."
    )


if __name__ == "__main__":
    q = argparse.ArgumentParser(description=__doc__)
    q.add_argument("image", type=Path)
    q.add_argument("out", type=Path)
    q.add_argument("--pace", type=float, default=1)
    run(**vars(q.parse_args()))
