#!/usr/bin/env python3
"""Optional fixed-size, host-only continuation of tests/ink_ab.py.
Use only an output you just created from trusted source. Draw directly from
unmodified outlines; change in-memory Pango and Fontconfig options together.
Do not substitute this for a real guest frame or rank fonts by pixel counts.
"""

import os
import sys
import shlex
import subprocess
import json
from pathlib import Path
from PIL import Image
import numpy as np


def run(source, folder):
    case = Path(__file__).resolve().with_name("ink_ab.c")
    folder.mkdir(mode=0o700)
    flags = shlex.split(
        subprocess.check_output(["pkg-config", "--cflags", "--libs", "pangocairo", "pangoft2"], text=True)
    )
    results = {}
    for variant in ("slight", "full"):
        dest = folder / variant
        dest.mkdir()
        text = (
            (source / "new.inc")
            .read_text()
            .replace("CAIRO_HINT_STYLE_NONE", "CAIRO_HINT_STYLE_" + variant.upper())
        )
        if variant == "full":
            text = text.replace("CAIRO_HINT_METRICS_OFF", "CAIRO_HINT_METRICS_ON").replace(
                "set_round_glyph_positions(p, FALSE)", "set_round_glyph_positions(p, TRUE)"
            )
        (dest / "new.inc").write_text(text)
        (dest / "old.inc").write_bytes((source / "old.inc").read_bytes())
        conf = (
            (source / "fc.conf")
            .read_text()
            .replace("hintnone", "hint" + variant)
            .replace('"hinting" mode="assign"><bool>false', '"hinting" mode="assign"><bool>true')
        )
        (dest / "fonts.conf").write_text(conf)
        env = os.environ | dict(LC_ALL="C.UTF-8", FONTCONFIG_FILE=str((dest / "fonts.conf").resolve()))
        query = subprocess.check_output(
            ["fc-match", "-f", "%{file} %{hinting} %{hintstyle} %{embeddedbitmap}", "MiSans"],
            env=env,
            text=True,
        )
        assert "MiSans-Medium.ttf True" in query
        subprocess.run(["gcc", "-O2", "-I.", case, "-o", "probe", *flags, "-lm"], cwd=dest, check=True)
        with (dest / "type.tsv").open("xb") as f:
            subprocess.run(["./probe"], env=env, cwd=dest, stdout=f, check=True)

        def read(root, i):
            return np.asarray(Image.open(root / f"1-1-{i}.png").convert("RGB"), np.int16)

        results[variant] = dict(
            effective_face=Path(query).name,
            different_rgb_pixels=[
                int(np.any(read(source, i) != read(dest, i), axis=2).sum()) for i in range(4)
            ],
        )
        assert (dest / "type.tsv").read_bytes() == (source / "fonts.tsv").read_bytes()
    print(json.dumps(results, indent=2))
    (folder / "changes.json").write_text(json.dumps(results, indent=2))


if __name__ == "__main__":
    run(*map(Path, sys.argv[1:]))
