#!/usr/bin/env python3
"""Make a private, whole-product delivery from the two pinned *unused* VM files.
Build-side helper. Repeated pages refer to the byte-identical 0.11.0 container;
no file paths, permissions, timestamps or commands in the page stream.
"""

from pathlib import Path
from ship_state import require_machine_clearance
import os
import hashlib
import struct
import lzma
import sys
from prism import check
from materialize import SIZE, IMAGE, CONFIG, HEADER, BLOCK, OLD_SIZE, OLD_HASH, sha


def run(old, new, archive):
    require_machine_clearance(IMAGE, CONFIG)
    for p, n, h in [(old, OLD_SIZE, OLD_HASH), (new, SIZE, IMAGE)]:
        check(
            p.is_file() and not p.is_symlink() and p.stat().st_size == n and sha(p) == h,
            "use unstarted reference disks only",
        )
    index = {}
    with old.open("rb") as src:
        src.seek(HEADER)
        for j in range((OLD_SIZE - HEADER) // BLOCK):
            b = src.read(BLOCK)
            check(len(b) == BLOCK, "partial input")
            index.setdefault(hashlib.sha256(b).digest(), j)
    used = 0
    with (
        new.open("rb") as src,
        archive.open("xb") as raw,
        lzma.LZMAFile(raw, "w", format=lzma.FORMAT_XZ, preset=5) as out,
    ):
        out.write(src.read(HEADER))
        for _ in range((SIZE - HEADER) // BLOCK):
            b = src.read(BLOCK)
            check(len(b) == BLOCK, "short read")
            j = index.get(hashlib.sha256(b).digest(), -1)
            out.write(struct.pack("<i", j))
            if j < 0:
                out.write(b)
            else:
                used += 1
        check(src.read(1) == b"", "size")
    print(
        "COPY bytes",
        used * BLOCK,
        "NEW bytes",
        SIZE - used * BLOCK,
        "archive",
        os.stat(archive).st_size,
        sha(archive),
    )


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
