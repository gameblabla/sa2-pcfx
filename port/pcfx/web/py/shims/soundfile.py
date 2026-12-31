"""The part of python-soundfile that sfx.py uses: 8 and 16 bit mono AIFF."""
from pathlib import Path
from struct import unpack_from
import numpy as np


def _rate(raw):
    exponent, mantissa = unpack_from('>HQ', raw)
    return mantissa * 2.0 ** ((exponent & 0x7fff) - 16383 - 63)


def read(path):
    data = Path(path).read_bytes()
    assert data[:4] == b'FORM' and data[8:12] == b'AIFF', path
    at, chunks = 12, {}
    while at + 8 <= len(data):
        size = unpack_from('>I', data, at + 4)[0]
        chunks[data[at:at+4]] = data[at+8:at+8+size]
        at += 8 + size + (size & 1)
    channels, frames, bits = unpack_from('>HIH', chunks[b'COMM'])
    assert channels == 1 and bits in (8, 16), path
    start = 8 + unpack_from('>I', chunks[b'SSND'])[0]
    pcm = np.frombuffer(chunks[b'SSND'][start:start + frames*bits//8], 'i1' if bits == 8 else '>i2')
    return pcm.astype(np.float64) / (1 << bits - 1), int(_rate(chunks[b'COMM'][8:18]))
