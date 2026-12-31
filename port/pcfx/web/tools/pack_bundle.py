#!/usr/bin/env python3
"""Pack the web builder's bundle from a finished PC-FX build and the ROMs.

    pack_bundle.py OUT.zip europe.gba [usa.gba japan.gba]

Run `make cd` in port/pcfx first. The bundle holds copy lists into each ROM and
the bytes that no ROM supplies. It also writes OUT.report.txt, which counts those
bytes file by file.
"""
from hashlib import sha1
from pathlib import Path
from struct import iter_unpack, pack
import json
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

PCFX = Path(__file__).resolve().parents[2]
ROOT = PCFX.parents[1]
sys.path.insert(0, str(PCFX / 'web/py'))
import formats  # noqa: E402
from steps import STEPS  # noqa: E402
from PIL import Image  # noqa: E402

# Records which repository files the converters read.
TRACER = '''
import sys, os, runpy, json
root = os.path.realpath('../..') + '/'
reads, writes = set(), set()
def hook(event, args):
    if event == 'open' and isinstance(args[0], str):
        path = os.path.realpath(args[0])
        if path.startswith(root):
            writing = args[1] and set('wa') & set(str(args[1]))
            (writes if writing else reads).add(path[len(root):])
sys.addaudithook(hook)
sys.path[:0] = ['web/py', 'tools']
from steps import STEPS
for script, *args in STEPS:
    sys.argv = ['tools/' + script, *args]
    runpy.run_path('tools/' + script, run_name='__main__')
skip = ('.py', '.pyc')
json.dump({'inputs': sorted(p for p in reads - writes if not p.endswith(skip) and '__pycache__' not in p),
           'outputs': sorted(p for p in writes if '__pycache__' not in p)}, open(sys.argv_out, 'w'))
'''


def trace(work):
    out = work / 'trace.json'
    subprocess.run([sys.executable, '-c', TRACER.replace('sys.argv_out', repr(str(out)))],
                   cwd=PCFX, check=True, stdout=subprocess.DEVNULL)
    result = json.loads(out.read_text())
    # libsndfile opens the samples itself, so the audit hook does not see them.
    inc = (ROOT / 'sound/sa2/direct_sound_data.inc').read_text()
    for name in re.findall(r'\.incbin "([^"]+)\.bin"', inc):
        if (ROOT / (name + '.aif')).exists():
            result['inputs'].append(name + '.aif')
    return result


def palette_555(rgb):
    words = formats.rgb_to_555(rgb)
    for mode in range(len(formats.EXPAND)):
        if formats.rgb_from_555(words, mode) == rgb:
            return words, mode
    return None


