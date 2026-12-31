"""Decode the generated KING bank and check the SoundBox field programs."""
from pathlib import Path
import re

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

from sfx import RATE, STEP_TABLE, STEP_SHIFT


def decode(data):
    pred = index = 0
    for byte in data:
        for code in (byte & 15, byte >> 4):
            delta = STEP_TABLE[index] * (1 + (code & 7))
            pred = max(-16384, min(16383, pred + (-delta if code & 8 else delta)))
            index = max(0, min(48, index + STEP_SHIFT[code & 7]))
            yield pred


def rows(name):
    body = header.split(name + '[] = {')[1].split('};')[0]
    return [tuple(map(int, row.split(', '))) for row in re.findall(r'\{ ([\d, ]+) \}', body)]


bank = Path('build/sfx.bin').read_bytes()
header = Path('build/sfx.h').read_text()
assert len(bank) % 2048 == 0 and len(bank) <= 0x1C000
samples = {102: 'ring', 109: 'spin_attack', 117: 'ring', 118: 'rings_lost',
           135: 'sa1_goal', 141: 'score_count_complete', 147: 'spin_attack'}
for song, start, words, ch, volume in rows('pcm_table'):
    assert start % 256 == 0 and (start + words) * 2 <= len(bank)
    assert ch in (0, 1) and 27 < volume <= 63
    name = samples.pop(song)
    pcm, rate = sf.read(f'../../sound/shared/direct_sound_samples/sfx/{name}.aif')
    original = resample_poly(pcm, RATE, rate)
    actual = np.fromiter(decode(bank[start * 2:(start + words) * 2]), float)
    assert 64 <= len(actual) - len(original) <= 67 and abs(actual[-1]) <= 16
    error = actual[:len(original)] / 16384 - original
    snr = 20 * np.log10(np.linalg.norm(original) / np.linalg.norm(error))
    print(name, round(snr, 1), 'dB')
    assert snr > 12
assert not samples

writes = rows('psg_writes')
channels = {}
for song, first, count, ch in rows('psg_table'):
    track = writes[first:first + count]
    assert len(track) == count and track[0][0] == 0 and track[-1][2] == 0
    assert all(a[0] < b[0] for a, b in zip(track, track[1:]))
    assert any(v for _, _, v in track)
    assert all(0 <= v <= 31 and 0 <= f <= (31 if ch >= 4 else 4095) for _, f, v in track)
    channels.setdefault(song, set()).add(ch)
    if song == 116:
        assert len({freq for _, freq, _ in track}) > 15
assert channels[138] == {2, 4} and channels[116] == {2}
