#!/usr/bin/env python3
"""Makes src/phoneapp_tile.inc: the phone app's tile, art/kerosene-icon-transparent-trimmed.png,
128 x 128, BC7 (mode 6), its blocks in the order of the game's texture memory.

python tools/make_phone_tile.py [preview.png]      needs Pillow and numpy"""
import os, sys
import numpy as np
from PIL import Image
N, S = 128, 4
here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
big = N * S
plate = Image.new("RGBA", (big, big))
k = Image.open(os.path.join(here, "art", "kerosene-icon-transparent-trimmed.png")).convert("RGBA")
h = int(big * .94)
k = k.resize((k.width * h // k.height, h), Image.LANCZOS)
plate.alpha_composite(k, ((big - k.width) // 2, (big - h) // 2))
raw = np.asarray(plate).astype(float)  # reduced with the colours weighed by their alpha, so none come from what isn't seen
a = raw[:, :, 3:].reshape(N, S, N, S, 1).sum((1, 3))
rgb = (raw[:, :, :3] * raw[:, :, 3:]).reshape(N, S, N, S, 3).sum((1, 3)) / np.maximum(a, 1)
known = a[:, :, 0] > 0
for _ in range(6):  # and what isn't seen takes its neighbours' colours: the picture is smoothed when it's drawn
    near, n = np.zeros_like(rgb), np.zeros((N, N, 1))
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            k2 = np.roll(known, (dy, dx), (0, 1))[:, :, None]
            near += np.roll(rgb, (dy, dx), (0, 1)) * k2
            n += k2
    rgb = np.where(known[:, :, None], rgb, near / np.maximum(n, 1))
    known = known | (n[:, :, 0] > 0)
img = np.clip(np.rint(np.concatenate([rgb, a / (S * S)], 2)), 0, 255).astype(int)
W = [0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64]


def ends(v):  # 7 bits a channel and one shared low bit: the nearest
    best = None
    for p in (0, 1):
        q = np.clip(np.rint((v - p) / 2), 0, 127).astype(int)
        e = ((q * 2 + p - v) ** 2).sum()
        if best is None or e < best[0]:
            best = (e, q, p)
    return best[1], best[2]


def block(px):  # 16 x RGBA -> 16 bytes
    f = px.astype(float)
    seen = np.append(np.repeat((f[:, 3:] / 255) ** 2 + .02, 3, 1), np.ones((16, 1)), 1)  # a colour counts as much as it shows
    mean = f.mean(0)
    _, _, vt = np.linalg.svd(f - mean)
    t = (f - mean) @ vt[0]
    best = None
    for less in (0, .03, .06):
        lo, hi = t.min(), t.max()
        a, b = mean + vt[0] * (lo + (hi - lo) * less), mean + vt[0] * (hi - (hi - lo) * less)
        (qa, pa), (qb, pb) = ends(np.clip(a, 0, 255)), ends(np.clip(b, 0, 255))
        ea, eb = qa * 2 + pa, qb * 2 + pb
        pal = np.array([((64 - w) * ea + w * eb + 32) >> 6 for w in W])
        d = ((f[:, None, :] - pal[None]) ** 2 * seen[:, None, :]).sum(2)
        i = d.argmin(1)
        e = d.min(1).sum()
        if best is None or e < best[0]:
            best = (e, qa, pa, qb, pb, i)
    _, qa, pa, qb, pb, i = best
    if i[0] >= 8:  # the first index's top bit isn't stored
        qa, pa, qb, pb, i = qb, pb, qa, pa, 15 - i
    bits, at = 1 << 6, 7
    for c in range(4):
        for q in (qa, qb):
            bits |= int(q[c]) << at; at += 7
    for p in (pa, pb):
        bits |= p << at; at += 1
    for n in range(16):
        bits |= int(i[n]) << at; at += 3 if n == 0 else 4
    assert at == 128
    return bits.to_bytes(16, "little")


X, Y = [4, 8, 32, 128, 256], [1, 2, 16, 64, 512]


def place(x, y):  # where block (x, y) is in 4 KB tiles of 16 x 16 blocks: its bits woven, the tiles in rows
    return sum(v for i, v in enumerate(X) if x >> i & 1) + sum(v for i, v in enumerate(Y) if y >> i & 1)


out = bytearray(N * N)
for by in range(N // 4):
    for bx in range(N // 4):
        at = place(bx, by) * 16
        out[at:at + 16] = block(img[by * 4:by * 4 + 4, bx * 4:bx * 4 + 4].reshape(16, 4))
with open(os.path.join(here, "src", "phoneapp_tile.inc"), "w", newline="\n") as f:
    f.write("// Made by tools/make_phone_tile.py: the phone app's tile (128 x 128, BC7, as the game holds it in memory).\n")
    for i in range(0, len(out), 32):
        f.write(",".join("%d" % b for b in out[i:i + 32]) + ",\n")
if len(sys.argv) > 1:
    plate.resize((N, N), Image.LANCZOS).save(sys.argv[1])
    open(sys.argv[1] + ".bin", "wb").write(out)
