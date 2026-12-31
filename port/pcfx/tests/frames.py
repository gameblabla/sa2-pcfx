"""Draw every frame the game's animation scripts can show, once from the GBA
tables and once from the port's offline records, and compare the pixels."""
from collections import Counter
from pathlib import Path
from struct import calcsize, unpack_from
import sys

import numpy as np

sys.path.insert(0, 'tools')
from objects import frames, manifest

elf = Path('build/sa2fx.elf').read_bytes()
segments = [unpack_from('<8I', elf, unpack_from('<I', elf, 28)[0] + 32*i)
            for i in range(unpack_from('<H', elf, 44)[0])]


def read(address, form):
    for kind, offset, start, _, size, *_ in segments:
        if kind == 1 and start <= address <= start + size - calcsize(form):
            return unpack_from(form, elf, offset + address - start)
    raise KeyError(hex(address))


tables = next(int(line.split()[0], 16) for line in Path('build/sa2fx.map').read_text().splitlines()
              if line.endswith(' _gSpriteTables'))
scripts, sizes, pieces = read(tables, '<3I')
WORDS = {-1: 3, -2: 3, -3: 2, -4: 1, -5: 2, -6: 3, -7: 2, -8: 3, -9: 2, -10: 4, -11: 2, -12: 2}
SHAPES = (((8, 8), (16, 16), (32, 32), (64, 64)), ((16, 8), (32, 8), (32, 16), (64, 32)),
          ((8, 16), (8, 32), (16, 32), (32, 64)))

raw = np.frombuffer(b''.join(p.with_suffix('.4bpp').read_bytes() for p in manifest()), np.uint8).reshape(-1, 32)
tiles = np.stack([raw & 15, raw >> 4], -1).reshape(-1, 8, 8)
records, first, last = {}, 0, 0
for anim, image in frames():
    records[first] = np.asarray(image)
    first += image.width*image.height//64
    last = anim


def shown():
    """Every (animation, first tile, frame) that a script shows."""
    lists = [read(scripts + 4*a, '<I')[0] for a in range(last + 1)]
    starts = sorted(set(lists) - {0})
    for anim, variants in enumerate(lists):
        if not variants:
            continue
        end = next((s for s in starts if s > variants), variants + 256)
        for entry in range(variants, end, 4):
            try:
                at = read(entry, '<I')[0]
                tile = None
                for _ in range(2000):
                    command = read(at, '<i')[0]
                    if command < -12:
                        break  # past the last variant
                    if command >= 0:
                        frame = read(at + 4, '<i')[0]
                        if frame != -1 and tile is not None:
                            yield anim, tile, frame
                        at += 8
                        continue
                    if command == -1:
                        tile = read(at + 4, '<i')[0]
                    if command in (-3, -4, -9):
                        break
                    at += 4*WORDS[command]
            except KeyError:
                break


def paste(canvas, x, y, image):
    area = canvas[y:y + image.shape[0], x:x + image.shape[1]]
    image = image[:area.shape[0], :area.shape[1]]
    area[area == 0] = image[area == 0]


count, wrong = 0, Counter()
for anim, tile, frame in sorted(set(shown())):
    if tile < 0:
        continue  # 256 colors, handled by the screens that use them
    _, start, parts, w, h, _, _ = read(read(sizes + 4*anim, '<I')[0] + 12*frame, '<BBHHHhh')
    wanted, drawn = np.zeros((2, h + 64, w + 64), np.uint8)
    for i in range(parts):
        x, y, attr, _, name = read(read(pieces + 4*anim, '<I')[0] + 10*(start + i), '<hhHHH')
        x, y, key = x & 511, y & 255, tile + (name & 1023)
        sw, sh = SHAPES[attr >> 6 & 3][attr >> 13 & 3]
        piece = tiles[key:key + sw*sh//64].reshape(sh//8, sw//8, 8, 8).swapaxes(1, 2).reshape(sh, sw)
        piece = piece[::-1 if attr & 0x1000 else 1, ::-1 if attr & 0x800 else 1]
        paste(wanted, x, y, piece)
        if key in records:
            whole = parts > 1 and i == 0
            paste(drawn, 0 if whole else x, 0 if whole else y, records[key])
    count += 1
    if (wanted != drawn).any():
        wrong[anim] += 1
assert count > 7000 and not wrong, (count, wrong)
print(f'{count} animation frames match their offline records')
