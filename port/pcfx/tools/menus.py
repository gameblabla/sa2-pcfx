"""Pack Time Attack, Multiplayer Mode Select, and Options sprites into build/menus.bin."""
from math import cos, pi, sin
from pathlib import Path
from struct import iter_unpack, pack, unpack_from
import re
from pack import color
from objects import patterns
from PIL import Image


archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))

MENU_SPECS = [
    ('timeattack',  (1057, 1058, 1059, 1060, 1061, 1062)),
    ('multiplayer', (1073, 1094, 1095, 1096, 1097, 1098)),
]
# The language picker previews all six headers. The rest of the text
# follows the profile language, one VDC bank at a time.
for lang in range(6):
    common = {950, 952, 953, 954, 955, 957, 958, 962, 963, 1119, *range(995, 1000), *range(1010, 1015)}
    local = range(950, 962) if not lang else range(974 + lang, 1029 + lang, 5)
    MENU_SPECS.append((f'options{lang}', sorted(common.union(local))))
MENU_SPECS += [
    ('records', (950, 959, 962, *range(1015, 1020), 1047, 1048, 1049, 1050, 1063, 1064, 1065)),
    ('sound', (*range(965, 975), *range(1030, 1044), 1119)),
]
# The Time Attack lobby, a bank per character in SA2's order: the runner
# standing and running, Cream's Cheese, and the choices in all six languages.
LOBBY_BANK = len(MENU_SPECS)
LOBBY_CHARACTERS = ((0, 9), (91, 100), (182, 191), (273, 282), (364, 373))
# Animation 9 variant 3 and its counterparts only show these frames.
LOBBY_FRAMES = {9: range(24, 32), 100: range(33, 45), 191: range(33, 44),
                282: range(24, 32), 373: range(35, 46)}
for character, (stand, run) in enumerate(LOBBY_CHARACTERS):
    cheese = (455, 456) if character == 1 else ()
    MENU_SPECS.append((f'lobby{character}', (stand, run, *cheese, *range(1051, 1057))))


# The GBA cuts these backdrops with a window that sweeps into place, computed
# line by line. Here every step of the sweep is a ready-made KING map.
WEDGES = {
    # name: angle of step n in 1/1024 turns, whether it hangs from the top
    'timeattack': (lambda n: 700 + n*20, False),
    'multiplayer': (lambda n: 320 - n*20, True),
}
WEDGE_STEPS = 17 # The last one covers the whole screen, for the fade in.


def wedge_edges(name, step):
    """Right edge of the colored side on each of the 240 lines."""
    angle, top = WEDGES[name]
    if step == WEDGE_STEPS - 1:
        return [256]*240

    def slope(n):
        a = angle(n)*pi/512
        # Same rounding as ScreenMask_Right_Origin*().
        return int((round(cos(a)*16384)*15 >> 2) / (round(sin(a)*16384) >> 6))

    # The 240x160 picture sits at 8,40. Carry its final edge on to the end
    # of the taller screen, and turn the others around that point.
    way = 1 if top else -1
    pivot = 108*256 - way*40*slope(0)
    lines = range(1, 241) if top else range(240, 0, -1)
    return [min(256, max(0, pivot + way*slope(step)*n >> 8)) for n in lines]


def wedge_maps(name):
    tiles, bats = {bytes(32): 0}, []
    for step in range(WEDGE_STEPS):
        edges = wedge_edges(name, step)
        edges += edges[-1:]*16
        for top in range(0, 256, 8):
            for left in range(0, 256, 8):
                tile = b''.join(
                    pack('<H', int(''.join('1' if x < edges[y] else '0' for x in range(start, start+4)), 16))
                    for y in range(top, top+8) for start in (left, left+4))
                bats.append(tiles.setdefault(tile, len(tiles)))
    return pack(f'<{len(bats)}H', *bats) + b''.join(tiles)


def menu_layers(anim, frame, width, options):
    # VDC1 draws values and cursors in front of the wide VDC0 rows.
    row = anim == 956 or 975 <= anim <= 979
    back = (row or (anim == 953 and frame < 6) or (anim == 954 and frame in (0, 7))
            or ((anim == 957 or 1005 <= anim <= 1009) and frame < 4)
            or anim in (969, 972, 974))
    idle = 15 if row else 14 if options and (back or width == 64) else 0
    return (back << 7) | idle


