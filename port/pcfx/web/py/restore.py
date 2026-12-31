"""Rebuild the converters' input tree from a bundle and the player's ROM."""
from hashlib import sha1
from pathlib import Path
import json
import zipfile
import formats


class Bundle:
    def __init__(self, path, rom):
        self.zip = zipfile.ZipFile(path)
        self.manifest = json.loads(self.zip.read('manifest.json'))
        digest = sha1(rom).hexdigest()
        if digest not in self.manifest['regions']:
            raise ValueError(f'Unsupported ROM (SHA-1 {digest}). Use a clean USA, Europe or Japan '
                             'Sonic Advance 2 dump.')
        self.region = self.manifest['regions'][digest]
        self.rom = rom

    def blob(self, name):
        return self.zip.read(f'{self.region}/{name}')

    def build(self, name, source):
        return formats.apply(self.blob(name + '.ops'), self.blob(name + '.lit'), source)


def restore(bundle, root):
    """Write every input file below root, laid out like the decomp."""
    # All inputs are one recipe each over the ROM, then cut apart and re-encoded.
    # Some files are only in the ROM as run-length streams, so unpack those too.
    streams = json.loads(bundle.blob('streams.json'))
    source = bundle.rom + b''.join(formats.unrl(bundle.rom, at) for at in streams)
    data = bundle.build('inputs', source)
    at = 0
    for entry in json.loads(bundle.blob('inputs.json')):
        kind, path = entry['kind'], Path(root) / entry['path']
        path.parent.mkdir(parents=True, exist_ok=True)
        part = data[at:at + entry['size']]
        at += entry['size']
        if kind == 'raw':
            out = part
        elif kind == 'jasc':
            out = formats.jasc(formats.rgb_from_555(part, entry['mode']))
        elif kind == 'table':
            # A C array that a converter reads out of the decomp's source.
            unit = entry['unit']
            values = [int.from_bytes(part[i:i+unit], 'little') for i in range(0, len(part), unit)]
            out = (entry['head'] + ', '.join(map(str, values)) + entry['tail']).encode()
        elif kind == 'png4':
            w, h = entry['w'], entry['h']
            n = entry['colors'] * 2
            out = formats.png('P', (w, h), formats.pixels_from_tiles(part[n:], w, h),
                              formats.rgb_from_555(part[:n], entry['mode']))
        elif kind == 'pngL':
            w, h = entry['w'], entry['h']
            pixels = formats.pixels_from_tiles(part, w, h)
            out = formats.png('L', (w, h), bytes((15 - v) * 17 for v in pixels))
        else:
            raise ValueError(kind)
        path.write_bytes(out)
