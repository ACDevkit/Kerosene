"""Draws the Main Menu's category icons: data/themes/icons/*.png (Category Customization, 0.15.6).

One white picture a category, 64 x 64 with see-through edges, named after the category as src/home_layout.h's slug names it.
All drawn here from plain shapes, nothing downloaded or traced.

usage: python tools/gen_menu_icons.py   (pip install pillow)
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'data', 'themes', 'icons')
SIZE, K = 64, 8  # drawn K times as large, then made smaller: smooth edges


class Pic:
    """A mask drawn in 64 x 64 units: on (white) or off (cut out)."""

    def __init__(self):
        self.im = Image.new('L', (SIZE * K, SIZE * K), 0)
        self.d = ImageDraw.Draw(self.im)

    def poly(self, pts, on=True):
        self.d.polygon([(x * K, y * K) for x, y in pts], fill=255 if on else 0)

    def disc(self, x, y, r, on=True):
        self.d.ellipse([(x - r) * K, (y - r) * K, (x + r) * K, (y + r) * K], fill=255 if on else 0)

    def ring(self, x, y, r, w):
        layer = Pic()
        layer.disc(x, y, r)
        layer.disc(x, y, r - w, False)
        self.im.paste(255, (0, 0), layer.im)

    def box(self, x0, y0, x1, y1, r=0, on=True):
        self.d.rounded_rectangle([x0 * K, y0 * K, x1 * K, y1 * K], r * K, fill=255 if on else 0)

    def line(self, pts, w, on=True):
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            a = math.atan2(y1 - y0, x1 - x0) + math.pi / 2
            dx, dy = math.cos(a) * w / 2, math.sin(a) * w / 2
            self.poly([(x0 + dx, y0 + dy), (x1 + dx, y1 + dy), (x1 - dx, y1 - dy), (x0 - dx, y0 - dy)], on)
        for x, y in pts:
            self.disc(x, y, w / 2, on)

    def save(self, name):
        alpha = self.im.resize((SIZE, SIZE), Image.LANCZOS)
        white = Image.new('L', alpha.size, 255)
        Image.merge('RGBA', (white, white, white, alpha)).save(os.path.join(OUT, name + '.png'), optimize=True)


def search_all(p):
    p.ring(27, 27, 19, 6)
    p.line([(42, 42), (55, 55)], 8)


def favorites(p):
    pts = []
    for i in range(10):
        a, r = -math.pi / 2 + i * math.pi / 5, 27 if i % 2 == 0 else 11.5
        pts.append((32 + math.cos(a) * r, 34 + math.sin(a) * r))
    p.poly(pts)


def player(p):
    p.disc(32, 19, 12)
    p.box(10, 36, 54, 76, 19)
    p.box(0, 57, 64, 64, 0, False)


def weapons(p):  # a pistol
    p.box(6, 16, 58, 29, 2)
    p.box(50, 12, 54, 18)
    p.poly([(38, 27), (54, 27), (58, 52), (43, 52)])
    p.ring(33, 32, 8, 4)
    p.box(24, 16, 42, 25, 0)


def vehicle(p):  # a car from the front
    p.poly([(18, 12), (46, 12), (53, 31), (11, 31)])
    p.poly([(21, 17), (43, 17), (47, 29), (17, 29)], False)
    p.box(7, 29, 57, 48, 5)
    p.box(10, 44, 20, 55, 2)
    p.box(44, 44, 54, 55, 2)
    p.disc(16, 38, 4, False)
    p.disc(48, 38, 4, False)


def teleport(p):  # a map pin
    p.disc(32, 24, 18)
    p.poly([(15.5, 31), (48.5, 31), (32, 59)])
    p.disc(32, 24, 7.5, False)


def spawner(p):  # a box with a plus
    p.box(7, 7, 57, 57, 8)
    p.box(13, 13, 51, 51, 4, False)
    p.box(28, 19, 36, 45, 1)
    p.box(19, 28, 45, 36, 1)


def world(p):  # a globe
    p.ring(32, 32, 26, 5)
    side = Pic()
    side.d.ellipse([20 * K, 6 * K, 44 * K, 58 * K], fill=255)
    side.d.ellipse([24.5 * K, 6 * K, 39.5 * K, 58 * K], fill=0)
    p.im = ImageChops.lighter(p.im, side.im)
    p.d = ImageDraw.Draw(p.im)
    p.box(8, 29.7, 56, 34.3)


def npc_inspector(p):  # a person in a scan frame
    for x, sx in ((6, 1), (58, -1)):
        for y, sy in ((6, 1), (58, -1)):
            p.line([(x + 2.5 * sx, y + 13 * sy), (x + 2.5 * sx, y + 2.5 * sy), (x + 13 * sx, y + 2.5 * sy)], 5)
    p.disc(32, 24, 8)
    p.box(18, 35, 46, 62, 12)
    p.box(16, 49, 48, 63, 0, False)
    for x, sx in ((6, 1), (58, -1)):  # what the cut took of the lower corners
        p.line([(x + 2.5 * sx, 45), (x + 2.5 * sx, 55.5), (x + 13 * sx, 55.5)], 5)


def visuals(p):  # an eye
    a, b = Pic(), Pic()
    a.disc(32, 51, 34)
    b.disc(32, 13, 34)
    p.im = ImageChops.darker(a.im, b.im)
    p.d = ImageDraw.Draw(p.im)
    c, d = Pic(), Pic()
    c.disc(32, 51, 28.5)
    d.disc(32, 13, 28.5)
    p.im = ImageChops.subtract(p.im, ImageChops.darker(c.im, d.im))
    p.d = ImageDraw.Draw(p.im)
    p.disc(32, 32, 7.5)


def creator_freecam(p):  # a film camera
    p.box(5, 24, 43, 53, 5)
    p.poly([(43, 36), (59, 27), (59, 50), (43, 41)])
    p.ring(15, 15, 8, 4)
    p.ring(33, 15, 8, 4)


def spooner(p):  # move arrows
    p.box(29, 14, 35, 50)
    p.box(14, 29, 50, 35)
    for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
        tip, back = 28, 16
        p.poly([(32 + dx * tip, 32 + dy * tip), (32 + dx * back + dy * 10, 32 + dy * back + dx * 10),
                (32 + dx * back - dy * 10, 32 + dy * back - dx * 10)])


def sandbox(p):  # a bucket
    p.ring(32, 26, 20, 4)
    p.box(0, 26, 64, 64, 0, False)
    p.box(8, 24, 56, 32, 3)
    p.poly([(12, 35), (52, 35), (46, 58), (18, 58)])


def mission(p):  # a flag
    p.line([(14, 8), (14, 57)], 6)
    p.poly([(17, 9), (55, 9), (44, 22), (55, 35), (17, 35)])


def workshop(p):  # a wrench
    p.line([(19, 45), (42, 22)], 10)
    p.disc(44, 20, 14)
    p.poly([(41, 23), (47, 2), (66, 0), (62, 17)], False)
    p.disc(17, 47, 9)
    p.disc(17, 47, 3.5, False)


def addons(p):  # a puzzle piece
    p.box(8, 19, 46, 57, 3)
    p.disc(27, 14, 7.5)
    p.box(23, 14, 31, 22)
    p.disc(51, 38, 7.5)
    p.box(43, 34, 51, 42)
    p.disc(27, 52, 7.5, False)
    p.box(23, 52, 31, 60, 0, False)
    p.disc(13, 38, 7.5, False)
    p.box(5, 34, 13, 42, 0, False)


def settings(p):  # a gear
    for i in range(8):
        a = i * math.pi / 4
        c, s = math.cos(a), math.sin(a)
        p.poly([(32 + c * r - s * w, 32 + s * r + c * w) for r, w in ((16, 6.5), (28, 4.5), (28, -4.5), (16, -6.5))])
    p.disc(32, 32, 20)
    p.disc(32, 32, 8.5, False)


CATEGORIES = [search_all, favorites, player, weapons, vehicle, teleport, spawner, world, npc_inspector, visuals, creator_freecam,
              spooner, sandbox, mission, workshop, addons, settings]

if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    for draw in CATEGORIES:
        pic = Pic()
        draw(pic)
        pic.save(draw.__name__)
    print('%d icons in %s' % (len(CATEGORIES), os.path.normpath(OUT)))
