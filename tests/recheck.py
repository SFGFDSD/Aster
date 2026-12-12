#!/usr/bin/env python3
"""Offline consistency check of the supplied evidence against this checkout.
Only reads trusted, already extracted directories. No VMs or external websites.
An archive can correctly document a failed trial; integrity is NOT a pass grade.
"""

import argparse, csv, io, json, re, sys
from pathlib import Path
from evidence import inventory, need, sha, summary

ROOT = Path(__file__).resolve().parents[1]


def table(p):
    return list(csv.DictReader(io.StringIO(p.read_text(encoding="utf8")), delimiter="\t"))


def read(p):
    return json.loads(p.read_bytes())


def audio(folder, label, expected_frames):
    import soundfile
    import hashlib
    import numpy as np

    key = ("tones" if label in (80, 106) else "orbit") + str(label)
    with soundfile.SoundFile(folder / (key + ".flac")) as f:
        need(f.channels == 2 and f.samplerate == 44100 and f.subtype == "PCM_16", key)
        need(0 < len(f) <= 75 * 44100, "unexpected frame count")
        samples = f.read(dtype="int16").astype("<i2", copy=False)
    frames = len(samples)
    active = int((samples != 0).any(axis=1).sum())
    digest = hashlib.sha256(samples.tobytes()).hexdigest()
    row = (folder / ("pcm%d.log" % label)).read_text(encoding="utf8")
    need(f"44100 Hz {frames} frames, nonzero {active} {digest}" in row, key + " PCM mismatch")
    if expected_frames:
        need(
            frames == expected_frames["frames"]
            and active == expected_frames["nonzero_frames"]
            and expected_frames["rate"] == 44100
            and expected_frames["channels"] == 2,
            "different capture",
        )
    print(key, frames, "stereo frames, PCM SHA-256", digest)
    if key.startswith("orbit"):
        # State all long runs of simultaneous exact zeros between samples with
        # signal. Do not splice them out, locally re-align, or rescore the clip.
        nz = np.flatnonzero((samples != 0).any(axis=1))
        gaps = np.diff(nz) - 1
        print(
            "  internal stereo zero runs >8 frames (start, count)",
            [(int(nz[i] + 1), int(gaps[i])) for i in np.flatnonzero(gaps > 8)[:24]],
        )


# These are reference scripts for earlier measurements only. Never execute
# any files supplied in an evidence archive, even if their hashes match.
PREVIOUS = {
    "Q76": ("replica", "2879ac13ce110b4f43d9e277d44e6aedcbfc127328e6e5f7eed361f893de531a"),
    "Q86": ("dbcase", "929c9dba9a26b1aca4db740b5a0fc6bbb664e6ef3031e28b73b6c5fb51db8558"),
}


def storage(dirs, clean):
    """Compare the synthetic HTTP response stream, S5 markers and receipts.
    Does not open any guest database or infer correctness of the fixture.
    """
    base = dirs["Q94"]
    values = read(base / "tokens.json")
    need(
        set(values) == {"Amber", "Birch", "ordinary", "private"}
        and all(type(i) is int and 0 < i < 2**32 for i in values.values()),
        "bad synthetic values",
    )
    a, b, o, p = (values[k] for k in ("Amber", "Birch", "ordinary", "private"))
    need(len({a, b, o}) == 3, "unexpected token reuse")

    def events(folder):
        log = (folder / "actions.log").read_text(encoding="utf-8")
        metrics = read(folder / "metrics.json")
        need(len(metrics["S5"]) == 1 and metrics["S5"][0]["forced"] == 0, "storage shutdown")
        return [
            (k, v, int(n))
            for k, v, n in re.findall(r" IDB ([A-Za-z]+) ([a-zA-Z-]+) ([0-9]+)$", log, re.M)
        ]

    ae = ("Amber", "empty", 0)
    be = ("Birch", "empty", 0)
    av = ("Amber", "verified", a)
    bv = ("Birch", "verified", b)
    need(
        events(base / "work")
        == [
            ae,
            ("Amber", "committed", o),
            ("Amber", "bytes", o),
            ("Birch", "ordinary-Amber", o),
            ae,
            ("Amber", "committed", a),
            av,
            av,
            ("Amber", "abort-explicit", 0),
            av,
            ("Amber", "abort-QuotaExceededError", 0),
            av,
            be,
            ("Birch", "committed", b),
            bv,
        ],
        "work sequence",
    )
    need(events(base / "cold") == [ae, av, bv] and events(base / "after") == [ae, bv], "cold sequences")
    need(
        events(base / "live") == [av, ae, bv, be, ("Birch", "committed", p), ("Birch", "bytes", p), be]
        and not events(base / "full"),
        "clear, private or full sequence",
    )
    restore = dirs["Q103"]
    need(events(restore / "cold") == [av, bv], "restored sequence")
    pre = read(restore / "plan/plan.json")
    done = read(restore / "machine/manifest.json")
    backup = read(restore / "inventory/manifest.json")
    source = read(base / "cold/test.json")["input"]
    need(
        source == read(base / "live/test.json")["input"] == pre["input_sha256"] == done["input_sha256"],
        "rebuild source identity",
    )
    need(
        clean == pre["base_sha256"] == done["base_sha256"] == read(base / "work/test.json")["input"],
        "clean image identity",
    )
    need(
        pre["entries"] == done["entries"]
        and backup["entries"] == [dict(x, member=x["path"]) for x in pre["entries"]],
        "personal volume inventory",
    )
    for d in (dirs["Q102"], dirs["Q83"] / "echo"):
        echo = read(d / "input/manifest.json")["entries"]
        need(
            any(
                x["path"] == "Inbox/IndexedDB.html"
                and x["sha256"] == sha(ROOT / "examples/IndexedDB.html")
                for x in echo
            ),
            "sample not identical",
        )
        for step in ("write", "cold"):
            m = read(d / step / "metrics.json")
            need(
                not m["e1000"] and len(m["S5"]) == 1 and not m["S5"][0]["forced"],
                "unexpected echo configuration or exit",
            )
    print(
        "Matched two application tokens across S5 and rebuild; checked manifests and two offline sample pairs."
    )


