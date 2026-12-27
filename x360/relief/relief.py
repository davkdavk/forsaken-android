#!/usr/bin/env python3
"""Height maps for wall pictures: what stands out of a painted wall, and by how much.

    python3 relief.py <folder with Forsaken's own data> <the 360's data folder> [preview folder]

Everything is measured in the original picture's pixels, 256 across. Heights run from -8 (a hole) to 8; 0 is the
wall as the level has it. Pipes and panels were traced by hand. Rock and torn metal come from how dark the paint is.
Each map is written beside its picture with the ending .rlf: a texture as x360_data.py makes them, its alpha the height
and its red and green the slope, then "TILE" and 64 times four bytes, the picture's pieces: for each 32 pixel square,
the left, top, right and bottom of the piece it is in, in such squares. The shader keeps to the piece.
"""
import struct, sys
from pathlib import Path
import numpy as np
from PIL import Image
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import x360_data

S = 2                       # the maps have twice the picture's pixels
N = 256 * S
Y, X = (np.mgrid[0:N, 0:N].astype(np.float32) + 0.5) / S


def blur(a, r):
    if r <= 0:
        return a
    k = np.exp(-0.5 * (np.arange(-int(r * 3 + 1), int(r * 3 + 2)) / r) ** 2)
    k /= k.sum()
    pad = len(k) // 2
    for axis in (0, 1):
        p = np.pad(a, [(pad, pad) if i == axis else (0, 0) for i in (0, 1)], 'edge')
        a = np.apply_along_axis(lambda v: np.convolve(v, k, 'valid'), axis, p)
    return a.astype(np.float32)


class Map:
    def __init__(self, picture):
        im = Image.open(picture).convert('RGB').resize((N, N), Image.BICUBIC)
        self.rgb = np.array(im, np.float32)
        self.light = self.rgb.mean(2)
        self.h = np.zeros((N, N), np.float32)
        self.tiles = []

    def tile(self, *boxes):
        self.tiles += boxes

    def inside(self, x0, y0, x1, y1):
        return (X >= x0) & (X < x1) & (Y >= y0) & (Y < y1)

    def poly(self, points):
        """Inside is where a line to the left crosses the edge an odd number of times."""
        out = np.zeros((N, N), bool)
        for (ax, ay), (bx, by) in zip(points, points[1:] + points[:1]):
            if ay != by:
                out ^= ((ay > Y) != (by > Y)) & (X < (bx - ax) * (Y - ay) / (by - ay) + ax)
        return out

    def pipe(self, r, *points, z=0.0, high=1.0):
        d = np.full((N, N), 1e9, np.float32)
        for (ax, ay), (bx, by) in zip(points, points[1:] or points):
            dx, dy = bx - ax, by - ay
            t = np.clip(((X - ax) * dx + (Y - ay) * dy) / max(dx * dx + dy * dy, 1e-6), 0, 1)
            d = np.minimum(d, np.hypot(X - ax - t * dx, Y - ay - t * dy))
        self.h = np.where(d < r, np.maximum(self.h, z + high * np.sqrt(np.maximum(r * r - d * d, 0))), self.h)

    def box(self, x0, y0, x1, y1, top, edge=1.5):
        """A plate that stands out (or is let in), its sides sloping over `edge` pixels."""
        d = np.minimum(np.minimum(X - x0, x1 - X), np.minimum(Y - y0, y1 - Y))
        k = np.clip(d / edge, 0, 1)
        self.h = np.where(d > 0, self.h * (1 - k) + top * k, self.h)

    def cut(self, where, depth, soft=0.6):
        k = blur(where.astype(np.float32), soft * S)
        self.h = self.h * (1 - k) + depth * k

    def paint(self, box, dark, bright, low, high, soft=1.0):
        """Height from the paint: `dark` is at `low`, `bright` at `high`."""
        k = np.clip((blur(self.light, soft * S) - dark) / (bright - dark), 0, 1)
        self.h = np.where(self.inside(*box), low + (high - low) * k, self.h)

    def settle(self, x0, y0, x1, y1, over=9):
        """Down to the wall's own level at the edges, or the next piece would not meet this one when seen from the side."""
        d = np.minimum(np.minimum(X - x0, x1 - X), np.minimum(Y - y0, y1 - Y))
        k = np.clip(d / over, 0, 1)
        self.h = np.where(self.inside(x0, y0, x1, y1), self.h * k * k * (3 - 2 * k), self.h)

    def add(self, box, amount, soft):
        """The paint's small light and dark as small bumps."""
        d = blur(self.light, 0.7 * S) - blur(self.light, soft * S)
        self.h = np.where(self.inside(*box), self.h + np.clip(d / 40, -1, 1) * amount, self.h)


