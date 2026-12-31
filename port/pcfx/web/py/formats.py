"""File formats shared by the packer and the in-browser restore step."""
from io import BytesIO
import re
from struct import iter_unpack, pack
from PIL import Image

# How the decomp's extractors widened a 5-bit channel to 8 bits.
EXPAND = (lambda c: c << 3, lambda c: c * 255 // 31, lambda c: c << 3 | c >> 2,
          lambda c: (c * 255 + 15) // 31)


def apply(ops, literals, source):
    out, at = bytearray(), 0
    for lit, size, offset in iter_unpack('<III', ops):
        out += literals[at:at + lit]
        out += source[offset:offset + size]
        at += lit
    return bytes(out)


def unrl(data, at):
    """The GBA's run-length stream at data[at:]."""
    size = int.from_bytes(data[at+1:at+4], 'little')
    out, at = bytearray(), at + 4
    while len(out) < size:
        flag = data[at]
        count = (flag & 127) + (3 if flag & 128 else 1)
        out += data[at+1:at+2] * count if flag & 128 else data[at+1:at+1+count]
        at += 2 if flag & 128 else 1 + count
    return bytes(out[:size])


def rgb_from_555(words, mode):
    f = EXPAND[mode]
    return bytes(f(w >> s & 31) for w, in iter_unpack('<H', words) for s in (0, 5, 10))


def rgb_to_555(rgb):
    return b''.join(pack('<H', rgb[i] >> 3 | rgb[i+1] >> 3 << 5 | rgb[i+2] >> 3 << 10)
                    for i in range(0, len(rgb), 3))


def tiles_from_pixels(pixels, w, h):
    """8-bit indices to GBA 4bpp tiles in raster order."""
    out = bytearray()
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            for y in range(ty, ty + 8):
                row = pixels[y*w + tx:y*w + tx + 8]
                out += bytes(row[x] | row[x+1] << 4 for x in range(0, 8, 2))
    return bytes(out)


def pixels_from_tiles(tiles, w, h):
    out, at = bytearray(w * h), 0
    for ty in range(0, h, 8):
        for tx in range(0, w, 8):
            for y in range(ty, ty + 8):
                row = tiles[at:at+4]
                out[y*w + tx:y*w + tx + 8] = bytes(v for b in row for v in (b & 15, b >> 4))
                at += 4
    return bytes(out)


def png(mode, size, pixels, palette=None):
    image = Image.frombytes(mode, size, pixels)
    if palette is not None:
        image.putpalette(palette)
    out = BytesIO()
    image.save(out, 'PNG', compress_level=1)
    return out.getvalue()


def jasc(rgb):
    lines = ['JASC-PAL', '0100', str(len(rgb) // 3)]
    lines += ['%d %d %d' % tuple(rgb[i:i+3]) for i in range(0, len(rgb), 3)]
    return ('\r\n'.join(lines) + '\r\n').encode()


def header_arrays(path):
    """The numbers in a generated header, as the compiler lays them out."""
    out = bytearray()
    for body in re.findall(r'=\s*\{(.*?)\};', path.read_text(), re.S):
        values = [int(v, 0) for v in re.findall(r'(?<![\w.])(?:0x[0-9a-fA-F]+|\d+)', re.sub(r'/\*.*?\*/', '', body))]
        for width in (2, 4):
            out += b''.join((v & (1 << width*8) - 1).to_bytes(width, 'little') for v in values)
    return bytes(out)
