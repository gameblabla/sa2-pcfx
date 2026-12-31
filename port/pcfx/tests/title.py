"""Check both KING logo fetches and the VDC menu rows in emulator output."""
from PIL import Image

for scene, rows in [('press', [150]), ('mode', [136,154]), ('single', [140,158,176])]:
    image = Image.open('build/'+scene+'.png').convert('RGB')
    logo = image.crop((32,24,224,100))
    assert sum(r > 180 and g > 120 and b < 90 for r,g,b in logo.get_flattened_data()) > 1000
    # Open sky below the clouds. Stale intro water tiles once showed here.
    sky = image.crop((0,184,256,196)).get_flattened_data()
    assert sum(b > 150 and r < 80 for r,g,b in sky) > 2900, (scene, 'sky')
    for y in rows:
        row = image.crop((45,y-8,211,y+8))
        assert sum(max(rgb) < 70 for rgb in row.get_flattened_data()) > 90, (scene, y)
    assert sum(min(rgb) > 220 for rgb in image.crop((45,rows[0]-8,211,rows[0]+8)).get_flattened_data()) > 100