def rock_and_pipes(m):              # therma: most of Volcano's walls
    m.tile((0, 0, 8, 4), (0, 4, 4, 8), (4, 4, 6, 6), (6, 4, 8, 6), (4, 6, 8, 8))
    # Glowing rock with pipes along the top.
    m.paint((0, 0, 256, 128), 25, 150, -4.0, 2.0, 1.6)
    top = m.inside(0, 0, 256, 34)
    m.h = np.where(top, -3.5 + (m.h + 3.5) * 0.35, m.h)
    m.settle(0, 0, 256, 128)
    m.pipe(1.6, (0, 2.5), (78, 2.5))
    m.pipe(1.8, (0, 9.5), (78, 9.5), (82, 6), (83, 0))
    m.pipe(1.8, (91, 0), (92, 7), (96, 9.5), (131, 9.5))
    m.pipe(1.8, (137.5, 0), (137.5, 14))
    m.pipe(4.2, (0, 20), (124, 20), (130, 17.5), (133, 13), (133, 0))
    m.pipe(4.2, (175, 0), (175.5, 12), (179, 18), (186, 20), (256, 20))
    m.pipe(1.8, (0, 29.8), (76, 29.8))
    m.pipe(1.8, (88, 33), (142, 33))
    m.pipe(1.8, (171, 29.8), (256, 29.8))
    # Dark rock: the cracks and the lava in them lie deep.
    m.paint((0, 128, 128, 256), 28, 88, -4.5, 2.5, 1.4)
    lava = m.inside(0, 128, 128, 256) & (blur(m.rgb[..., 0] - m.rgb[..., 2], 1.5 * S) > 75)
    m.cut(lava, -5.0, 1.5)
    m.settle(0, 128, 128, 256)
    # The fan's ring, and its blades behind it.
    d = np.hypot(X - 160, Y - 160)
    m.h = np.where(d < 24, -6.0, m.h)
    for y in (142, 149.3, 156.4, 163.3, 170.3, 177.4):
        blade = (d < 24) & (np.abs(Y - y) < 2.6)
        m.h = np.where(blade, -4.5 + (Y - y + 2.6) * 0.7, m.h)
    ring = np.abs(d - 25.2)
    m.h = np.where(ring < 3.2, np.maximum(m.h, 1.4 * np.sqrt(np.maximum(10.2 - ring ** 2, 0))), m.h)
    for a, b in (((135, 135), (143, 140)), ((185, 135), (177, 140)), ((135, 184), (143, 179)), ((185, 184), (177, 179))):
        m.pipe(3.0, a, b, z=2.0)
    m.paint((192, 128, 256, 192), 25, 60, -7.0, 0.0, 0.8)
    for a, b in (((199, 134), (206, 139)), ((248, 134), (241, 139)), ((199, 184), (206, 178)), ((249, 184), (241, 178))):
        m.pipe(2.5, a, b)
    # A shaft full of pipes under a ledge.
    m.h = np.where(m.inside(128, 201, 256, 256), -6.0, m.h)
    m.h = np.where(m.inside(128, 192, 256, 201), 0.0, m.h)
    thin = dict(z=-4.0, high=1.5)
    for line in ([(130, 202), (130, 256)], [(142, 202), (142, 232)], [(148, 203), (148, 226)], [(148, 226), (171, 250)],
                 [(158, 202), (158, 229), (176, 248)], [(163, 202), (163, 222), (166, 226), (177, 226), (180, 230)],
                 [(175, 201), (175.5, 212), (178, 214), (185, 215), (188, 219), (188, 228), (184, 232), (178, 233), (176, 236), (176, 256)],
                 [(193, 202), (193, 236), (190, 238), (183, 239), (181, 242), (181, 256)], [(220, 204), (220, 256)],
                 [(226, 201), (226, 221), (223, 226)], [(231, 201), (231, 256)], [(218, 226), (212, 226), (209, 229), (209, 256)],
                 [(220, 233), (216, 235), (215, 238), (215, 256)], [(237, 202), (237, 225)], [(247, 204), (247, 230), (234, 242)],
                 [(241, 228), (241, 256)], [(231, 247), (225, 252), (224, 256)], [(254, 202), (254, 256)]):
        m.pipe(1.8, *line, **thin)
    m.pipe(5.4, (202, 199), (202, 221), z=-3.5)
    m.pipe(2.7, (202, 221), (202, 256), z=-3.5)
    m.pipe(3.0, (142, 234), (142, 244), z=-4.0)
    m.pipe(7.0, (142, 247), (142, 256), z=-5.0)
    m.pipe(4.4, (128, 196.8), (256, 196.8))


