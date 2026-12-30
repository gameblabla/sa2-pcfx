"""Pack the title and opening intro UI/sprite variants into native SATB pattern order."""
from pathlib import Path
from struct import iter_unpack, pack

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
patterns = bytearray()
pat_map = {}
palettes = {}
frames = []
pieces = []

for anim in (830, 831, 832, 868, *range(874, 879)):
    variant = 0
    for _, offset, size, number, width, height, _ in records:
        if number != anim:
            continue
        palette = archive[offset:offset+32]
        pal = palettes.setdefault(palette, len(palettes))
        first_piece = len(pieces)
        cols = (width + 15) // 16
        for i in range(size // 128):
            chunk = archive[offset+32+i*128:offset+32+(i+1)*128]
            if not any(chunk):
                continue
            pat_idx = pat_map.get(chunk)
            if pat_idx is None:
                pat_idx = len(patterns) // 128
                pat_map[chunk] = pat_idx
                patterns += chunk
            row, col = divmod(i, cols)
            pieces.append((pat_idx, col * 16, row * 16))
        frames.append(f'    {{ {anim}, {variant}, {width}, {height}, {first_piece}, {len(pieces) - first_piece}, {pal} }},')
        variant += 1

assert len(patterns) <= 1020 * 128, len(patterns) // 128
assert len(palettes) <= 8, len(palettes)
piece_data = b''.join(pack('<HBB', p, x, y) for p, x, y in pieces)
colors = b''.join(palettes)
# Dim unselected labels using Tetsu's high luminance byte.
dim = b''.join(pack('<H', (v & 255) | ((v >> 9) << 8)) for v, in iter_unpack('<H', colors))
header = colors.ljust(256, b'\0') + dim.ljust(256, b'\0')
blob = header + piece_data
blob += bytes(-len(blob) % 4)
pat_offset = len(blob)
blob += patterns
blob += bytes(-len(blob) % 2048)

Path('build/title.bin').write_bytes(blob)
Path('build/title.h').write_text(
    f'#define TITLE_BYTES {len(blob)}\n'
    f'#define TITLE_PIECE_OFFSET 512\n'
    f'#define TITLE_PAT_OFFSET {pat_offset}\n'
    f'#define TITLE_PAT_BYTES {len(patterns)}\n'
    'static const struct { u16 anim, variant, w, h, first, count, pal; } labels[] = {\n'
    + '\n'.join(frames) + '\n};\n'
)
