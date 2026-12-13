#!/usr/bin/env python3
"""AC'97: idle start, short writes, three 25-ms stalls and recovery.
This synthetic kernel test is separate from the two Orbit comparisons.
Requires a trusted kernel.bin, gcc, nasm, QEMU TCG and NumPy; see tones.py.
Retains the untouched WAV and serial log in a NEW directory, even on failure.
"""

from pathlib import Path
import argparse, hashlib, shutil, subprocess, sys, tempfile, wave
import numpy as np
from driver import require

R = Path(__file__).resolve().parents[1]


def check(path):
    with wave.open(str(path), "rb") as f:
        rate = f.getframerate()
        require(
            rate == 44100 and f.getnchannels() == 2 and f.getsampwidth() == 2,
            "unexpected WAV format",
        )
        pcm = np.frombuffer(f.readframes(f.getnframes()), "<i2").reshape(-1, 2)
    # A boundary needs >3 ms of consecutive silence. Do not splice a split
    # tone back together or credit just the total number of nonzero samples.
    nz = np.flatnonzero(np.any(pcm != 0, axis=1))
    require(nz.size > 0, "empty recording")
    groups = np.split(nz, np.flatnonzero(np.diff(nz) > int(rate * 0.003) + 1) + 1)
    spans = [(int(g[0]), int(g[-1]) + 1) for g in groups]
    print("nonempty spans, sample indices [start,end):", spans[:15])
    require(len(spans) == 5, "expected exactly five separate tones without extra gaps")
    for (a, b), steps, pitch in zip(
        spans, (1, 2, 170, 3, 2), (1000, 800, 500, 700, 900), strict=True
    ):
        signal = pcm[a:b].astype(float)
        n = len(signal)
        require(abs(n - steps * 441) < 60, "tone length does not match")
        ft = np.abs(np.fft.rfft(signal * np.hanning(n)[:, None], axis=0))
        peak = np.argmax(ft, axis=0) * rate / n
        print("%.3f ms" % (1000 * n / rate), "peak Hz L/R", peak.round(2).tolist())
        require(
            np.max(np.abs(peak - [pitch, pitch + 300])) < max(3, rate / n),
            "channel or pitch mismatch",
        )
    print("PASS two short starts, paced tone, two restarts. Not a speaker or A/V sync test.")


def run(kernel, out):
    out.mkdir(mode=0o700)
    print("kernel SHA256", hashlib.sha256(kernel.read_bytes()).hexdigest())
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        (d / "root/system").mkdir(parents=True)
        shutil.copyfile(kernel, d / "kernel.bin")
        subprocess.run(
            [
                "gcc",
                "-Wall",
                "-Os",
                "-static",
                "-nostdlib",
                "-ffreestanding",
                "-fno-stack-protector",
                R / "tests/pcm_prime.c",
                "-o",
                d / "root/system/aster",
            ],
            check=True,
        )
        subprocess.run([sys.executable, R / "tools/disk.py", d], check=True)
        cmd = (
            "qemu-system-x86_64 -machine pc,accel=tcg -cpu Nehalem -m 384 -smp 1 -vga std "
            "-nic none -display none -boot c -no-reboot -monitor none -serial file:serial.log "
            "-drive file=aster.raw,format=raw,if=ide,index=0 -audiodev wav,id=snd,path=pace.wav "
            "-device AC97,audiodev=snd"
        ).split()
        subprocess.run(cmd, cwd=d, check=True, timeout=60)
        for filename in ("pace.wav", "serial.log"):
            shutil.copyfile(d / filename, out / filename)
    serial = (out / "serial.log").read_text(errors="replace")
    require(
        "FAIL" not in serial
        and "[pace] submitted 85440 stereo frames" in serial
        and "S5 request, forced=0" in serial,
        "wrong guest status",
    )
    check(out / "pace.wav")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("kernel", type=Path)
    p.add_argument("out", type=Path)
    a = p.parse_args()
    run(a.kernel, a.out)