def check(root, with_audio):
    need(root.is_dir() and not root.is_symlink(), "expected an evidence directory")
    root = root.resolve()
    sub = root / "QEMU"
    need(inventory(root) == (root / "SHA256SUMS").read_bytes(), "manifest mismatch")
    for name in ("BASE08.id", "IMAGE.sha256", "SYSTEM.id", "CONTENTS.tsv"):
        need(sha(ROOT / "docs" / name) == sha(root / "Identity" / name), name)
    scripts = table(sub / "scripts.tsv")
    dirs = {}
    runs = table(sub / "runs.tsv")
    for row in scripts:
        label, key = row["run"], row["test"]
        need(
            re.fullmatch(r"Q[0-9]+", label) and re.fullmatch("[a-z_]+", key) and label not in dirs,
            "script key",
        )
        if label in PREVIOUS:
            old, digest = PREVIOUS[label]
            need(
                old == key and sha(root / "Before" / (old + ".py.txt")) == digest,
                "historical reference script",
            )
        else:
            digest = sha(ROOT / "tests" / (key + ".py"))
        need(digest == row["script_sha256"], "mismatched test " + key)
        dirs[label] = sub / (label + "-" + key)
        need(dirs[label].is_dir(), label)
    need(
        {"Q%d" % n for n in [*range(59, 87), *range(93, 108)]} <= set(dirs),
        "incomplete dev.1 script index",
    )
    singles = {"Q80", "Q106"}
    for label in singles:
        need(
            dirs[label].name == label + "-tones" and (dirs[label] / "serial.log").is_file(),
            "standalone tone test",
        )
    need({r["run"] for r in runs} == set(dirs) - singles, "missing runs")
    indexed = set()
    captures = {}
    reparsed = external = 0
    for row in runs:
        label = row["run"]
        rel = Path(row["path"])
        path = dirs[label] / rel
        need(
            not rel.is_absolute() and ".." not in rel.parts and path not in indexed,
            "path or duplicate",
        )
        indexed.add(path)
        cfg = read(path / "test.json")
        m = read(path / "metrics.json")
        need(
            cfg["input"] == row["input_sha256"] == m["input_sha256"]
            and re.fullmatch(r"[a-f0-9]{64}", cfg["input"]),
            label + " input",
        )
        argv = cfg["argv"]
        s5 = ";".join(str(x["generation"]) + "/" + str(x["forced"]) for x in m["S5"]) or "-"
        need(
            row["S5_generation/forced"] == s5
            and int(row["boots"]) == m["boots"]
            and int(row["reset"]) == m["reboots"]
            and len(m["commits"]) == int(row["commits"]),
            label + " event count",
        )
        need(
            row["MiB"] + "M" == argv[argv.index("-m") + 1]
            and int(row["MiB"]) == m["ram_MiB"]
            and int(row["E1000"]) == m["e1000"]
            and row["CPU"] == argv[argv.index("-cpu") + 1]
            and row["RTC"] == argv[argv.index("-rtc") + 1],
            label + " profile",
        )
        if label == "Q82":
            need(
                path.parent.name == "Q82-network"
                and {v.name for v in path.iterdir()} == {"test.json", "metrics.json"},
                "unexpected external-site data",
            )
            external += 1
            continue
        # serial_sha256 identifies the unedited original, not the scrubbed log.
        # No WAV files are distributed. Verify the other fields from the logs.
        parsed = summary(path)
        for name in ("device_capture", "serial_sha256"):
            parsed.pop(name, None)
        if "device_capture" in m:
            captures[label] = m["device_capture"]
        need(
            parsed == {k: v for k, v in m.items() if k not in ("serial_sha256", "device_capture")},
            "metrics differ in " + str(path.relative_to(root)),
        )
        reparsed += 1
    need(
        indexed
        == {p.parent for p in sub.rglob("metrics.json")}
        == {p.parent for p in sub.rglob("test.json")},
        "unindexed configuration or metrics",
    )
    print(
        len(scripts),
        "matching script hashes;",
        reparsed,
        "runs reparsed;",
        external,
        "external run(s) with no original media/logs.",
    )
    storage(dirs, (root / "Identity/IMAGE.sha256").read_text(encoding="ascii").split()[0])
    if with_audio:
        for n in (64, 79, 80, 104, 105, 106, 107):
            audio(root / "Audio", n, None if n in (80, 106) else captures["Q%d" % n])
    print("Consistent records, not a signature, safety assessment or test verdict.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument("--audio", action="store_true", help="also need full Evidence, soundfile and NumPy")
    a = p.parse_args()
    try:
        check(a.folder, a.audio)
    except (ValueError, TypeError, OSError, KeyError, RuntimeError, ImportError) as e:
        sys.exit("Stopped: " + str(e))
