#!/usr/bin/env python3
"""Compare a real QEMU AC97 capture with only the trusted reference Orbit.mp4.
The film's AAC, not the capture, is decoded at 44100 Hz. Fit just one stereo
lag on the first left-channel window; compare the complete overlap with it.
Requires numpy and ffmpeg, and optionally soundfile for a lossless FLAC copy.
Not a speaker, A/V sync or VirtualBox test. Does not run the guest.
"""

from pathlib import Path
import argparse, hashlib, subprocess, wave, sys
import numpy as np
from check_orbit import offset, read_film
from prism import check

RATE = 44100
FILM_HASH = "81083ca14479277ad3b4da405070ed4262142648fb49f205f235223f712d8dd9"


def listen(path):
    check(path.stat().st_size <= RATE * 4 * 75 + 256, "expected one short local clip")
    if path.suffix.lower() == ".flac":
        import soundfile as sf

        with sf.SoundFile(path) as f:
            check(
                (f.format, f.subtype, f.channels, f.samplerate) == ("FLAC", "PCM_16", 2, RATE),
                "expected a stereo 44.1 kHz S16 FLAC",
            )
            check(0 < len(f) <= 75 * RATE, "unexpected length")
            pcm = f.read(dtype="int16").astype("<i2", copy=False)
            check(len(pcm) == len(f), "truncated FLAC")
    else:
        with wave.open(str(path), "rb") as f:
            check(
                (f.getframerate(), f.getsampwidth(), f.getnchannels()) == (RATE, 2, 2),
                "expected 44.1 kHz stereo 16-bit PCM WAV",
            )
            check(0 < f.getnframes() <= 75 * RATE, "unexpected length")
            pcm = np.frombuffer(f.readframes(f.getnframes()), "<i2").reshape(-1, 2)
            check(len(pcm) == f.getnframes(), "short WAV")
    print("Captured frames:", len(pcm), "nonzero frames:", np.count_nonzero(pcm.any(axis=1)))
    print("Raw PCM SHA256:", hashlib.sha256(pcm.tobytes()).hexdigest())
    return pcm.astype(float)


def decode(img):
    media = read_film(img)
    check(hashlib.sha256(media).hexdigest() == FILM_HASH, "not the trusted reference film")
    print("Reference on guest disk:", FILM_HASH)
    print(subprocess.check_output(["ffmpeg", "-version"], text=True).splitlines()[0])
    cmd = "ffmpeg -nostdin -v error -protocol_whitelist pipe -f mov -i pipe:0 -map 0:a:0 -vn -t 16 -ar 44100 -c:a pcm_s16le -f s16le pipe:1".split()
    data = subprocess.run(cmd, input=media, stdout=subprocess.PIPE, check=True, timeout=30).stdout
    check(len(data) == 16 * 4 * RATE, "reference length")
    print("Reference decoded @44100 (FFmpeg version dependent):", hashlib.sha256(data).hexdigest())
    return np.frombuffer(data, "<i2").reshape(-1, 2).astype(float)


def score(a, b):
    energy = np.sum(a * a, axis=0) * np.sum(b * b, axis=0)
    check(min(energy) > 0, "silent channel")
    return np.sum(a * b, axis=0) / np.sqrt(energy)


def check_capture(a, b):
    check(len(a) > 15 * RATE, "short capture")
    lag = offset(a, b, RATE)
    ha = max(0, -lag)
    hb = max(0, lag)
    n = min(len(a) - ha, len(b) - hb)
    x = a[ha : ha + n]
    y = b[hb : hb + n]
    print("One fixed lag, reference index = capture index +", lag, "frames")
    print("Overlap", n, "frames, %.6f seconds" % (n / RATE))
    print("Capture out of overlap: prefix", ha, "suffix", len(a) - ha - n, "frames (not compared)")
    for i in range(n // RATE):
        s = slice(i * RATE, (i + 1) * RATE)
        print("  %2d s  L %.6f  R %.6f" % (i, *score(x[s], y[s])))
    q = score(x, y)
    print("Normalized dot product over full overlap L %.9f R %.9f" % tuple(q))
    check(n > 15 * RATE and min(q) > 0.99, "insufficient match")
    print("PASS >15 s of matching stereo content at QEMU. Not a speaker or synchronization test.")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("image", type=Path)
    p.add_argument("capture", type=Path)
    a = p.parse_args()
    try:
        check_capture(listen(a.capture), decode(a.image))
    except (ValueError, RuntimeError, OSError, subprocess.SubprocessError, wave.Error) as e:
        sys.exit("Stopped: " + str(e))
