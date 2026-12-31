"""Link one sector-aligned image per act at the same V810 address."""
from pathlib import Path
from struct import pack, unpack_from
from terrain import animated_bank
from scenery import scenery_bank
import subprocess
import sys

BASE = 0x1a8000
LIMIT = 0x1fc000
core, linker = sys.argv[1:]
archive = bytearray()
index = []
tile_bytes = []


def ring_hunt(image):
    """The Single Pak's circular map, from the program it sends down the cable.

    That image is linked at 0x2033000. Its tables point at each other and at
    tiles that live in a second file. Rings and objects are RL streams.
    """
    root = Path('../../multi_boot/collect_rings_assets')
    blob = bytearray((root / 'tilemaps.bin').read_bytes())
    tiles = (root / 'maps/stage_tiles.4bpp').read_bytes()
    linked = 0x2033000
    base = BASE + len(image)

    def unpack_rl(at):
        size = unpack_from('<I', blob, at)[0] >> 8
        out = bytearray()
        at += 4
        while len(out) < size:
            flag = blob[at]
            count = (flag & 127) + (3 if flag & 128 else 1)
            out += blob[at+1:at+2] * count if flag & 128 else blob[at+1:at+1+count]
            at += 2 if flag & 128 else 1 + count
        return bytes(out[:size])

    collision, rings, objects, front, back = (v - linked for v in unpack_from('<5I', blob, 4))
    for table, count in ((collision, 6), (front + 16, 1), (back + 16, 1), (front + 24, 2), (back + 24, 2)):
        for at in range(table, table + 4*count, 4):
            blob[at:at+4] = pack('<I', unpack_from('<I', blob, at)[0] - linked + base)
    for table in (front, back):
        assert unpack_from('<I', blob, table + 12)[0] == len(tiles)
        blob[table+8:table+12] = pack('<I', base + len(blob))
    data = image + bytes(blob) + tiles
    streams = []
    # Only rings and objects. There are no enemies and no plain item boxes.
    empty = pack('<4I', 16 << 8, 1, 1, 0)
    for raw in (unpack_rl(objects), empty, empty, unpack_rl(rings)):
        # Round the size up like RLUnCompWram's buffers.
        streams.append(BASE + len(data))
        data += pack('<I', len(raw) << 8) + raw[4:] + bytes(-len(raw) % 4)
    background, = unpack_from('<I', data, 12)
    return pack('<4I', base + collision, base + front, base + back, background) + pack('<4I', *streams) + data[32:]


