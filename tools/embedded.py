"""Pin the original MiSans SC files. Do not subset, rename or export them separately.
Supply a local official ZIP or opt into fetching explicitly (see BUILD)."""
import hashlib
import os
from pathlib import Path
from urllib.parse import quote
from urllib.request import urlopen
from zipfile import ZipFile
import shutil

XIAOMI = "https://hyperos.mi.com/font-download/"
FONTS = {
    "MiSans-Medium.ttf": "b03e98374e971594b0b7a9706d0704241f76e1b88556cdda79c5039ef8a638d1",
    "MiSans-Semibold.ttf": "77c23f31ae124867778344970155a0c8d34a89897dedaab81aeee82ff00a4ce6",
}


def verified(path, url, digest):
    if not path.exists():
        if os.getenv("ASTER_FETCH") != "yes":
            raise SystemExit(f"Read docs/DEV12.md before building. Supply {path} from {url}")
        tmp = path.with_suffix(".part")
        with urlopen(url, timeout=90) as source, tmp.open("xb") as f:
            while data := source.read(1 << 20):
                if f.tell() + len(data) > 256 << 20:
                    raise ValueError("oversized download")
                f.write(data)
        tmp.rename(path)
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != digest:
            raise SystemExit(f"Unrecognised digest for {path}. Check upstream; do not skip verification.")
    return path


def install(w, a):
    cache = Path(os.getenv("ASTER_INPUTS", w / "inputs"))
    cache.mkdir(exist_ok=True)
    tools = Path(__file__).resolve().parent
    license_file = verified(cache / "MiSans-License.pdf", XIAOMI + quote("MiSans字体知识产权许可协议.pdf"),
                            "4a93a27cd2bd81b3b5ecfd0a853144a876fa26938a93a68443c67d74172fcb86")
    source = verified(cache / "MiSans.zip", XIAOMI + "MiSans.zip",
                      "b6aa1fc827035922612df8edf36e5609bca1c5441e25cd57572204569b7b81d9")
    shutil.copyfile(license_file, a / "fonts/MiSans-License.pdf")
    with ZipFile(source) as z:
        for name, sha in FONTS.items():
            data = z.read("MiSans/ttf/" + name)
            if hashlib.sha256(data).hexdigest() != sha:
                raise SystemExit("Wrong face: " + name)
            (a / "fonts" / name).write_bytes(data)
    shutil.copyfile(tools / "fonts.conf", w / "root/etc/fonts/fonts.conf")
    notes = """

Aster 使用 MiSans 字体 (简体中文, Medium / Semibold, v4.009).
Copyright © 2020-2025 Beijing Xiaomi Mobile Software Co.,Ltd. All Rights Reserved.
Original files from https://hyperos.mi.com/font/download
Included in this software only. Read /system/fonts/MiSans-License.pdf.
Do not redistribute the fonts separately or adapt their components.
"""
    (w / "addition.txt").write_text(notes, encoding="utf-8")
