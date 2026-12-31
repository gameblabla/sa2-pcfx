"""Every pair of runners must fit in every act of a match, see share_poses()."""
from pathlib import Path
import re

acts = Path('build/acts.h').read_text()
sizes = [int(b) for b in re.findall(r'\{ \d+, (\d+) \}', acts.split('act_tiles')[0])]
tiles = [tuple(map(int, t)) for t in re.findall(r'\{(\d+), (\d+)\}', acts.split('act_tiles[] =')[1])]
ends = list(map(int, re.search(r'race_poses\[\].*?\{(.*?)\};', Path('build/leaf.h').read_text(), re.S)[1].replace('\n', '').strip(',').split(',')))
fixed = int(re.search(r'RACE_FIXED = (\d+)', Path('src/actors.h').read_text())[1])
names = 'sonic cream tails knuckles amy'.split()

least = None
for act in [i for i in range(21) if i % 3 != 2] + [24]:
    # Leaves out what the objects and Leaf Forest's clouds may use.
    room = 4096 + max(0, 0x10000 - tiles[act][0]//2)//64
    room += (512 if 3 <= act < 24 else 0) + (0x8000 - tiles[act][1]//2)//64 + (0x54000 - sizes[act])//128
    for a in range(5):
        for b in range(a, 5):
            need = 0
            for c in {a, b}:
                core, turns = ends[4*c:4*c+2]
                need += turns - (0 if act//3 == 2 else turns - core) - fixed
            spare = room - need
            assert spare >= 0, (act, names[a], names[b], spare)
            least = min(least or (spare,), (spare, act, names[a], names[b]))
print('Every pair of runners fits in every act. Least room to spare, in patterns:', *least)
