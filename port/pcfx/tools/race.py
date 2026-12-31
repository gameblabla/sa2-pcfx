"""Pack the menus of the two-player modes and the art of their split view."""
from struct import pack, unpack_from, iter_unpack
from pathlib import Path
from PIL import Image, ImageDraw
from pack import CHARACTERS, pixels, color, encode_vdc_pieces

archive = Path('build/objects.bin').read_bytes()
records = list(iter_unpack('<IIIHHHH', Path('build/objects.idx').read_bytes()))


def sprite(anim, index):
    _, off, size, _, w, h, _ = [r for r in records if r[3] == anim][index]
    data = pixels(archive[off+32:off+32+size], w, h)[:h, :w]
    pal = []
    for c in unpack_from('<16H', archive, off):
        y, u, v = c >> 8, (c & 240)-128, (c & 15)*16-128
        pal.append(tuple(max(0, min(255, round(n))) for n in
                         (y+1.402*v, y-.344*u-.714*v, y+1.772*u)))
    image = Image.new('RGBA', (w, h))
    image.putdata([pal[i]+(255 if i else 0,) for i in data.flat])
    return image

# Small block capitals drawn directly on the native pixel grid.
FONT = dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-<>", [
    "0e11111f111111","1e11111e11111e","0f10101010100f","1e11111111111e",
    "1f10101e10101f","1f10101e101010","0f10101711110f","1111111f111111",
    "1f04040404041f","0702020212120c","11121418141211","1010101010101f",
    "111b1515111111","11191513111111","0e11111111110e","1e11111e101010",
    "0e11111115120d","1e11111e141211","0f10100e01011e","1f040404040404",
    "1111111111110e","11111111110a04","1111111515150a","11110a040a1111",
    "11110a04040404","1f01020408101f","0e11131519110e","040c040404040e",
    "0e11010204081f","1e01010e01011e","02060a121f0202","1f10101e01011e",
    "0e10101e11110e","1f010204080808","0e11110e11110e","0e11110f01010e",
    "0000001f000000","01020408040201","10080402040810"]))
WHITE, INK, GOLD = '#fffaff', '#101433', '#ffdb35'
ACCENTS = ['#42edff', '#ff8770']
NAMES = [name.upper() for name, *_ in CHARACTERS]
# The life icons use a different order than the character IDs.
ICONS = [sprite(1125, i) for i in [0, 3, 1, 2, 4]]
ART = [sprite(736, i) for i in [0, 4, 12, 16, 24]]