def menu_images(anim, options):
    if anim == 969:
        # Extend the title disc through the PC-FX margins. Continue the
        # lower arc to the left and reflect the right rim above its center.
        with Image.open('../../graphics/sa2/obj_tiles/4bpp/anim_0969/f000.png') as source:
            disc = Image.new('P', (104, 104))
            disc.paste(source, (8, 40))
            for x in range(8):
                for y in range(40, 104):
                    disc.putpixel((x, y), disc.getpixel((8, min(103, y + (9-x)//2))))
            for y in range(40):
                src = max(40, 64-y)
                disc.paste(disc.crop((0, src, 104, src+1)), (0, y))
        yield 0, next(r[1] for r in records if r[3] == anim), *disc.size, patterns(disc)
        return
    if anim == 974:
        # GBA rotates one padded 40x40 quadrant about its bottom right.
        # Bake the full speaker and beat sizes for the VDC.
        with Image.open('../../graphics/sa2/obj_tiles/4bpp/anim_0974/f000.png') as source:
            quarter = source.crop((0, 0, 40, 40))
        circle = Image.new('P', (80, 80))
        for turn, xy in enumerate(((0, 0), (40, 0), (40, 40), (0, 40))):
            circle.paste(quarter.rotate(-90 * turn), xy)
        off = next(r[1] for r in records if r[3] == anim)
        for frame, size in enumerate((80, 88, 96)):
            yield frame, off, size, size, patterns(circle.resize((size, size), Image.Resampling.NEAREST))
        return
    for frame, (_, off, size, _, w, h, _) in enumerate(r for r in records if r[3] == anim):
        if options and anim == 1119 and not 16 <= frame <= 25:
            continue
        if anim in LOBBY_FRAMES and frame not in LOBBY_FRAMES[anim]:
            continue
        yield frame, off, w, h, archive[off + 32:off + 32 + size]


def idle_row_palette(number):
    lines = Path(f'../../graphics/sa2/obj_palettes/pal_{number}.pal').read_text().splitlines()
    # Increase idle label contrast on the blue checks.
    colors = lines[3:19]
    colors[6] = '8 32 64'
    colors[7] = '12 44 76'
    colors[15] = '104 211 228' if number == 698 else '80 181 208'
    return [color(line) for line in colors]


def pack_menu(anims, options=False, lobby=False):
    palettes = {}

    def pal_id(offset):
        return palettes.setdefault(archive[offset:offset + 32], len(palettes))

    frame_raw = []
    for anim in anims:
        for var, off, w, h, image in menu_images(anim, options):
            pal = pal_id(off)
            cw, ch = (w + 15) // 16, (h + 15) // 16
            grid = [[image[(r * cw + c) * 128:(r * cw + c + 1) * 128]
                     for c in range(cw)] for r in range(ch)]
            used = [[False] * cw for _ in range(ch)]
            items = []
            for r in range(ch):
                for c in range(cw - 1):
                    if used[r][c] or used[r][c + 1]:
                        continue
                    if any(grid[r][c]) and any(grid[r][c + 1]):
                        items.append(('P', (grid[r][c], grid[r][c + 1]), c * 16, r * 16))
                        used[r][c] = used[r][c + 1] = True
            for r in range(ch):
                for c in range(cw):
                    if not used[r][c] and any(grid[r][c]):
                        items.append(('S', grid[r][c], c * 16, r * 16))
            frame_raw.append((anim, var, w, h, pal, items))

    pmap, smap = {}, {}
    pats = []
    for _, _, _, _, _, items in frame_raw:
        for kind, data, _, _ in items:
            if kind == 'P' and data not in pmap:
                if len(pats) % 2:
                    pats.append(bytes(128))
                pmap[data] = len(pats)
                for tile in data:
                    if any(tile):
                        smap.setdefault(tile, len(pats))
                    pats.append(tile)
    for _, _, _, _, _, items in frame_raw:
        for kind, data, _, _ in items:
            if kind == 'S' and data not in smap:
                smap[data] = len(pats)
                pats.append(data)

    assert len(pats) <= 1020, f'menu patterns overflow: {len(pats)}'
    assert len(palettes) <= 16, f'menu palettes overflow: {len(palettes)}'

    frames_out, pieces_out = [], []
    for anim, var, w, h, pal, items in frame_raw:
        first = len(pieces_out)
        for kind, data, x, y in items:
            if kind == 'P':
                pieces_out.append((pmap[data], x, y, 1))
            else:
                pieces_out.append((smap[data], x, y, 0))
        frames_out.append((anim, var, w, h, first, len(pieces_out) - first, pal))

    pal_block = b''.join(palettes)
    if options:
        # Animation 964 supplies two idle palettes without graphics.
        assert len(palettes) <= 14
        pal_block = pal_block.ljust(14 * 32, b'\0')
        for number in (698, 699):
            pal_block += pack('<16H', *idle_row_palette(number))
    elif lobby:
        # Choices that are not selected use a second palette.
        assert len(palettes) <= 15
        lines = Path('../../graphics/sa2/obj_palettes/pal_711.pal').read_text().splitlines()
        pal_block = pal_block.ljust(15 * 32, b'\0') + pack('<16H', *(color(line) for line in lines[3:19]))
    pal_block = pal_block.ljust(512, b'\0')
    frame_data = b''.join(pack('<HHHHHHBB', a, v, w, h, f, c, p, menu_layers(a, v, w, options))
                          for a, v, w, h, f, c, p in frames_out)
    piece_data = b''.join(pack('<HBBBB', p, x, y, cg, 0) for p, x, y, cg in pieces_out)
    header = pack('<4I', len(frames_out), len(pieces_out), len(pats) * 128, 0)
    desc = header + frame_data + piece_data
    desc += bytes(-len(desc) % 4)
    assert len(desc) <= 16384, f'menu desc overflow: {len(desc)}'
    pat_bytes = b''.join(pats)
    blob = pal_block + desc + pat_bytes
    blob += bytes(-len(blob) % 2048)
    return blob, len(frames_out), len(pieces_out), len(desc), len(pat_bytes), len(pats)


def solid_color(name):
    """The one color of a backdrop that the GBA draws as a tilemap."""
    sector = int(re.search(r'\{ (\d+), \d+ \}, /\* ' + name + r' \*/', Path('build/screens.h').read_text())[1])
    data = Path('build/screens.bin').read_bytes()[sector*2048:]
    w, h, _, size = unpack_from('<4I', data)
    colors = unpack_from('<256H', data, 32)
    tiles = data[544 + w*h*2:][:size]
    used = {colors[(entry >> 12)*16 + pixel]
            for entry in set(unpack_from(f'<{w*h}H', data, 544))
            for byte in tiles[(entry & 0xfff)*32:][:32] for pixel in (byte & 15, byte >> 4)}
    assert len(used) == 1, f'{name} is not a solid color'
    return used.pop()


# Letters cut from the decomp's English Options art: anim, frame, left, right.
TITLE_GLYPHS = {
    'A': (995, 0, 111, 122), 'C': (995, 0, 51, 61), 'D': (985, 2, 121, 131), 'E': (995, 0, 17, 26),
    'I': (1020, 2, 19, 23), 'M': (1020, 2, 24, 36), 'S': (995, 0, 5, 16), 'T': (995, 0, 62, 74),
    'U': (987, 3, 84, 95), 'V': (987, 3, 60, 71),
}
ROW_GLYPHS = {
    'A': (975, 0, 28, 38), 'B': (975, 4, 9, 18), 'C': (975, 4, 74, 84), 'D': (975, 0, 74, 84),
    'E': (975, 0, 48, 58), 'F': (975, 4, 105, 113), 'H': (976, 5, 140, 150), 'I': (975, 4, 114, 117),
    'L': (975, 0, 19, 28), 'M': (975, 2, 22, 32), 'N': (975, 4, 94, 104), 'O': (975, 4, 84, 94),
    'P': (975, 0, 9, 18), 'R': (975, 0, 58, 68), 'T': (975, 6, 65, 75), 'U': (975, 4, 19, 29),
    'Y': (975, 0, 38, 48),
}
# SA2 never writes these in this lettering. Same strokes and shading.
ROW_DRAWN = {
    'G': ('..777777..', '.76666667.', '766a..a667', '766.......', '766..7777.',
          '766..6666.', '766....667', '766a..a667', '.76666667.', '..e9999e..'),
    'W': ('977....779', 'c66....66c', '.66....66.', '.66.77.66.', '.66.66.66.',
          '.66.66.66.', '.66666666.', '.666aa666.', 'c66a..a66c', 'c9e....e9c'),
    '.': ('', '', '', '', '', '', '', '77', '66', 'ee'),
    'X': ('977c..c779', 'c667bb766c', '.a667766a.', '..a6666a..', '...7667...',
          '...7667...', '..a6666a..', '.a667766a.', 'c667bb766c', 'c99e..e99c'),
    '-': ('', '', '', '', '777777', '666666'),
}


def art(anim, frame):
    with Image.open(f'../../graphics/sa2/obj_tiles/4bpp/anim_{anim:04d}/f{frame:03d}.png') as source:
        return source.copy()


def options_backdrop():
    """The Options screen as PcfxMenuEnter lays it out. Colors 8-15 of one bank."""
    sector = int(re.search(r'\{ (\d+), \d+ \}, /\* _options_bg0 \*/', Path('build/screens.h').read_text())[1])
    data = Path('build/screens.bin').read_bytes()[sector*2048:]
    w, h = unpack_from('<2I', data)
    entries = unpack_from(f'<{w*h}H', data, 544)
    assert {entry >> 12 for entry in entries} == {14}
    screen = Image.new('P', (256, 240))
    for y in range(240):
        row = y//8 - 5
        row += 12 if row < 0 else -12 if row >= h else 0
        for x in range(256):
            entry = entries[row*w + min(max(x//8 - 1, 0), w - 1)]
            word, = unpack_from('<H', data, 544 + w*h*2 + (entry & 4095)*32 + y%8*4 + x%8//4*2)
            screen.putpixel((x, y), word >> 12 - x%4*4 & 15)
    return screen, unpack_from('<16H', data, 32 + 14*32)


# One BAT palette for each part. The two rows trade palettes for the highlight.
TITLE_BANK, ROW_BANK, PROMPT_BANK, BOOT_BANKS = 0, 1, 3, 4
ROW_TOP, PROMPT_TOP = 80, 136


def draw_title(screen, text, x, y):
    """Orange letters with the outline of the OPTIONS heading, on its white band."""
    core = set()
    for char in text:
        if char == ' ':
            x += 7
            continue
        anim, frame, left, right = TITLE_GLYPHS[char]
        glyph = art(anim, frame)
        for gy in range(16):
            for gx in range(left, right):
                pixel = glyph.getpixel((gx, gy))
                if 6 <= pixel <= 10:
                    screen.putpixel((x + gx - left, y + gy), pixel - 4)
                    core.add((x + gx - left, y + gy))
        x += right - left + 2
    outline = {(px + dx, py + dy) for px, py in core for dx in (-1, 0, 1) for dy in (-1, 0, 1)} - core
    edge = {(px + dx, py + dy) for px, py in outline
            for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1))} - core - outline
    for points, pixel in (outline, 1), (edge, 7):
        for point in points:
            # Everything around the heading must be the band.
            assert screen.getpixel(point) == 15, (text, point)
            screen.putpixel(point, pixel)


def draw_row(screen, text, top, center=False):
    """A 200 pixel Options bar. Color 15 is the bar and 6-14 the lettering."""
    for y in range(top + 2, top + 14):
        for x in range(40, 240):
            screen.putpixel((x, y), 15)
    x = 49
    if center:
        x = 140 - sum(6 if c == ' ' else len(ROW_DRAWN[c][-1]) if c in ROW_DRAWN
                      else ROW_GLYPHS[c][3] - ROW_GLYPHS[c][2] + (c == 'I') for c in text) // 2
    for char in text:
        if char == ' ':
            x += 6
            continue
        if char in ROW_DRAWN:
            rows = ROW_DRAWN[char]
            width = max(map(len, rows))
            pixels = {(gx, gy + 3): int(v, 16) for gy, row in enumerate(rows) for gx, v in enumerate(row) if v != '.'}
        else:
            anim, frame, left, right = ROW_GLYPHS[char]
            glyph, width = art(anim, frame), right - left
            pixels = {(gx, gy): glyph.getpixel((left + gx, gy)) for gy in range(3, 13) for gx in range(width)}
        for (gx, gy), pixel in pixels.items():
            screen.putpixel((x + gx, top + gy), pixel)
        x += width + (char in 'IX-') # The narrow cuts carry no side bearing.


def boot_screen(title, rows):
    """A boot choice in the style of the Options menu, on one KING plane."""
    screen, checks = options_backdrop()
    banks = [0]*30
    draw_title(screen, title, 20, 48)
    # Four check colors make room for the lettering below the band.
    for y in range(ROW_TOP - 8, 240):
        for x in range(256):
            pixel = screen.getpixel((x, y))
            assert 8 <= pixel <= 11
            screen.putpixel((x, y), pixel - 7)
    for i, text in enumerate(rows):
        top = ROW_TOP + 16*i
        draw_row(screen, text, top)
        banks[top//8:top//8 + 2] = [ROW_BANK + i]*2

    # A:OK, with the PC-FX button's name in the circle.
    prompt = art(1010, 0).crop((0, 0, 33, 17))
    for y, row in enumerate(('1111', 'ffff', '1ff1', '1ff1', 'ffff', '1111'), 8):
        for x, pixel in enumerate(row, 3):
            prompt.putpixel((x, y), int(pixel, 16))
    # Drop the yellow fringe around the circle.
    for y in range(16):
        for x in range(10):
            if prompt.getpixel((x, y)) in (6, 7, 8, 12, 13, 14):
                prompt.putpixel((x, y), 0)
    # The original strokes are teal with a yellow fringe, which fades into the
    # checks. Fill them with its yellow and outline them like the headings.
    for y in range(16):
        for x in range(10, 33):
            prompt.putpixel((x, y), {9: 12, 6: 12, 7: 8}.get(prompt.getpixel((x, y)), 0))
    # Without the shading the small K looks like an H.
    for y, row in enumerate(('cc..cc.', 'cc.cc..', 'cccc...', 'ccc....', 'ccc....', 'cccc...', 'cc.cc..', 'cc..cc.'), 8):
        for x, pixel in enumerate(row, 25):
            prompt.putpixel((x, y), 12 if pixel == 'c' else 0)
    lit = {(x, y) for y in range(16) for x in range(10, 33) if prompt.getpixel((x, y))}
    for x, y in {(x + dx, y + dy) for x, y in lit for dx in (-1, 0, 1) for dy in (-1, 0, 1)} - lit:
        if 10 <= x < 33 and y < 17:
            prompt.putpixel((x, y), 1)
    colors = prompt.getpalette()
    used = sorted(set(prompt.tobytes()) - {0})
    assert len(used) <= 11
    for y in range(17):
        for x in range(33):
            if pixel := prompt.getpixel((x, y)):
                screen.putpixel((112 + x, PROMPT_TOP + y), 5 + used.index(pixel))
    banks[PROMPT_TOP//8:PROMPT_TOP//8 + 3] = [PROMPT_BANK]*3
    for y in range(ROW_TOP//8 - 1, 30):
        banks[y] = banks[y] or PROMPT_BANK

    def ramp(image, first, last):
        rgb = image.getpalette()
        return [color(' '.join(map(str, rgb[i*3:i*3 + 3]))) for i in range(first, last + 1)]

    heading, bar = art(995, 0), art(975, 0)
    # Entry 0 is also the backdrop: black while the layers are off.
    palettes = [[0x0088, ramp(heading, 1, 1)[0], *ramp(heading, 6, 10), ramp(heading, 4, 4)[0], *checks[8:]]]
    palettes.append([0, *checks[8:12], 0, *ramp(bar, 6, 15)])
    palettes.append([0, *checks[8:12], 0, *idle_row_palette(698)[6:]])
    palettes.append([0, *checks[8:12], *(color(' '.join(map(str, colors[i*3:i*3 + 3]))) for i in used)])
    assert len(palettes) == BOOT_BANKS
    palette = [entry for bank in palettes for entry in bank + [0]*(16 - len(bank))]
    assert len(palette) == BOOT_BANKS*16
    tiles, bat = {}, []
    for y in range(0, 240, 8):
        for x in range(0, 256, 8):
            pixels = screen.crop((x, y, x+8, y+8)).tobytes()
            tile = pack(
                '<16H', *(sum(pixels[i+j] << (12-4*j) for j in range(4)) for i in range(0, 64, 4)))
            bat.append(banks[y//8] << 12 | tiles.setdefault(tile, len(tiles)))
    return pack(f'<{len(palette)}H960H', *palette, *bat) + b''.join(tiles)


def loading_screen():
    """One bar on the Options backdrop, for the reads before the opening."""
    screen, checks = options_backdrop()
    banks = [0]*30
    top = 112
    for y in range(240):
        for x in range(256):
            # No heading here: the checks repeat every 48 lines and cover its band.
            pixel = screen.getpixel((x, y))
            sy = y
            while not 8 <= pixel <= 11:
                sy += 48
                pixel = screen.getpixel((x, sy))
            screen.putpixel((x, y), pixel - 7)
    draw_row(screen, 'NOW LOADING...', top, center=True)
    banks[top//8:top//8 + 2] = [1]*2
    bar = art(975, 0).getpalette()
    ramp = [color(' '.join(map(str, bar[i*3:i*3 + 3]))) for i in range(6, 16)]
    # Entry 0 is also the backdrop: black, where an empty word would be green.
    palettes = [[0x0088, *checks[8:12]], [0, *checks[8:12], 0, *ramp]]
    palette = [entry for bank in palettes for entry in bank + [0]*(16 - len(bank))]
    tiles, bat = {}, []
    for y in range(0, 240, 8):
        for x in range(0, 256, 8):
            pixels = screen.crop((x, y, x+8, y+8)).tobytes()
            tile = pack(
                '<16H', *(sum(pixels[i+j] << (12-4*j) for j in range(4)) for i in range(0, 64, 4)))
            bat.append(banks[y//8] << 12 | tiles.setdefault(tile, len(tiles)))
    return pack(f'<{len(palette)}H960H', *palette, *bat) + b''.join(tiles), len(palette)


def build():
    all_blob = bytearray()
    table = []
    for name, anims in MENU_SPECS:
        blob, nframes, npieces, desc_bytes, pat_bytes, npats = pack_menu(
            anims, name.startswith("options"), name.startswith("lobby"))
        wedge = len(blob)
        if name in WEDGES:
            blob += wedge_maps(name)
        wedge_bytes = len(blob) - wedge
        blob += bytes(-len(blob) % 2048)
        assert len(blob) <= 0x54000
        sec = len(all_blob) // 2048
        all_blob.extend(blob)
        table.append(f'    {{ {sec}, {len(blob)}, {desc_bytes}, {pat_bytes}, {wedge}, {wedge_bytes} }}, /* {name}: {nframes}f {npats}p */')
        print(f'menu {name}: {nframes} frames, {npieces} pieces, {npats} VDC1 patterns, {len(blob)} bytes')
    storage = boot_screen('SAVE DATA', ('INTERNAL MEMORY', 'FX-BMP CARD'))
    storage_sector = len(all_blob) // 2048
    all_blob += storage + bytes(-len(storage) % 2048)
    music = boot_screen('MUSIC', ('CD-DA', 'CHIPTUNE'))
    music_sector = len(all_blob) // 2048
    all_blob += music + bytes(-len(music) % 2048)
    loading, loading_colors = loading_screen()
    loading_sector = len(all_blob) // 2048
    all_blob += loading + bytes(-len(loading) % 2048)
    Path('build/menus.bin').write_bytes(all_blob)
    Path('build/menus.h').write_text(
        f'enum {{ LOBBY_BANK = {LOBBY_BANK} }};\n'
        f'enum {{ MUSIC_SECTOR = {music_sector}, MUSIC_BYTES = {len(music)} }};\n'
        f'enum {{ LOADING_SECTOR = {loading_sector}, LOADING_BYTES = {len(loading)}, LOADING_COLORS = {loading_colors} }};\n'
        f'enum {{ BOOT_ROW_BANK = {ROW_BANK}, BOOT_COLORS = {BOOT_BANKS*16} }};\n'
        f'enum {{ STORAGE_SECTOR = {storage_sector}, STORAGE_BYTES = {len(storage)} }};\n'
        'static const struct { unsigned sector, bytes, desc_bytes, pat_bytes, wedge, wedge_bytes; } menu_banks[] = {\n'
        + '\n'.join(table) + '\n};\n'
        + f'enum {{ MENU_WHITE = {solid_color("_ta_and_mp_white_bg")}, '
        f'MENU_GREEN = {solid_color("_ta_orange_bg")}, MENU_ORANGE = {solid_color("_mp_orange_bg")}, MENU_WEDGE_STEPS = {WEDGE_STEPS} }};\n'
    )


if __name__ == '__main__':
    build()
