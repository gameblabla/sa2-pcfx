"""What the tests compare the converters' output (tools/gen) against: a second,
independent reading of the source art, in Python."""
from functools import lru_cache
from pathlib import Path
from struct import iter_unpack
import re
import subprocess

import numpy as np
from PIL import Image


def words(path):
    return [v for v, in iter_unpack('<H', path.read_bytes())]


def convert(image, descriptors, limit):
    pixels = Image.open(image)
    assert pixels.width == 8 and pixels.mode == 'L'
    tiles = bytes(15 - v // 17 for v in pixels.tobytes())
    patterns = {bytes(64): 0}
    entries = []
    for d in descriptors:
        base = (d & 1023) * 64
        flip = (7 if d & 1024 else 0) | (56 if d & 2048 else 0)
        tile = bytes(tiles[base + (i ^ flip)] for i in range(64))
        entries.append((d & 0xf000) | patterns.setdefault(tile, len(patterns)))
    if len(patterns) > limit:
        raise ValueError(f'{image}: {len(patterns)} patterns exceed {limit}')
    cg = [a << 12 | b << 8 | c << 4 | d for tile in patterns
          for a, b, c, d in iter_unpack('4B', tile)]
    return entries, cg


def color(line):
    r, g, b = map(int, line.split())
    y = (77*r + 150*g + 29*b) >> 8
    u = 128 + ((b-y)*144 >> 8)
    v = 128 + ((r-y)*182 >> 8)
    # Pick the closest legal RGB result after chroma quantization.
    best = float('inf')
    for a in range(max(0, u//16-2), min(16, u//16+4)):
        for b_index in range(max(0, v//16-2), min(16, v//16+4)):
            du, dv = (a-8)*16, (b_index-8)*16
            offsets = (1.402*dv, -0.344*du-0.714*dv, 1.772*du)
            lo, hi = max(0, 2-int(min(offsets))), min(255, 253-int(max(offsets)))
            if lo > hi:
                continue
            luma = min(hi, max(lo, round((r+g+b-sum(offsets))/3)))
            error = sum((luma+off-channel)**2 for off, channel in zip(offsets, (r,g,b)))
            if error < best:
                best = error
                word = luma << 8 | a << 4 | b_index
    return word


# True Area 53 has a 256x160 picture: the planet at the top, then stars. A copy
# of it below would show a second planet, so the other 80 lines are star rows
# in a new order, some of them mirrored. (source row, mirrored, columns moved)
STARS = ((17, 1, 5), (14, 0, 11), (19, 1, 19), (12, 0, 23), (16, 1, 13),
         (13, 1, 27), (18, 0, 9), (15, 1, 21), (12, 1, 3), (17, 0, 15))


def extend_sky(entries):
    rows = list(entries)
    for row, mirrored, moved in STARS:
        line = entries[row*32:row*32 + 32]
        if mirrored:
            line = [d ^ 0x400 for d in reversed(line)]
        rows += line[moved:] + line[:moved]
    return rows


def pixels(cells, w, h):
    """Color indices of a frame stored as 16x16 VDC cells in raster order."""
    cols, rows = (w + 15)//16, (h + 15)//16
    planes = np.frombuffer(cells, '<u2').reshape(rows, cols, 4, 16)
    bits = planes[..., None] >> np.arange(15, -1, -1) & 1
    cell = (bits << np.arange(4)[:, None, None]).sum(2).astype(np.uint8)
    return cell.swapaxes(1, 2).reshape(rows*16, cols*16)


def manifest():
    source = '../../graphics/sa2/obj_tiles_4bpp.inc'
    text = Path(source).read_text()
    if '#' in text:  # The web builder supplies it already preprocessed.
        text = subprocess.check_output(['cpp', '-P', '-DEUROPE', source], text=True)
    for line in text.split('.if ENABLE_DECOMP_CREDITS')[0].splitlines():
        if line.strip():
            yield (Path('../..') / re.fullmatch(r'\.incbin "([^"]+)"', line)[1]).with_suffix('.png')


# These animations keep all their square frames in one tall PNG.
STRIPS = (707, 714, 727, 848, 853, 854, 882)


def frames():
    for path in manifest():
        with Image.open(path) as image:
            assert image.mode == 'P' and image.getextrema()[1] < 16
            w, h = image.size
            assert not (w%8 or h%8)
            anim = int(path.parent.name[5:9])
            step = w if anim in STRIPS else h
            assert not h%step
            for y in range(0, h, step):
                yield anim, image.crop((0, y, w, y+step))


RATE = 15734


# HuC6230 / PC-FX ADPCM step table (identical to pcfxemu soundbox.c).
STEP_TABLE = [
    16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66,
    73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411,
    1552,
]


STEP_SHIFT = [-1, -1, -1, -1, 2, 4, 6, 8]
