#!/usr/bin/env python3
"""Audit original font hashes, Unicode coverage and alias outcomes on the host.
Checks characters used by the shell plus a fixed mixed test, not language-wide
coverage, locale-specific glyph forms or subjective rendering quality.
"""

from pathlib import Path
from fontTools.ttLib import TTFont
import json
import os
import sys
import subprocess
import hashlib

CHECK = "设置便笺器窗国目重中文标点：夜航，远潮。Il1 / O0 / 8B 香港臺灣繁體漢字網頁顏色閱讀儲存權限軟體瀏覽器觀塘麥當勞「」〈〉《》… café cafe\u0301"


def main(root, folder):
    folder.mkdir(mode=0o700)
    src = Path(__file__).resolve().parents[1]
    m = root / "system/fonts"
    points = {
        ord(c)
        for f in (src / "apps").glob("*")
        if f.suffix in (".html", ".c", ".h")
        for c in f.read_text()
        if ord(c) > 127
    }
    cp = points | {ord(c) for c in CHECK}
    left = cp.copy()
    faces = []
    subsets = []
    for name in ("MiSans-Medium.ttf", "MiSans-Semibold.ttf", "DejaVuSans.ttf", "wqy-zenhei.ttc"):
        path = m / name
        with TTFont(path, fontNumber=0, lazy=True) as face:
            codes = set(face.getBestCmap())
            family = face["name"].getDebugName(1)
            with path.open("rb") as f:
                h = hashlib.file_digest(f, "sha256").hexdigest()
            item = dict(
                file=name,
                family=family,
                version=face["name"].getDebugName(5),
                weight=face["OS/2"].usWeightClass,
                cmap=len(codes),
                size=path.stat().st_size,
                sha256=h,
                missing_test="".join(sorted(set(CHECK) - set(map(chr, codes)))),
                missing_app_points=sorted(points - codes),
            )
            left -= codes
            faces.append(item)
            if name.startswith("MiSans"):
                subsets.append(codes)
    assert subsets[0] == subsets[1] and faces[0]["sha256"] != faces[1]["sha256"]
    cfg = folder / "fonts.conf"
    cfg.write_text(
        (root / "etc/fonts/fonts.conf")
        .read_text()
        .replace("/system/fonts", str(m.resolve()))
        .replace("/var/cache/fontconfig", str((folder / "fc").resolve()))
    )

    def alias(pattern):
        raw = subprocess.check_output(
            ["fc-match", "-f", "%{file}\t%{weight}\t%{embolden}", pattern],
            env=os.environ | {"FONTCONFIG_FILE": str(cfg.resolve())},
            text=True,
        )
        f, w, emb = raw.split("\t")
        return [Path(f).name, w, emb]

    aliases = {
        k: alias(k)
        for k in [
            "sans-serif:lang=zh-cn",
            "sans-serif:lang=zh-hk",
            "MiSans:weight=regular",
            "MiSans:weight=demibold",
            "monospace:lang=en",
        ]
    }
    assert aliases["MiSans:weight=regular"][:2] == ["MiSans-Medium.ttf", "80"]
    assert aliases["MiSans:weight=demibold"][:2] == ["MiSans-Semibold.ttf", "180"]
    assert aliases["monospace:lang=en"][0] == "DejaVuSansMono.ttf"
    report = dict(
        non_ascii_app_points=len(points),
        mixed_test=CHECK,
        faces=faces,
        aliases=aliases,
        missing_unicode=sorted(left),
    )
    (folder / "coverage.json").write_text(json.dumps(report, indent=2, ensure_ascii=False))
    print("non-ASCII app source code points", len(points), "missing with fallbacks", len(left))
    for item in faces:
        print(
            item["file"],
            item["weight"],
            item["cmap"],
            len(item["missing_app_points"]),
            item["missing_test"],
        )
    print(aliases)


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