def torn_wall(m):                   # Volcano's own thermb
    m.tile((0, 0, 8, 4))
    m.tile(*[(x, y, x + 2, y + 2) for y in (4, 6) for x in (0, 2, 4, 6)])
    m.add((0, 0, 256, 128), 0.7, 4)
    m.settle(0, 0, 256, 128)
    for hole in ([(163, 62), (172, 54), (187, 54), (194, 84), (199, 108), (200, 129), (135, 129), (150, 110), (155, 104), (154, 87), (162, 84), (165, 72)],
                 [(212, 48), (232, 41), (236, 58), (240, 84), (246, 108), (250, 129), (209, 129), (207, 112), (214, 96), (224, 96), (221, 78), (222, 69), (213, 68)],
                 [(105, 110), (115, 100), (119, 129), (103, 129)]):
        where = m.poly(hole)
        deep = -7.5 + 3.5 * np.clip((blur(m.light, 1.2 * S) - 30) / 110, 0, 1)
        k = blur(where.astype(np.float32), 0.5 * S)
        m.h = m.h * (1 - k) + deep * k
    for dent in ([(31, 64), (48, 82), (16, 104), (15, 79)], [(96, 66), (107, 74), (107, 90), (86, 85)]):
        m.cut(m.poly(dent), -2.0, 0.8)
    m.pipe(3.6, (0, 13), (55, 13), (60, 11), (63, 7), (64, 0))
    m.pipe(4.6, (9.5, 13), (12.5, 13)); m.pipe(4.6, (28.5, 13), (31, 13))
    m.pipe(3.6, (90, 0), (91, 7), (97, 13), (125, 13))
    m.pipe(3.4, (128, 14), (145, 14), (156, 10))
    m.pipe(3.6, (212, 0), (213, 7), (219, 12.5), (227, 14), (256, 14)); m.pipe(4.6, (245, 14), (248, 14))
    for x, top in ((79.3, 80.5), (105, 105)):
        m.pipe(9.0, (x, 50), high=0.3)
        m.pipe(5.0, (top, 0), (top, 10), high=1.1)
        m.pipe(6.4, (x, 13), (x, 50), high=1.1)
        m.box(x - 7.2, 22, x + 7.2, 25, 7.6, 1.0)


