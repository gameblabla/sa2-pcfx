"""Convert linked GBA 4bpp tiles, including flips, into KING character data."""
from struct import pack


def terrain_bank(tiles, descriptors):
    patterns = {bytes(32): 0}
    lookup = [0] * 4096
    for key in dict.fromkeys(d & 4095 for d in descriptors):
        start = (key & 1023) * 32
        raw = tiles[start:start+32]
        if len(raw) != 32:
            raise ValueError(f'No tile for descriptor {key:#x}')
        pixels = [v for byte in raw for v in (byte & 15, byte >> 4)]
        flip = (7 if key & 1024 else 0) | (56 if key & 2048 else 0)
        # Each little-endian KING word presents the highest nibble first.
        flipped = [pixels[i ^ flip] for i in range(64)]
        words = [(a << 12) | (b << 8) | (c << 4) | d
                 for a, b, c, d in zip(*[iter(flipped)] * 4)]
        pattern = pack('<16H', *words)
        lookup[key] = patterns.setdefault(pattern, len(patterns))
    if len(patterns) > 4096:
        raise ValueError('KING character index overflow')
    return pack('<4096H', *lookup) + b''.join(patterns)
