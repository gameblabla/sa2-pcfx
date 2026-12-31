"""Cover a sprite frame with as few 16x16 cells and SAT entries as possible.

The source art sits on the GBA's 8 pixel tiles, so a 24 pixel ball fills four
VDC cells on the plain grid even when 16 pixels hold it. Every cell costs one of
the 16 fetches its lines have, and VDC patterns can go anywhere in the frame.
"""
from functools import lru_cache

import numpy as np

# Pattern flag, cells across, cells down, the fewest that must have pixels.
SHAPES = ((0x5000, 2, 4, 6), (0x1000, 2, 2, 3), (0x2000, 2, 1, 2))
EMPTY = bytes(128)


def pixels(cells, w, h):
    """Color indices of a frame stored as 16x16 VDC cells in raster order."""
    cols, rows = (w + 15)//16, (h + 15)//16
    planes = np.frombuffer(cells, '<u2').reshape(rows, cols, 4, 16)
    bits = planes[..., None] >> np.arange(15, -1, -1) & 1
    cell = (bits << np.arange(4)[:, None, None]).sum(2).astype(np.uint8)
    return cell.swapaxes(1, 2).reshape(rows*16, cols*16)


def cell_at(image, x, y):
    part = np.zeros((16, 16), np.uint16)
    source = image[y:y + 16, x:x + 16]
    part[:source.shape[0], :source.shape[1]] = source
    planes = part[None] >> np.arange(4)[:, None, None] & 1
    return (planes << np.arange(15, -1, -1)).sum(2).astype('<u2').tobytes()


def grid(solid, x0, y0):
    return {(x, y) for y in range(y0, solid.shape[0], 16) for x in range(x0, solid.shape[1], 16)
            if solid[y:y + 16, x:x + 16].any()}


def spans(line):
    """Fewest 16 pixel spans over the set entries of a line."""
    at, found = 0, []
    while line[at:].any():
        at += int(line[at:].argmax())
        found.append(at)
        at += 16
    return found


def rows_first(solid):
    return {(x, y) for y in spans(solid.any(1)) for x in spans(solid[y:y + 16].any(0))}


def merge(cells, wide):
    """Join neighbors into the wide shapes. Returns (flag, x, y, cells)."""
    left, found = set(cells), []
    for flag, w, h, least in SHAPES if wide else ():
        for x, y in sorted(left, key=lambda c: (c[1], c[0])):
            block = [(x + 16*i, y + 16*j) for j in range(h) for i in range(w)]
            if (x, y) in left and sum(c in left for c in block) >= least:
                # A cell may be empty, but never one that another piece draws.
                if any(c not in left and c in cells for c in block):
                    continue
                left -= set(block)
                found.append((flag, x, y, block))
    return found + [(0, x, y, [(x, y)]) for x, y in left]


@lru_cache(None)
def tile(cells, w, h, wide):
    """Pieces of a frame as (flag, x, y, patterns), in raster order."""
    image = pixels(cells, w, h)
    solid = image != 0
    if not solid.any():
        return ()
    top, left = int(solid.any(1).argmax()), int(solid.any(0).argmax())
    turned = {(x, y) for y, x in rows_first(solid.T)}
    layouts = [grid(solid, 0, 0), grid(solid, left, top), grid(solid, left, 0), grid(solid, 0, top),
               rows_first(solid), turned]
    best = None
    for layout in layouts:
        pieces = merge(layout, wide)
        # Fetches matter most. Keep the shared source grid unless one is saved.
        cost = 2*sum(len(p[3]) for p in pieces) + len(pieces)
        if best is None or cost < best[0]:
            best = cost, pieces
    return tuple((flag, x, y, tuple(cell_at(image, *c) for c in block))
                 for flag, x, y, block in sorted(best[1], key=lambda p: (p[2], p[1])))
