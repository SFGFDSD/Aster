#!/usr/bin/env python3
"""Compare the VirtualBox AC97 DMA recording with the test film *from the disk*.

Requires Python 3.11+, NumPy and FFmpeg. Never boots
or mounts a disk. A single offset is used for the whole take, with no resampling,
time stretching, crossfading, trimming of silent passages or local realignment.
This tests the content of the device capture, not timing, display or speakers.
"""

from pathlib import Path
import argparse
import hashlib
import struct
import subprocess
import wave
import numpy as np
from prism import INDEX, Disk, check, records

RATE = 48000
ORBIT = b"/system/media/Orbit.mp4"


def read_film(image):
    """Read the local MP4 bytes from the fixed system volume, not a host copy."""
    with image.open("rb") as f:
        d = Disk(f)
        tag, count, base = struct.unpack_from("<8sII", d.at(INDEX))
        check(tag in (b"ASTERFS2", b"ASTERFS3") and 0 < count <= 6016, "bad index")
        matches = [row for row in records(d.at(INDEX + 1, count)) if row[0] == ORBIT]
        check(len(matches) == 1, "expected Orbit.mp4 in the system tree")
        _, pos, size, *_ = matches[0]
        n = (size + 511) // 512
        check(0 < size <= 4 << 20 and pos + n <= base, "unexpected movie extent")
        film = d.at(pos, n)[:size]
    return film


def reference(image):
    film = read_film(image)
    print("On-disk Orbit.mp4 SHA256:", hashlib.sha256(film).hexdigest())
    # Decode the known local file, not a network stream. No file/URL protocols.
    command = [
        "ffmpeg",
        "-nostdin",
        "-v",
        "error",
        "-protocol_whitelist",
        "pipe",
        "-f",
        "mov",
        "-i",
        "pipe:0",
        "-map",
        "0:a:0",
        "-vn",
        "-t",
        "16",
        "-c:a",
        "pcm_s16le",
        "-f",
        "s16le",
        "pipe:1",
    ]
    raw = subprocess.run(command, input=film, stdout=subprocess.PIPE, check=True, timeout=30).stdout
    check(len(raw) == 16 * RATE * 4, "expected 16 seconds of 48 kHz stereo audio")
    return np.frombuffer(raw, "<i2").reshape(-1, 2).astype(float)


def capture(file, output=None):
    check(file.stat().st_size <= RATE * 4 * 18 + 1024, "need a single short recording")
    with file.open("rb") as f:
        head = f.read(68)
        if (
            len(head) == 68
            and head[:4] == b"RIFF"
            and head[8:16] == b"WAVEfmt "
            and head[60:64] == b"data"
            and struct.unpack_from("<I", head, 16)[0] == 40
        ):
            # VirtualBox 7.2.22: 68-byte WAVE_FORMAT_EXTENSIBLE, stereo PCM.
            fmt = struct.unpack_from("<HHIIHHHHI", head, 20)
            check(
                fmt == (0xFFFE, 2, RATE, 4 * RATE, 4, 16, 24, 16, 3)
                and head[44:60] == bytes.fromhex("0100000000001000800000aa00389b71"),
                "bad format",
            )
            raw = f.read()
            sizes = (struct.unpack_from("<I", head, 4)[0], struct.unpack_from("<I", head, 64)[0])
            if sizes == (0, 0):
                # The Linux debug backend used for this test appended the two
                # closing size words instead of writing them into the header.
                check(len(raw) >= 8, "no size trailer")
                sizes = struct.unpack_from("<II", raw, len(raw) - 8)
                raw = raw[:-8]
                print("Read closing RIFF/data lengths from validated trailer:", sizes)
            check(sizes == (60 + len(raw), len(raw)), "lengths inconsistent with actual data")
        else:
            f.seek(0)
            with wave.open(f, "rb") as wav:
                check(
                    (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) == (RATE, 2, 2),
                    "need a 48 kHz stereo S16LE device dump, not the QEMU 44.1 kHz WAV",
                )
                frames = wav.getnframes()
                raw = wav.readframes(frames)
                check(len(raw) == frames * 4, "truncated recording")
    check(len(raw) % 4 == 0 and RATE * 2 <= len(raw) // 4 <= RATE * 18, "need a single short take")
    print("Captured raw PCM SHA256:", hashlib.sha256(raw).hexdigest())
    if output is not None:
        # Ordinary PCM WAVE container; no filtering, padding or format conversion.
        with output.open("xb") as dest, wave.open(dest, "wb") as wav:
            wav.setparams((2, 2, RATE, 0, "NONE", "not compressed"))
            wav.writeframes(raw)
        print("Wrote an unchanged PCM copy to", output.name)
    return np.frombuffer(raw, "<i2").reshape(-1, 2).astype(float)


def offset(a, b, rate=RATE):
    # Find an offset once, using the left channel for one second starting at
    # capture frame 16384. Search +/-8192 frames in the reference via FFT.
    start, delta = 16384, 8192
    x = a[start : start + rate, 0]
    y = b[start - delta : start + rate + delta, 0]
    n = 1 << (len(x) + len(y) - 1).bit_length()
    xy = np.fft.irfft(np.conj(np.fft.rfft(x, n)) * np.fft.rfft(y, n), n)[: 2 * delta + 1]
    energy = np.r_[0.0, np.cumsum(y * y)]
    norm = np.sqrt(np.sum(x * x) * (energy[rate:] - energy[:-rate]))
    check(norm.min() > 0, "silence in alignment interval")
    return int(np.argmax(xy / norm)) - delta


def compare(a, b):
    lag = offset(a, b)
    x, y = a[max(0, -lag) :], b[max(0, lag) :]
    n = min(len(x), len(y))
    x, y = x[:n], y[:n]
    print("Input frames: capture", len(a), "reference", len(b))
    print("Reference index = capture index +", lag, "frames")
    print("Overlapping stereo frames:", n, "seconds:", f"{n / RATE:.6f}")
    dot = np.sum(x * y, axis=0)
    xx, yy = np.sum(x * x, axis=0), np.sum(y * y, axis=0)
    check(min(*xx, *yy) > 0, "silent channel")
    correlation, gain = dot / np.sqrt(xx * yy), dot / yy
    for i, side in enumerate(("L", "R")):
        print(f"{side}: normalized dot product {correlation[i]:.9f}; fitted gain {gain[i]:.6f}")
    print("Only the captured sample sequence is compared. No real-time or host audio claim.")
    check(n > 15 * RATE and min(correlation) > 0.99, "capture is too short or not a close match")
    print("PASS: more than 15 seconds of matching stereo PCM at the virtual device.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path, help="trusted, closed Aster VDI or raw image")
    p.add_argument("wav", type=Path, help="closed VirtualBox device dump or 48 kHz PCM WAV")
    p.add_argument("--save-wav", type=Path, help="also write the captured PCM to a new WAV file")
    args = p.parse_args()
    compare(capture(args.wav, args.save_wav), reference(args.image))
