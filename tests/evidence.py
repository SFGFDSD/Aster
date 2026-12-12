#!/usr/bin/env python3
"""Read-only audit of Aster 0.8 evidence. Does not run a VM or use the network.

Requires Python 3.11+, NumPy and Pillow. Supply --vdi with the pristine disk to
also decode the local movie and the separate QEMU FLAC recording with FFmpeg.
These checks compare stored artifacts, not playback speed or user experience.
"""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import wave

import numpy as np
from PIL import Image, ImageChops, ImageStat

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from prism import check
from check_orbit import capture, compare, read_film, reference

ORBIT = (400, 271, 880, 541)
BILI = (318, 424, 635, 545)


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def rows(path, delimiter=','):
    with path.open('r', encoding='utf-8', newline='') as stream:
        yield from csv.DictReader(stream, delimiter=delimiter)


def manifests(root):
    seen = set()
    for line in (root/'Checksums.txt').read_text(encoding='utf-8').splitlines():
        code, name = line.split('  ', 1)
        path = (root/name).resolve(strict=True)
        check(path.is_relative_to(root) and name not in seen, 'invalid file list')
        check(code == digest(path), 'file mismatch: '+name)
        seen.add(name)
    images = {s for s in seen if s.endswith('.png')}
    count = len(images)
    for row in rows(root/'Pixels.tsv', '\t'):
        name = row['path']
        check(name in images, 'unexpected screenshot')
        images.remove(name)
        with Image.open(root/name) as im:
            check(im.size == (int(row['width']), int(row['height'])), 'dimensions: '+name)
            rgb = im.convert('RGB').tobytes()
        check(hashlib.sha256(rgb).hexdigest() == row['SHA256_RGB_pixels'], 'pixels: '+name)
    check(not images and count > 0, 'missing pixel records')
    print(f'Archive: checked {len(seen)} file hashes, {count} RGB screenshots.')


def rectangles(folder, box, log):
    samples = {}
    for line in (folder/log).read_text(encoding='utf-8', errors='replace').splitlines():
        match = re.match(r'^\[media (\d+) ms\] (\[.*\])', line)
        if match:
            samples[match[1]] = json.loads(match[2])
    previous, hashes = None, {}
    for row in rows(folder/'rectangles.csv'):
        name = row.get('filename') or row['name']
        check(re.fullmatch(r'[a-z0-9-]+\.png', name) and name not in hashes, 'bad sample name')
        with Image.open(folder/name) as im:
            crop = im.convert('RGB').crop(box)
        hashes[name] = hashlib.sha256(crop.tobytes()).hexdigest()
        want = row.get('RGB_crop_SHA256') or row['SHA256_video_rectangle_RGB']
        check(hashes[name] == want, 'crop: '+name)
        gray = crop.convert('L')
        if previous is not None:
            mad = ImageStat.Stat(ImageChops.difference(gray, previous)).mean[0]
            digits = 3 if box == ORBIT else 2
            check(round(mad, digits) == float(row['MAD_luma_to_prev']), 'MAD: '+name)
        previous = gray
        media = samples[row['previous_sample_guest_ms']][0]
        time = row.get('previous_media_time_s') or row['previous_media_position']
        check(abs(media['time']-float(time)) < 1e-6, 'media sample: '+name)
        if box == ORBIT:
            check(media['frames'] == int(row['reported_frames']) and
                  media['dropped'] == int(row['reported_dropped']) and
                  media['paused'] == bool(int(row['paused'])), 'video counters: '+name)
    print(f'{folder.name}: {len(hashes)} crop hashes, luminance differences and COM1 samples agree.')
    return hashes


def online(folder):
    hashes = rectangles(folder, BILI, 'web.log')
    still = {hashes[f'b{i}.png'] for i in range(32, 37)}
    check(len(still) == 1 and hashes['b31.png'] not in still and hashes['b42.png'] not in still,
          'unexpected freeze pattern')
    total = active = distinct = silent = run = longest = 0
    for i, row in enumerate(rows(folder/'activity.csv')):
        n, nz, diff = (int(row[k]) for k in ('frames', 'nonzero_frames', 'L_neq_R'))
        check(int(row['second']) == i and 0 <= diff <= nz <= n <= 44100, 'activity bin')
        total += n
        active += nz
        distinct += diff
        silent += nz == 0
        run = run+1 if nz == 0 else 0
        longest = max(longest, run)
    check((total, active, distinct, silent, longest) == (6767619, 2889597, 2881874, 52, 38),
          'Bilibili activity totals')
    print('Bilibili / QEMU: B32-B36 identical crop despite advancing media time.')
    print(f'CSV only, no online audio distributed: {active}/44100 = {active/44100:.3f} s active, '
          f'{silent} silent bins, longest run {longest}. Not continuous viewing.')


def pcm(path):
    with wave.open(str(path), 'rb') as f:
        check((f.getframerate(), f.getsampwidth(), f.getnchannels()) == (48000, 2, 2), 'PCM format')
        return f.readframes(f.getnframes())


