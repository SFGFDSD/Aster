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

    key = ("tones" if label == 80 else "orbit") + str(label)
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
        need(sha(ROOT / "tests" / (key + ".py")) == row["script_sha256"], "mismatched test " + key)
        dirs[label] = sub / (label + "-" + key)
        need(dirs[label].is_dir(), label)
    need(set("Q%d" % n for n in range(59, 86)) <= set(dirs), "incomplete dev.1 script index")
    need(
        dirs["Q80"].name == "Q80-tones" and (dirs["Q80"] / "serial.log").is_file(),
        "standalone tone test",
    )
    need({r["run"] for r in runs} == set(dirs) - {"Q80"}, "missing runs")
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
    if with_audio:
        for n in (64, 79, 80):
            audio(root / "Audio", n, None if n == 80 else captures["Q%d" % n])
    print("Consistent records, not a signature, safety assessment or test verdict.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("folder", type=Path)
    p.add_argument(
        "--audio", action="store_true", help="also need full Evidence, soundfile and NumPy"
    )
    a = p.parse_args()
    try:
        check(a.folder, a.audio)
    except (ValueError, TypeError, OSError, KeyError, RuntimeError, ImportError) as e:
        sys.exit("Stopped: " + str(e))
