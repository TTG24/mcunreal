#!/usr/bin/env python3
"""Everything the GUI painter (Gui/MCGuiDraw.cpp) samples, from the client jar:
  Textures/mcguiatlas.png  all gui sprites, gui textures, effect icons, default skins, map decorations and font pages (nearest filter)
  Textures/gui/*.png       textures whose .mcmeta says blur (linear filter), kept separate
  Data/mcguiatlas.bin      rectangles, sprite scaling (nine-slice, tile), animations, glyph tables
Usage: python Tools/build_gui_atlas.py [jar]"""
import io, json, os, struct, sys, zipfile
from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Content', 'MCUnreal')
JAR = sys.argv[1] if len(sys.argv) > 1 else 'G:/minecraftunreal/mc264-data/client-26.4.jar'
W = 2048
z = zipfile.ZipFile(JAR); names = set(z.namelist())
A = 'assets/minecraft/'; T = A + 'textures/'
png = lambda n: Image.open(io.BytesIO(z.read(n))).convert('RGBA')
meta = lambda n: json.loads(z.read(n + '.mcmeta')) if n + '.mcmeta' in names else {}

SKIP = ('gui/title/background/', 'gui/title/mojangstudios')
PREFIX = ('gui/', 'mob_effect/', 'misc/', 'entity/player/', 'map/', 'font/')
images = {}; info = {}; blur = []
for n in sorted(names):
    if not (n.startswith(T) and n.endswith('.png')): continue
    r = n[len(T):]
    if r != 'block/dirt.png' and (not r.startswith(PREFIX) or r.startswith(SKIP)): continue # dirt: menu background while the panorama files are missing
    m = meta(n)
    if m.get('texture', {}).get('blur') or r.startswith('misc/enchanted_glint'):
        blur.append(r); continue
    if r.startswith('gui/sprites/'): key = r[12:-4]
    elif r.startswith('mob_effect/'): key = r[:-4]
    else: key = 'textures/' + r
    images[key] = png(n); info[key] = m

# shelf packing, tallest first, one transparent pixel between neighbours
white = Image.new('RGBA', (4, 4), (255, 255, 255, 255)); images['#white'] = white; info['#white'] = {}
order = sorted(images, key=lambda k: (-images[k].height, -images[k].width, k)); pos = {}; x = y = shelf = 0
for k in order:
    w, h = images[k].size
    if x + w > W: x = 0; y += shelf + 1; shelf = 0
    pos[k] = (x, y); x += w + 1; shelf = max(shelf, h)
H = 1
while H < y + shelf: H *= 2
atlas = Image.new('RGBA', (W, H), (0, 0, 0, 0))
for k in order: atlas.paste(images[k], pos[k])
atlas.save(os.path.join(ROOT, 'Textures', 'mcguiatlas.png'))
os.makedirs(os.path.join(ROOT, 'Textures', 'gui'), exist_ok=True)
for r in blur: png(T + r).save(os.path.join(ROOT, 'Textures', 'gui', os.path.basename(r)))

out = bytearray(b'MCG1'); s = lambda t: out.extend(bytes([len(t.encode())]) + t.encode()); p = lambda f, *a: out.extend(struct.pack('<' + f, *a))
p('III', W, H, len(order))
for k in order:
    w, h = images[k].size; g = info[k].get('gui', {}).get('scaling', {}); a = info[k].get('animation')
    s(k); p('4H', *pos[k], w, h); kind = {'stretch': 0, 'tile': 1, 'nine_slice': 2}[g.get('type', 'stretch')]; b = g.get('border', 0)
    b = b if isinstance(b, dict) else dict(left=b, top=b, right=b, bottom=b)
    p('B7H', kind, g.get('width', 0), g.get('height', 0), b['left'], b['top'], b['right'], b['bottom'], int(g.get('stretch_inner', False)))
    if a is None: p('H', 0); continue
    # AnimationMetadataSection.calculateFrameSize: given sizes, else the shorter side for both
    fw, fh = a.get('width'), a.get('height'); side = min(w, h)
    if fw is None and fh is None: fw = fh = side
    elif fw is None: fw = w
    elif fh is None: fh = h
    ft = a.get('frametime', 1); fr = a.get('frames') or list(range((w // fw) * (h // fh)))
    fr = [(f, ft) if isinstance(f, int) else (f['index'], f.get('time', ft)) for f in fr]
    p('3H', len(fr), fw, fh)
    for f in fr: p('2H', *f)

def glyphs(font, seen=None):
    """first provider that has a character wins (FontManager / FontSet)"""
    g = {} if seen is None else seen
    for pr in json.loads(z.read(A + 'font/' + font + '.json'))['providers']:
        if pr['type'] == 'reference': glyphs(pr['id'].split(':')[-1], g)
        elif pr['type'] == 'space':
            for c, a in pr['advances'].items(): g.setdefault(ord(c), (0, 0, 0, 0, 1.0, 0.0, float(a)))
        elif pr['type'] == 'bitmap':
            f = pr['file'].split(':')[-1]; key = 'textures/' + f; im = images[key]; al = im.getchannel('A'); rows = pr['chars']
            cw, ch = im.width // len(rows[0]), im.height // len(rows); sc = pr.get('height', 8) / ch
            for j, row in enumerate(rows):
                for i, c in enumerate(row):
                    if c == '\0' or ord(c) in g: continue
                    bb = al.crop((i * cw, j * ch, i * cw + cw, j * ch + ch)).getbbox(); aw = bb[2] if bb else 0
                    g[ord(c)] = (pos[key][0] + i * cw, pos[key][1] + j * ch, cw, ch, sc, float(pr['ascent']), float(int(0.5 + aw * sc) + 1))
        else: print('font', font, 'provider', pr['type'], 'not baked')
    return g
fonts = ['default', 'alt', 'illageralt']; p('I', len(fonts))
for f in fonts:
    g = glyphs(f); s(f); p('I', len(g))
    for c in sorted(g): p('I4H3f', c, *g[c])
    print(f, len(g), 'glyphs')
open(os.path.join(ROOT, 'Data', 'mcguiatlas.bin'), 'wb').write(out)
print(len(order), 'images', W, 'x', H, 'blur:', blur)
