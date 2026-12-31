"""Make the data track's user data from a bundle and a ROM. Runs in Pyodide
and, for testing, on the host:

    python3 build.py bundle.zip rom.gba WORKDIR
"""
from hashlib import sha1
from pathlib import Path
import os
import runpy
import shutil
import sys
import zipfile

HERE = Path(__file__).resolve().parent


def build(bundle_path, rom_path, work, progress=print):
    sys.path[:0] = [str(HERE), str(HERE / 'shims')]
    import formats
    import restore
    from steps import STEPS
    bundle = restore.Bundle(bundle_path, Path(rom_path).read_bytes())
    work = Path(work).resolve()
    shutil.rmtree(work, ignore_errors=True)
    pcfx = work / 'port/pcfx'
    (pcfx / 'build').mkdir(parents=True)
    for name in bundle.zip.namelist():
        if name.startswith('scripts/tools/'):
            (pcfx / 'tools').mkdir(exist_ok=True)
            (pcfx / name[len('scripts/'):]).write_bytes(bundle.zip.read(name))
    progress(f'Found the {bundle.region.title()} ROM. Unpacking its graphics and data…')
    restore.restore(bundle, work)
    previous = os.getcwd()
    os.chdir(pcfx)
    sys.path.insert(0, str(pcfx / 'tools'))
    try:
        for i, (script, *args) in enumerate(STEPS):
            progress(f'Converting for the PC-FX ({i+1}/{len(STEPS)}): {script[:-3]}…')
            sys.argv = ['tools/' + script, *args]
            runpy.run_path('tools/' + script, run_name='__main__')
        progress('Assembling the program…')
        manifest = bundle.manifest
        converted = [formats.header_arrays(Path(p)) if p.endswith('.h') else Path(p).read_bytes()
                     for p in manifest['program_sources']]
        program = bundle.build('program', b''.join([bundle.rom, *converted]))
        Path('build/graphics.bin').write_bytes(bundle.build('graphics', bundle.rom))
        Path('build/chip.bin').write_bytes(bundle.zip.read('free/chip.bin'))
        track = bundle.build('track', program + b''.join(Path(p).read_bytes() for p in manifest['appended']))
        for name, data in (('program', program), ('track', track)):
            if sha1(data).hexdigest() != manifest['sha1'][name]:
                raise ValueError(f'The rebuilt {name} does not match the release. Please report this.')
        (work / 'track.iso').write_bytes(track)
    finally:
        os.chdir(previous)
    return work / 'track.iso'


if __name__ == '__main__':
    build(*sys.argv[1:])