def alsa(folder):
    # Independent test VM. Recreate the mathematical signal, including both
    # truncations towards zero (pcm_guest.c and the kernel's 75% volume).
    freq = np.array([[440, 660], [880, 550]])
    phase = np.arange(57600)[:, None] * freq[:, None, :] % 48000
    triangle = np.minimum(phase, 48000-phase) - 12000
    expected = np.trunc(np.trunc(triangle/3)*75/100).astype('<i2')
    raw = (folder/'alsa.raw').read_bytes()
    check(expected.tobytes() == raw == pcm(folder/'ALSA.wav'), 'ALSA sample mismatch')
    received = np.frombuffer(raw, '<i2').reshape(2, 57600, 2)
    peaks = np.abs(np.fft.rfft(received, axis=1)).argmax(axis=1) * 48000 / 57600
    check(np.array_equal(peaks, freq), 'ALSA frequency mismatch')
    for kind in ('ac97DMAReadSD1', 'ac97StreamReadSD1', 'DrvAudioPlay'):
        buf = capture(folder/'raw'/(kind+'-0.wav.bin'))
        check(buf.astype('<i2').tobytes() == raw, 'ALSA and '+kind+' differ')
    print('ALSA test only: L/R 440/660 -> 880/550 Hz; 115200 stereo frames, '
          'zero differing samples vs calculated waveform and three VirtualBox captures.')


def decode(data, fmt, args):
    cmd = ['ffmpeg', '-nostdin', '-v', 'error', '-threads', '1', '-protocol_whitelist', 'pipe',
           '-f', fmt, '-i', 'pipe:0', *args, 'pipe:1']
    return subprocess.run(cmd, input=data, stdout=subprocess.PIPE, check=True, timeout=45).stdout


def video(release, movie):
    raw = decode(movie, 'mov', ['-map', '0:v:0', '-an', '-pix_fmt', 'gray', '-f', 'rawvideo'])
    frames = np.frombuffer(raw, np.uint8).reshape(288, 270, 480)
    # The observed numbers below are checked AFTER finding the best match over
    # all 288 frames. Do not infer continuity or time alignment between shots.
    shots = ['vbox/film-ready'] + [f'vbox/film-{i:02}' for i in range(1, 8)]
    shots += ['film3'] + [f'play{i}' for i in range(1, 6)] + ['offline/orbit', 'offline/ended']
    observed = [0, 1, 74, 117, 117, 150, 150, 221, 0, 67, 120, 162, 207, 235, 33, 287]
    print('Screenshot           best frame   sec+frame   gray MAD   runner-up MAD')
    for name, want in zip(shots, observed, strict=True):
        with Image.open(release/(name+'.png')) as image:
            crop = np.array(image.convert('L').crop(ORBIT), dtype=np.int16)
        scores = np.concatenate([np.abs(chunk-crop).mean(axis=(1, 2))
                                 for chunk in np.split(frames, 18)])
        i, j = np.argsort(scores)[:2]
        print(f'{name:<21}{i:>5}         {i//18:02}+{i%18:02}     {scores[i]:.4f}        {scores[j]:.4f}')
        check(i == want and scores[i] < 6 and scores[j] > scores[i], 'source frame: '+name)


def review(release, vdi):
    folder = release/'vbox'
    hashes = rectangles(folder, ORBIT, 'COM1.log')
    check(hashes['film-03.png'] == hashes['film-04.png'] and
          hashes['film-05.png'] == hashes['film-06.png'], 'expected repeated images')
    dma = folder/'raw/ac97DMAReadSD1-0.wav.bin'
    check(digest(dma) == digest(folder/'raw/ac97StreamReadSD1-0.wav.bin'), 'device dumps differ')
    audio = capture(dma)
    check(len(audio) == 766976 and audio.astype('<i2').tobytes() == pcm(folder/'Orbit-AC97.wav'),
          'repackaged PCM mismatch')
    print('Orbit / VirtualBox: DMA = device stream = WAV payload, 766976 stereo frames.')
    alsa(release/'alsa-test')
    online(release/'bili')
    if vdi is not None:
        expected = (ROOT/'docs/IMAGE.sha256').read_text(encoding='ascii').split()[0]
        check(digest(vdi) == expected, 'need the pristine Aster 0.8 VDI, before first boot')
        compare(audio, reference(vdi))
        video(release, read_film(vdi))
        qemu = decode((release/'Orbit-AC97.flac').read_bytes(), 'flac',
                      ['-map', '0:a:0', '-c:a', 'pcm_s16le', '-f', 's16le'])
        expected = (release/'Orbit-pcm.txt').read_text(encoding='utf-8').splitlines()[1].split()[0]
        check(len(qemu) == 4079593*4 and hashlib.sha256(qemu).hexdigest() == expected, 'QEMU FLAC')
        print('QEMU Orbit recording: decoded FLAC matches the original PCM digest.')
    print('PASS: archived measurements agree. Not a real-time, sync or physical speaker test.')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('evidence', type=Path, help='extracted Evidence directory')
    p.add_argument('--vdi', type=Path, help='pristine Aster.vdi; enables FFmpeg tests')
    args = p.parse_args()
    try:
        manifests(args.evidence.resolve(strict=True))
        review(args.evidence/'release', args.vdi)
    except (ValueError, KeyError, IndexError, OSError, subprocess.SubprocessError, wave.Error) as err:
        sys.exit('Verification failed: '+str(err))
