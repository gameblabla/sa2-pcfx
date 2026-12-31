"""Offline stereo CD-DA masters from local arrangements and SA2 sequence data."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import subprocess
import mido
import numpy as np
import soundfile as sf
import soundfont

ROOT = Path('../..')
MIDI = ROOT / 'sound/sa2/songs/midi'
OUTPUT = Path('music')
BANK = Path('build/sa2.sf2')
SOURCE = Path(os.environ.get('SA2_SF2', '/usr/share/soundfonts/General_User.sf2'))

# Keep existing disc numbers, then append the other acts and sustained cues.
ORDER = [1, 2, 3, 4, 7, 9, 66, 13, 14, 15, 17, 19, 21, 23, 25, 32, 51, 41,
         16, 18, 20, 22, 24, 26, 27, 28, 37, 5, 6, 33, 34, 35, 36, 38,
         42, 43, 44, 45, 46, 48, 49, 52, 55, 57, 58, 61, 64]
CLEAR_CUES = [401, 402, 403, 404, 54, 405, 406]
ORDER += CLEAR_CUES
CHIP_ONLY = [29, 59]
JINGLES = [31, 50, 53, 56, 407, 408, 410, 411, 412, 413, 414, 415, 504, 505, 506]
CHIP_ONLY += JINGLES
ARRANGEMENTS = {
    1: 'SonicAdvance2_Intro_GMv3', 13: 'SAdv2_LeafForestA1XG',
    14: 'Sonic_Advance_2_-_Leaf_Forest_Zone_2', 15: 'SAdv2_HotCrater1',
    16: 'hot_crater_act2_fixed', 17: 'duo_sadv2_musicplant1',
    18: 'MusicPlantZoneAct2', 19: 'duo_sadv2_iceparadise1',
    20: 'gba_sa2_icep2', 21: 'SonicAdvance2_SkyCanyon1', 22: 'skycanyon_act2',
    25: 'Egg_Utopia', 28: 'TrueArea53', 32: 'SA2_Boss-KM',
    37: 'SAdv2_Final_Boss', 45: 'SA2demo', 55: 'sa2sp',
    61: 'sa2-pleaswait', 66: 'CreamLock',
}

# Match literal names (square brackets are part of the filenames).
RECORDINGS = {
    3: 'Character Select [Loopable]',
    9: 'SA Player Data',
    23: 'Sonic Advance 2 - Techno Base [Silent Dreams Remix]',
    25: 'Sonic Advance 2 - Egg Utopia (Silent Dreams Remix)',
    32: 'Sonic Advance 2 - Boss Theme [Silent Dreams Remix]',
    34: 'Sonic Advance 2 - Sky Canyon [Boss] [Silent Dreams Remix]',
    44: 'Sonic Advance 2 - Staff Roll [Silent Dreams Remix]',
    401: 'SA1-2-3 Act Clear Jingle',
}


def recordings(directory):
    files = {f.stem.strip(): f for f in directory.glob('*.mp3')}
    if 'Character Select' in files:
        files.setdefault(RECORDINGS[3], files['Character Select'])
    return {song: files[name] for song, name in RECORDINGS.items() if name in files}


# GM voicings by source part, in SA2 MIDI track order. D is the rhythm kit.
D = -1
# Offset private-bank voices to distinguish them from GM program numbers.
SA2 = 128
PARTS = {
    29: [D, 38, 29, 2, 80, 81, 62, 61],
    31: [61, 62, D],
    50: [D, 38, 87, 81, 12],
    53: [D, 38, 87, 81, 80],
    56: [10, 34, 35, 48, 61, 62, 63, 64],
    59: [D, 38, 29, 30, 48, 81, 80],
    407: [D, SA2 + 74, SA2 + 80, SA2 + 90],
    408: [D, 34, 41, 10, 12, 64],
    410: [D, 13, 13, 13, 12, 61, 37, 38],
    411: [D, 38, 61, 62, 80, 81, 61, D],
    412: [113, 114, 68, 69, 68],
    413: [10, 12, 64, 63],
    414: [10, 12, 63, 64],
    415: [D, 38, 41, 10, 12, 64],
    504: [D, 61, 62, 48, 81, 61, 80],
    505: [63, 61, 38, 60, 60, 5, 6, 7, D],
    506: [D, 81, 81, 10, 80, 12, 48],
    401: [61, 38, 62, D],
    402: [D, 61, 38, 29, 29, 62, 62, 81],
    403: [61, 48, 38, 29, 62, 80, 81, D, 36],
    404: [61, 48, 29, 38, 80, 62, D],
    54: [D, 38, 61, 10, 80, 81],
    405: [38, D, D, 2, 12, 61, 62, 80],
    406: [38, D, D, 115, 1, 12, 61, 62, 80],
    2: [D, 81, 61, 4, 18, 39, 17],
    3: [D, 38, 108],
    4: [11, 38, 61, 4, 62, 33, 5, D],
    5: [D, 11, 38, 4, 81, 5, 26, 18, 80, 26],
    6: [D, 11, 38, 4, 80, 5, 26, 18, 61, 62],
    7: [39, D, 48, 80, 4, 10],
    9: [38, D, D, 4, 5, 11, 98, 61, 62, 18],
    23: [D, 126, 125, 125, 125, 80, 80, SA2 + 96, SA2 + 99, 38, 11, SA2 + 65, SA2 + 98, SA2 + 64],
    24: [SA2 + 123, D, 125, 125, 125, 80, 80, SA2 + 96, SA2 + 99, 38, 11, SA2 + 65, SA2 + 61, SA2 + 64, SA2 + 98, D],
    26: [D, 61, 34, 46, 30, 62, 81, 38, 80, 55, 18],
    27: [D, 80, 38, 112, 113, 81, 114],
    33: [126, 80, 38, SA2 + 93, SA2 + 84, D, SA2 + 68, 80, SA2 + 66],
    34: [123, D, 34, 61, 62, 18, 80, 81, 48, 29, 11, 50, 87],
    35: [38, D, D, 30, 80, 81, 61, 18, 18, 11, 62, 48, 29, 50, 55, 34],
    36: [38, D, D, 80, 81, 61, 11, 62, 48, 29, 34],
    38: [D, 33, 30, 55, 61, 48, 81, 62, 29],
    41: [D, 4, 33, 48],
    42: [SA2 + 22, D, 38, SA2 + 74, SA2 + 111, 80, 11, SA2 + 78],
    43: [33, D, D, 80, 11, 61, 26, 98, 48, 48, 4, 5, 18],
    44: [34, D, D, 80, 81, 61, 11, 48, 26, 50, 18, 29, 80, 80, 62, 4],
    46: [D, 22, 38, 16, 17, 18],
    48: [38, D, D, 48, 80, 81, 4, 5],
    49: [38, D, D, 48, 61, 80, 81, 4, 5, 50, 62, 18],
    51: [D, 39, 80, 81, 11, 55, 18],
    52: [39, D, 80, 11, 18],
    57: [80, 81, 38, 4, D],
    58: [D, 38, 81, 61, 62, 48, 11],
    64: [D, 38, 26, 18, 4, 80, 81],
}


# (gain in dB, pan offset) by one-based part. Leave room for the sampled
# leads above the louder GM rhythm section. Keep source fades and pan moves.
TECHNO = {3: (0, -6), 4: (0, 0), 5: (0, -30), 6: (-3, 10), 7: (-6, 8),
          8: (0, 8), 9: (-3, -9), 10: (-2, -17), 12: (3, -14), 14: (1, 16)}
BOSS_MUSIC = {32, 33, 35, 36, 37, 38}
MIX = {
    23: {**TECHNO, 13: (3, -16)},
    24: {**TECHNO, 2: (-4, 0), 13: (-4, -10), 15: (2, -16)},
    33: {3: (-6, 0), 6: (-2, 0), 7: (3, -27), 8: (-2, 8), 9: (1, 27)},
    42: {1: (-3, 0), 2: (-6, 0), 3: (-8, 0), 4: (0, -16), 5: (2, 18),
         7: (-3, -8), 8: (0, 12)},
    407: {1: (-6, 0), 2: (5, -14), 3: (2, 17), 4: (-6, 0)},
}


# MP2K kit 127 is shared by the music voicegroups. Two sets of kick/snare
# samples, three noise envelopes, ascending toms and pitched crashes.
DRUMS = {
    36: 36, 37: 38, 38: 42, 39: 44, 40: 46,
    41: 41, 42: 43, 43: 45, 44: 47, 45: 50,
    46: 40, 47: 39, 48: 51, 49: 49, 50: 37,
    51: 35, 52: 40, 53: 57, 54: 49, 55: 55,
    **soundfont.EXTRA_KEYS,
}


TECHNO_FILES = {23: 'Techno_Base_Act_1.mid', 24: 'Techno_Base_Act_2.mid'}


def replacements(root):
    sources = recordings(root / 'Extra_Music')
    boss = root / 'music' / (ARRANGEMENTS[32] + '.mid')
    if boss.is_file():
        sources[32] = boss
    for song, name in TECHNO_FILES.items():
        path = root / 'extra_midi' / name
        if path.is_file():
            sources[song] = path
    return sources


# The two GM arrangements use the same channel layout. Values are
# (program, volume, pan). Keep the 303 and four-on-the-floor kick centered.
TECHNO_CHANNELS = {
    0: (18, 105, 52), 1: (38, 94, 64), 2: (80, 91, 74),
    3: (80, 79, 38), 4: (17, 110, 84), 6: (87, 86, 55),
    7: (61, 100, 73), 8: (81, 90, 78), 9: (25, 99, 64),
    10: (50, 111, 47), 11: (127, 85, 64),
}


def techno_mix(midi):
    for track in midi.tracks:
        for msg in track:
            if msg.is_meta:
                continue
            # Act 2 puts two conflicting program changes on the drum
            # channel. Give the break its own layered Standard kit.
            if track.name == 'Amen Break':
                msg.channel = 11
                if msg.type in ('note_on', 'note_off') and msg.note == 28:
                    msg.note = 37  # rim layer on the snare accents
            program, volume, pan = TECHNO_CHANNELS[msg.channel]
            if msg.type == 'program_change':
                msg.program = program
            elif msg.type == 'control_change' and msg.control == 7:
                msg.value = volume
            elif msg.type == 'control_change' and msg.control == 10:
                msg.value = pan


def extend_pinch(midi, source, passes=5):
    """Repeat the marked phrase in ticks, keeping the intro and final hit once."""
    tick = 0
    markers = {}
    for msg in source.tracks[0]:
        tick += msg.time
        if msg.type == 'marker':
            markers[msg.text] = tick
    start, end = markers['['], markers[']']
    period = end - start
    assert period > 0
    for track in midi.tracks:
        intro, phrase, tail = [], [], []
        tick = 0
        for msg in track:
            tick += msg.time
            # Releases at either boundary belong to the preceding phrase.
            off = msg.type == 'note_off' or (msg.type == 'note_on' and not msg.velocity)
            position = tick - int(off)
            section = intro if position < start else phrase if position < end else tail
            section.append((tick, msg))
        track.clear()
        previous = 0
        sections = [(0, intro)]
        sections.extend((i * period, phrase) for i in range(passes))
        sections.append(((passes - 1) * period, tail))
        for offset, section in sections:
            for tick, msg in section:
                at = tick + offset
                track.append(msg.copy(time=at - previous))
                previous = at


def arrange(song, src, dest):
    midi = mido.MidiFile(src, clip=True)
    if src.name == TECHNO_FILES.get(song):
        techno_mix(midi)
        midi.save(dest)
        return
    parts = iter(PARTS.get(song, []))
    channels = iter(i for i in range(16) if i != 9)
    kit_available = True
    out = mido.MidiFile(type=1, ticks_per_beat=midi.ticks_per_beat)
    part = 0
    for track in midi.tracks:
        dst = out.add_track()
        native = song in PARTS and any(x.type == 'note_on' and x.velocity for x in track)
        if native:
            patch = next(parts)
            part += 1
            gain, pan = MIX.get(song, {}).get(part, (0, 0))
            # Keep each part's controllers independent. The melodic-bank kit
            # also carries non-GM triggers above the regular drum range.
            program = patch
            if patch == D and kit_available and not any(
                    x.type == 'note_on' and x.note in soundfont.EXTRA_KEYS for x in track):
                channel, program = 9, 0
                kit_available = False
            else:
                channel = next(channels)
                if patch == D:
                    program = 127
            if patch >= SA2:
                dst.append(mido.Message('control_change', channel=channel, control=0,
                                        value=soundfont.SA2_BANK))
                program -= SA2
            dst.append(mido.Message('program_change', channel=channel, program=program))
            if pan:
                dst.append(mido.Message('control_change', channel=channel, control=10, value=64 + pan))
        delay = 0
        for x in track:
            if x.type == 'end_of_track':
                continue  # includes an overflowing delta in mus_final_ending
            delay += x.time
            if x.is_meta and x.type != 'set_tempo' or x.type == 'sysex':
                continue
            # The GS arrangement sets up a second percussion channel via
            # SysEx. Use the auxiliary Standard kit for the first part so
            # the Electronic kit can take FluidSynth's drum channel.
            if song == 32 and not x.is_meta and x.channel in (9, 10):
                x.channel = 10 if x.channel == 9 else 9
                if x.type == 'program_change' and x.channel == 10:
                    x.program = 127
            if x.type == 'control_change':
                if native and x.control == 20:
                    # MP2K BENDR is a semitone range. Select MIDI RPN 0,
                    # set the range, then deselect it before later CCs.
                    for cc, value in ((101, 0), (100, 0), (6, x.value), (101, 127), (100, 127)):
                        dst.append(x.copy(channel=channel, control=cc, value=value, time=delay))
                        delay = 0
                    continue
                if x.control in (0, 32) or (native and x.control not in (1, 7, 10, 11, 64)):
                    continue
                if x.control == 10:
                    x.value = round(64 + .76 * (x.value - 64)) + (pan if native else 0)
            if native and not x.is_meta:
                if x.type == 'program_change':
                    if song == 3 and patch == 108:
                        x.program = {70: 108, 71: 109, 72: 110, 73: 111}[x.program]
                    elif patch == SA2 + 99:
                        assert x.program in (99, 100, 101)
                    else:
                        continue
                if patch == D and x.type in ('note_on', 'note_off'):
                    x.note = DRUMS[x.note]
                # MP2K scales amplitude linearly. Compensate for the synth's
                # steeper response without flattening accents or fades.
                if x.type == 'note_on' and x.velocity:
                    x.velocity = round(127 * (x.velocity / 127) ** .75)
                if x.type == 'control_change' and x.control == 7:
                    # FluidSynth applies a quadratic volume curve.
                    x.value = min(127, round(127 * (x.value / 127) ** .75 * 10 ** (gain / 40)))
                x.channel = channel
            dst.append(x.copy(time=delay))
            delay = 0
    assert next(parts, None) is None, src
    if song == 33:
        extend_pinch(out, midi)
    out.save(dest)


def loops(sequence):
    # The original sequence controls playback even for replacement arrangements.
    markers = {x.text for track in mido.MidiFile(sequence).tracks
               for x in track if x.type == 'marker'}
    return {'[', ']'} <= markers


def midi_mix(song, src):
    # Bass, low mids, presence, air and side gain relative to the mid signal.
    bass, body, bite, air, width = 2, -2, 1, 3, 1.25
    if song in BOSS_MUSIC:
        bass, body, bite, air, width = 5, -5, 0, 9, 2.0
    elif src.name == TECHNO_FILES.get(song):
        # The supplied 303 and 808 kick already fill the low end.
        bass, body, bite, air, width = 0, -1, 1, 3, 1.8
    elif song in (23, 24):
        bass, body, bite, air, width = 5, -2, 1, 6, 1.9
    elif song in (25, 26):
        bass, body, bite, air, width = 5, -4, 1, 8, 1.35
    return (f'highpass=f=28,bass=g={bass}:f=85,equalizer=f=210:t=q:w=0.85:g={body},'
            f'equalizer=f=3300:t=q:w=1:g={bite},treble=g={air}:f=6500,'
            f'extrastereo=m={width}:c=0')


def synthesize(song, src, mid, raw):
    arrange(song, src, mid)
    synth = subprocess.run([
        'fluidsynth', '-ni', '-q', '-g', '0.25', '-r', '44100', '-O', 'float',
        '-o', 'synth.polyphony=512', '-o', 'synth.reverb.room-size=0.32',
        '-o', 'synth.reverb.level=0.22', '-o', 'synth.chorus.level=0.4',
        '-F', raw, BANK, mid,
    ], capture_output=True, text=True)
    if synth.returncode or 'fluidsynth: error:' in synth.stderr:
        raise RuntimeError(synth.stderr)
    return mido.MidiFile(mid).length


def decode_recording(src, raw):
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', src, '-ar', '44100',
                    '-ac', '2', '-c:a', 'pcm_f32le', raw], check=True)
    # Trim only the outer padding. Preserve internal rests and quiet tails.
    with sf.SoundFile(raw) as stream:
        active = []
        for i, block in enumerate(stream.blocks(44100, dtype='float32')):
            hits = np.where(np.max(abs(block), axis=1) > .0005)[0]
            if hits.size:
                active.extend([i * 44100 + hits[0], i * 44100 + hits[-1]])
        if not active:
            raise ValueError(f'{src}: silent recording')
        return max(0, active[0] - 220), min(len(stream), active[-1] + 441)


# Silence for the drive to stop in: TAIL in src/cdda.c.
PAD = 40 * 588


def render(job):
    song, src, name, tmp = job
    mid, raw = tmp / (name + '.mid'), tmp / (name + '.wav')
    recording = src.suffix == '.mp3'
    if recording:
        skip, stop = decode_recording(src, raw)
        eq = 'anull'
    else:
        length = synthesize(song, src, mid, raw)
        eq = midi_mix(song, src)
    meter = subprocess.run(['ffmpeg', '-nostats', '-i', raw, '-af', eq + ',silencedetect=n=-80dB:d=0.01,ebur128=framelog=verbose',
                            '-f', 'null', '-'], capture_output=True, text=True, check=True)
    loudness = float(re.findall(r'I:\s+(-?[\d.]+) LUFS', meter.stderr)[-1])
    if loudness < -60:
        raise ValueError(f'{src}: silent render')
    if recording:
        fade = 220 if song == 3 else 441
    else:
        start = re.search(r'silence_start: ([\d.]+)', meter.stderr)
        end = re.search(r'silence_end: ([\d.]+)', meter.stderr)
        skip = 0
        if start and end and float(start[1]) == 0:
            skip = max(0, round((float(end[1]) - .005) * 44100))
        stop = round((length + 1.25) * 44100)
        fade = 44100
    frames = (stop - skip + 587) // 588 * 588 + PAD
    # The supplied boss mix has short, dense hits. Tame the higher crest
    # factor of the MIDI kit after level matching, without limiting the MP3.
    ceiling = .84 if recording else .44 if song in BOSS_MUSIC else .65
    filters = (f'{eq},atrim=start_sample={skip}:end_sample={stop},asetpts=PTS-STARTPTS,'
               f'volume={-16-loudness}dB,alimiter=limit={ceiling}:attack=5:release=55:level=0:latency=1,'
               f'afade=t=out:ss={stop-skip-fade}:ns={fade},apad=whole_len={frames},atrim=end_sample={frames}')
    dest = OUTPUT / (name + '.wav')
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', raw, '-af', filters, '-ar', '44100',
                    '-ac', '2', '-c:a', 'pcm_s16le', dest], check=True)
    raw.unlink()
    print(f'{name}  {dest.stat().st_size/176400:.1f}s  {src.name}', flush=True)


def build_music(tmp):
    OUTPUT.mkdir(exist_ok=True)
    soundfont.build(SOURCE, BANK)
    songs = re.findall(r'song C_DECL\((\w+)\)', (ROOT / 'sound/sa2/song_table.inc').read_text())
    overrides = replacements(ROOT)
    jobs, mapping = [], []
    for index, song in enumerate(ORDER, 1):
        stem = songs[song]
        name = f'{index:02}_{stem.removeprefix("mus_").replace("__act_", "_")}'
        src = ROOT / 'music' / (ARRANGEMENTS[song] + '.mid') if song in ARRANGEMENTS else MIDI / (stem + '.mid')
        jobs.append((song, overrides.get(song, src), name, tmp))
        mapping.append(f'    {{ {song}, {index + 2}, {int(loops(MIDI / (stem + ".mid")))} }}, /* {name} */')
    expected = {name + '.wav' for _, _, name, _ in jobs}
    extra = {path.name for path in OUTPUT.glob('*.wav')} - expected
    # Retire only outputs listed by the previous generator.
    previous = Path('build/audio_map.h')
    if previous.exists():
        for old in re.findall(r'/\* (\d\d_\w+) \*/', previous.read_text()):
            filename = old + '.wav'
            if filename in extra:
                (OUTPUT / filename).replace(previous.parent / filename)
                extra.remove(filename)
    if extra:
        raise ValueError(f'Unexpected CD tracks in {OUTPUT}: {sorted(extra)}')
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(render, jobs))
    return mapping
