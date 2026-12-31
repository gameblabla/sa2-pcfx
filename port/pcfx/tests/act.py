"""Start one archive index through the paused act selector and inspect RAM."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from saves import seed
import sys

emulator, bios, number = sys.argv[1:]
index = int(number)
assert 0 <= index < 23
steps = min(index, 23-index)
button = 'DOWN' if index <= 11 else 'UP'
commands = Path('tests/story.txt').read_text().splitlines()
if steps:
    # RUN and the D-pad only pick acts inside the camera inspector.
    commands.extend(['2820 SELECT', '2830 NONE', '2850 START', '2860 NONE'])
    for i in range(steps):
        t = 2880 + 300*i
        commands.extend([f'{t} {button}', f'{t+35} NONE'])
    # Zones 3 and 4 are still loading 180 fields after the press.
    commands.extend([f'{t+320} START', f'{t+350} NONE'])
name = f'act{index}'
prefix = f'build/{name}'
Path(prefix+'.txt').write_text('\n'.join(commands)+'\n')
# The Hammer Tank is in full view for its first two seconds only.
extra = -320 if index == 2 else 0
with TemporaryDirectory() as saves:
    subprocess.run([emulator, '--bios-dir', bios, '--save-dir', seed(saves), '--pcfx', '--no-fxbmp', '--auto-run',
                    '--frames', str(3550 + 300*steps + extra + (80 if steps else 0)), '--commands', prefix+'.txt',
                    '--screenshot', prefix+'.png', '--dump', 'ram', prefix+'.ram',
                    'build/sa2fx.cue'], check=True)
subprocess.run([sys.executable, 'tests/boot.py', name], check=True)