def boxes(m):                       # thermc
    m.tile((0, 0, 4, 4), (4, 0, 6, 2), (6, 0, 8, 2), (4, 2, 6, 4), (6, 2, 8, 4), (0, 4, 4, 6), (4, 4, 6, 6), (6, 4, 8, 6),
           (0, 6, 2, 8), (2, 6, 4, 8), (4, 6, 6, 8), (6, 6, 8, 8))
    m.add((0, 0, 128, 128), 0.9, 4)
    m.add((0, 128, 128, 192), 0.5, 4)
    m.settle(0, 0, 128, 128)
    m.settle(0, 128, 128, 192)
    for x in (128, 192):            # the danger box, whole and shot open
        for line in ([(9, 0), (9, 25)], [(21, 0), (21, 20)], [(28, 0), (28, 10), (35, 12), (36, 20)], [(40, 0), (40, 16)], [(45, 0), (45, 16)],
                     [(56, 0), (56, 38), (53, 41), (45, 41)]):
            m.pipe(1.7, *[(x + a, b) for a, b in line])
        m.box(x + 13, 15, x + 50, 55, 5.0, 2.0)
        m.box(x + 21, 20, x + 43, 48, 4.0, 1.5)
        m.box(x + 2, 68, x + 51, 99, 5.0, 4.0)
        m.box(x + 2, 97, x + 63, 101, 6.0, 1.2)
        m.box(x + 2, 101, x + 63, 108, 0.0, 1.0)
        m.box(x + 2, 108, x + 63, 111, 6.0, 1.2)
        m.pipe(5.0, (x + 56.5, 78), (x + 56.5, 94), z=1.0)
        m.pipe(4.0, (x + 56, 115), (x + 56, 122))
    m.cut(m.inside(204, 20, 240, 46) & (blur(m.light, S) < 62), -3.0)
    m.cut(m.inside(194, 74, 242, 108) & (blur(m.light, S) < 60), -4.0)
    for x0, x1 in ((5, 27), (36, 58)):
        m.box(x0, 143, x1, 160, -4.0, 0.7)
        for y in (146, 149.7, 153, 157.5):
            m.pipe(1.4, (x0, y), (x1, y), z=-1.6)
    m.box(81, 128, 105, 192, -3.0, 1.5)
    m.pipe(3.0, (87, 128), (87, 192), z=-1.0)
    m.pipe(1.6, (90, 145), (95, 146), (96, 149), (96, 164), (94, 168), (90, 168), z=0.5)
    m.pipe(1.8, (99, 128), (99, 177), (94, 177))
    m.pipe(3.4, (107, 146), (107, 192))
    m.pipe(5.2, (106, 126), (106, 147))
    m.box(136, 135, 184, 179, -7.0, 0.7)
    for y in (141, 149.5, 157.5, 165.5, 173.5):
        m.h = np.where(m.inside(136, y - 2.2, 184, y + 2.2), -6 + (Y - y + 2.2) * 1.4, m.h)
    m.box(201, 128, 246, 181, 5.0, 2.5)
    m.box(224, 130, 240, 144, 2.5, 1.0)
    for a in ((205, 161, 218, 176), (220, 161, 234, 176)):
        m.box(*a, 6.0, 1.5)
    m.box(202, 183, 246, 192.5, 4.0, 2.0)


def panels(m):                      # thermd
    m.tile((0, 0, 2, 2), (2, 0, 4, 2), (4, 0, 6, 2), (6, 0, 7, 1), (7, 0, 8, 1), (6, 1, 7, 2), (7, 1, 8, 2), (0, 2, 3, 5), (3, 2, 7, 6),
           (7, 2, 8, 3), (7, 3, 8, 4), (0, 5, 2, 6), (2, 5, 3, 6), (7, 4, 8, 5), (7, 5, 8, 6), (0, 6, 2, 8), (2, 6, 4, 8), (4, 6, 6, 8), (6, 6, 8, 8))
    m.paint((0, 0, 64, 64), 45, 85, -3.0, 1.0, 0.5)
    m.add((128, 0, 192, 64), 2.0, 5)
    m.settle(128, 0, 192, 64)
    m.box(201, 5, 214, 33, -4.0, 1.0)
    m.pipe(3.2, (207.5, 14), (207.5, 32), z=-3.0)
    for y in (39.2, 48.2, 57.2):
        for x in (199, 207.7, 216.5):
            m.box(x - 4.2, y - 4.2, x + 4.2, y + 4.2, 1.8, 2.2)
    m.box(225, 1, 255, 31, 2.0, 1.0)
    m.box(228, 4, 252, 28, -3.0, 1.0)
    ribs = np.where(m.inside(224, 32, 256, 64), m.light, 0)
    rib = ribs[32 * S:64 * S].mean(0, keepdims=True)
    m.h = np.where(m.inside(224, 32, 256, 64), np.clip((blur(np.repeat(rib, N, 0), S) - 60) / 14, -2.5, 3), m.h)
    # Wall with two rails.
    m.add((0, 64, 96, 160), 0.6, 5)
    m.settle(0, 64, 96, 160)
    m.box(0, 136, 96, 152, -1.5, 2.0)
    m.pipe(2.3, (-4, 140.6), (100, 140.6), z=0.5)
    m.pipe(2.3, (-4, 146.8), (100, 146.8), z=0.5)
    # Panels with machinery behind the gaps.
    seams = np.clip((blur(m.light, 5 * S) - blur(m.light, 0.7 * S) - 12) / 30, 0, 1)
    m.h = np.where(m.inside(96, 64, 224, 192), -1.8 * seams, m.h)
    for a in ((114, 134, 127, 143), (114, 149, 140, 158.5), (154, 134, 192, 158.5), (96, 158, 224, 169), (137, 168, 158, 188), (180, 168, 193, 177),
              (203, 168, 224, 184), (96, 168, 108, 178)):
        inside = m.inside(*a)
        m.h = np.where(inside, -7.5 + 4.5 * np.clip((blur(m.light, 0.6 * S) - 25) / 130, 0, 1), m.h)
    m.h = np.where(m.inside(162, 133, 173, 139), 0.0, m.h)
    # Torn pieces, a vent, computers.
    m.paint((224, 64, 256, 96), 20, 60, -5.0, 0.0, 0.8)
    m.paint((224, 96, 256, 128), 40, 110, -5.0, 0.0, 0.8)
    m.paint((0, 160, 64, 192), 25, 75, -6.0, 0.0, 0.8)
    for y in (178.5, 180.6, 182.7, 184.8, 186.8):
        m.box(78, y - 0.7, 91, y + 0.7, -2.0, 0.4)
    for x in (0, 64, 128):
        m.box(x + 5, 196, x + 31, 252, 1.5, 1.0)
        m.box(x + 8, 199, x + 27, 249, -2.0, 1.0)
        m.box(x + 41, 230, x + 59, 250, 1.5, 1.0)


