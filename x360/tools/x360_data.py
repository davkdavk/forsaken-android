#!/usr/bin/env python3
"""Makes the Xbox 360's game folder from Forsaken's own files.

    python3 x360_data.py <folder that holds data, scripts, configs ...> <output folder>

Pictures become textures the 360 reads (.xtx); everything else is copied. Needs Pillow and numpy.
"""
import shutil, struct, sys
from pathlib import Path
import numpy as np
from PIL import Image

LARGEST = 2048


def blocks(p):
    h, w = p.shape[:2]
    return p.reshape(h // 4, 4, w // 4, 4, -1).swapaxes(1, 2).reshape(-1, 16, p.shape[-1])


def colours(b):
    """The 8 bytes of a DXT1 block: ends along the line through its colours."""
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

    def unpack(v):
        return np.stack([(v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31], 1)
    a, z = pack(ends[0]), pack(ends[1])
    a, z = np.maximum(a, z), np.minimum(a, z)
    ca, cz = unpack(a), unpack(z)
    table = np.stack([ca, cz, (ca * 2 + cz) / 3, (ca + cz * 2) / 3], 1).astype(np.float32)
    pick = ((b[:, :, None] - table[:, None]) ** 2).sum(3).argmin(2).astype(np.uint32)
    pick[a == z] = 0
    bits = np.zeros(len(b), np.uint32)
    for i in range(16):
        bits |= pick[:, i] << (2 * i)
    return np.stack([a, z, bits & 0xFFFF, bits >> 16], 1).astype(np.uint16)


def alphas(b):
    """The 8 bytes a DXT5 block has for alpha."""
    hi, lo = b.max(1).astype(np.uint64), b.min(1).astype(np.uint64)
    steps = [hi, lo] + [(hi * (7 - i) + lo * i) / 7 for i in range(1, 7)]
    table = np.stack([s.astype(np.float32) for s in steps], 1)
    pick = np.abs(b[:, :, None].astype(np.float32) - table[:, None]).argmin(2).astype(np.uint64)
    pick[hi == lo] = 0
    bits = np.zeros(len(b), np.uint64)
    for i in range(16):
        bits |= pick[:, i] << np.uint64(3 * i)
    return np.stack([hi | lo << np.uint64(8), bits & 0xFFFF, bits >> 16 & 0xFFFF, bits >> 32], 1).astype(np.uint16)


def dxt(p, alpha):
    """In pieces, as the largest pictures take gigabytes at once."""
    out = []
    for b in np.array_split(blocks(p), max(1, p.shape[0] * p.shape[1] // 2 ** 19)):
        c = colours(b[..., :3].astype(np.float32))
        out.append(np.concatenate([alphas(b[..., 3]), c], 1) if alpha else c)
    return np.concatenate(out).astype('>u2').tobytes()


def power_of_two(n):
    p = 8
    while p * 2 <= min(n, LARGEST):
        p *= 2
    return p


def texture(source, target, exact=False):
    image = Image.open(source)
    width, height = image.size
    key = image.mode in ('RGBA', 'LA') or 'transparency' in image.info
    image = image.convert('RGBA')
    w, h = (width, height) if exact else (power_of_two(width), power_of_two(height))
    if key:                                                 # the game makes black invisible in these
        pixels = np.array(image)
        pixels[(pixels[..., :3].sum(2) == 0)] = 0
        image = Image.fromarray(pixels)
    whole = exact or (key and w * h <= 512 * 512)            # small ones with holes, letters among them, stay sharp
    kind = 0 if whole else 2 if key else 1
    first, levels, data = (w, h), 0, []
    while True:
        level = image if image.size == (w, h) else image.convert('RGBa').resize((w, h), Image.BOX if key else Image.LANCZOS).convert('RGBA')
        p = np.array(level)
        if kind:
            data.append(dxt(p, kind == 2))
        else:
            data.append(p[..., [3, 0, 1, 2]].tobytes())     # 0xAARRGGBB, largest byte first
        levels += 1
        if exact or min(w, h) <= 8:
            break
        w, h = w // 2, h // 2
    data = b''.join(data)
    head = struct.pack('>4sHHHHBBBBI12x', b'XTX1', width, height, *first, kind, levels, key, 0, len(data))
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
            texture(path, target.with_suffix('.xtx'), path.stem.lower() == 'controls')
            done += 1
        else:
            shutil.copyfile(path, target)
    print(done, 'pictures converted')


if __name__ == '__main__':
    main()