# After the story's acts comes the arena of the two-player ring hunt.
for zone in range(1, 10):
    for slot, act in enumerate(('1', '2', 'boss') if zone < 9 else ('hunt',)):
        hunt = zone == 9
        stem = f'zone_{zone}_act_{act}'
        bg = f'zone_{zone}_act_1_bg'
        if zone == 8:
            stem = 'zone_final_act_' + ('xx', 'ta53', 'unused')[slot]
            # XX shares its background with the dummy act.
            bg = stem + '_bg' if slot else 'zone_1_act_dummy_bg'
        if hunt: # It borrows the first act's sky and palette.
            stem, bg = 'zone_1_act_1', 'zone_1_act_1_bg'
        entities = Path('../../data/sa2/maps') / stem.replace('_act_', '/act_') / 'entities'
        roots = [f'CollHeader_{stem}_fg', f'MapHeader_{stem}_fg0',
                 f'MapHeader_{stem}_fg1', bg]
        if hunt:
            roots[:3] = [None] * 3
        roots += [None] * 4  # Filled from the pre-compression outputs below.
        pointers = ' '.join(f'LONG(_{name})' if name else 'LONG(0)' for name in roots)
        # Keep each linked act for the web builder; '-' reuses them.
        raw = Path(f'build/act_{zone}_{slot}.raw')
        if core != '-':
            script = Path('build/act.ld')
            script.write_text(f'''SECTIONS {{
                .act {BASE} : {{ {pointers} LONG(0) LONG(0) *(.rodata*) . = ALIGN(2048); }}
                ASSERT(SIZEOF(.act) <= {LIMIT - BASE}, "act exceeds RAM")
            }}''')
            args = [f'--undefined=_{name}' for name in roots if name]
            subprocess.run([linker, '--gc-sections', '--oformat=binary', '-T', script,
                            *args, core, '-o', 'build/act.bin'], check=True)
            raw.write_bytes(Path('build/act.bin').read_bytes())
        data = raw.read_bytes()
        assert len(data) % 2048 == 0 and len(data) <= LIMIT - BASE
        for name, ptr in zip(roots, unpack_from('<8I', data)):
            assert (BASE + 40 <= ptr < BASE + len(data)) if name else ptr == 0
        if hunt:
            data = ring_hunt(data)
            stem = 'ring_hunt'
        collision, front, back, background = unpack_from('<4I', data)
        streams = []
        for kind in ('interactables', 'enemies', 'itemboxes', 'rings') if not hunt else ():
            raw = (entities / f'{kind}.bin').read_bytes()
            assert len(raw) >= 12 and unpack_from('<I', raw)[0] >> 8 == len(raw), stem
            streams.append(BASE + len(data))
            data += raw + bytes(-len(raw) % 4)
        if not hunt:
            data = data[:16] + pack('<4I', *streams) + data[32:]
        data += bytes(-len(data) % 2048)
        *tables, width, height, px, py = unpack_from('<6IHHII', data, collision - BASE)
        assert all(BASE <= ptr < BASE + len(data) for ptr in tables), stem
        max_meta = 0
        for layer, header in enumerate((front, back)):
            tiles, size, palette, _, meta, grid, w, h = unpack_from('<6IHH', data, header - BASE + 8)
            assert BASE <= tiles <= BASE + len(data) - size, stem
            assert BASE <= palette < BASE + len(data), stem
            assert (meta, grid, w, h) == (tables[2], tables[3 + layer], width, height), stem
            assert grid + w * h * 2 <= BASE + len(data), stem
            grid_ids = unpack_from(f'<{w*h}H', data, grid-BASE)
            max_meta = max(max_meta, max(grid_ids))
            source = (tiles, size, meta)
            if layer == 0:
                foreground = source
            else:
                assert source == foreground, stem
        # The unused final map declares 0x2200 bytes but defines only four.
        # Leave its terrain pointer and length zero instead of reading past it.
        if stem != 'zone_final_act_unused':
            descriptors = unpack_from(f'<{(max_meta+1)*144}H', data, meta-BASE)
            stride, count, delay = unpack_from('<HBB', data, front-BASE+4)
            extra = (entities.parent / 'tilemaps/fg/tileset_anim.4bpp').read_bytes() if count else b''
            bank, animation = animated_bank(data[tiles-BASE:tiles-BASE+size], descriptors,
                                            stride, count, delay, extra)
            lookup_at = len(data)
            data = data[:32] + pack('<II', BASE+len(data), len(bank)-8192) + data[40:] + bank
            data += scenery_bank(data, BASE, background, entities.parent, descriptors) + animation
            # One MSB-first coverage byte per row, shared across tile flips
            # and animation frames with identical silhouettes.
            masks = {}
            offsets = bytearray()
            covers = []
            pixels = bank[8192:] + animation[8:]
            for pos in range(0, len(pixels), 32):
                mask = bytes(sum(bool(row & (15 << (28 - x*4))) << (7-x) for x in range(8))
                             for a,b in [unpack_from('<HH', pixels, pos+y*4) for y in range(8)]
                             for row in [(a << 16) | b])
                covers.append(any(mask))
                offsets += pack('<H', masks.setdefault(mask, len(masks)*8))
            data += offsets + b''.join(masks)
            # Bit 15 of a lookup entry: the tile can hide a sprite. An animated
            # one always counts, since its cells are not written again.
            first, _, frames, _ = unpack_from('<4H', animation)
            lookup = [v | 0x8000 if covers[v] or (frames and v >= first) else v
                      for v in unpack_from('<4096H', bank)]
            data = data[:lookup_at] + pack('<4096H', *lookup) + data[lookup_at+8192:]
            data += bytes(-len(data) % 2048)
        assert len(data) <= LIMIT-BASE, stem
        # The split view keeps more poses in what these leave free.
        terrain, = unpack_from('<I', data, 36)
        scene = unpack_from('<I', data, 32)[0] - BASE + 8192 + terrain if terrain else 0
        tile_bytes.append((terrain, unpack_from('<I', data, scene)[0] if terrain else 0))
        index.append(f'    {{ {len(archive)//2048}, {len(data)} }}, /* {stem} */')
        archive.extend(data)
Path('build/level.bin').write_bytes(archive)
Path('build/acts.h').write_text(f'#define ACT_BASE {BASE}u\n' + 'static const struct { unsigned sector, bytes; } acts[] = {\n'
                                + '\n'.join(index) + '\n};\n'
                                + 'static const struct { unsigned terrain, scenery; } act_tiles[] = {\n'
                                + '\n'.join('    {%u, %u},' % t for t in tile_bytes) + '\n};\n')
