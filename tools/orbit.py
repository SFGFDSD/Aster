"""Generate the included open test film and its stereo score from scratch."""

from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from math import pi, cos, sin
import sys, subprocess, numpy as np, wave

work = Path(sys.argv[1])
media = work / "media"
media.mkdir(exist_ok=True)
seconds = 16
fps = 18
width, height = 480, 270
rate = 48000
t = np.arange(rate * seconds) / rate
ch = np.zeros((len(t), 2))
for i, note in enumerate(
    [
        62,
        69,
        73,
        76,
        66,
        69,
        74,
        81,
        59,
        66,
        71,
        74,
        62,
        69,
        73,
        78,
        55,
        62,
        66,
        69,
        59,
        66,
        71,
        74,
        57,
        64,
        69,
        73,
        61,
        69,
        76,
        81,
    ]
):
    start = int(i * rate * 0.5)
    length = min(rate * 3, len(t) - start)
    a = t[:length]
    freq = 440 * 2 ** ((note - 69) / 12)
    env = (1 - np.exp(-45 * a)) * np.exp(-1.8 * a)
    for j in range(2):
        phase = 2 * pi * a * freq * (1 + 0.001 * j)
        sig = env * (np.sin(phase) + 0.15 * np.sin(phase * 2.001) + 0.08 * np.sin(phase * 3.002))
        if i % 4 == 0:
            sig += np.sin(phase * 0.25) * np.sin(np.pi * a / 3) ** 2 * 0.45
        ch[start : start + length, j] += sig * (0.22 + 0.04 * sin(i + j * pi))
ch[-rate:] *= np.linspace(1, 0, rate)[:, None]
with wave.open(str(work / "score.wav"), "wb") as f:
    f.setnchannels(2)
    f.setsampwidth(2)
    f.setframerate(rate)
    f.writeframes(np.int16(np.clip(ch * 32767, -32767, 32767)).tobytes())
p = subprocess.Popen(
    [
        "ffmpeg",
        "-v",
        "error",
        "-y",
        "-f",
        "rawvideo",
        "-pix_fmt",
        "rgb24",
        "-r",
        str(fps),
        "-s",
        f"{width}x{height}",
        "-i",
        "-",
        "-i",
        str(work / "score.wav"),
        "-c:v",
        "libx264",
        "-profile:v",
        "baseline",
        "-crf",
        "21",
        "-g",
        "36",
        "-preset",
        "fast",
        "-pix_fmt",
        "yuv420p",
        "-c:a",
        "aac",
        "-b:a",
        "112k",
        "-movflags",
        "+faststart",
        str(media / "Orbit.mp4"),
    ],
    stdin=subprocess.PIPE,
)
rng = np.random.default_rng(12)
y, x = np.mgrid[:height, :width]
sky = np.zeros((height, width, 3))
for i, c in enumerate([[15, 62, 228], [17, 46, 123], [47, 111, 151]]):
    sky[:, :, i] = np.interp(y, [0, height * 0.59, height], c)
for i in range(180):
    sky[rng.integers(height), rng.integers(width)] += rng.uniform(40, 150)
font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 19)
label = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 10)
for j in range(seconds * fps):
    z = j / (seconds * fps) * 2 * pi
    im = Image.fromarray(np.uint8(np.clip(sky, 0, 255)))
    d = ImageDraw.Draw(im, "RGBA")
    cx, cy = 264, 134

    def ball(x, y, r, c):
        d.ellipse((x - r, y - r, x + r, y + r), fill=c)

    for r in range(110, 20, -2):
        ball(cx, cy, r, (255, 153, 101, 4))
    for k in range(4):
        radius = 68 + 38 * k
        theta = -0.28 + sin(z) * 0.1

        def pos(a):
            return cx + radius * (cos(a) * cos(theta) - sin(a) * 0.46 * sin(theta)), cy + radius * (
                cos(a) * sin(theta) + sin(a) * 0.46 * cos(theta)
            )

        d.line([pos(a) for a in np.linspace(0, 2 * pi, 140)], fill=(237, 238, 255, 110), width=1)
        a = z * (4 - k) + k * 1.9
        for i in range(60):
            ball(*pos(a - i * 0.012), 2, (255, 224, 192, 105 - i))
        col = [(255, 190, 168), (169, 232, 241), (255, 246, 212), (177, 189, 255)][k]
        u, v = pos(a)
        ball(u, v, 5 + k * 2, col)
        ball(u + 2, v + 2, 4 + k * 2, (*col[:2], 255, 95))
    r = 27 + sin(z * 4) * 1.8
    ball(cx, cy, r, (255, 209, 158))
    ball(cx + 3, cy - 3, r * 0.87, (255, 237, 200))
    d.text((23, 17), "O R B I T", font=font, fill="white")
    d.text((24, 41), "ASTER   /   01", font=label, fill="#bdccef")
    d.text((24, 236), f"00:{j // fps:02d}   +   {j % fps:02d}", font=label, fill="white")
    d.line((24, 254, 24 + 430 * j / (seconds * fps), 254), fill="#fff5de", width=1)
    p.stdin.write(im.tobytes())
if p.stdin:
    p.stdin.close()
assert p.wait() == 0
