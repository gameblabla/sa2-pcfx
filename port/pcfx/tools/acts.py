"""Link one sector-aligned image per act at the same V810 address."""
from pathlib import Path
from struct import unpack_from
import subprocess
import sys

BASE = 0x180000
LIMIT = 0x1f8000
core, linker = sys.argv[1:]
archive = bytearray()
index = []
for zone in range(1, 9):
    for slot, act in enumerate(('1', '2', 'boss')):
        stem = f'zone_{zone}_act_{act}'
        bg = f'zone_{zone}_act_1_bg'
        if zone == 8:
            stem = 'zone_final_act_' + ('xx', 'ta53', 'unused')[slot]
            bg = stem + '_bg' if slot else None
        entities = f'zone{zone}_' + ('act1', 'act2', 'boss')[slot]
        roots = [f'CollHeader_{stem}_fg', f'MapHeader_{stem}_fg0',
                 f'MapHeader_{stem}_fg1', bg]
        roots += [f'{entities}_{kind}' for kind in ('interactables', 'enemies', 'itemboxes', 'rings')]
        pointers = ' '.join(f'LONG(_{name})' if name else 'LONG(0)' for name in roots)
        script = Path('build/act.ld')
        script.write_text(f'''SECTIONS {{
            .act {BASE} : {{ {pointers} *(.rodata*) . = ALIGN(2048); }}
            ASSERT(SIZEOF(.act) <= {LIMIT - BASE}, "act exceeds RAM")
        }}''')
        args = [f'--undefined=_{name}' for name in roots if name]
        subprocess.run([linker, '--gc-sections', '--oformat=binary', '-T', script,
                        *args, core, '-o', 'build/act.bin'], check=True)
        data = Path('build/act.bin').read_bytes()
        assert len(data) % 2048 == 0 and len(data) <= LIMIT - BASE
        for name, ptr in zip(roots, unpack_from('<8I', data)):
            assert (BASE + 32 <= ptr < BASE + len(data)) if name else ptr == 0
        collision, front, back, _, *streams = unpack_from('<8I', data)
        *tables, width, height, px, py = unpack_from('<6IHHII', data, collision - BASE)
        assert all(BASE <= ptr < BASE + len(data) for ptr in tables), stem
        for layer, header in enumerate((front, back)):
            tiles, size, palette, _, meta, grid, w, h = unpack_from('<6IHH', data, header - BASE + 8)
            assert BASE <= tiles <= BASE + len(data) - size, stem
            assert BASE <= palette < BASE + len(data), stem
            assert (meta, grid, w, h) == (tables[2], tables[3 + layer], width, height), stem
            assert grid + w * h * 2 <= BASE + len(data), stem
        assert all(data[p - BASE] == 0x30 for p in streams), stem
        index.append(f'    {{ {len(archive)//2048}, {len(data)} }}, /* {stem} */')
        archive.extend(data)
Path('build/level.bin').write_bytes(archive)
Path('build/acts.h').write_text(f'#define ACT_BASE {BASE}u\n' + 'static const struct { unsigned sector, bytes; } acts[] = {\n'
                                + '\n'.join(index) + '\n};\n')
