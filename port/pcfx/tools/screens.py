"""Resolve the decomp's tilemap IDs once, then bank non-act screens individually."""
from functools import cache
from pathlib import Path
from struct import pack, unpack_from
import subprocess
import sys

from pack import color
from terrain import terrain_bank


@cache
def tetsu(rgb):
    return color(' '.join(str(((rgb >> shift) & 31)*255//31) for shift in (0, 5, 10)))


def stage_panel(data, symbols):
    # KING BG0 replaces the GBA window during the stage name hold.
    # Both black (1) and the character accent (2) must be opaque.
    tiles = {}
    bat = []
    for top in range(0, 256, 8):
        for left in range(0, 256, 8):
            tile = bytearray()
            for y in range(top, top+8):
                for start in (left, left+4):
                    word = 0
                    for x in range(start, start+4):
                        accent = y < 16 or y >= 192 + x*3//16
                        word = (word << 4) | (2 if accent else 1)
                    tile += pack('<H', word)
            bat.append(tiles.setdefault(bytes(tile), len(tiles)))
    colors = unpack_from('<5H', data, symbols['_sZoneLoadingCharacterColors'][0])
    return pack('<5H', *map(tetsu, colors)) + pack('<1024H', *bat) + b''.join(tiles)


def convert(data, address, symbols):
    w, h, anim, frames, delay, tiles, size, palette, offset, count, grid = unpack_from('<HHHBBIIIHHI', data, address)
    name = symbols[address][1]
    assert symbols[tiles][0] == size and symbols[palette][0] == 512
    assert (offset, count) == (0, 256)
    colors = [tetsu(v) for v in unpack_from('<256H', data, palette)]
    if name == '_intro_water':
        gradient = unpack_from('<176H', data, symbols['_sWavesBrightnessPalette'][0])
        for i, bank in enumerate((5, 6, 7, 8, 9, 10, 11, 14, 15)):
            for half in range(2):
                # Clipped whites and quantized cyans can collapse a whole
                # ripple into a solid line. Keep six luma steps per ramp.
                limit = 253
                for j in reversed(range(6)):
                    value = tetsu(gradient[(i+half)*16+1+j])
                    y = min(limit, value >> 8)
                    colors[bank*16+1+half*6+j] = (y << 8) | (value & 255)
                    limit = y - 6
    length = symbols[grid][0]
    if name == '_character_select_background':
        # Its C header uses DISPLAY_WIDTH/HEIGHT, but the file is GBA-sized.
        w, h = 30, 20
    raw = data[tiles:tiles+size]
    # The credits logos use 256-color text mode with 16-bit map entries.
    logo = name in ('_credits_sa2_logo_en', '_credits_sa2_logo_jp')
    if logo or length in (w*h, (w*h+3) & ~3):
        assert size % 64 == 0 and not anim
        depth = 8
        entries = unpack_from(f'<{w*h}H', data, grid) if logo else data[grid:grid+w*h]
        assert max(entries) < size//64
        patterns = bytearray(raw)
        patterns[::2], patterns[1::2] = raw[1::2], raw[::2]
    else:
        assert w*h*2 <= length <= w*h*2+3, name
        depth = 4
        source = unpack_from(f'<{w*h}H', data, grid)
        banks = []
        if anim:
            start, length = symbols['_Tiles_AnimTiles' + name]
            assert length == (frames-1)*anim
            banks.append(raw)
            for i in range(frames-1):
                banks.append(data[start+i*anim:start+(i+1)*anim] + raw[anim:])
        else:
            banks.append(raw)
        # Keep identical tile indices in every frame, even for duplicate pixels.
        keys = list(dict.fromkeys(d & 4095 for d in source))
        indices = {key: i for i, key in enumerate(keys)}
        entries = [(d & 0xf000) | indices[d & 4095] for d in source]
        patterns = bytearray()
        for bank in banks:
            converted = terrain_bank(bank, source)
            lookup = unpack_from('<4096H', converted)
            for key in keys:
                start = 8192 + lookup[key]*32
                patterns += converted[start:start+32]
    header = pack('<8I', w, h, depth, len(patterns), frames or 1, delay, 0, 0)
    return header + pack('<256H', *colors) + pack(f'<{w*h}H', *entries) + patterns


core, linker = sys.argv[1:]
if core != '-':  # '-': build/screens.raw and .map are prebuilt (web builder)
    script = Path('build/screens.ld')
    script.write_text('SECTIONS { .screens 0 : { *(.rodata*) } }')
    subprocess.run([linker, '--gc-sections', '--oformat=binary', '-u', '_gDiscTilemaps',
                    '-u', '_sZoneLoadingCharacterColors', '-u', '_sWavesBrightnessPalette', '-u', '_Tiles_AnimTiles_spotlight_snow', '-T', script, core,
                    '-o', 'build/screens.raw', '-Map', 'build/screens.map'], check=True)
data = Path('build/screens.raw').read_bytes()
symbols = {}
for line in Path('build/screens.map').read_text().splitlines():
    fields = line.split()
    if len(fields) == 5 and fields[-1].startswith('_'):
        address, size = int(fields[0], 16), int(fields[2], 16)
        symbols[address] = size, fields[-1]
        symbols[fields[-1]] = address, size
table, length = symbols['_gDiscTilemaps']
archive = bytearray()
index = []
seen = {}
for i, address in enumerate(unpack_from(f'<{length//4}I', data, table)):
    if i < 94 or not address:
        continue
    if address not in seen:
        record = convert(data, address, symbols)
        if symbols[address][1] == '_stage_1_bg_0_copy':
            panel = stage_panel(data, symbols)
            record = record[:28] + pack('<I', len(panel)) + record[32:] + panel
            assert len(record) <= 8192
        record += bytes(-len(record) % 2048)
        seen[address] = len(archive)//2048, len(record)
        archive += record
    sector, size = seen[address]
    index.append(f'    [{i}] = {{ {sector}, {size} }}, /* {symbols[address][1]} */')
Path('build/screens.bin').write_bytes(archive)
Path('build/screens.h').write_text('static const struct { unsigned sector, bytes; } screens[] = {\n'
                                  + '\n'.join(index) + '\n};\n')
print(len(index), 'screen IDs, largest bank', max(size for _, size in seen.values()))
