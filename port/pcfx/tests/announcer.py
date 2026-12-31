"""Find the actual announcer calls in a mixed story-mode emulator capture."""
from pathlib import Path
import sys

import numpy as np
import soundfile as sf
from scipy.signal import correlate, resample_poly

audio, rate = sf.read(sys.argv[1])
audio = audio.mean(axis=1)
voices = Path('../../sound/sa2/direct_sound_samples/voices/announcer')


def locate(name, start, duration):
    data, hz = sf.read(voices / (name + '.aif'))
    reference = resample_poly(data, rate, hz)[:rate // 2]
    window = audio[start:start + duration + len(reference)]
    pos = np.argmax(correlate(window, reference, 'valid'))
    score = np.corrcoef(reference, window[pos:pos + len(reference)])[0, 1]
    print(name, round((start + pos) / rate, 2), 'seconds, correlation', round(score, 3))
    assert score > 0.45
    return start + pos


title = locate('sonic_advance_2', 0, len(audio))
sonic = locate('sonic', title + rate, len(audio))
pos = locate('countdown_3', sonic + rate, len(audio))
for digit in ('2', '1', 'go'):
    pos = locate('countdown_' + digit, pos + int(0.9 * rate), rate // 5)
