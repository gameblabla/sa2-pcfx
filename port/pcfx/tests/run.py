"""Check that Leaf Forest keeps 60 fps, or that act changes keep sprite colors.

Without options this runs and jumps through Act 1 on the normal disc.
With --colors it follows an act clear on a PCFX_TEST_CAMPAIGN disc.
"""
import argparse
import csv
from pathlib import Path
from struct import unpack_from
import subprocess
from tempfile import TemporaryDirectory

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--bios', default=str(Path.home()/'.mednafen/pcfx.rom'))
parser.add_argument('--colors', action='store_true')
args = parser.parse_args()
symbols = {}
for line in Path('build/sa2fx.map').read_text().splitlines():
    parts = line.split()
    if parts and parts[-1].startswith('_'):
        symbols[parts[-1]] = int(parts[0], 16)


def emulate(frames, commands, *options):
    with TemporaryDirectory() as saves:
        path = Path(saves)/'commands.txt'
        path.write_text(commands)
        subprocess.run(['pcfx-headless', '--bios-dir', args.bios, '--save-dir', saves, '--pcfx', '--auto-run',
                        '--frames', str(frames), '--commands', path, *options, 'build/sa2fx.cue'],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


story = Path('tests/story.txt').read_text().rstrip() + '\n'
if args.colors:
    # Act 2 shares its sprite bank with Act 1, which ended in a fade.
    with TemporaryDirectory() as directory:
        ram, state = Path(directory)/'ram', Path(directory)/'state'
        emulate(3790, story, '--dump', 'ram', ram, '--state-out', state)
        ram, state = ram.read_bytes(), state.read_bytes()
    assert unpack_from('<I', ram, symbols['_resident_act'])[0] == 1
    assert not unpack_from('<I', ram, symbols['_stage_fade'])[0]
    chip = unpack_from('<512H', state, state.index(b'palette_table') + 17)
    wanted = unpack_from('<256H', ram, symbols['_sprite_pal'])
    bound = ram[symbols['_active_palettes']:]
    used = [p for p in range(16) if p < 10 or bound[p - 10] != 255]
    assert len(used) > 10
    for p in used:
        assert chip[256 + p*16:272 + p*16] == wanted[p*16:p*16 + 16], f'sprite palette {p}'
    print(f'{len(used)} sprite palettes intact after an act change')
else:
    first, last = 3850, 5095
    moves = ['3850 RIGHT'] + [f'{t} RIGHT+A\n{t+15} RIGHT' for t in range(4000, 5000, 90)]
    with TemporaryDirectory() as directory:
        trace = Path(directory)/'trace.csv'
        emulate(5100, story + '\n'.join(moves) + '\n', '--ram-csv', trace, '--ram-word', hex(symbols['_fields']))
        ticks = [int(list(row.values())[-1]) for row in csv.DictReader(trace.open())]
    missed = (last - first) - (ticks[last] - ticks[first])
    print(f'Leaf Forest: {last - first} fields, {missed} missed')
    assert missed <= 6
