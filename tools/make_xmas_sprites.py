"""Renders the Christmas (Limited) light sprites into data/xmas/.

Bulbs: C9-style glass on a green socket, one sprite per colour, direction and lit/unlit state. The
anchor (the socket's end, where the wire attaches) sits ANCHOR units from the sprite centre, opposite the
direction the bulb points. Wire: a twisted two-strand cord drooping between two sockets.
Run: python tools/make_xmas_sprites.py
"""
import os

import numpy as np
from PIL import Image

SS = 4                      # supersampling
SIZE = 96                   # bulb sprite, units = output pixels
ANCHOR = 34                 # centre -> socket end
OUT = os.path.join(os.path.dirname(__file__), "..", "data", "xmas")

COLOURS = {
    "red": (1.00, 0.12, 0.10),
    "green": (0.10, 0.85, 0.30),
    "blue": (0.20, 0.42, 1.00),
    "orange": (1.00, 0.50, 0.08),
    "gold": (1.00, 0.80, 0.22),
}


def grid(w, h):
    ys, xs = np.mgrid[0:h * SS, 0:w * SS].astype(np.float32)
    return (xs + 0.5) / SS, (ys + 0.5) / SS


def over(dst, rgb, a):
    """Premultiplied 'over': dst is HxWx4 premultiplied, rgb HxWx3 straight, a HxW."""
    a = np.clip(a, 0, 1)[..., None]
    dst[..., :3] = rgb * a + dst[..., :3] * (1 - a)
    dst[..., 3:] = a + dst[..., 3:] * (1 - a)


def finish(buf, w, h):
    small = buf.reshape(h, SS, w, SS, 4).mean(axis=(1, 3))
    a = small[..., 3:]
    rgb = np.where(a > 1e-4, small[..., :3] / np.maximum(a, 1e-4), 0)
    out = np.concatenate([np.clip(rgb, 0, 1), np.clip(a, 0, 1)], axis=-1)
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8))


def bulb(colour, lit):
    x, y = grid(SIZE, SIZE)
    c = np.array(colour, np.float32)
    white = np.ones(3, np.float32)
    buf = np.zeros(y.shape + (4,), np.float32)
    cx = SIZE / 2
    base_y = SIZE / 2 + ANCHOR - 13          # glass meets the socket here
    length, R = 33.0, 10.0
    s = (base_y - y) / length                # 0 at the socket, 1 at the tip
    # Profile: a short ellipse at the neck, a long one tapering to a rounded tip (C9 cone).
    c0 = 0.34
    lower = np.sqrt(np.clip(1 - ((c0 - s) / 0.44) ** 2, 0, 1))
    upper = np.sqrt(np.clip(1 - ((s - c0) / (1 - c0)) ** 2, 0, 1)) ** 0.85
    r = R * np.where(s < c0, lower, upper)
    inside = (s >= 0) & (s <= 1) & (np.abs(x - cx) < r)
    u = np.where(r > 0.01, (x - cx) / np.maximum(r, 0.01), 2)
    curv = np.sqrt(np.clip(1 - u ** 2, 0, 1))

    if lit:
        gy = base_y - length * 0.42
        d = np.hypot(x - cx, (y - gy) * 0.9)
        halo = 0.55 * np.exp(-(d / 10.5) ** 2) + 0.24 * np.exp(-(d / 20.0) ** 2)
        halo *= np.clip((SIZE / 2 - np.maximum(np.abs(x - SIZE / 2), np.abs(y - SIZE / 2))) / 6.0, 0, 1)
        hc = c * 0.85 + white * 0.15
        over(buf, np.broadcast_to(hc, buf[..., :3].shape), halo)

    if lit:
        glass = c * (0.62 + 0.38 * curv)[..., None]
        core = np.exp(-((u / 0.55) ** 2 + ((s - 0.40) / 0.30) ** 2))
        glass = glass + (white - glass) * (core * 0.80)[..., None]
        rim = np.clip((np.abs(u) - 0.75) / 0.25, 0, 1) * 0.35
        glass = glass * (1 - rim[..., None]) + c * 0.55 * rim[..., None]
        spec_k = 0.55
    else:
        glass = c * (0.20 + 0.16 * curv)[..., None] + 0.03
        glass = glass + c * 0.25 * np.clip((np.abs(u) - 0.6) / 0.4, 0, 1)[..., None]
        spec_k = 0.45
    spec = np.exp(-(((u + 0.48) / 0.14) ** 2 + ((s - 0.58) / 0.22) ** 2)) * spec_k
    spec += np.exp(-(((u - 0.42) / 0.10) ** 2 + ((s - 0.30) / 0.10) ** 2)) * spec_k * 0.35
    glass = glass + (white - glass) * spec[..., None]
    over(buf, glass, inside.astype(np.float32) * (1.0 if lit else 0.94))

    # Socket: green moulded plastic with ridges.
    top, bot = base_y - 1.5, SIZE / 2 + ANCHOR
    t = (y - top) / (bot - top)
    half = 4.6 - 0.8 * t
    sock = (y >= top) & (y <= bot) & (np.abs(x - cx) < half)
    su = (x - cx) / half
    sc = np.sqrt(np.clip(1 - su ** 2, 0, 1))
    green = np.array([0.07, 0.30, 0.13], np.float32)
    col = green * (0.45 + 0.75 * sc)[..., None]
    ridge = (np.mod(y - top, 2.6) < 0.7) & (t > 0.25)
    col = col * np.where(ridge, 0.6, 1.0)[..., None]
    hl = np.exp(-((su + 0.45) / 0.18) ** 2) * 0.35
    col = col + (white - col) * hl[..., None]
    if lit:
        bleed = np.clip(1 - t * 2.5, 0, 1) * 0.35
        col = col + (c - col) * bleed[..., None]
    over(buf, col, sock.astype(np.float32))
    return finish(buf, SIZE, SIZE)


