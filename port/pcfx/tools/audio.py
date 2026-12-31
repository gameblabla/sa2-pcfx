"""Generate the PC-FX CD-DA music tracks and song map."""
from pathlib import Path
import tempfile

from remaster import build_music


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as td:
        tracks = build_music(Path(td))
    Path('build/audio_map.h').write_text(
        'static const struct { u16 song_id; u8 track, loop; } cdda_tracks[] = {\n'
        + '\n'.join(tracks) + '\n};\n'
    )
