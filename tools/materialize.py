#!/usr/bin/env python3
"""Recreate the complete Aster 0.12.0-dev.1 VM, NOT an update or migration.
Usage: python -I -B materialize.py /fresh-copy-of-0.11.0/Aster.vdi NEW_DIR
Python 3.11+ stdlib. Offline only. The reference disk is opened as rb; no
executables from it are run. Never point at a personal VM or a snapshot.
"""

from pathlib import Path
from contextlib import contextmanager
import base64
import gzip
import tempfile
import argparse
import hashlib
import os
import sys
import shutil
import lzma
import struct
import re

OLD_SIZE = 313530368
OLD_HASH = "d1222b0ccc8724d2127bae1fe4fde42c8029ede68f6a7e379b950442977cd77e"
SIZE = 378542080
IMAGE = "cfbac525b7161018a62cac309d386556a0cf9a85acba24b21bfb03ba884f3b7d"
CONFIG = "1b022d5d87681707ebd52e42d24b6f9438413827ce3c66e73b48c9f6c285e4ae"
HEADER = 6144
BLOCK = 4096
BASE = Path(__file__).resolve().parent


def check(test, message):
    if not test:
        raise ValueError(message)


def sha(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def content(folder):
    # Permit only fixed, relative paths, not symlinks, drives, .. or streams.
    check(folder.is_dir() and not folder.is_symlink(), "missing Machine directory")
    table = folder / "Extras.sha256"
    check(
        not table.is_symlink() and table.is_file() and table.stat().st_size <= 65536,
        "manifest",
    )
    entries = {"Aster.vbox": CONFIG}
    for line in table.read_text(encoding="ascii").splitlines():
        digest, name = line.split("  ")
        check(
            re.fullmatch("[0-9a-f]{64}", digest)
            and name not in entries
            and len(name) < 170,
            "invalid entry",
        )
        parts = name.split("/")
        check(
            len(parts) <= 3
            and all(
                re.fullmatch("[a-zA-Z0-9][a-zA-Z0-9._-]*", x) and not x.endswith(".")
                for x in parts
            ),
            "path",
        )
        check(
            parts[0] in ("docs", "tools", "third-party")
            if len(parts) > 1
            else name
            in (
                "START.txt",
                "CONTENTS.tsv",
                "SYSTEM.id",
                "SHA256SUMS",
                "ThirdParty.txt",
            ),
            "folder",
        )
        entries[name] = digest
    check(
        "START.txt" in entries
        and "SYSTEM.id" in entries
        and "tools/verify.py" in entries,
        "incomplete distribution",
    )
    entries["Extras.sha256"] = sha(table)
    for name, digest in entries.items():
        p = folder / name
        check(
            p.is_file()
            and not p.is_symlink()
            and p.resolve() == p
            and p.stat().st_size < 8 << 20
            and sha(p) == digest,
            "missing or damaged: " + name,
        )
    return entries


def exact(f, n):
    b = f.read(n)
    check(len(b) == n, "short reference or incomplete package")
    return b


@contextmanager
def records():
    """The same page stream is either XZ or embedded GZIP. Never execute the HTML."""
    compressed = BASE / "Aster.pages.xz"
    if compressed.is_file():
        check(
            not compressed.is_symlink() and 1048576 < compressed.stat().st_size < SIZE,
            "page container",
        )
        with lzma.open(compressed, "rb") as stream:
            yield stream
        return
    html = BASE / "Start.html"
    check(
        html.is_file()
        and not html.is_symlink()
        and 1048576 < html.stat().st_size < (80 << 20),
        "keep Start.html alongside this script",
    )
    marker = b'<script type="application/octet-stream" id="delta">'
    with html.open("rb") as source, tempfile.TemporaryFile() as packed:
        for line in source:
            if line.strip() == marker:
                break
        else:
            raise ValueError("missing data in Start.html")
        for line in source:
            if line.strip() == b"</script>":
                break
            check(len(line) <= 65540, "frame length")
            packed.write(base64.b64decode(line.strip(), validate=True))
        else:
            raise ValueError("missing end of stream")
        packed.seek(0)
        with gzip.GzipFile(fileobj=packed, mode="rb") as stream:
            yield stream


def restore(old, target):
    check(
        not target.exists() and not target.is_symlink() and target.parent.is_dir(),
        "use a NEW folder under an existing directory",
    )
    check(
        old.is_file()
        and not old.is_symlink()
        and old.stat().st_size == OLD_SIZE
        and sha(old) == OLD_HASH,
        "not the exact unused 0.11.0 Aster.vdi; do not use a working VM",
    )
    check(
        shutil.disk_usage(target.parent).free > SIZE + 32 * 1024 * 1024,
        "need free disk space",
    )
    folder = BASE / "Machine"
    entries = content(folder)
    # Reserve a new directory; expose the VM XML only after checking the entire disk.
    target.mkdir(mode=0o700)
    tmp = target / "unverified.part"
    h = hashlib.sha256()
    with old.open("rb") as inp, records() as delta, tmp.open("xb") as output:

        def send(data):
            h.update(data)
            output.write(data)

        send(exact(delta, HEADER))
        for _ in range((SIZE - HEADER) // BLOCK):
            (j,) = struct.unpack("<i", exact(delta, 4))
            if j == -1:
                send(exact(delta, BLOCK))
            else:
                check(0 <= j < (OLD_SIZE - HEADER) // BLOCK, "page outside reference")
                inp.seek(HEADER + BLOCK * j)
                send(exact(inp, BLOCK))
        check(delta.read(1) == b"" and h.hexdigest() == IMAGE, "disk digest mismatch")
        output.flush()
        os.fsync(output.fileno())
    check(sha(tmp) == IMAGE and sha(old) == OLD_HASH, "read-back failed")
    final = target / "Aster.vdi"
    check(not final.exists() and not final.is_symlink(), "unexpected destination file")
    tmp.rename(final)
    for name in sorted(entries, key=lambda n: n == "Aster.vbox"):
        dest = target / name
        dest.parent.mkdir(exist_ok=True, parents=True)
        check(
            not dest.is_symlink()
            and dest.parent.resolve() == target.resolve() / Path(name).parent,
            "destination link",
        )
        with (folder / name).open("rb") as src, dest.open("xb") as out:
            shutil.copyfileobj(src, out)
        check(sha(dest) == entries[name], "damage writing " + name)
    print("OK: Aster 0.12.0-dev.1. The old disk is unchanged.")
    print("VDI SHA256:", IMAGE)
    print("Read START.txt; add a writable COPY of", target / "Aster.vbox")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("fresh_0_11_vdi", type=Path)
    ap.add_argument("new_folder", type=Path)
    args = ap.parse_args()
    try:
        restore(args.fresh_0_11_vdi, args.new_folder)
    except (ValueError, OSError, lzma.LZMAError, EOFError) as e:
        sys.exit("Stopped. Do not use a partial result. " + str(e))
