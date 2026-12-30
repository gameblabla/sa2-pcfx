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


def animated_bank(tiles, descriptors, stride, count, delay, extra):
    """Keep moving patterns contiguous and independent of static duplicates."""
    if not count:
        return terrain_bank(tiles, descriptors), bytes(8)
    assert stride and stride % 32 == 0 and delay
    assert len(extra) == stride * (count - 1)
    keys = sorted({d & 4095 for d in descriptors if (d & 1023)*32 < stride})
    if not keys:
        return terrain_bank(tiles, descriptors), bytes(8)
    fixed = terrain_bank(tiles, [d for d in descriptors if (d & 1023)*32 >= stride])
    first = (len(fixed)-8192)//32
    assert first + len(keys) <= 4096
    lookup = bytearray(fixed[:8192])
    for i, key in enumerate(keys):
        lookup[key*2:key*2+2] = pack('<H', first+i)
    frames = bytearray()
    for frame in [tiles[:stride]] + [extra[i:i+stride] for i in range(0, len(extra), stride)]:
        converted = terrain_bank(frame, keys)
        for key in keys:
            pos = 8192 + int.from_bytes(converted[key*2:key*2+2], 'little')*32
            frames.extend(converted[pos:pos+32])
    size = len(keys)*32
    return lookup + fixed[8192:] + frames[:size], pack('<4H', first, size, count, delay) + frames[size:]
