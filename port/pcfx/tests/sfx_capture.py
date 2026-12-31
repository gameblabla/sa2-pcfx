"""Check the headless WAV from the PCFX_TEST_SFX build."""
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import correlate, resample_poly

audio, rate = sf.read('build/sfx.wav')
audio = audio.mean(axis=1)
assert rate == 44100
field = 736  # approximate samples per video field


def source(name):
    data, hz = sf.read(Path('../../sound/shared/direct_sound_samples/sfx') / (name + '.aif'))
    return resample_poly(data, rate, hz)


ring = source('ring')[:rate // 8]
spin = source('spin_attack')
# Locate the two isolated ring attacks independently of BIOS and disc timing.
matches = correlate(audio, ring, 'valid')
pair = 60 * field
radius = 3 * field
first = np.argmax(matches[:-pair] + matches[pair:])


def match(frame, reference, offset=0):
    pos = first + (frame - 80) * field + offset
    window = audio[pos - radius:pos + radius + len(reference)]
    index = np.argmax(correlate(window, reference, 'valid'))
    return np.corrcoef(reference, window[index:index + len(reference)])[0, 1]


for frame in (80, 140, 235, 247):
    assert match(frame, ring) > 0.7, frame
# The player sample must still be advancing after both world-channel restarts.
for offset in (0, int(0.55 * rate), int(0.8 * rate)):
    assert match(220, spin[offset:offset + rate // 8], offset) > 0.3, offset
for frame in (20, 320):
    start = first + (frame - 80) * field
    assert audio[start:start + 15 * field].std() > 0.005
    assert audio[start - 10 * field:start - 3 * field].std() < 0.002
print('Captured pulse, noise, repeated rings and uninterrupted spin attack')
for frame, digit in zip((400, 460, 520, 580), ('3', '2', '1', 'go')):
    data, hz = sf.read(f'../../sound/sa2/direct_sound_samples/voices/announcer/countdown_{digit}.aif')
    score = match(frame, resample_poly(data, rate, hz))
    print(digit, round(score, 3))
    assert score > 0.6
