"""Build the resident Tetsu palette, 64x64 KING BG3 BAT and patterns."""
from struct import pack, unpack_from
from pack import color
from terrain import terrain_bank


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


def scenery_bank(data, base, bg, root, foreground):
    def palette(directory):
        lines = (directory / 'palette.pal').read_text().splitlines()[3:]
        assert len(lines) == 256, directory
        return lines

    colors = palette(root / 'tilemaps/fg')
    bat = [0] * 4096
    patterns = bytes(32)
    if bg:
        width, height, _, tiles, size, _, _, grid = unpack_from('<HH6I', data, bg-base)
        assert width == 32 and 0 < height <= 64
        assert base <= grid <= base+len(data)-width*height*2
        assert base <= tiles <= base+len(data)-size
        entries = list(unpack_from(f'<{width*height}H', data, grid-base))
        if root.name == 'act_ta53':
            assert height == 20
            entries, height = extend_sky(entries), 30
        converted = terrain_bank(data[tiles-base:tiles-base+size], entries)
        lookup = unpack_from('<4096H', converted)
        patterns = converted[8192:]
        for i in range(4096):
            descriptor = entries[(i//64 % height)*width + i%width]
            bat[i] = (descriptor & 0xf000) | lookup[descriptor & 4095]
        source = root if root.parent.name == 'zone_final' else root.parent / 'act_1'
        sky = palette(source / 'tilemaps/bg')
        used = {d >> 12 for d in foreground}
        for bank in {d >> 12 for d in entries}:
            span = slice(bank*16, (bank+1)*16)
            assert bank not in used or colors[span] == sky[span], (root, bank)
            colors[span] = sky[span]
    assert len(patterns) <= 2048*32
    return pack('<I256H4096H', len(patterns), *map(color, colors), *bat) + patterns
