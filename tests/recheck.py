#!/usr/bin/env python3
"""Read a trusted, extracted dev.2 Evidence folder. No VM boots, imports from
that folder, network calls, uploaded logs, or guest HTML execution. The dev.1
report used a different layout; check that with the matched dev.1 checkout.
Consistency is not a signature or a general pass/fail test for a desktop.
"""

import argparse, hashlib, json, re, sys
from pathlib import Path
from PIL import Image
from evidence import inventory, need, sha, summary

ROOT = Path(__file__).resolve().parents[1]
BOX = (303, 415, 964, 543)


def read(p):
    return json.loads(p.read_bytes())


def compare(before, after, digest):
    for p in before, after:
        with Image.open(p) as im:
            need(im.size == (1280, 800) and im.format == "PNG", p)
            rgb = im.convert("RGB").crop(BOX).tobytes()
        need(hashlib.sha256(rgb).hexdigest() == digest, "record panel differs: " + str(p))


def check(root):
    need(root.is_dir() and not root.is_symlink(), "expected extracted Evidence folder")
    root = root.resolve()
    sums = root / "SHA256SUMS"
    need(not sums.is_symlink() and inventory(root) == sums.read_bytes(), "file list or checksum")
    for name in ("SYSTEM.id", "IMAGE.sha256", "CONTENTS.tsv"):
        need(sha(ROOT / "docs" / name) == sha(root / name), name)
    clean = (ROOT / "docs/IMAGE.sha256").read_text("ascii").split()[0]
    q = root / "QEMU"
    runs = read(q / "runs.json")
    required = {
        "echo": {"write", "cold"},
        "selection": {"work"},
        "previous": {"read"},
        "focus": {"work"},
        "guard": {"work", "cold"},
        "limit_ui": {"work"},
        "readonly": {"work"},
        "store_restore": {"cold"},
        "context": {"files", "cold", "manual"},
        "indexed": {"work", "cold", "after", "live", "full"},
    }
    need(required.keys() <= runs.keys(), "missing trial")
    folders = set()
    for name, info in runs.items():
        need(re.fullmatch("[a-z_]+", name), "script name")
        need(
            sha(ROOT / "tests" / (name + ".py")) == info["script_sha256"], "different script: " + name
        )
        need(required.get(name, set()) <= set(info["steps"]), "missing boot: " + name)
        for key in info["steps"]:
            need(re.fullmatch("[a-zA-Z0-9_-]+", key), "invalid stage")
            d = q / name / key
            need(d not in folders, "duplicate")
            folders.add(d)
            m = summary(d)
            need(m == read(d / "metrics.json"), "statistics: " + str(d))
            need(
                m["boots"] == 1
                and m["reboots"] == 0
                and len(m["S5"]) == 1
                and not m["S5"][0]["forced"],
                "not one normal S5 per process",
            )
            s = (d / "serial.log").read_text(errors="replace")
            need(
                "0.9.0-dev.2 Fold" in s
                and not re.search("!! ASTER|exception |WebProcess terminated|PANIC", s),
                "guest error",
            )
            if name == "context":
                need("[context]" not in s, "custom page unexpectedly requested fallback")
            if name == "selection":
                need(
                    "[context] browser fallback win=0 flags=130" in s,
                    "selection fallback not exercised",
                )
    need(folders == {p.parent for p in q.rglob("test.json")}, "unindexed run")
    idx = q / "indexed"
    tokens = read(idx / "tokens.json")
    need(read(idx / "work/test.json")["input"] == clean, "unexpected base VM")
    need(
        set(tokens) == {"ordinary", "private", "Amber", "Birch"}
        and len(set(tokens.values())) == 4
        and all(type(n) == int and 0 < n < 2**32 for n in tokens.values()),
        "fixture ids",
    )
    for step, expected in {
        "work": [("Amber", "verified"), ("Birch", "verified")],
        "cold": [("Amber", "verified"), ("Birch", "verified")],
        "after": [("Amber", "empty"), ("Birch", "verified")],
        "live": [("Amber", "empty"), ("Birch", "verified"), ("Birch", "bytes")],
    }.items():
        actions = (idx / step / "actions.log").read_text()
        for label, status in expected:
            value = 0 if status == "empty" else tokens["private" if status == "bytes" else label]
            need(f"IDB {label} {status} {value}\n" in actions, "unexpected fixture response: " + step)
    actions = (q / "store_restore/cold/actions.log").read_text()
    for label in ("Amber", "Birch"):
        need(f"IDB {label} verified {tokens[label]}\n" in actions, "restore mismatch")
    for key in ("abort-explicit", "abort-QuotaExceededError"):
        need(
            f"IDB Amber {key} 0\n" in (idx / "work/actions.log").read_text(), "missing negative case"
        )
    serial = (idx / "work/serial.log").read_text()
    for i in (101, 102):
        need(f"[icon] app={i} 64x64 persistent=1" in serial, "no icon record")
    base = q / "echo"
    m = read(base / "input/manifest.json")
    need(
        m["base_sha256"] == clean
        and any(
            row["path"] == "Inbox/IndexedDB.html"
            and row["sha256"] == sha(ROOT / "examples/IndexedDB.html")
            for row in m["entries"]
        ),
        "offline HTML or image",
    )
    for step in ("write", "cold"):
        need(not read(base / step / "metrics.json")["e1000"], "expected offline experiment")
    compare(
        base / "write/result.png",
        base / "cold/result.png",
        "437dd068098b5a27c92e4a97291deada32c9bbb0b559b716027186e0047c8719",
    )
    compare(
        q / "previous/before.png",
        q / "previous/read/result.png",
        "c87ce190d243157df5ef87604495f3dfb8bf8808f7d01ea6813e16d713d5b2ce",
    )
    print(
        "PASS checksums,",
        len(runs),
        "matching test scripts,",
        len(folders),
        "normal shutdowns, event markers and both pairs of database panels",
    )


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    a = p.parse_args()
    try:
        check(a.folder)
    except (OSError, TypeError, KeyError, ValueError, AssertionError) as e:
        sys.exit("Stopped: " + str(e))
