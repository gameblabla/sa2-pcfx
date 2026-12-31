"""Layer GeneralUser GS presets offline, retaining its instruments and samples."""
import re
import numpy as np
import soundfile as sf
from pathlib import Path
from struct import iter_unpack, pack, unpack_from

# GM program -> supporting program, attenuation (dB), fine tune (cents), pan.
# Leave the bass centered. Give keyboards a transient and leads a wider body.
LAYERS = {
    0: (4, 14, 0, 45), 4: (5, 9, 3, 80), 5: (11, 14, 0, -70),
    8: (98, 12, 4, 60), 11: (8, 10, 0, -85), 12: (45, 10, 0, 60),
    16: (18, 12, -4, 70), 18: (17, 9, 4, -100),
    26: (4, 12, -3, 85), 29: (30, 8, 5, 150), 30: (29, 7, -5, -150),
    34: (38, 9, 0, 0), 38: (33, 7, 0, 0), 39: (34, 8, 0, 0),
    48: (50, 11, 4, 95), 50: (48, 9, -4, -95),
    56: (61, 8, 3, 85), 61: (62, 9, -4, 90), 62: (61, 8, 4, -90),
    80: (81, 11, -5, 110), 81: (80, 10, 5, -110), 82: (5, 12, 0, 70),
    87: (81, 11, 4, 75), 89: (48, 12, -4, 100), 98: (9, 11, 0, 80),
}


def chunks(data):
    pos = 0
    while pos < len(data):
        tag, size = unpack_from('<4sI', data, pos)
        yield tag, data[pos + 8:pos + 8 + size]
        pos += 8 + size + size % 2


def chunk(tag, data):
    return pack('<4sI', tag, len(data)) + data + bytes(len(data) % 2)


# Source trigger -> (wave, playback key). Reserve the top octave of
# the auxiliary kit for pitched percussion, effects and the ring sound.
EXTRA_WAVES = {**{56 + i: (46, 45 + 5 * i) for i in range(5)},
               62: (124, 60), 63: (125, 70), 85: (50, 60)}
EXTRA_KEYS = {key: 116 + i for i, key in enumerate(EXTRA_WAVES)}


# Private melodic bank, keyed by the original voice number. Programs shared
# across voicegroups 007, 014 and 020 use the same samples in these five cues.
SA2_BANK = 120
VOICES = {61: 103, 64: 9, 65: 105, 66: 95, 68: 106, 74: 5, 78: 9, 80: 11,
          84: 14, 90: 19, 93: 25, 96: 114, 98: 26, 99: 115, 100: 116,
          101: 117, 111: 95}


def wind():
    """Smooth loop for the noise-channel swells before the ending fanfare."""
    rate = 22050
    frequency = np.fft.rfftfreq(rate * 4, 1 / rate)
    phase = np.random.default_rng(42).uniform(0, 2 * np.pi, len(frequency))
    shape = frequency / (1 + (frequency / 420) ** 2) ** 1.5
    noise = np.fft.irfft(shape * np.exp(1j * phase))
    return np.round(noise * (30000 / np.max(abs(noise)))).astype('<i2'), rate


