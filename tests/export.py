#!/usr/bin/env python3
"""CLI recovery test on a temporary copy of a *test* disk, after two or more saves.
Both banks must contain version 1 commits; the newest needs one nonempty file.
Only use an offline, trusted disk with throwaway data, never a working VM.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory

TOOLS = Path(__file__).resolve().parents[1] / "tools"
sys.path.insert(0, str(TOOLS))
from prism import BANK, DOCS, INDEX, SECTOR, Disk, check, read_bank, records


def digest(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def test(work, original):
    copy = work / ("copy" + original.suffix)
    shutil.copyfile(original, copy)
    with copy.open("rb") as f:
        disk = Disk(f)
        tag, _, base = struct.unpack_from("<8sII", disk.at(INDEX))
        check(tag == b"ASTERFS2", "need PrismFS")
        a, b = (read_bank(disk, base + i * BANK, i) for i in (0, 1))
        check(a and b and a.checked and b.checked, "need two intact version 1 generations")
        if 0 < (a.generation - b.generation) % (1 << 32) < (1 << 31):
            a, b = b, a
        check((b.generation - a.generation) % (1 << 32) == 1, "need two successive commits")
        table = disk.at(base + b.bank * BANK + 1, len(b.files))
        file = next((r for r in records(table) if r[2] > 0), None)
        check(file, "newest generation needs one nonempty file")

        def address(lba, offset):
            byte = lba * SECTOR + offset
            if disk.blocks is None:
                return byte
            block, skip = divmod(byte, disk.unit)
            host = disk.blocks[block]
            check(host < 0xFFFFFFFE, "expected allocated data")
            return disk.offset + host * disk.unit + skip

        payload = address(file[1], 0)
        guard = address(base + a.bank * BANK, 24)

    def cli(label, status, *options):
        cmd = [sys.executable, str(TOOLS / "verify.py"), copy.name, *options]
        result = subprocess.run(cmd, cwd=work, capture_output=True)
        print(label, "exit", result.returncode)
        check(result.returncode == status, "unexpected verify.py exit code")
        if status == 2:
            check(b"WARNING: ignoring bank" in result.stderr, "no recovery warning")
        return result

    def flip(offset):
        with copy.open("r+b") as f:
            f.seek(offset)
            byte = f.read(1)
            f.seek(offset)
            f.write(bytes([byte[0] ^ 1]))

    def validate(dest, snap):
        directory = work / dest
        index = json.loads((directory / "index.json").read_text(encoding="utf-8"))
        check(set(index) | {"index.json"} == {p.name for p in directory.iterdir()}, "wrong outputs")
        expected = {k[len(DOCS) :].decode(): v for k, v in snap.files.items() if v is not None}
        check(len(index) == len(expected), "wrong file count")
        for name, entry in index.items():
            check(re.fullmatch(r"[0-9]{2}-[A-Za-z0-9_-]+\.(txt|bin)", name), "unsafe filename")
            out = directory / name
            data = expected.pop(entry["name"])
            check(out.read_bytes() == data and entry["sha256"] == digest(out), "wrong bytes or hash")
        print(" generation", snap.generation, ":", len(index), "files, contents and hashes match")

    cli("clean check on used disk", 1, "--clean")
    cli("intact", 0, "--export", "recent")
    validate("recent", b)
    cli("refuse existing destination", 1, "--export", "recent")
    validate("recent", b)
    flip(payload)
    cli("newer payload damaged", 2, "--export", "earlier")
    validate("earlier", a)
    flip(guard)
    failed = cli("both commits damaged", 1, "--export", "nothing")
    check(
        b"no verified alternate generation" in failed.stderr and not (work / "nothing").exists(),
        "double failure was not reported or partial output was written",
    )
    print(" no partial output")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    args = parser.parse_args()
    before = digest(args.image)
    print("Test input SHA256:", before)
    with TemporaryDirectory(prefix="prism-export-") as tmp:
        test(Path(tmp), args.image)
    check(digest(args.image) == before, "input changed")
    print("PASS: export, no overwrite, fallback and double failure; input hash unchanged.")
