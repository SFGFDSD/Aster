"""Five landscapes for Aster. All shapes, light, and textures are functions of
pixel coordinates and seeds. No image, model, network, or font input."""

import pathlib
import sys
import random
import numpy as np
from PIL import Image, ImageDraw

# Coordinates below are in 16:10 design units, not raster indices. Re-evaluate
# the light field, terrain, reflection samples and line work for each master.
DW, DH = 1280, 800
out = pathlib.Path(sys.argv[1]) / "media"
out.mkdir(exist_ok=True)


def canvas(scale):
    global K, W, H, x, y, u, v
    K, W, H = scale, DW * scale, DH * scale
    x = np.broadcast_to((np.arange(W, dtype="f") + 0.5) / K, (H, W))
    y = np.broadcast_to((np.arange(H, dtype="f")[:, None] + 0.5) / K, (H, W))
    u, v = x / DW, y / DH


def edge(z):
    return sat(0.5 + K * z)


pi = np.pi
sin = np.sin
cos = np.cos
exp = np.exp
rng = np.random.default_rng(960125)
r = random.Random(7325)


def c(s):
    return np.array(list(bytes.fromhex(s)), dtype="f")


def sat(a):
    return np.clip(a, 0, 1)


def mix(a, b, k):
    return a + (b - a) * sat(k)[..., None]


def col(t, stops):
    a = np.array([c(s) for _, s in stops])
    out = np.empty(t.shape + (3,), dtype="f")
    for row in range(0, t.shape[0], 160):
        block = slice(row, row + 160)
        for i, b in enumerate(a.T):
            out[block, :, i] = np.interp(t[block], [q for q, _ in stops], b)
    return out


def noise(i, j):
    return (
        np.asarray(
            Image.fromarray(rng.random((j, i), dtype="f")).resize((W, H), Image.Resampling.BICUBIC)
        )
        - 0.5
    )


def dist(a, b):
    return np.hypot(x - a, y - b)


def img(a):
    return Image.fromarray(np.uint8(np.clip(a + 0.5, 0, 255)))


def save(a, name, d=0.2):
    if not isinstance(a, Image.Image):
        a = img(a + (rng.random((H, W, 1), dtype="f") - 0.5) * d)
    a.save(out / (name + ".png"), compress_level=6)
    if name == "Inlet":
        # A ready-to-paint 1:1 rendition for the default VM. The larger levels
        # are retained for resize, not made from this small image at runtime.
        for factor in [1, 2]:
            size = (DW * factor, DH * factor)
            small = a.resize(size, Image.Resampling.LANCZOS)
            small.save(out / f"Inlet-{factor}x.png", compress_level=6)
    print(name, a.size, flush=True)


def stars(a, n, cap):
    for _ in range(n):
        cx, cy = r.randrange(4, DW - 4), r.randrange(4, cap)
        s = 0.18 + r.random() ** 7 * 0.64
        sl = np.s_[(cy - 4) * K:(cy + 4) * K, (cx - 4) * K:(cx + 4) * K]
        dx, dy = x[sl] - cx, y[sl] - cy
        b = exp(-(dx * dx + dy * dy) / (2 * s * s)) * (r.random() * 0.7 + 0.3)
        if s > 0.74:
            b += 0.2 * exp(-abs(dx * dy)) * exp(-np.hypot(dx, dy) / 3)
        a[sl] += c("feffff") * b[..., None]


def profile(points, amp=0):
    xx = x[0]
    p = np.interp(xx, np.linspace(0, DW, len(points)), points)
    for n in [17, 35, 79, 140, 312, 620, 1200]:
        p += amp * (17 / n) ** 0.76 * np.interp(xx, np.linspace(0, DW, n), rng.normal(size=n))
    return p.astype("f")