def wire():
    W, H, Y0, SAG = 128, 24, 4.0, 9.0
    x, y = grid(W, H)
    buf = np.zeros(y.shape + (4,), np.float32)
    cy = Y0 + SAG * (1 - ((x - W / 2) / (W / 2)) ** 2)
    k = 2 * np.pi / 6.0
    green = np.array([0.08, 0.24, 0.12], np.float32)
    white = np.ones(3, np.float32)
    strands = [(np.sin(k * x) * 0.85, np.cos(k * x)), (-np.sin(k * x) * 0.85, -np.cos(k * x))]
    for front in (False, True):
        for off, depth in strands:
            mask = (depth > 0) == front
            v = (y - (cy + off)) / 1.05
            body = (np.abs(v) < 1) & mask
            shade = 0.55 + 0.45 * np.sqrt(np.clip(1 - v ** 2, 0, 1))
            col = green * shade[..., None]
            col = col + (white - col) * (np.exp(-((v + 0.45) / 0.25) ** 2) * 0.22)[..., None]
            over(buf, col, body.astype(np.float32))
    return finish(buf, W, H)


def main():
    os.makedirs(OUT, exist_ok=True)
    for name, colour in COLOURS.items():
        for lit in (True, False):
            up = bulb(colour, lit)
            for d, img in (("up", up), ("down", up.rotate(180)), ("left", up.rotate(90)), ("right", up.rotate(-90))):
                img.save(os.path.join(OUT, f"bulb_{name}_{d}_{'on' if lit else 'off'}.png"), optimize=True)
    h = wire()
    h.save(os.path.join(OUT, "wire_h.png"), optimize=True)
    h.transpose(Image.TRANSPOSE).save(os.path.join(OUT, "wire_r.png"), optimize=True)
    h.transpose(Image.TRANSPOSE).transpose(Image.FLIP_LEFT_RIGHT).save(os.path.join(OUT, "wire_l.png"), optimize=True)
    # Preview sheet for checking by eye.
    sheet = Image.new("RGBA", (SIZE * 5, SIZE * 2 + 40), (14, 10, 23, 255))
    for i, name in enumerate(COLOURS):
        for j, st in enumerate(("on", "off")):
            im = Image.open(os.path.join(OUT, f"bulb_{name}_up_{st}.png"))
            sheet.alpha_composite(im, (i * SIZE, j * SIZE))
    sheet.alpha_composite(h.resize((h.width * 3, h.height * 3), Image.LANCZOS).crop((0, 0, SIZE * 5, 40)), (0, SIZE * 2))
    sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST).save(os.path.join(os.path.dirname(__file__), "xmas_preview.png"))


if __name__ == "__main__":
    main()
