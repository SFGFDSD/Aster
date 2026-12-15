#!/usr/bin/env python3
"""2x2 face/render matrix at controlled sizes + Notes/frame pixel audit.
Needs an unmodified v0.11.0 tree, new work/root, both dark100.png, new output folder.
The subtests render trusted local source from these two code trees.
"""

import json
import itertools
import os
import shlex
import subprocess
import sys
from pathlib import Path
import numpy as np
from PIL import Image


def main(old, root, photo0, photo1, out):
    src = Path(__file__).resolve().parents[1]
    out.mkdir(mode=0o700)
    for name, folder in [("old", old), ("new", src)]:
        data = (folder / "apps/draw.c").read_text()
        part = data[data.index("void type_layout(") : data.index("static void style(")]
        (out / (name + ".inc")).write_text(part)
    conf = (
        (root / "etc/fonts/fonts.conf")
        .read_text()
        .replace("/system/fonts", str(root.resolve() / "system/fonts"))
        .replace("/var/cache/fontconfig", str(out.resolve() / "fc"))
    )
    (out / "fc.conf").write_text(conf)
    flags = shlex.split(
        subprocess.check_output(["pkg-config", "--cflags", "--libs", "pangocairo", "pangoft2"], text=True)
    )
    subprocess.run(
        ["gcc", "-Wall", "-O2", "-I.", src / "tests/ink_ab.c", "-o", "probe", *flags, "-lm"],
        cwd=out,
        check=True,
    )
    with (out / "fonts.tsv").open("xb") as log:
        subprocess.run(
            ["./probe"],
            cwd=out,
            env=dict(os.environ, FONTCONFIG_FILE=str(out.resolve() / "fc.conf"), LC_ALL="C.UTF-8"),
            stdout=log,
            check=True,
        )

    def png(a):
        return np.asarray(Image.open(a).convert("RGB"), dtype=int)

    metrics = {}
    for i, (sz, mode) in enumerate(((15, "body"), (17, "body"), (16, "normal"), (16, "strong"))):
        array = [png(out / f"{f}-{p}-{i}.png") for f, p in itertools.product([0, 1], repeat=2)]
        deltas = [
            int(np.any(array[left] != array[right], axis=2).sum())
            for left, right in ((0, 1), (0, 2), (2, 3), (1, 3))
        ]
        metrics[f"{mode}{sz}"] = dict(
            old_face_render_change=deltas[0],
            old_render_face_change=deltas[1],
            new_face_render_change=deltas[2],
            new_render_face_change=deltas[3],
        )
    for i, f in enumerate([photo0, photo1]):
        im = png(f)
        pred = png(out / f"{i}-{i}-{i}.png")
        # First two complete lines, excluding the blinking caret on the third.
        h, w = (48 if i == 0 else 54), 370

        def err(x, y):
            return np.abs(pred[:h, :w] - im[y : y + h, x : x + w])

        errors, x, y = min((int(err(x, y).sum()), x, y) for x in range(660, 667) for y in range(103, 111))
        dy = err(x, y)
        metrics[f"guest{i}"] = dict(
            x=x,
            y=y,
            width=w,
            height=h,
            changed=int(np.any(dy != 0, axis=2).sum()),
            first_han_run=int(
                np.any(dy[: (21 if i == 0 else 24), : 11 * (15 if i == 0 else 17)] != 0, axis=2).sum()
            ),
            max_abs=int(dy.max()),
            L1=errors,
        )
    (out / "summary.json").write_text(json.dumps(metrics, indent=2))
    print(json.dumps(metrics, indent=2))
    # Strict on the Chinese run. Report, rather than hide, the small host
    # vs guest differences at the upper edge of a few Latin digits.
    if any(
        row["first_han_run"] or row["max_abs"] > 32 or row["changed"] * 1000 > row["width"] * row["height"]
        for row in (metrics["guest0"], metrics["guest1"])
    ):
        raise AssertionError("body crop did not reproduce; see summary.json")


if __name__ == "__main__":
    main(*map(Path, sys.argv[1:]))
