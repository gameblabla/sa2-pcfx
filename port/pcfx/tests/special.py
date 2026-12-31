"""Exercise all seven special stages on the PCFX_TEST_SCENE disc."""
import argparse
import csv
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bios', default=str(Path.home()/'.mednafen/pcfx.rom'))
parser.add_argument('--replay', type=Path)
args = parser.parse_args()
directory = args.replay or Path('build')
watch = {'_fields', '_errors', '_special_running', '_special_active', '_gCurrentLevel'}
addresses = {}
for line in (directory/'sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts and parts[-1] in watch:
        addresses[parts[-1]] = f'ram_0x{int(parts[0], 16):x}'
assert addresses.keys() == watch
words = [arg for address in addresses.values() for arg in ('--ram-word', address[4:])]
for zone, buttons in enumerate(('NONE', 'RIGHT', 'LEFT', 'LEFT+RIGHT', 'UP', 'UP+RIGHT', 'UP+LEFT', None)):
    prefix = directory / (f'z{zone}' if buttons else 'zidle')
    trace = prefix.with_suffix('.csv')
    picture = prefix.with_suffix('.png')
    if not args.replay:
        commands = prefix.with_suffix('.txt')
        commands.write_text(f'1690 {buttons}\n2350 NONE\n2600 UP\n3370 UP+RIGHT\n' if buttons else '')
        with TemporaryDirectory() as saves:
            subprocess.run(['pcfx-headless', '--bios-dir', args.bios, '--save-dir', saves, '--pcfx',
                            '--auto-run', '--frames', '3650' if buttons else '7400',
                            '--commands', commands, '--screenshot', picture, '--ram-csv', trace,
                            *words, directory/'sa2fx.cue'], check=True,
                           env=dict(os.environ, PCFXEMU_KING_STRICT_AFFINE='1'))
    states = []
    ticks = {}
    with trace.open() as stream:
        for row in csv.DictReader(stream):
            def read(name):
                return int(row[addresses[name]])

            assert read('_errors') == 0
            state = (read('_special_active') & 1, read('_special_running') & 1)
            if not states or state != states[-1]:
                states.append(state)
            frame = int(row['frame'])
            if frame in (2700, 3600):
                ticks[frame] = read('_fields')
            if frame >= 7300:
                break
    if buttons:
        assert states == [(0, 0), (1, 0), (1, 1)], states
        assert read('_gCurrentLevel') & 255 == zone*4
        rate = (ticks[3600] - ticks[2700]) / 15
        assert rate >= 29, rate
        screen = Image.open(picture).convert('RGB')
        for top, bottom in ((40, 100), (100, 200)):
            band = screen.crop((0, top, 256, bottom))
            assert len(band.getcolors(65536)) >= 8
        assert not screen.crop((0, 0, 256, 32)).getbbox()
        print(f'Zone {zone+1} {rate:.1f} fps')
    else:
        assert states == [(0, 0), (1, 0), (1, 1), (1, 0), (0, 0)], states
        print('Guard capture, results and return to act')