def rhythm_layers(pcm, inst, bags, gens, samples, mod):
    """Add a centered sub oscillator and electronic transients under the kit."""
    def instrument(name):
        index = len(inst) // 22
        inst.extend(pack('<20sH', name.encode(), len(bags) // 4))
        return index

    def sample(name, data, root, rate, keys, loop=False):
        start = len(pcm) // 2
        pcm.extend(np.round(30000 * data / max(abs(data))).astype('<i2').tobytes())
        end = len(pcm) // 2
        pcm.extend(bytes(92))
        for lo, hi in keys:
            bags.extend(pack('<HH', len(gens) // 4, mod))
            gens.extend(pack('<HH', 43, lo + 256 * hi))
            if loop:
                gens.extend(pack('<HhHhHH', 34, -9600, 38, -5800, 54, 1))
            else:
                gens.extend(pack('<HhHh', 38, -1800, 56, 0))
            gens.extend(pack('<HH', 53, len(samples) // 46))
        samples.extend(pack('<20sIIIIIBbHH', name.encode(), start, end, start + 8,
                            end - 8, rate, root, 0, 0, 1))

    sub = instrument('SA2 Sub')
    # One period at A1, with eight guard samples either side of the loop.
    phase = 2 * np.pi * (np.arange(818) - 8) / 802
    sample('Sub', np.sin(phase) + .13 * np.sin(3 * phase), 45, 44110, [(39, 62)], True)

    drums = instrument('SA2 Impact')
    t = np.arange(15435) / 44100
    noise = np.random.default_rng(7).standard_normal(len(t))
    air = np.diff(noise, prepend=0)
    kick = np.sin(2 * np.pi * (54 * t + 2.4 * (1 - np.exp(-75 * t))))
    sample('Kick', kick * np.exp(-17 * t) + .22 * air * np.exp(-450 * t), 35, 44100, [(35, 36)])
    snap = .6 * np.sin(2 * np.pi * 195 * t) * np.exp(-30 * t) + .4 * noise * np.exp(-21 * t)
    sample('Snap', snap, 38, 44100, [(38, 38), (40, 40)])
    sample('Tick', air * np.exp(-65 * t), 42, 44100, [(42, 42), (44, 44)])
    sample('Open', air * np.exp(-19 * t), 46, 44100, [(46, 46)])
    return sub, drums


def add_slices(lists, tables):
    """Voicegroup 014 uses note numbers as sample addresses, even across groups."""
    root = Path('../../sound/sa2')
    paths = dict(re.findall(r'(DirectSoundWaveData_\d+):.*\s*\.incbin "([^"]+)"',
                            (root / 'direct_sound_data.inc').read_text()))
    voices = []
    offsets = {}
    for group in range(16, 20):
        offsets[group] = len(voices)
        lines = (root / f'voicegroups/voicegroup{group:03}.inc').read_text().splitlines()
        voices.extend(line.strip() for line in lines if line.strip().startswith('voice_'))

    pcm = bytearray(dict(chunks(lists[b'sdta']))[b'smpl'])
    # Remove terminal records while extending the instrument and sample tables.
    inst = bytearray(tables[b'inst'][:-22])
    bags = bytearray(tables[b'ibag'][:-4])
    gens = bytearray(tables[b'igen'][:-4])
    samples = bytearray(tables[b'shdr'][:-46])
    mod = len(tables[b'imod']) // 10 - 1
    instruments = {}
    # Pitched Direct Sound voices use middle C as their root. Preserve
    # the loop markers of sustained organ and string samples.
    pitched = dict(enumerate((1, 2, 3, 4, 116, 26, 25), 108))
    pitched.update({128 + voice: wave for voice, wave in VOICES.items()})
    for patch, wave in pitched.items():
        path = (Path('../..') / paths[f'DirectSoundWaveData_{wave}']).with_suffix('.aif')
        data, rate = sf.read(path, dtype='int16')
        start = len(pcm) // 2
        pcm.extend(data.astype('<i2').tobytes())
        end = len(pcm) // 2
        pcm.extend(bytes(92))
        instruments[patch] = len(inst) // 22
        inst.extend(pack('<20sH', f'SA2 {wave}'.encode(), len(bags) // 4))
        bags.extend(pack('<HH', len(gens) // 4, mod))
        raw = path.read_bytes()
        marker = raw.find(b'MARK')
        lo, hi = start + 8, end - 8
        if marker >= 0:
            lo = start + unpack_from('>I', raw, marker + 12)[0]
            hi = start + unpack_from('>I', raw, marker + 24)[0]
            assert start <= lo < hi <= end, path
            gens.extend(pack('<HH', 54, 1))
        # Give the timpani time to ring. Decay the sustained synth attacks
        # toward their MP2K sustain levels instead of holding at full gain.
        if patch in (128 + 65, 128 + 84, 128 + 96):
            sustain = {65: 600, 84: 120, 96: 90}[patch - 128]
            gens.extend(pack('<HhHh', 36, 1000, 37, sustain))
        release = -1000 if patch == 128 + 90 else -4800
        gens.extend(pack('<HhHH', 38, release, 53, len(samples) // 46))
        samples.extend(pack('<20sIIIIIBbHH', path.stem.encode(), start, end, lo, hi, rate, 60, 0, 0, 1))
    data, rate = wind()
    start = len(pcm) // 2
    pcm.extend(data.tobytes())
    end = len(pcm) // 2
    pcm.extend(bytes(92))
    instruments[128 + 22] = len(inst) // 22
    inst.extend(pack('<20sH', b'Ending wind', len(bags) // 4))
    bags.extend(pack('<HH', len(gens) // 4, mod))
    gens.extend(pack('<HhHhHHHH', 34, -6000, 38, -1200, 54, 1, 53, len(samples) // 46))
    samples.extend(pack('<20sIIIIIBbHH', b'Wind', start, end, start, end, rate, 48, 0, 0, 1))
    for patch, group in [(123, 19), (128 + 123, 19), (125, 17), (126, 16)]:
        instruments[patch] = len(inst) // 22
        inst.extend(pack('<20sH', f'Slices {patch}'.encode(), len(bags) // 4))
        for key, line in enumerate(voices[offsets[group]:offsets[group] + 128]):
            if not line.startswith('voice_directsound_no_resample '):
                continue
            wave = re.search(r'DirectSoundWaveData_\d+', line)[0]
            data, rate = sf.read((Path('../..') / paths[wave]).with_suffix('.aif'), dtype='int16')
            start = len(pcm) // 2
            pcm.extend(data.astype('<i2').tobytes())
            end = len(pcm) // 2
            pcm.extend(bytes(92))
            bags.extend(pack('<HH', len(gens) // 4, mod))
            # Gate fast slices at note-off (~8 ms). Keep the original tail
            # on bank 0 preset 123 used by the Zone 7 boss.
            release = -3600 if patch == 123 else -8400
            gens.extend(pack('<HHHhHH', 43, key * 257, 38, release, 53, len(samples) // 46))
            samples.extend(pack('<20sIIIIIBbHH', wave.encode(), start, end, start + 8,
                                end - 8, rate, key, 0, 0, 1))
    instruments[127] = len(inst) // 22
    inst.extend(pack('<20sH', b'SA2 percussion', len(bags) // 4))
    for trigger, (wave, pitch) in EXTRA_WAVES.items():
        key = EXTRA_KEYS[trigger]
        path = (Path('../..') / paths[f'DirectSoundWaveData_{wave}']).with_suffix('.aif')
        data, rate = sf.read(path, dtype='int16')
        start = len(pcm) // 2
        pcm.extend(data.astype('<i2').tobytes())
        end = len(pcm) // 2
        pcm.extend(bytes(92))
        bags.extend(pack('<HH', len(gens) // 4, mod))
        gens.extend(pack('<HHHhHH', 43, key * 257, 38, -3600, 53, len(samples) // 46))
        samples.extend(pack('<20sIIIIIBbHH', path.stem.encode(), start, end, start + 8,
                            end - 8, round(rate * 2 ** ((pitch - 60) / 12)), key, 0, 0, 1))
    sub, drums = rhythm_layers(pcm, inst, bags, gens, samples, mod)
    lists[b'sdta'] = chunk(b'smpl', pcm)
    tables[b'inst'] = inst + pack('<20sH', b'EOI', len(bags) // 4)
    tables[b'ibag'] = bags + pack('<HH', len(gens) // 4, mod)
    tables[b'igen'] = gens + bytes(4)
    tables[b'shdr'] = samples + pack('<20s26x', b'EOS')
    return instruments, sub, drums


def build(source, dest):
    lists = {data[:4]: data[4:] for tag, data in chunks(Path(source).read_bytes()[12:]) if tag == b'LIST'}
    tables = dict(chunks(lists[b'pdta']))
    slices, sub, drums = add_slices(lists, tables)
    headers = list(iter_unpack('<20sHHHIII', tables[b'phdr']))
    bags = list(iter_unpack('<HH', tables[b'pbag']))
    gens = list(iter_unpack('<Hh', tables[b'pgen']))
    mods = list(iter_unpack('<HHhHH', tables[b'pmod']))
    presets = {(h[2], h[1]): range(h[3], end[3]) for h, end in zip(headers, headers[1:])}

    ph, pb, pg, pm = (bytearray() for _ in range(4))

    def zone(g, m):
        pb.extend(pack('<HH', len(pg) // 4, len(pm) // 10))
        for op, value in g:
            pg.extend(pack('<Hh', op, value))
        for mod in m:
            pm.extend(pack('<HHhHH', *mod))

    for name, program, bank, _, lib, genre, morph in headers:
        if name.rstrip(b'\0') == b'EOP':
            for patch, instrument in sorted(slices.items()):
                if patch >= 128:
                    voice = patch - 128
                    ph.extend(pack('<20sHHHIII', f'SA2 voice {voice}'.encode(), voice,
                                   SA2_BANK, len(pb) // 4, 0, 0, 0))
                    zone([(41, instrument)], [])
        ph.extend(pack('<20sHHHIII', name, program, bank, len(pb) // 4, lib, genre, morph))
        if name.rstrip(b'\0') == b'EOP':
            break
        if bank == 0 and program == 127:
            zone([(41, slices[program])], [])
            bank, program = 128, 0  # append Standard kit zones
        elif bank == 0 and program in slices:
            zone([(41, slices[program])], [])
            continue
        # FluidSynth applies 0.4 times the SF2 attenuation in centibels.
        if (bank, program) == (128, 0):
            zone([(48, 225), (41, drums)], [])
        if bank == 0 and program in (33, 34, 38, 39):
            zone([(48, 300), (41, sub)], [])
        layers = [(program, 0, 0, 0)]
        if bank == 0 and program in LAYERS:
            layers.append(LAYERS[program])
        if bank == 0 and program in (30, 61, 62, 80, 81, 87):
            # Opposing detune and pan keep the dry attack centered.
            layers.extend([(81, 14, -8, -325), (81, 14, 8, 325)])
        for voice, db, cents, pan in layers:
            # Flatten global zones so they don't leak into the other layer.
            base, common = {}, {}
            for i in presets[bank, voice]:
                a, b = bags[i]
                c, d = bags[i + 1]
                g = dict(gens[a:c])
                m = {(x[0], x[1], x[3], x[4]): x for x in mods[b:d]}
                if 41 not in g:
                    base, common = g, m
                    continue
                g = base | g
                for op, delta in ((48, db * 25), (52, cents), (17, pan)):
                    if delta:
                        g[op] = g.get(op, 0) + delta
                # SF2 requires key/velocity ranges first and instrument last.
                order = {43: -2, 44: -1, 41: 1}
                zone(sorted(g.items(), key=lambda p: order.get(p[0], 0)), (common | m).values())
    zone([(0, 0)], [(0, 0, 0, 0, 0)])
    tables.update({b'phdr': ph, b'pbag': pb, b'pgen': pg, b'pmod': pm})
    lists[b'pdta'] = b''.join(chunk(k, v) for k, v in tables.items())
    info = dict(chunks(lists[b'INFO']))
    info[b'INAM'] = b'SA2 - GeneralUser GS layered\0\0'
    lists[b'INFO'] = b''.join(chunk(k, v) for k, v in info.items())
    dest.write_bytes(chunk(b'RIFF', b'sfbk' + b''.join(chunk(b'LIST', k + v) for k, v in lists.items())))