def inlet():
    a = col(v, [(0, "070f27"), (0.22, "0a2848"), (0.49, "296d80"), (0.6, "90dbc2"), (1, "0b1d33")])
    a += exp(-(dist(832, 431)[..., None] ** 2) / (290**2)) * c("35674a")
    # A curtain built from refracted rays. Thin intensity striations are
    # sampled along t, not across the whole image.
    for j in range(3):
        t = u + (0.22 - j * 0.12) * (v - 0.35) + 0.037 * sin(v * 8 + u * 6)
        crest = (
            310
            + 56 * j
            + (135 - 32 * j) * sin(t * 6.8 + 1.05 + j * 0.55)
            + 40 * sin(12 * t + 2 * j)
            + 9 * cos(29 * t)
        )
        z = crest - y
        f = (
            0.78
            + 0.1 * cos(t * 44)
            + 0.06 * sin(92 * t)
            + 0.035 * cos(190 * t)
            + 0.013 * sin(1000 * t)
        )
        f *= 0.72 + 0.35 * cos(11 * t + 0.65 * j)
        glow = (
            sat(0.47 + z / (28 + j * 12)) ** 1.4 * exp(-np.maximum(z, 0) / (81 + j * 13))
            + 0.13 * exp(-((z / 45) ** 2))
        ) * f
        tint = col(z, [(0, "48ffc4"), (48, "1debce"), (134, "1c9de3"), (242, "995aff")])
        a += tint * glow[..., None] * [0.9, 0.54, 0.33][j]
    del t, z, glow, f, tint, crest
    stars(a, 1250, 360)
    R = dist(979, 219)
    a += c("628ca6") * exp(-((R / 53) ** 2))[..., None] * 0.5
    a = mix(a, c("f4ffef"), edge(25 - R) * edge(dist(987, 211) - 24.5))
    del R
    hor = DH * 465 // 800
    for j, (pts, low, hi) in enumerate(
        [
            (
                [344, 410, 392, 368, 396, 321, 365, 402, 420, 362, 397, 381, 395, 316, 341],
                "306180",
                "8ad6bf",
            ),
            (
                [321, 284, 357, 377, 316, 348, 392, 427, 390, 413, 437, 412, 376, 404, 325, 294, 253],
                "153951",
                "5897a4",
            ),
            (
                [292, 309, 340, 407, 375, 388, 392, 429, 437, 426, 453, 418, 379, 316, 338, 297],
                "0e233a",
                "24536a",
            ),
            (
                [327, 373, 393, 413, 435, 458, 455, 490, 509, 464, 455, 450, 421, 374, 312],
                "081524",
                "12293b",
            ),
        ]
    ):
        p = profile(pts, 10 - 1.5 * j)
        fine = np.interp(x[0], np.linspace(0, DW, W // 2), rng.normal(size=W // 2))
        p += fine.astype("f") * (0.19 - 0.023 * j)
        z = y - p
        sh = col(z, [(0, low), (130, hi)])
        # Facets cast downhill, broken up by snow tongues.
        at = np.minimum(W - 2, np.maximum(8 * K, ((x + z * 0.44 + 4 * noise(110, 83)) * K).astype("i")))
        slope = sat((p[at] - p[at - 8 * K]) * 0.12 + 0.05) * exp(-((np.maximum(0, z) / 56) ** 2))
        sh += slope[..., None] * c("5c8992") * (1 - j / 3.0)
        a = mix(a, sh, edge(z))
        del at, z, sh, slope
    band = np.s_[hor * K:]
    h = sat((y[band] - hor) / (DH - hor))
    ripple = noise(53, 488)[band] + noise(14, 250)[band] * 0.64 + noise(170, 950)[band] * 0.15
    b = a[
        np.int32(np.clip((2 * hor - y[band] + (4 + 32 * h) * ripple) * K, 0, hor * K - 1)),
        np.int32(np.clip((x[band] + (6 + 17 * h) * ripple) * K, 0, W - 1)),
    ]
    surface = mix(
        b, col(h, [(0, "53a7a4"), (0.09, "1b566e"), (0.55, "071730"), (1, "030b19")]), 0.15 + 0.7 * h
    )
    surface += c("0a1b26") * (ripple * (1 - 0.7 * h))[..., None]
    a[band] = surface
    del b, surface, ripple, h
    for j, (pts, shade) in enumerate(
        [
            ([412, 451, 472, 487, 512, 532, 566, 566, 581, 543, 491, 465, 455], "091925"),
            ([493, 523, 552, 577, 624, 705, 736, 711, 692, 620, 561, 551, 494], "04101d"),
        ]
    ):
        p = profile(pts, 3)
        base = 505 + j * 118
        a = mix(
            a, c(shade), edge(y - p) * edge(base + np.abs(u - 0.53) * j * 60 - y + noise(38, 23) * 7)
        )
    im = img(a)
    del a
    d = ImageDraw.Draw(im, "RGBA")

    def line(coords, color, weight=0.45):
        d.line(tuple(round(t * K) for t in coords), fill=color, width=max(1, round(weight * K)))

    def facet(coords, color):
        d.polygon([(round(i * K), round(j * K)) for i, j in coords], fill=color)

    for _ in range(880):
        k = r.random()
        cy = hor + 295 * k
        cx = r.randrange(DW)
        half_wave = r.randrange(2, 30) * (k + 0.25)
        if im.getpixel((cx * K, int(cy * K)))[1] > 26:
            line((cx - half_wave, cy, cx + half_wave, cy), (137, 244, 227, r.randint(6, 45)))

    def tree(X, Y, S):
        ink = "#030d19"
        line((X, Y, X, Y - S), ink, max(0.45, S / 67))
        for n in range(max(2, int(S * 0.65))):
            k = r.uniform(0.08, 1.0)
            z = Y - S + k * S
            w = S * k * r.uniform(0.06, 0.17)
            facet([(X, z - S * 0.13), (X - w, z + S * 0.035), (X, z - S * 0.024),
                   (X + w * r.uniform(0.7, 1.2), z + S * 0.047)], ink)

    for side in [0, 1]:
        p = profile(
            [532, 558, 619, 650, 699, 791, 835, 920]
            if side == 0
            else [507, 542, 579, 612, 644, 757, 836, 947], 5,
        )
        for i in range(940 * K):
            j = W - 1 - i if side else i
            d.line((j, int(K * p[i]), j, H), fill="#030d19")
            if i < 716 * K and r.random() < 0.58 / K:
                tree(j / K, p[i] + 2, r.uniform(5, 140) * (1 - i / (752 * K)) ** 2.1)
    # Two sails, mast, deck lights and broken specular reflections.
    X, Y = 816, 521
    for i in range(26):
        y1 = Y + 6 + i * 1.18
        x1 = X + r.uniform(-4, 4)
        line((x1 - 12 + r.random() * 8, y1, x1 + r.random() * 6, y1),
             (255, 226, 135, 153 - 5 * i), 0.5)
    facet([(X - 20, Y), (X + 20, Y), (X + 11, Y + 5), (X - 12, Y + 5)], "#07182b")
    line((X - 17, Y + 1, X + 16, Y + 1), "#a97451", 0.68)
    line((X, Y, X, Y - 49), "#051426", 1.2)
    line((X, Y - 49, X - 6, Y - 47, X, Y - 46), "#ffb757", 0.78)
    facet([(X - 1, Y - 45), (X - 2, Y - 2), (X - 17, Y - 2)], "#fff5c2")
    facet([(X - 1, Y - 43), (X - 2, Y - 2), (X - 6, Y - 2)], "#ffcf75")
    facet([(X + 2, Y - 31), (X + 2, Y - 2), (X + 17, Y - 2)], "#ffae5b")
    line((X + 2, Y - 29, X + 15.6, Y - 2), "#ffdf94", 0.75)
    line((X - 25, Y + 5.5, X + 25, Y + 5.5), (234, 255, 252, 166))
    save(im, "Inlet")


def dunes():
    a = col(v, [(0, "462449"), (0.2, "ae4960"), (0.4, "ff9466"), (0.62, "ffdfa4"), (1, "ffc57a")])
    R = dist(838, 296)
    a += c("80451a") * exp(-((R / 217) ** 2))[..., None]
    a = mix(a, c("fff0b5"), edge(90 - R))
    a += noise(10, 180)[..., None] * c("0b0803")
    for j in range(10):
        ridge = (
            410
            + j * 37
            + (16 + 10 * j) * cos(u * (6.35 - j * 0.21) + j * 2.37)
            + 17 * sin(u * 12 - j * 0.96)
        )
        if j < 3:
            ridge += profile([0, 0], 3)[None, :]
        z = y - ridge
        f = sat(np.maximum(z, 0) / 127)
        twist = u + (z / 1080) ** 2
        left = col(f, [(0, "ffc47a"), (0.38, "df6036"), (0.86, "781c3d"), (1, "3e183d")])
        right = col(f, [(0, "a53433"), (0.45, "711c40"), (1, "351331")])
        sh = mix(left, right, sat(0.5 + 8 * sin(twist * (5.2 + j * 0.1) + j * 2.1 + z * 0.012)))
        sh = mix(sh, c("200e2c"), np.full_like(x, (j / 10.0) ** 2.7))
        sh = mix(sh, c("ffc081"), np.full_like(x, max(0, (5 - j) / 6)))
        sh += exp(-np.abs(z) * 0.45)[..., None] * c("442116") * (1 - j / 11)
        a = mix(a, sh, edge(z))
    save(a, "Sirocco", 0.65)


def sail(bright):
    a = col(
        u * 0.4 + v * 0.75,
        [(0, "edf6ff"), (0.46, "e3f6ef"), (1, "78bfcd")]
        if bright
        else [(0, "050d20"), (0.58, "0e1e48"), (1, "0b0a26")],
    )
    for i in range(12):
        t = i / 11
        ox = -0.07 + 0.89 * t
        oy = 0.48 - 0.19 * t
        he = (
            oy
            + 0.28 * sin((u - ox) * 4.6 - 0.92)
            + 0.16 * sin(u * 5 + t * 3)
            + 0.115 * cos(5 * u + 2 * t)
            + 0.18 * t
        )
        he += 0.22 * (1 - u)
        z = (v - he) * DH
        if bright:
            f = col(
                z,
                [
                    (0, "fffbdc"),
                    (3, "fffdf4"),
                    (12, "fff0d4"),
                    (42, "dcf5f7"),
                    (90, "afd9f5"),
                    (145, "8ca9d7"),
                    (210, "796eb6"),
                    (360, "b6f6ee"),
                ],
            )
            f = mix(f, c("6082bc"), sat(0.5 + 0.48 * sin(9 * u + 0.37 * i)) * 0.43)
        else:
            f = col(
                z,
                [
                    (0, "aceaff"),
                    (2, "54cffa"),
                    (9, "2f8cfc"),
                    (36, "2a52da"),
                    (113, "171873"),
                    (219, "0e123d"),
                    (381, "070e29"),
                ],
            )
            f = mix(f, c("080a20"), sat(0.47 + 0.5 * sin(8 * u + 0.55 * i)) * 0.9)
            f += (
                c("ca4696")
                * exp(-(((z - 12) / 70) ** 2))[..., None]
                * exp(-(((u - 0.43 + 0.08 * sin(t * 7)) / 0.16) ** 2))[..., None]
            )
        a = mix(a, c("29405a" if bright else "040917"), 0.17 * exp(-np.abs(z) / 30))
        a = mix(a, f, edge(z) * (0.79 if bright else 0.88))
    save(a, "Pearl" if bright else "Cobalt", 0.4)


def mist():
    a = col(v, [(0, "5f8897"), (0.37, "fff0d6"), (0.58, "fae3ba"), (1, "4b8080")])
    R = dist(766, 247)
    a += c("674123") * exp(-((R / 261) ** 2))[..., None]
    a = mix(a, c("fffbe2"), edge(48 - R))
    cloud = noise(15, 82)
    for i in range(8):
        ridge_y = profile(
            [330 + 42 * i + 40 * sin(j * 0.74 + i * 3.5) - 110 * (j / 8 - 1) ** 2 for j in range(17)],
            13,
        )
        z = y - ridge_y - 14 * sin(x / 125 + i * 0.2) - 12 * cloud
        shade = mix(c("235d6b"), c("001f30"), np.full_like(x, i / 7))
        f = mix(shade, c("dbebd9"), sat(0.01 * z + 0.59 - 0.092 * i + 0.07 * cloud))
        a = mix(a, f, edge(z))
    im = img(a)
    d = ImageDraw.Draw(im, "RGBA")
    for i in range(12):
        X, Y = r.randrange(708, 976), r.randrange(190, 310)
        s = r.randrange(3, 12)
        d.line(
            tuple(round(z * K) for z in
                  (X - s, Y - 2, X - 3, Y - 1, X, Y + 1, X + s * 0.55, Y - 3, X + s, Y - 4)),
            fill=(32, 60, 70, 184),
            width=K,
        )
    save(im, "Moss")


if __name__ == "__main__":
    canvas(3)
    inlet()
    canvas(2)
    dunes()
    sail(False)
    sail(True)
    mist()
