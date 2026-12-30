"""Start one archive index through the paused act selector and inspect RAM."""
from pathlib import Path
import subprocess
import sys

emulator, bios, number = sys.argv[1:]
index = int(number)
assert 0 <= index < 23
steps = min(index, 23-index)
button = 'DOWN' if index <= 11 else 'UP'
commands = []
if steps:
    commands.extend(['1450 START', '1460 NONE'])
    for i in range(steps):
        t = 1480 + 240*i
        commands.extend([f'{t} {button}', f'{t+35} NONE'])
    commands.extend([f'{t+180} START', f'{t+210} NONE'])
name = f'act{index}'
prefix = f'build/{name}'
Path(prefix+'.txt').write_text('\n'.join(commands)+'\n')
subprocess.run([emulator, '--bios-dir', bios, '--pcfx', '--auto-run',
                '--frames', str(2150 + 240*steps), '--commands', prefix+'.txt',
                '--screenshot', prefix+'.png', '--dump', 'ram', prefix+'.ram',
                'build/sa2fx.cue'], check=True)
subprocess.run([sys.executable, 'tests/boot.py', name], check=True)