MAPS = (('textures/therma', rock_and_pipes), ('levels/volcano/textures/thermb', torn_wall), ('levels/vol2/textures/thermb', torn_wall),
        ('textures/thermc', boxes), ('textures/thermd', panels))


def slopes(m, h):
    """How steep it is, piece by piece. The next piece is most often this one mirrored, so there must be no slope across
    an edge, or the light on it would jump there."""
    gx, gy = np.zeros_like(h), np.zeros_like(h)
    for x0, y0, x1, y1 in m.tiles:
        s = np.s_[y0 * 32 * S:y1 * 32 * S, x0 * 32 * S:x1 * 32 * S]
        b, a = np.gradient(blur(h[s], 0.4 * S) * S)
        kx, ky = (np.clip(np.minimum(np.arange(n), np.arange(n)[::-1]) / S / 5, 0, 1) for n in (a.shape[1], a.shape[0]))
        gx[s], gy[s] = a * kx[None], b * ky[:, None]
    return gx, gy


def write(m, target):
    h = np.clip(m.h, -8, 8)
    gx, gy = slopes(m, h)
    n = np.stack([-gx, -gy, np.ones_like(h)], 2)
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    p = np.dstack([n * 127.5 + 127.5, (h + 8) / 16 * 255]).clip(0, 255)
    levels, w = [], N
    while w >= 8:
        q = p if w == N else p.reshape(w, N // w, w, N // w, 4).mean((1, 3))
        levels.append(x360_data.dxt(np.rint(q).astype(np.uint8), True))
        w //= 2
    data = b''.join(levels)
    head = struct.pack('>4sHHHHBBBBI12x', b'XTX1', N, N, N, N, 2, len(levels), 0, 0, len(data))
    cells = bytearray([0, 0, 8, 8] * 64)
    for x0, y0, x1, y1 in m.tiles:
        for y in range(y0, y1):
            for x in range(x0, x1):
                cells[(y * 8 + x) * 4:(y * 8 + x) * 4 + 4] = bytes([x0, y0, x1, y1])
    target.write_bytes(head + data + b'TILE' + bytes(cells))


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    source, out = Path(sys.argv[1]), Path(sys.argv[2])
    for name, make in MAPS:
        m = Map(source / (name + '.png'))
        make(m)
        write(m, out / (name + '.rlf'))
        if len(sys.argv) > 3:
            Image.fromarray(((np.clip(m.h, -8, 8) + 8) / 16 * 255).astype(np.uint8)).save(Path(sys.argv[3]) / (name.replace('/', '_') + '_h.png'))
        print(name)


if __name__ == '__main__':
    main()
