#!/usr/bin/env python3
"""List the fixed PrismFS contents. Never boots, mounts or writes the input.

Run `python3 tools/catalog.py Aster.vdi > my-index.tsv`. The paths printed
are guest paths, not instructions to extract files. Names must be safe UTF-8.
"""

import argparse
import hashlib
from pathlib import Path
import stat
import struct
import sys
from prism import BANK, DATA_SECTORS, INDEX, Disk, check, records


def catalog(disk):
    tag, count, base = struct.unpack_from("<8sII", disk.at(INDEX))
    check(
        tag in (b"ASTERFS2", b"ASTERFS3")
        and 0 < count <= 6016
        and INDEX + count < base
        and base + (DATA_SECTORS if tag == b"ASTERFS3" else 2 * BANK) <= disk.sectors,
        "invalid PrismFS index",
    )
    entries = records(disk.at(INDEX + 1, count))
    yield "path\ttype\tbytes\tsha256"
    previous = INDEX + 1 + count
    paths = set()
    for name, pos, size, mode, _, _ in entries:
        path = name.decode("utf-8")
        check(path.isprintable() and name not in paths, "invalid path or duplicate")
        paths.add(name)
        if stat.S_ISDIR(mode):
            check(not pos and not size, "directory payload")
            yield f"{path}\tdir\t0\t-"
            continue
        if size:
            end = pos + (size + 511) // 512
            check(previous <= pos < end <= base and pos % 8 == 0, "invalid extent")
            previous = end
        else:
            check(pos == 0, "bad empty extent")
        h = hashlib.sha256()
        for start in range(0, size, 1 << 20):
            n = min(1 << 20, size - start)
            h.update(disk.at(pos + start // 512, (n + 511) // 512)[:n])
        yield f"{path}\tfile\t{size}\t{h.hexdigest()}"


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    try:
        with args.image.open("rb") as file:
            for row in catalog(Disk(file)):
                print(row)
    except (ValueError, OSError, struct.error) as e:
        sys.exit("Cannot read index: " + str(e))
