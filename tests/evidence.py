#!/usr/bin/env python3
"""Summarize one driver.py run (including a public-site run) as numbers.
Do NOT archive a results directory. Select and review synthetic artifacts in a
new staging tree, then seal that tree. No upload, no automatic privacy claim.
"""

from pathlib import Path
import argparse, hashlib, json, math, re, sys, wave


def need(ok, msg):
    if not ok:
        raise ValueError(str(msg))


def sha(f):
    with f.open("rb") as s:
        return hashlib.file_digest(s, "sha256").hexdigest()


def numeric_media(s):
    """Permit only known numeric fields; no src, titles, headers or console text."""
    keys = (
        "w h time duration paused muted volume ready seeking buffered frames dropped error".split()
    )
    for ms, row in re.findall(r"^\[media (\d+) ms\] (\[.*\])", s, re.M):
        for i, obj in enumerate(json.loads(row)):
            sample = dict(guest_ms=int(ms), element=i)
            for k in keys:
                v = obj.get(k)
                if v is None or (isinstance(v, (bool, float, int)) and math.isfinite(v)):
                    sample[k] = v
            yield sample


def wave_stats(p):
    with wave.open(str(p)) as f:
        need(f.getsampwidth() == 2 and f.getnchannels() == 2, "need signed stereo 16-bit PCM")
        n = nz = 0
        while chunk := f.readframes(8192):
            need(not len(chunk) % 4, "frame alignment")
            frames = memoryview(chunk).cast("I")
            n += len(frames)
            nz += sum(x != 0 for x in frames)
        need(n == f.getnframes(), "short capture")
        return dict(sha256=sha(p), rate=f.getframerate(), channels=2, frames=n, nonzero_frames=nz)


def summary(folder):
    serial = folder / "serial.log"
    info = json.loads((folder / "test.json").read_bytes())
    argv = info["argv"]
    ram = argv[argv.index("-m") + 1]
    s = serial.read_text(errors="replace")
    actions = (folder / "actions.log").read_text(errors="replace")
    need(re.fullmatch("[0-9a-f]{64}", info["input"]), "no reference disk hash")
    need(
        re.fullmatch("[0-9]+M", ram) and "-smp" in argv and "accel=tcg" in " ".join(argv),
        "not driver.py",
    )
    counters = "guest_ms free_MiB RX TX PCM paint processes tasks fds".split()
    r = (
        r"^\[sample\] (\d+) ms, (\d+) MiB free, RX (\d+) TX (\d+) PCM (\d+) "
        r"page paints (\d+) processes (\d+) tasks (\d+) fds (\d+)"
    )
    periodic = [dict(zip(counters, map(int, a))) for a in re.findall(r, s, re.M)]
    span = {
        k: [min(x[k] for x in periodic), max(x[k] for x in periodic)] for k in counters if periodic
    }
    media = list(numeric_media(s))
    playing = [
        x
        for x in media
        if x.get("paused") is False
        and x.get("seeking") is False
        and x.get("time")
        and x.get("w")
        and x.get("h")
    ]
    changes = [
        dict(generation=int(a), entries=int(b), logical=int(c), new_blocks=int(d))
        for a, b, c, d in re.findall(
            r"^Prism commit (\d+), (\d+) records, (\d+) bytes, (\d+) new blocks", s, re.M
        )
    ]
    shutdown = [
        dict(forced=int(x), generation=int(y))
        for x, y in re.findall(r"\[Aster\] S5 request, forced=(\d+), generation=(\d+)", s)
    ]
    clicks = [
        dict(host_s=float(a), x=int(x), y=int(y))
        for a, x, y in re.findall(
            r"^\s*([.0-9]+) pointer (\d+),(\d+) button=0\n\s*[.0-9]+ button 1\s*$", actions, re.M
        )
    ]
    # The play click in network.py follows an additional frame and a guard.
    play = [float(v) for v in re.findall(r"frame pre-play\s+([.0-9]+) button 1\s*$", actions, re.M)]
    results = dict(
        input_sha256=info["input"],
        serial_sha256=sha(serial),
        ram_MiB=int(ram[:-1]),
        vcpu=int(argv[argv.index("-smp") + 1]),
        e1000=any(x.startswith("e1000,") for x in argv),
        boots=s.count("[Aster] desktop ready"),
        reboots=s.count("[Aster] reset request"),
        S5=shutdown,
        observations=len(periodic),
        sampled_min_max=span,
        commits=changes,
        clicks_after_move=clicks,
        play_click_host_s=play,
        first_last_not_paused_not_seeking=[playing[0], playing[-1]] if playing else [],
        media=media,
    )
    results["external_finished_guest_ms"] = [
        int(x) for x in re.findall(r"^\[WebKit (\d+) ms\] finished www\.bilibili\.com ", s, re.M)
    ]
    capture = folder / "orbit.wav"
    if capture.is_file():
        results["device_capture"] = wave_stats(capture)
    return results


