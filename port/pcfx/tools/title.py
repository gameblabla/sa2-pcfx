"""Pack the title task's UI variants into native SATB pattern order."""
from pathlib import Path
from struct import iter_unpack, pack

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
patterns = bytearray()
palettes = {}
frames = []
for anim in (830, 868, *range(874, 879)):
    variant = 0
    for _, offset, size, number, width, height, _ in records:
        if number != anim:
            continue
        palette = archive[offset:offset+32]
        pal = palettes.setdefault(palette, len(palettes))
        frames.append(f'    {{ {anim}, {variant}, {width}, {height}, {len(patterns)//128}, {pal} }},')
        patterns += archive[offset+32:offset+32+size]
        variant += 1
assert len(patterns) <= 1020*128 and len(palettes) <= 8
colors = b''.join(palettes)
# Dim unselected labels using Tetsu's high luminance byte.
dim = b''.join(pack('<H', (v & 255) | ((v >> 9) << 8)) for v, in iter_unpack('<H', colors))
blob = colors.ljust(256, b'\0') + dim.ljust(256, b'\0') + patterns
blob += bytes(-len(blob) % 2048)
Path('build/title.bin').write_bytes(blob)
Path('build/title.h').write_text(f'#define TITLE_BYTES {len(blob)}\n'
    'static const struct { u16 anim, variant, w, h, first, pal; } labels[] = {\n'
    + '\n'.join(frames) + '\n};\n')
