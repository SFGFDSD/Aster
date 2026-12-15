#!/usr/bin/env python3
"""Wrap a *complete software product* for a disconnected host. Build-side only.

Requires a verified, extracted VM kit (Aster.vdi + Extras.sha256 etc.), the
corresponding XZ from pack_delta.py, a fresh 0.11.0 reference, and the Inlet
preview from the verified build tree. Does not package arbitrary paths, run
downloaded code, or send anything. Keep the resulting private copies offline.
"""

from pathlib import Path
from ship_state import require_machine_clearance
import argparse
import base64
import gzip
import hashlib
import json
import lzma
import shutil
import tempfile
import zipfile
from materialize import (
    sha,
    check,
    content,
    OLD_HASH,
    OLD_SIZE,
    IMAGE,
    CONFIG,
    SIZE,
    HEADER,
    BLOCK,
)

TITLE = "Aster-0.12.0-dev.1"
CHUNK = 4 << 20
TIME = (2026, 12, 12, 0, 0, 0)
HERE = Path(__file__).resolve().parent


def chunks(path):
    with path.open("rb") as f:
        return [hashlib.sha256(b).hexdigest() for b in iter(lambda: f.read(CHUNK), b"")]


def describe(p):
    return dict(size=p.stat().st_size, sha=sha(p), blocks=chunks(p))


def put(arc, path, name, store=False):
    zi = zipfile.ZipInfo(TITLE + "/" + name, TIME)
    zi.create_system = 3
    zi.external_attr = 0o100644 << 16
    zi.compress_type = zipfile.ZIP_STORED if store else zipfile.ZIP_DEFLATED
    with arc.open(zi, "w") as out, path.open("rb") as inp:
        shutil.copyfileobj(inp, out, 1 << 20)


def write_payload(out, data, key):
    pre = '<script type="application/octet-stream" id="' + key + '">\n'
    out.write(pre.encode("ascii"))
    for b in iter(lambda: data.read(49152), b""):
        out.write(base64.b64encode(b) + b"\n")
    out.write(b"</script>\n")


def portable(reference, kit, delta, preview, output):
    require_machine_clearance(IMAGE, CONFIG)
    old = reference.absolute()
    kit = kit.absolute()
    new = kit / "Aster.vdi"
    for p, s, h in [(old, OLD_SIZE, OLD_HASH), (new, SIZE, IMAGE)]:
        check(
            p.is_file()
            and not p.is_symlink()
            and p.stat().st_size == s
            and sha(p) == h,
            "wrong disk",
        )
    check(
        not output.exists() and output.parent.is_dir(),
        "destination already exists or missing parent",
    )
    fp = "/system/previews/Inlet.png"
    expected = [
        row.split("\t")[3]
        for row in (kit / "CONTENTS.tsv").read_text().splitlines()
        if row.startswith(fp + "\t")
    ]
    check([sha(preview)] == expected, "not the corresponding built-in thumbnail")
    mapping = content(kit)
    check(
        "Aster.vbox" in mapping and "ThirdParty.txt" in mapping,
        "missing XML or notices",
    )
    check(shutil.disk_usage(output.parent).free > SIZE + 250000000, "low space")
    output.mkdir(mode=0o700)
    folder = output / "Machine"
    folder.mkdir()
    for name, h in sorted(mapping.items()):
        dst = folder / name
        dst.parent.mkdir(exist_ok=True, parents=True)
        with (kit / name).open("rb") as src, dst.open("xb") as f:
            shutil.copyfileobj(src, f)
        check(sha(dst) == h, "copy error")
    check(content(folder) == mapping, "metadata mismatch")
    shutil.copyfile(HERE / "materialize.py", output / "materialize.py")
    with tempfile.TemporaryDirectory(dir=output.parent) as scratch:
        work = Path(scratch)
        temp = work / "reference.zip"
        with zipfile.ZipFile(temp, "x", allowZip64=False) as z:
            put(z, new, "Aster.vdi", store=True)
            for f in sorted(mapping):
                put(z, folder / f, f)
        with zipfile.ZipFile(temp) as z:
            check(z.testzip() is None, "damaged computed ZIP")
        start = 30 + len((TITLE + "/Aster.vdi").encode("ascii"))
        with temp.open("rb") as f:
            pre = f.read(start)
            h = hashlib.sha256()
            for off in range(0, SIZE, CHUNK):
                h.update(f.read(min(SIZE - off, CHUNK)))
            check(h.hexdigest() == IMAGE, "ZIP has an extra header or a different disk")
            tail = f.read()
            check(len(tail) < 8 << 20, "extras too large")
        gz = work / "data.gz"
        with (
            lzma.open(delta, "rb") as inp,
            gz.open("xb") as w,
            gzip.GzipFile(
                filename="", mode="wb", fileobj=w, compresslevel=6, mtime=0
            ) as g,
        ):
            shutil.copyfileobj(inp, g, 1 << 20)
        # Verify that the alternative transport does not change a byte before embedding.
        with lzma.open(delta, "rb") as i, gzip.open(gz, "rb") as j:
            check(
                hashlib.file_digest(i, "sha256").digest()
                == hashlib.file_digest(j, "sha256").digest(),
                "codec",
            )
        meta = dict(
            old=describe(old),
            new=describe(new),
            zip=describe(temp),
            chunk=CHUNK,
            head=HEADER,
            page=BLOCK,
            packed=sha(gz),
            compressed=gz.stat().st_size,
            pre=base64.b64encode(pre).decode(),
            tail=base64.b64encode(tail).decode(),
        )
        doc = (HERE / "portable.html").read_text(encoding="utf-8")
        doc = doc.replace("@@DATA@@", json.dumps(meta, separators=(",", ":"))).replace(
            "@@THUMB@@", base64.b64encode(preview.read_bytes()).decode()
        )
        left, right = doc.split("@@STREAM@@")
        with (output / "Start.html").open("xb") as out, gz.open("rb") as data:
            out.write(left.encode())
            write_payload(out, data, "delta")
            out.write(right.encode())
        print("Calculated ZIP:", meta["zip"]["size"], meta["zip"]["sha"])
        print(
            "Start.html:",
            (output / "Start.html").stat().st_size,
            sha(output / "Start.html"),
        )
    check(sha(old) == OLD_HASH and sha(new) == IMAGE, "inputs changed")
    print("Stream", meta["compressed"], meta["packed"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("reference", "kit", "delta", "preview", "output"):
        parser.add_argument(key, type=Path)
    portable(**vars(parser.parse_args()))