FORMATS = {".md", ".txt", ".log", ".json", ".tsv", ".id", ".sha256", ".png", ".flac", ".csv"}


def inventory(root):
    """A small, explicit list of formats. Never recurse into links or VM folders."""
    rows = []
    for p in sorted(root.rglob("*")):
        rel = p.relative_to(root).as_posix()
        need(
            not p.is_symlink() and all(not x.startswith(".") for x in p.relative_to(root).parts),
            rel,
        )
        need(not re.search(r"[\\\x00-\x1f:]", rel) and p.resolve().is_relative_to(root), rel)
        if p.is_dir():
            continue
        need(p.is_file(), rel)
        if rel == "SHA256SUMS":
            continue
        need(p.suffix.lower() in FORMATS and p.stat().st_size < 24 * 1024**2, rel)
        if p.suffix.lower() in {".png", ".flac"}:
            with p.open("rb") as f:
                need(
                    f.read(8).startswith(
                        b"\x89PNG\r\n\x1a\n" if p.suffix.lower() == ".png" else b"fLaC"
                    ),
                    rel,
                )
        else:
            text = p.read_text(encoding="utf8")
            need(
                not re.search(
                    r"\x00|BEGIN [^\n]*PRIVATE KEY|^\s*(?:Set-Cookie|Cookie|Authorization):|https?://[^\s]+\?",
                    text,
                    re.I | re.M,
                ),
                "inspect: " + rel,
            )
        rows.append(f"{sha(p)}  {rel}\n")
    need(rows, "empty evidence")
    return "".join(rows).encode("utf8")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    cmd = p.add_subparsers(dest="cmd", required=True)
    a = cmd.add_parser("summary")
    a.add_argument(
        "run", type=Path, help="one VM folder with test.json, actions.log and serial.log"
    )
    a.add_argument("new_report", type=Path)
    for name in ["seal", "check"]:
        b = cmd.add_parser(name)
        b.add_argument("folder", type=Path)
        if name == "seal":
            b.add_argument(
                "--reviewed",
                action="store_true",
                required=True,
                help="I reviewed every item; no external media or personal data",
            )
    args = p.parse_args()
    if args.cmd == "summary":
        doc = summary(args.run)
        with args.new_report.open("x", encoding="utf8", newline="\n") as f:
            json.dump(doc, f, indent=2, allow_nan=False)
            f.write("\n")
        print("Numeric report (not a pass verdict):", args.new_report)
        return
    need(not args.folder.is_symlink() and args.folder.is_dir(), "expected a real directory")
    root = args.folder.resolve()
    manifest = inventory(root)
    sums = root / "SHA256SUMS"
    if args.cmd == "seal":
        with sums.open("xb") as f:
            f.write(manifest)
    need(
        not sums.is_symlink() and sums.read_bytes() == manifest, "different file set, order or hash"
    )
    print("Checked", manifest.count(b"\n"), "evidence files; not a signature or a privacy audit.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, TypeError, wave.Error) as e:
        sys.exit("Stopped: " + str(e))
