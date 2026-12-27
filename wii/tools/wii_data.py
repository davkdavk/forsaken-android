#!/usr/bin/env python3
"""Makes the folder for the SD card from Forsaken's own files.

    python3 wii_data.py <folder that holds data, scripts, configs ...> <output folder>

Pictures become GX textures (.gxt); everything else is copied. Needs Pillow and numpy.
"""
import shutil, struct, sys
from pathlib import Path
import numpy as np
from PIL import Image

LARGEST = 512


def tiles(pixels, tw, th):
    """h x w x c into rows of tw x th tiles."""
    h, w = pixels.shape[:2]
    return pixels.reshape(h // th, th, w // tw, tw, -1).swapaxes(1, 2).reshape(-1, th, tw, pixels.shape[-1])


def rgb5a3(p):
    p = p.astype(np.uint32)
    solid = 0x8000 | (p[..., 0] >> 3) << 10 | (p[..., 1] >> 3) << 5 | p[..., 2] >> 3
    clear = (p[..., 3] >> 5) << 12 | (p[..., 0] >> 4) << 8 | (p[..., 1] >> 4) << 4 | p[..., 2] >> 4
    out = np.where(p[..., 3] >= 224, solid, clear).astype('>u2')
    return tiles(out[..., None], 4, 4).tobytes()


def cmpr(p):
    """DXT1 blocks: ends along the line through the colours, four 4x4 blocks to an 8x8 tile."""
    b = tiles(p[..., :3].astype(np.float32), 4, 4)          # blocks in rows
    h, w = p.shape[0] // 4, p.shape[1] // 4
    order = tiles(np.arange(h * w).reshape(h, w, 1), 2, 2).reshape(-1)
    b = b[order].reshape(-1, 16, 3)
    mean = b.mean(1, keepdims=True)
    d = b - mean
    cov = np.einsum('nij,nik->njk', d, d)
    axis = np.ones((len(b), 3), np.float32)
    for _ in range(6):
        axis = np.einsum('njk,nk->nj', cov, axis)
        axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-6)
    t = np.einsum('nij,nj->ni', d, axis)
    lo, hi = t.min(1, keepdims=True), t.max(1, keepdims=True)
    inset = (hi - lo) / 32
    ends = [np.clip(mean[:, 0] + axis * v, 0, 255) for v in (hi - inset, lo + inset)]

    def pack(c):
        c = np.rint(c * [31 / 255, 63 / 255, 31 / 255]).astype(np.uint32)
        return c[:, 0] << 11 | c[:, 1] << 5 | c[:, 2]
    a, z = pack(ends[0]), pack(ends[1])
    a, z = np.maximum(a, z), np.minimum(a, z)

    def unpack(v):
        return np.stack([(v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31], 1)
    ca, cz = unpack(a), unpack(z)
    table = np.stack([ca, cz, (ca * 2 + cz) / 3, (ca + cz * 2) / 3], 1)
    pick = ((b[:, :, None] - table[:, None]) ** 2).sum(3).argmin(2).astype(np.uint32)
    pick[a == z] = 0                                       # equal ends mean something else to GX
    bits = np.zeros(len(b), np.uint32)
    for i in range(16):
        bits |= pick[:, i] << (30 - 2 * i)
    out = np.zeros(len(b), [('a', '>u2'), ('z', '>u2'), ('bits', '>u4')])
    out['a'], out['z'], out['bits'] = a, z, bits
    return out.tobytes()


def power_of_two(n):
    p = 8
    while p * 2 <= min(n, LARGEST):
        p *= 2
    return p


def texture(source, target):
    image = Image.open(source)
    width, height = image.size
    key = image.mode in ('RGBA', 'LA') or 'transparency' in image.info
    image = image.convert('RGBA')
    w, h = power_of_two(width), power_of_two(height)
    pixels = np.array(image)
    if key:                                                 # the game makes black invisible in these
        pixels[(pixels[..., :3].sum(2) == 0)] = 0
        image = Image.fromarray(pixels)
    levels, data = 0, b''
    while True:
        # RGBA is resized with its alpha taken into account, so edges do not go dark.
        level = image if image.size == (w, h) else image.convert('RGBa').resize((w, h), Image.LANCZOS if not key else Image.BOX).convert('RGBA')
        part = rgb5a3(np.array(level)) if key else cmpr(np.array(level))
        data += part + bytes(-len(part) % 32)
        levels += 1
        if min(w, h) <= 8 or levels == 8:
            break
        w, h = w // 2, h // 2
    w, h = power_of_two(width), power_of_two(height)
    head = struct.pack('>4sHHHHBBBBI12x', b'GXT1', width, height, w, h, 5 if key else 14, levels, key, 0, len(data))
    target.write_bytes(head + data)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source, out = Path(sys.argv[1]), Path(sys.argv[2])
    done = 0
    for path in sorted(source.rglob('*')):
        target = out / str(path.relative_to(source)).lower()
        if path.is_dir():
            target.mkdir(parents=True, exist_ok=True)
            continue
        target.parent.mkdir(parents=True, exist_ok=True)
        if path.suffix.lower() == '.png':
            texture(path, target.with_suffix('.gxt'))
            done += 1
        else:
            shutil.copyfile(path, target)
    print(done, 'pictures converted')


if __name__ == '__main__':
    main()
