"""Train icache.ld: trace the disc's instruction fetches while it is being played.

The toolkit's `make icache` traces with an idle pad. This warms up and traces with
the same pad script, so that running, jumping and both multiplayer modes count.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, 'tests')
from saves import seed  # noqa: E402  without a profile the scripts stop at the name screen

toolkit, bios = Path(sys.argv[1]), sys.argv[2]
if not bios or not Path(bios).exists():  # without it every run traces a blank machine
    sys.exit('set PCFX_BIOS_DIR to the BIOS')
build = Path('build').resolve()
work = build / 'icache'
work.mkdir(exist_ok=True)
cue = build / 'sa2fx.cue'
emulator = toolkit / 'toolchain/bin/pcfx-headless'
tracer = build / 'pcfxemu-trace/pcfx-headless-trace'
FIELDS = 40
# Pad script and the fields at which to start tracing
SCENES = [('tests/icache_act.txt', (3900, 4300, 4800)),
          ('tests/icache_race.txt', (4700, 5200)),
          ('tests/hunt.txt', (3350, 3550))]


def shifted(script, start):
    """The pad script as seen by a run that resumes at field `start`."""
    commands = [line.split(maxsplit=1) for line in Path(script).read_text().splitlines()]
    held = 'NONE'
    for field, buttons in commands:
        if int(field) <= start:
            held = buttons
    return ''.join([f'0 {held}\n'] + [f'{int(f) - start} {b}\n' for f, b in commands if int(f) > start])


def trace(job):
    script, start = job
    out = work / f'{Path(script).stem}{start}.bin'
    with TemporaryDirectory() as tmp:
        seed(tmp)
        base = ['--pcfx', '--bios-dir', bios, '--save-dir', tmp]
        state, pad = Path(tmp, 'state'), Path(tmp, 'pad.txt')
        subprocess.run([emulator, *base, '--no-fxbmp', '--auto-run', '--commands', script, '--frames', str(start),
                        '--state-out', state, '--screenshot', out.with_suffix('.png'), cue], check=True, stdout=subprocess.DEVNULL)
        pad.write_text(shifted(script, start))
        subprocess.run([tracer, *base, '--commands', pad, '--state-in', state, '--frames', str(FIELDS), cue],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       env=dict(os.environ, V810_TRACE_OUT=str(out), V810_TRACE_MAX='60000000'))
    return out


shutil.copy(build / 'sa2fx.map', work / 'program.map')
if not tracer.exists():  # the toolkit's script builds the tracing emulator on first use
    subprocess.run([toolkit / 'tools/icache/mktrace.sh', cue, work / 'first.bin', '1800', '1'], check=True,
                   env=dict(os.environ, PCFX_BUILD_DIR=str(build), PCFX_BIOS_DIR=bios))
jobs = [(script, start) for script, starts in SCENES for start in starts]
with ThreadPoolExecutor(os.cpu_count()) as pool:
    traces = list(pool.map(trace, jobs))
inputs = [arg for path in traces for arg in ('--in', f'{work}/program.map:{path}')]
subprocess.run([sys.executable, '-I', toolkit / 'tools/icache/layout.py', *inputs, '-o', 'icache.ld',
                '--seconds', '120', '--validate'], check=True,
               env=dict(os.environ, V810_READELF=str(toolkit / 'toolchain/v810-llvm/bin/llvm-readelf')))
