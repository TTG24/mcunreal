"""Packs every sprite used by item models into Content/MCUnreal/Textures/mcitemsprites.png and writes their rectangles, in the order of
Data/mcitemmodels.bin, to Data/mcitemsprites.bin: i32 width, height, n, then n x { u16 x, y, w, h }. Run after Tools/java/run_dump_items.sh."""
import io, json, os, struct, zipfile
from PIL import Image
R = os.environ.get('MCOUT') or os.path.dirname(os.path.dirname(os.path.abspath(__file__))) + '/Content/MCUnreal/'; J = zipfile.ZipFile('G:/minecraftunreal/mc264-data/client-26.4.jar')
b = open(R + 'Data/mcitemmodels.bin', 'rb').read(); assert b[:4] == b'MCI1'; n = struct.unpack_from('<i', b, 4)[0]; o = 8; names = []
for _ in range(n): k = b[o]; names.append(b[o + 1:o + 1 + k].decode()); o += 1 + k
ims = []; names_in = set(J.namelist()); missing = []
def pic(n): return Image.open(io.BytesIO(J.read(f'assets/minecraft/{n}.png'))).convert('RGBA')
trims = {}  # PalettedPermutations.java: the trim pictures of atlases/items.json, <texture>_<palette>
for s in json.loads(J.read('assets/minecraft/atlases/items.json'))['sources']:
    if s['type'].endswith('paletted_permutations'):
        for t in s['textures']:
            for k, p in s['permutations'].items(): trims[t.split(':')[-1] + s.get('separator', '_') + k] = (t.split(':')[-1], s['palette_key'].split(':')[-1], p.split(':')[-1])
def trim(t, key, pal):  # opaque pixels of the key palette become those of the other one, the picture's alpha stays
    kp, pp = (palette(x) for x in (key, pal)); m = {a[:3]: b for a, b in zip(kp, pp) if a[3]}; im = pic('textures/' + t)
    im.putdata([(*m[c[:3]][:3], c[3] * m[c[:3]][3] // 255) if c[3] and c[:3] in m else c for c in im.getdata()]); return im
def palette(n):
    f = next(x for x in (f'textures/palette/{n}', f'textures/trims/color_palettes/{n.split("/")[-1]}', f'textures/palettes/{n}', f'textures/{n}') if f'assets/minecraft/{x}.png' in names_in); return list(pic(f).getdata())
for s in names:
    f = f'assets/minecraft/textures/{s}.png'
    if s in trims: ims.append(trim(*trims[s])); continue
    if f not in names_in: missing.append(s); ims.append(Image.new('RGBA', (16, 16), (255, 0, 255, 255))); continue
    im = Image.open(io.BytesIO(J.read(f))).convert('RGBA')
    if f + '.mcmeta' in names_in:
        a = json.loads(J.read(f + '.mcmeta')).get('animation')
        if a is not None: w = a.get('width', min(im.size)); h = a.get('height', min(im.size)); fr = a.get('frames', [0])[0]; fr = fr if isinstance(fr, int) else fr['index']; c = im.width // w; im = im.crop((fr % c * w, fr // c * h, fr % c * w + w, fr // c * h + h))
    ims.append(im)
W = 1024; x = y = row = 0; rects = [None] * n
for i in sorted(range(n), key=lambda i: (-ims[i].height, i)):
    w, h = ims[i].size
    if x + w > W: x = 0; y += row; row = 0
    rects[i] = (x, y, w, h); x += w; row = max(row, h)
H = y + row; A = Image.new('RGBA', (W, H)); [A.paste(m, r[:2]) for m, r in zip(ims, rects)]; A.save(R + 'Textures/mcitemsprites.png')
open(R + 'Data/mcitemsprites.bin', 'wb').write(struct.pack('<3i', W, H, n) + b''.join(struct.pack('<4H', *r) for r in rects)); print('sprites', n, 'atlas', A.size, 'not in the jar as files', missing[:20])
