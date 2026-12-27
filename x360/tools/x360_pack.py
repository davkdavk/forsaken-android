#!/usr/bin/env python3
"""Puts data and scripts of the Xbox 360's game folder into one file, which is much quicker to copy.

    python3 x360_pack.py <folder made by x360_data.py> <output folder>
"""
import hashlib, shutil, struct, sys
from pathlib import Path


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    files = {}
    for path in source.rglob('*'):
        name = path.relative_to(source).as_posix()
        if name.split('/')[0] in ('data', 'scripts'):
            if path.is_file():
                files[name.lower()] = path
        elif path.is_dir():
            (out / name).mkdir(parents=True, exist_ok=True)
        elif path.name != 'input_test.txt':
            (out / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, out / name)
    order = sorted(files, key=lambda n: n.encode())
    names, places = b'', {}
    for n in order:
        places[n] = len(names)
        names += n.encode() + b'\0'
    at = 12 + 12 * len(order) + len(names)
    entries, data, seen = b'', [], {}
    for n in order:
        content = files[n].read_bytes()
        key = hashlib.sha256(content).digest()
        if key not in seen:                                 # many sounds are there more than once
            pad = -at % 32
            data.append(bytes(pad) + content)
            seen[key] = at + pad
            at += pad + len(content)
        entries += struct.pack('>III', places[n], seen[key], len(content))
    with open(out / 'forsaken.pak', 'wb') as f:
        f.write(b'FPAK' + struct.pack('>II', len(order), len(names)) + entries + names)
        for part in data:
            f.write(part)
    print(len(order), 'files,', len(seen), 'different,', at // 1024 // 1024, 'MB')


if __name__ == '__main__':
    main()
