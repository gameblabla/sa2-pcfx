"""Pack the title and opening intro UI/sprite variants into native SATB pattern order."""
from pathlib import Path
from waves import waves
from struct import iter_unpack, pack, unpack_from
import re
from pack import decode_vdc_frame, encode_vdc_pieces

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))
patterns = bytearray()
pat_map = {}
palettes = {}
frames = []
pieces = []

def add_frame(anim, variant, width, height, palette, cells):
    pal = palettes.setdefault(palette, len(palettes))
    first = len(pieces)
    for x, y, chunk in cells:
        if chunk not in pat_map:
            pat_map[chunk] = len(patterns) // 128
            patterns.extend(chunk)
        pieces.append((pat_map[chunk], x, y))
    frames.append(f'    {{ {anim}, {variant}, {width}, {height}, {first}, {len(pieces)-first}, {pal} }},')


# The port's credit joins the copyright notice, above "Licensed by Nintendo" and
# drawn as that is: dark strokes, a white rim and a soft edge.
CREDIT, CREDIT_RIGHT, CREDIT_ROWS = 'PC-FX port by gameblabla', 232, 8
GLYPHS = {
    'P': '####. #...# #...# ####. #.... #.... #.... ..... .....',
    'C': '.###. #...# #.... #.... #.... #...# .###. ..... .....',
    'F': '##### #.... #.... ####. #.... #.... #.... ..... .....',
    'X': '#...# #...# .#.#. ..#.. .#.#. #...# #...# ..... .....',
    '-': '... ... ... ### ... ... ... ... ...',
    'p': '..... ..... ####. #...# #...# #...# ####. #.... #....',
    'o': '..... ..... .###. #...# #...# #...# .###. ..... .....',
    'r': '.... .... #.## ##.. #... #... #... .... ....',
    't': '.#. .#. ### .#. .#. .#. .## ... ...',
    'b': '#.... #.... ####. #...# #...# #...# ####. ..... .....',
    'y': '..... ..... #...# #...# #...# .#.#. ..#.. ..#.. .#...',
    'g': '..... ..... .#### #...# #...# #...# .#### ....# .###.',
    'a': '.... .... ###. ...# .### #..# .### .... ....',
    'm': '..... ..... ####. #.#.# #.#.# #.#.# #.#.# ..... .....',
    'e': '..... ..... .###. #...# ##### #.... .###. ..... .....',
    'l': '# # # # # # # . .',
    ' ': '.. .. .. .. .. .. .. .. ..',
}


def add_credit(pixels, width, height):
    """CREDIT_ROWS more rows on top, the last strokes just above the notice."""
    ink, x = set(), 0
    for letter in CREDIT:
        rows = GLYPHS[letter].split()
        ink |= {(x + i, y) for y, row in enumerate(rows) for i, dot in enumerate(row) if dot == '#'}
        x += len(rows[0]) + 1
    left, top = CREDIT_RIGHT - x, CREDIT_ROWS - 1
    out = bytearray(CREDIT_ROWS * width) + bytearray(pixels)
    # Palette: 1 black, 2 white, 13 light grey.
    near = {(i + a, j + b) for i, j in ink for a in (-1, 0, 1) for b in (-1, 0, 1)}
    edge = {(i + a, j + b) for i, j in near for a, b in ((-1, 0), (1, 0), (0, -1), (0, 1))}
    for points, color in ((edge, 13), (near, 2), (ink, 1)):
        for i, j in points:
            at = (top + j) * width + left + i
            if color != 13 or not out[at]:
                out[at] = color
    return bytes(out), height + CREDIT_ROWS


for anim in (830, 831, 832, 868, *range(874, 879)):
    variant = 0
    for _, offset, size, number, width, height, _ in records:
        if number != anim:
            continue
        palette = archive[offset:offset+32]
        pixels = decode_vdc_frame(archive, offset, size, width, height)
        if anim == 830:
            pixels, height = add_credit(pixels, width, height)
        if anim == 832:
            # CreateLensFlareAnimation uses the final graphic twice, at
            # two different scales. Preserve the pivot at the center.
            for x in ((20,), (36,), (52,), (68,), (92,), (124,), (148,180))[variant]:
                scale = 2*x + 176
                w, h = width*scale//256, height*scale//256
                scaled = bytes(pixels[(y*height//h)*width+i*width//w]
                               for y in range(h) for i in range(w))
                add_frame(anim, variant, w, h, palette, encode_vdc_pieces(scaled, w, h))
                variant += 1
        else:
            add_frame(anim, variant, width, height, palette, encode_vdc_pieces(pixels, width, height))
            variant += 1

# KING composites its planes before Tetsu. Put the two fading credits
# on VDC so Tetsu can blend them against the live wave pixels.
screens = Path('build/screens.bin').read_bytes()
index = Path('build/screens.h').read_text()
for screen in (96, 97):
    sector = int(re.search(rf'\[{screen}\] = {{ (\d+),', index)[1])
    data = screens[sector*2048:]
    assert unpack_from('<3I', data) == (30, 20, 4)
    bat = unpack_from('<600H', data, 544)
    bank, = {v >> 12 for v in bat}
    palette = data[32+bank*32:64+bank*32]
    words = unpack_from('<%dH' % (unpack_from('<I', data, 12)[0]//2), data, 1744)
    pixels = bytes((words[(bat[y//8*30+x//8]&4095)*16 + y%8*2+x%8//4] >> (12-x%4*4)) & 15
                   for y in range(160) for x in range(240))
    cells = encode_vdc_pieces(pixels, 240, 160)
    assert len(cells) <= 64
    add_frame(screen, 0, 240, 160, palette, cells)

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

Path('build/title.bin').write_bytes(blob + waves())
Path('build/title.h').write_text(
    f'#define TITLE_BYTES {len(blob)}\n'
    f'#define TITLE_PIECE_OFFSET 512\n'
    f'#define TITLE_PAT_OFFSET {pat_offset}\n'
    f'#define TITLE_PAT_BYTES {len(patterns)}\n'
    'static const struct { u16 anim, variant, w, h, first, count, pal; } labels[] = {\n'
    + '\n'.join(frames) + '\n};\n'
)
