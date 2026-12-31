"""Pack the simultaneous character picker and the racers' HUD plates."""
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


def panel(id, ch):
    accent = ACCENTS[id]
    bg, dark = [('#17437b', '#122759'), ('#8c2847', '#501f48')][id]
    im = Image.new('RGB', (256, 80), INK)
    d = ImageDraw.Draw(im)
    d.polygon([(8,1),(255,1),(247,78),(0,78)], dark)
    d.polygon([(8,1),(178,1),(148,78),(0,78)], bg)
    for i in range(160,280,12):
        d.line((i,78,i+30,2),bg,5)
    d.polygon([(8,1),(98,1),(91,15),(6,15)], accent)
    d.line((7,1,254,1),accent,2)
    d.line((1,78,246,78),accent)
    label(d,16,5,'PLAYER '+str(id+1),INK,1,True)
    label(d,15,24,NAMES[ch],INK,2,True)
    label(d,15,22,NAMES[ch],WHITE,2,True)
    label(d,10,54,'<',accent)
    label(d,162,54,'>',accent)
    for i, icon in enumerate(ICONS):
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


def banner(id, text):
    im = Image.new('RGB', (96,16), '#00ff00')
    d = ImageDraw.Draw(im)
    d.polygon([(6,0),(95,0),(89,15),(0,15)],INK)
    d.line((6,0,95,0),ACCENTS[id])
    d.line((0,15,89,15),ACCENTS[id])
    label(d,(96-6*len(text))//2,4,text)
    return im


def plate(id, ch):
    im = Image.new('RGB', (96,16), '#00ff00')
    d = ImageDraw.Draw(im)
    d.polygon([(0,0),(95,0),(89,15),(0,15)],INK)
    d.polygon([(0,0),(21,0),(16,15),(0,15)],ACCENTS[id])
    label(d,3,4,'P'+str(id+1), INK)
    icon = ICONS[ch]
    im.paste(icon,(22,0),icon)
    label(d,40,4,NAMES[ch])
    d.line((38,14,89,14),ACCENTS[id])
    q = im.quantize(16, dither=Image.Dither.NONE)
    zero = q.getpixel((95,15))
    pal = q.getpalette() + [0]*48
    def swap(i):
        return 0 if i == zero else zero if i == 0 else i
    colors = [color(' '.join(map(str,pal[3*swap(i):3*swap(i)+3]))) for i in range(16)]
    images = [bytes(swap(i) for i in q.get_flattened_data())]
    # The results reuse the name plate's palette.
    rgb = [pal[3*swap(i):3*swap(i)+3] for i in range(16)]
    used = {swap(i) for _, i in q.getcolors()} - {0}
    def nearest(c):
        if c == (0,255,0):
            return 0
        return min(used, key=lambda i: sum((a-b)**2 for a,b in zip(rgb[i],c)))
    for text in ('WINNER', 'DEFEAT', 'DRAW', 'RUN REMATCH'):
        images.append(bytes(nearest(c) for c in banner(id, text).get_flattened_data()))
    return pack('<16H',*colors)+b''.join(p for data in images for _,_,p in encode_vdc_pieces(data,96,16,True))


def picker():
    canvas = Image.new('RGB', (256, 240+800), INK)
    d = ImageDraw.Draw(canvas)
    for x in range(0,256,8):
        for y in range(0,240,8):
            if (x+y)%16:
                d.rectangle((x,y,x+7,y+7),'#191e42')
    label(d,13,12,'RING RUSH',GOLD,2,True)
    label(d,151,16,'FIRST TO 10',WHITE,1,True)
    for x in (132,230):
        ring = sprite(726,0)
        canvas.paste(ring,(x,11),ring)
    label(d,16,218,'<> PICK',ACCENTS[0])
    label(d,86,218,'RUN START',GOLD)
    label(d,188,218,'II BACK',ACCENTS[1])
    for i in range(10):
        canvas.paste(panel(*divmod(i,5)),(0,240+i*80))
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
    assert len(cg) <= 0x20000
    return pack('<256H', 0x88, *colors) + pack(f'<{len(bat)}H',*bat) + cg


def build():
    ui = picker()
    badges = b''.join(plate(*divmod(i,5)) for i in range(10))
    data = ui + badges
    data += bytes(-len(data)%2048)
    header = [f'#define RACE_UI_SIZE {len(data)}', f'#define RACE_PLATES {len(ui)}']
    Path('build/race.bin').write_bytes(data)
    Path('build/race.h').write_text('\n'.join(header+['']))


if __name__ == '__main__':
    build()
