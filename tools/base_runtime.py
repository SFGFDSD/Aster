#!/usr/bin/env python3
"""Stage only the hash-verified, fixed 0.8 runtime. No personal sectors read.
Used by the incremental build route; never execute binaries from the source VDI.
"""

from pathlib import Path
import os
import sys
import stat
import struct
import shutil
from prism import Disk, INDEX, records, check, DOCS
from verify import fingerprint

OLD = "73696d7e3f76bb203c2327407942a72bab7e01fa6c00b425ec417dd1217fb89e"


def stage(w, src):
    root = w / "root"
    root.mkdir(exist_ok=False)
    with src.open("rb") as f:
        d = Disk(f)
        tag, count, base = struct.unpack_from("<8sII", d.at(INDEX))
        check(
            tag == b"ASTERFS2" and base == 601448 and fingerprint(d, base) == OLD,
            "not the trusted 0.8 runtime",
        )
        for name, at, n, mode, t, _ in records(d.at(INDEX + 1, count)):
            check(at + (n + 511) // 512 <= base and not name.startswith(DOCS), "not system extent")
            a = root / name.decode()[1:]
            if stat.S_ISDIR(mode):
                a.mkdir()
            else:
                with a.open("xb") as out:
                    for o in range(0, n, 1048576):
                        k = min(n - o, 1048576)
                        out.write(d.at(at + o // 512, (k + 511) // 512)[:k])
                a.chmod(mode & 0o755)
            os.utime(a, (t, t))
    print("Verified and staged the 0.8 runtime")


def update(w):
    here = Path(__file__).resolve().parents[1]
    a = w / "root/system"
    from embedded import install
    install(w, a)
    (a / "Release").write_bytes(b"0.12.0-dev.1\n")
    shutil.copyfile(w / "aster", a / "aster")
    (a / "aster").chmod(0o755)
    shutil.copyfile(w / "libgstastersink.so", a / "gst/libgstastersink.so")
    for src in (here / "apps").glob("*.html"):
        shutil.copyfile(src, a / src.name)
    for src in (w / "media").glob("*.png"):
        shutil.copyfile(src, a / "media" / src.name)
    from PIL import Image
    for art in (here / "artwork/source").glob("*.png"):
        shutil.copyfile(art, a / "media" / art.name)

    # Immutable x86 scan-line caches, not a second resampling. The high
    # resolution master and lossless PNG fallbacks remain in the image.
    for scale in (1, 2):
        name = a / "media" / f"Inlet-{scale}x.png"
        with Image.open(name) as im:
            if im.size != (1280 * scale, 800 * scale):
                raise ValueError("wrong native layer")
            rgb = im.convert("RGB")
            data = rgb.tobytes("raw", "BGRX")
            if Image.frombytes("RGB", rgb.size, data, "raw", "BGRX").tobytes() != rgb.tobytes():
                raise ValueError("native layer differs from PNG")
            name.with_suffix(".bgrx").write_bytes(data)

    (a / "previews").mkdir(exist_ok=True)
    for name in ["Inlet", "Sirocco", "Cobalt", "Pearl", "Moss", "Tide", "Bits", "Map", "Pop", "Orbit"]:
        with Image.open(a / "media" / (name + ".png")) as im:
            im.convert("RGB").resize((240, 150), Image.Resampling.LANCZOS).save(
                a / "previews" / (name + ".png")
            )
    import lzma

    (a / "ThirdParty.txt").write_bytes(
        lzma.decompress((here / "third-party/NOTICES.txt.xz").read_bytes())
        + (w / "addition.txt").read_bytes()
    )


if __name__ == "__main__":
    w = Path(sys.argv[1])
    stage(w, Path(sys.argv[2])) if len(sys.argv) == 3 else update(w)
