#!/usr/bin/env python3
"""Standalone T15 AC97 channel check. Requires a trusted kernel.bin and a
NEW directory. This boots a separate two-object image without the desktop,
network or media player. It is not a recording of Orbit or physical speakers.
"""

from pathlib import Path
import sys, subprocess, tempfile, argparse, hashlib, shutil, wave
import numpy as np
from driver import require

R = Path(__file__).resolve().parents[1]


def read(path):
    with wave.open(str(path), "rb") as f:
        hz = f.getframerate()
        require(hz == 44100 and f.getnchannels() == 2 and f.getsampwidth() == 2, "QEMU WAV format")
        b = f.readframes(f.getnframes())
    pcm = np.frombuffer(b, "<i2").reshape(-1, 2)
    active = np.flatnonzero(np.max(np.abs(pcm.astype(float)), axis=1) > 200)
    require(len(active) > 2 * hz, "stereo signal too short")
    print(
        "capture samples per channel", len(pcm), "at", hz, "Hz; raw PCM", hashlib.sha256(b).hexdigest()
    )
    for when, expected in ((0.2, (440, 660)), (1.4, (880, 550))):
        start = active[0] + int(hz * when)
        n = int(0.8 * hz)
        frame = pcm[start : start + n].astype(float)
        require(len(frame) == n, "short phase")
        y = np.abs(np.fft.rfft(frame * np.hanning(n)[:, None], axis=0))
        dominant = np.argmax(y, axis=0) * hz / n
        print("window +%.1f s: L/R" % when, dominant.tolist(), "Hz (expected", expected, ")")
        require(np.max(np.abs(dominant - expected)) < 3, "wrong pitch or reversed channels")
    print("PASS each channel has two distinct expected tones, AC97 -> QEMU WAV")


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
                R / "tests/pcm_guest.c",
                "-o",
                d / "root/system/aster",
            ],
            check=True,
        )
        subprocess.run([sys.executable, R / "tools/disk.py", d], check=True)
        cmd = "qemu-system-x86_64 -machine pc,accel=tcg -cpu Nehalem -m 384 -smp 1 -vga std -nic none -display none -boot c -no-reboot -monitor none -serial file:serial.log -drive file=aster.raw,format=raw,if=ide,index=0 -audiodev wav,id=snd,path=tones.wav -device AC97,audiodev=snd".split()
        subprocess.run(cmd, cwd=d, check=True, timeout=70)
        for name in ("tones.wav", "serial.log"):
            shutil.copyfile(d / name, out / name)
    text = (out / "serial.log").read_text(errors="replace")
    require(
        "FAIL" not in text
        and "PASS: guest submitted 115200 stereo frames" in text
        and "S5 request" in text,
        "bad guest result",
    )
    read(out / "tones.wav")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("kernel", type=Path)
    p.add_argument("out", type=Path)
    a = p.parse_args()
    run(a.kernel, a.out)