def label(d, x, y, text, fill=WHITE, scale=1, slant=False):
    for ch in text:
        if ch != ' ':
            for j, bits in enumerate(bytes.fromhex(FONT[ch])):
                for i in range(5):
                    if bits & (16 >> i):
                        xx = x + i*scale + ((6-j)//2 if slant else 0)
                        yy = y + j*scale
                        d.rectangle((xx, yy, xx+scale-1+slant, yy+scale-1), fill)
        x += 6 * scale + slant


def panel(id, ch, ready):
    accent = ACCENTS[id]
    bg, dark = [('#17437b', '#122759'), ('#8c2847', '#501f48')][id]
    im = Image.new('RGB', (256, 80), INK)
    d = ImageDraw.Draw(im)
    d.polygon([(8,1),(255,1),(247,78),(0,78)], dark)
    d.polygon([(8,1),(178,1),(148,78),(0,78)], bg)
    d.polygon([(8,1),(98,1),(91,15),(6,15)], accent)
    d.line((7,1,254,1),accent,2)
    d.line((1,78,246,78),accent)
    label(d,16,5,'PLAYER '+str(id+1),INK,1,True)
    label(d,15,24,NAMES[ch],INK,2,True)
    label(d,15,22,NAMES[ch],WHITE,2,True)
    if ready:
        d.rectangle((104,3,142,15), GOLD)
        label(d,108,6,'READY',INK,1,True)
    else:
        label(d,10,54,'<',accent)
        label(d,162,54,'>',accent)
    for i, icon in enumerate(ICONS):
        if ready and i != ch:
            continue
        x = 20 + i*28
        d.rounded_rectangle((x,46,x+23,69),3, GOLD if i == ch else INK,
                            WHITE if i == ch else dark, 2)
        im.paste(icon,(x+4,50),icon)
        if i == ch:
            d.polygon([(x+7,41),(x+15,41),(x+11,45)],GOLD)
    art = ART[ch].crop(ART[ch].getbbox())
    # Keep the original pixels. The panel's lower edge crops the legs.
    art = art.crop((0,0,art.width,min(art.height,75)))
    im.paste(art, (207-art.width//2,78-art.height), art)
    return im


ZONES = ['LEAF FOREST', 'HOT CRATER', 'MUSIC PLANT', 'ICE PARADISE',
         'SKY CANYON', 'TECHNO BASE', 'EGG UTOPIA']
MODES = [
    ('ZONE RACE', ['FIRST TO THE GOAL WINS', '10 MINUTES - SPECIAL ITEMS', 'ANY CLEARED ZONE'], [0, 1, 2, 3, 4]),
    ('RING HUNT', ['MOST RINGS IN 3 MINUTES WINS', 'HIT YOUR RIVAL TO TAKE RINGS', 'SONIC AGAINST CREAM'], [0, 1]),
]


def mode_panel(mode, chosen):
    name, lines, icons = MODES[mode]
    accent = GOLD if chosen else '#5a648c'
    im = Image.new('RGB', (256, 80), INK)
    d = ImageDraw.Draw(im)
    d.polygon([(8,1),(255,1),(247,78),(0,78)], '#17437b' if chosen else '#1a2046')
    d.polygon([(8,1),(255,1),(253,19),(6,19)], accent)
    label(d, 16, 4, name, INK, 2, True)
    for i, line in enumerate(lines):
        label(d, 16, 28 + 11*i, line, WHITE if chosen else '#8c96b4')
    for i, id in enumerate(icons):
        im.paste(ICONS[id], (16 + 20*i, 60), ICONS[id])
    if mode:
        for i in range(3):
            ring = sprite(726, 0)
            im.paste(ring, (62 + 18*i, 60), ring)
    if chosen:
        d.polygon([(232,34),(242,42),(232,50)], GOLD)
    d.line((1,78,246,78), accent)
    return im


def zone_row(zone, act):
    """Act 0 and 1 are the cursor. 2 is a row without it."""
    im = Image.new('RGB', (256, 24), INK)
    d = ImageDraw.Draw(im)
    chosen = act < 2
    d.polygon([(6,1),(255,1),(249,22),(0,22)], '#17437b' if chosen else '#1a2046')
    icon = sprite(1116, zone)
    icon = icon.crop(icon.getbbox())
    if icon.height > 20:
        icon = icon.resize((icon.width * 20 // icon.height, 20), Image.Resampling.NEAREST)
    im.paste(icon, (24 - icon.width//2, 12 - icon.height//2), icon)
    label(d, 44, 8, f'{zone+1} ' + ZONES[zone], WHITE if chosen else '#8c96b4')
    for i in range(2):
        x = 164 + 42*i
        if i == act:
            d.rectangle((x,4,x+37,19), GOLD)
        label(d, x+4, 8, f'ACT {i+1}', INK if i == act else WHITE if chosen else '#8c96b4')
    return im


def strip(height, texts):
    """A header or a footer: (x, text, color, scale)."""
    im = Image.new('RGB', (256, height), INK)
    d = ImageDraw.Draw(im)
    for x in range(0, 256, 8):
        for y in range(0, height, 8):
            if (x+y) % 16:
                d.rectangle((x,y,x+7,y+7), '#191e42')
    for x, text, fill, scale in texts:
        label(d, x, 8 + (15 if height == 40 else 9) - 4*scale, text, fill, scale, True)
    return im


COUNTDOWN = 20 # Seconds to pick a runner


def countdown(n):
    """The seconds that are left, for the last four columns of the header."""
    im = strip(40, [(13, 'PICK A RUNNER', GOLD, 2)])
    d = ImageDraw.Draw(im)
    label(d, 222 if n > 9 else 234, 9, str(n), WHITE if n > 5 else ACCENTS[1], 2, True)
    return im


# The art of the split view shares one sprite palette.
KEY = (0, 255, 0)


def banner(text):
    im = Image.new('RGB', (96,16), KEY)
    d = ImageDraw.Draw(im)
    d.polygon([(6,0),(95,0),(89,15),(0,15)], INK)
    d.line((6,0,95,0), GOLD)
    d.line((0,15,89,15), GOLD)
    label(d, (96-6*len(text))//2, 4, text)
    return im


def cursor(id, angle):
    """SA2's own arrow in the player's color, pointing up, up right or right."""
    source = sprite(863, 0).rotate(-angle, Image.Resampling.NEAREST)
    im = Image.new('RGB', (16,16), KEY)
    accent = tuple(int(ACCENTS[id][i:i+2], 16) for i in (1,3,5))
    dark = tuple(v * 5 // 8 for v in accent)
    for i, (r, g, b, a) in enumerate(source.get_flattened_data()):
        if a:
            im.putpixel((i%16, i//16), (255,250,255) if min(r,g,b) > 160 else (16,20,51) if max(r,g,b) < 70
                        else accent if g > 60 else dark)
    return im


def marker(id):
    """Sits above a runner that is in view."""
    im = Image.new('RGB', (16,16), KEY)
    d = ImageDraw.Draw(im)
    d.polygon([(0,0),(15,0),(15,9),(10,9),(8,14),(7,14),(5,9),(0,9)], INK)
    d.polygon([(1,1),(14,1),(14,8),(9,8),(8,12),(7,12),(6,8),(1,8)], ACCENTS[id])
    label(d, 2, 1, 'P', INK)
    label(d, 9, 1, str(id+1), INK)
    return im


PLATES = ['WINNER', 'DEFEAT', 'DRAW', 'RUN REMATCH', 'SEL MENU', 'PAUSED']


def view_art():
    images = [banner(text) for text in PLATES]
    for id in range(2):
        images += [cursor(id, angle) for angle in (0, 45, 90)] + [marker(id)]
    for anim in (879, 880):
        flag = sprite(anim, 0)
        im = Image.new('RGB', (16,16), KEY)
        im.paste(flag, (0,0), flag)
        images.append(im)
    sheet = Image.new('RGB', (96, 16*len(images)), KEY)
    for i, im in enumerate(images):
        sheet.paste(im, (0,16*i))
    counts = sheet.getcolors(1 << 16)
    # Keep the most used colors and draw the few others with the nearest one.
    colors = [c for _, c in sorted(counts, reverse=True) if c != KEY][:15]
    def index(c):
        return 0 if c == KEY else 1 + min(range(len(colors)), key=lambda i: sum((a-b)**2 for a, b in zip(colors[i], c)))
    out = b''.join(p for im in images for _, _, p in
                   encode_vdc_pieces(bytes(index(c) for c in im.get_flattened_data()), *im.size, True))
    colors += [(0,0,0)] * (15 - len(colors))
    return pack('<16H', 0x88, *(color(' '.join(map(str, c))) for c in colors)) + out


def menus():
    """One atlas of 256-pixel strips. The game places their map rows."""
    strips = {
        'MODE_HEAD': [strip(40, [(13, 'MULTIPLAYER', GOLD, 2), (166, '2 PLAYERS', WHITE, 1)])],
        'ZONE_HEAD': [strip(40, [(13, 'ZONE RACE', GOLD, 2), (151, 'PICK A ZONE', WHITE, 1)])],
        'MODE_FOOT': [strip(32, [(16, 'P1 PICKS', ACCENTS[0], 1), (94, 'RUN OK', GOLD, 1), (188, 'II BACK', ACCENTS[1], 1)])],
        'RACER_FOOT': [strip(32, [(16, '<> PICK', ACCENTS[0], 1), (86, 'RUN READY', GOLD, 1), (188, 'II BACK', ACCENTS[1], 1)])],
        'ZONE_FOOT': [strip(32, [(16, 'P1 PICKS', ACCENTS[0], 1), (86, 'RUN START', GOLD, 1), (188, 'II BACK', ACCENTS[1], 1)])],
        'BLANK': [Image.new('RGB', (256, 24), INK)],
        'MODES': [mode_panel(m, c) for m in range(2) for c in range(2)],
        'RACERS': [panel(id, ch, ready) for ready in range(2) for id in range(2) for ch in range(5)],
        'ZONES': [zone_row(z, a) for z in range(7) for a in range(3)],
        'COUNTDOWN': [countdown(n) for n in range(COUNTDOWN + 1)],
    }
    height = sum(im.height for images in strips.values() for im in images)
    canvas = Image.new('RGB', (256, height), INK)
    defines, y = [], 0
    for name, images in strips.items():
        defines.append(f'#define RACE_{name} {y//8}')
        for im in images:
            canvas.paste(im, (0,y))
            y += im.height
    canvas = canvas.quantize(255, dither=Image.Dither.NONE)
    pal = canvas.getpalette() + [0]*765
    colors = [color(' '.join(map(str,pal[i:i+3]))) for i in range(0,765,3)]
    dictionary = {}
    bat = []
    for y in range(0,canvas.height,8):
        for x in range(0,256,8):
            tile = bytes(i+1 for i in canvas.crop((x,y,x+8,y+8)).get_flattened_data())
            bat.append(dictionary.setdefault(tile,len(dictionary)))
    cg = bytearray(b''.join(dictionary))
    cg[::2], cg[1::2] = cg[1::2], cg[::2]
    assert len(cg) <= 0x24000, len(cg)
    defines += [f'#define RACE_ROWS {canvas.height//8}', f'#define RACE_SECONDS {COUNTDOWN}']
    print(f'race menus: {len(dictionary)} tiles, {canvas.height//8} rows')
    return pack('<256H', 0x88, *colors) + pack(f'<{len(bat)}H',*bat) + cg, defines


def build():
    ui, defines = menus()
    art = view_art()
    data = ui + art
    data += bytes(-len(data)%2048)
    names = ['WINNER', 'DEFEAT', 'DRAW', 'REMATCH', 'MENU', 'PAUSED']
    defines += [f'#define RACE_UI_SIZE {len(data)}', f'#define RACE_ART {len(ui)}',
                f'#define RACE_ART_PATTERNS {(len(art) - 32)//128}',
                'enum { ' + ', '.join(f'PLATE_{n} = {6*i}' for i, n in enumerate(names))
                + f', CURSOR_ART = {6*len(PLATES)}, FLAG_ART = {6*len(PLATES) + 8} }};']
    Path('build/race.bin').write_bytes(data)
    Path('build/race.h').write_text('\n'.join(defines+['']))


if __name__ == '__main__':
    build()