def encode(path):
    """(manifest entry, bytes to look for in the ROM) for one input file."""
    data = (ROOT / path).read_bytes()
    if path.endswith('.inc') and b'#if' in data:
        # The browser has no C preprocessor.
        data = subprocess.check_output(['cpp', '-P', '-DEUROPE', str(ROOT / path)])
    if path.endswith('.c'):
        return stand_in(path, data.decode())
    if path.endswith('.png'):
        with Image.open(ROOT / path) as image:
            w, h = image.size
            if image.mode == 'P' and image.getextrema()[1] < 16 and not (w % 8 or h % 8):
                pal = palette_555(bytes(image.getpalette()[:48]))
                if pal:
                    tiles = formats.tiles_from_pixels(image.tobytes(), w, h)
                    return ({'kind': 'png4', 'w': w, 'h': h, 'mode': pal[1], 'colors': len(pal[0]) // 2},
                            pal[0] + tiles)
            if image.mode == 'L' and not (w % 8 or h % 8):
                pixels = image.tobytes()
                if all(v % 17 == 0 for v in pixels):
                    values = bytes(15 - v // 17 for v in pixels)
                    return {'kind': 'pngL', 'w': w, 'h': h}, formats.tiles_from_pixels(values, w, h)
        raise SystemExit(f'{path}: unhandled PNG layout')
    if path.endswith('.pal'):
        lines = data.decode().split()
        if lines[:1] == ['JASC-PAL']:
            pal = palette_555(bytes(map(int, lines[3:])))
            if pal and formats.jasc(formats.rgb_from_555(*pal)) == data:
                return {'kind': 'jasc', 'mode': pal[1]}, pal[0]
    return {'kind': 'raw'}, data


def stand_in(path, text):
    """Only what scenes.py reads from a C file, not the file itself."""
    if path.endswith('special_stage/data.c'):
        poses = text.split('gUnknown_080DF2F8[] = {')[1].split('};')[0]
        rows = [' '.join('{ %s,' % n for n in re.findall(r'[{] (\d+),', chunk))
                for chunk in poses.split('SPRITE_ARRAY_END')]
        return {'kind': 'raw'}, ('gUnknown_080DF2F8[] = {' + ' SPRITE_ARRAY_END '.join(rows) + '};\n').encode()
    name, pattern, unit, head, tail = (
        ('gUnknown_080E1AF4', r'gUnknown_080E1AF4\[0x10\] = \{([^}]*)\}', 2,
         'gUnknown_080E1AF4[0x10] = {', '};\n')
        if path.endswith('final_ending_land.c') else
        ('gUnknown_080E15C8', r'gUnknown_080E15C8\[\]\[0x20\] = \{(.*?)\n\};', 1,
         'gUnknown_080E15C8[][0x20] = {', '\n};\n'))
    body = re.search(pattern, text, re.S)[1]
    values = [int(v, 0) for v in re.findall(r'\b(?:0x[0-9a-fA-F]+|\d+)\b', re.sub(r'/\*.*?\*/|//[^\n]*', '', body))]
    return ({'kind': 'table', 'unit': unit, 'head': head, 'tail': tail},
            b''.join(v.to_bytes(unit, 'little') for v in values))


class Packer:
    def __init__(self, work, bundle):
        self.work, self.bundle, self.report = work, bundle, []
        self.matcher = work / 'match'
        subprocess.run(['cc', '-O2', '-Wall', str(PCFX / 'web/tools/match.c'), '-o', str(self.matcher)], check=True)

    def add(self, region, name, source, target):
        files = [self.work / n for n in ('source', 'target', 'ops', 'lit')]
        files[0].write_bytes(source)
        files[1].write_bytes(target)
        subprocess.run([str(self.matcher), *map(str, files)], check=True)
        ops, lit = files[2].read_bytes(), files[3].read_bytes()
        assert formats.apply(ops, lit, source) == target, name
        self.bundle.writestr(f'{region}/{name}.ops', ops)
        self.bundle.writestr(f'{region}/{name}.lit', lit)
        self.report.append(f'{region:7s} {name:12s} {len(target):10d} bytes, {len(lit):8d} from the bundle, '
                           f'{sum(map(bool, lit)):8d} of those nonzero')
        return lit


def data_sectors(image):
    assert len(image) % 2352 == 0
    return b''.join(image[i+16:i+2064] for i in range(0, len(image), 2352))


def tracks():
    """The cue sheet as (file, mode, {index: frame})."""
    result = []
    for line in (PCFX / 'build/sa2fx.cue').read_text().splitlines():
        words = line.split()
        if words[0] == 'FILE':
            file = line.split('"')[1]
        elif words[0] == 'TRACK':
            result.append({'file': file, 'number': int(words[1]), 'mode': words[2], 'index': {}})
        elif words[0] == 'INDEX':
            result[-1]['index'][int(words[1])] = words[2]
    return result


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    out, roms = Path(sys.argv[1]).resolve(), [Path(p).read_bytes() for p in sys.argv[2:]]
    known = {}
    for region, name in (('europe', 'sa2_europe'), ('usa', 'sa2'), ('japan', 'sa2_japan')):
        known[(ROOT / f'{name}.sha1').read_text().split()[0]] = region
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        traced = trace(work)
        entries, joined = [], bytearray()
        for path in traced['inputs']:
            entry, data = encode(path)
            entries.append({'path': path, 'size': len(data), **entry})
            joined += data
        build = PCFX / 'build'
        program = (build / 'sa2fx.program.bin').read_bytes()
        outputs = [ROOT / p for p in traced['outputs']]
        sources = [p.relative_to(PCFX).as_posix() for p in outputs if p.suffix in ('.bin', '.idx', '.h')]
        converted = [formats.header_arrays(PCFX / p) if p.endswith('.h') else (PCFX / p).read_bytes()
                     for p in sources]
        graphics = (build / 'graphics.bin').read_bytes()
        makefile = (PCFX / 'Makefile').read_text()
        appended = re.search(r'^APPEND := (.*)$', makefile, re.M)[1].split()
        data_track = data_sectors((build / 'sa2fx.bin').read_bytes())
        regions = {}
        with zipfile.ZipFile(out, 'w', zipfile.ZIP_LZMA) as bundle:
            packer = Packer(work, bundle)
            for rom in roms:
                digest = sha1(rom).hexdigest()
                if digest not in known:
                    raise SystemExit(f'Unknown ROM, SHA-1 {digest}')
                region = regions[digest] = known[digest]
                streams = []
                for entry in entries:
                    packed = ROOT / (entry['path'] + '.rl')
                    if packed.exists():
                        at = rom.find(packed.read_bytes())
                        if at >= 0:
                            streams.append(at)
                source = rom + b''.join(formats.unrl(rom, at) for at in streams)
                bundle.writestr(f'{region}/streams.json', json.dumps(streams))
                packer.add(region, 'inputs', source, bytes(joined))
                bundle.writestr(f'{region}/inputs.json', json.dumps(entries))
                packer.add(region, 'program', b''.join([rom, *converted]), program)
                packer.add(region, 'graphics', rom, graphics)
                source = program + b''.join((PCFX / p).read_bytes() for p in appended)
                packer.add(region, 'track', source, data_track)
            bundle.writestr('manifest.json', json.dumps({
                'regions': regions, 'appended': appended, 'tracks': tracks(), 'program_sources': sources,
                'sizes': {t['file']: (build / t['file']).stat().st_size for t in tracks()},
                'sha1': {'track': sha1(data_track).hexdigest(), 'program': sha1(program).hexdigest()},
            }))
            for script in sorted((PCFX / 'tools').glob('*.py')):
                bundle.write(script, f'scripts/tools/{script.name}')
            for script in sorted((PCFX / 'web/py').rglob('*.py')):
                bundle.write(script, f'scripts/web/py/{script.relative_to(PCFX / "web/py").as_posix()}')
            # Pyodide has no mido (MIT licensed, pure Python), so it rides along.
            import mido
            for module in sorted(Path(mido.__file__).parent.rglob('*.py')):
                bundle.write(module, 'scripts/web/py/mido/' + module.relative_to(Path(mido.__file__).parent).as_posix())
            # The chiptunes are recomposed, so they ship as they are.
            bundle.write(build / 'chip.bin', 'free/chip.bin')
        out.with_suffix('.report.txt').write_text('\n'.join(packer.report) + '\n')
        print('\n'.join(packer.report))


if __name__ == '__main__':
    main()
