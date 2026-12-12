#!/usr/bin/env python3
"""Rebuild the Chinese offline reading card for this exact dev.1 experiment.
Use the complete, already checked Evidence folder and a new .html filename.
The two embedded PNGs are original QEMU captures, not a mock desktop. This
is a fixed lab report, not a general-purpose converter or a test verdict.
"""

from pathlib import Path
import argparse, base64, hashlib, json, sys

SOURCE = Path(__file__).resolve().parents[1]
DISK = "036e305fd13e785151cb6e550c69e97d3635094934bff2b6a8acac44ce3a1367"
PAGE = "d22609aba20a9fef32298eb185f2a18bd228b207a16ef959829de52be9c510d6"
IMAGES = {
    "write": (28, "144f89c76b832010e5c2a00594bc7acd2b11c03f6f6ab62b98ca4352eb27564a"),
    "cold": (31, "9fb62fe657b069504b41e09515ac12b718aea13a77fcf4768f563599c654634f"),
}


def data(p):
    if p.is_symlink() or not p.is_file() or p.stat().st_size > 2 << 20:
        raise ValueError(f"not a small regular file: {p.name}")
    return p.read_bytes()


def verified(p, expected):
    x = data(p)
    if hashlib.sha256(x).hexdigest() != expected:
        raise ValueError(f"different input: {p.name}")
    return x


def render(evidence, out):
    if evidence.is_symlink() or not evidence.is_dir() or out.suffix != ".html":
        raise ValueError("use checked Evidence and a NEW .html path")
    base = evidence / "QEMU/Q102-echo"
    verified(SOURCE / "examples/IndexedDB.html", PAGE)
    manifest = json.loads(data(base / "input/manifest.json"))
    if manifest["base_sha256"] != DISK or not any(
        row["path"] == "Inbox/IndexedDB.html" and row["sha256"] == PAGE for row in manifest["entries"]
    ):
        raise ValueError("wrong sample or base")
    page = data(SOURCE / "tools/storage_card.html.in").decode("utf-8")
    for step, (generation, digest) in IMAGES.items():
        m = json.loads(data(base / step / "metrics.json"))
        if m["e1000"] or m["boots"] != 1 or m["S5"] != [{"generation": generation, "forced": 0}]:
            raise ValueError("unexpected offline trial")
        frame = verified(base / step / "result.png", digest)
        page = page.replace("@@" + step + "@@", base64.b64encode(frame).decode("ascii"))
        page = page.replace("@@" + step + "-digest@@", digest)
    page = page.replace("@@disk@@", DISK).replace("@@page@@", PAGE)
    if "@@" in page:
        raise ValueError("incomplete template")
    with out.open("xb") as stream:
        stream.write(page.encode("utf-8"))
    print("Embedded two checked dev.1 PNGs:", out)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("evidence", type=Path)
    p.add_argument("out", type=Path)
    a = p.parse_args()
    try:
        render(a.evidence, a.out)
    except (ValueError, KeyError, OSError, TypeError) as error:
        sys.exit("Stopped: " + str(error))
