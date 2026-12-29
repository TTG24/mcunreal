# build_particles.py : packs assets/minecraft/textures/particle/*.png into Textures/mcparticles.png and writes Data/mcparticles.txt:
#   S <name> <x> <y> <w> <h> <frames> <translucent>     sprite (pixels in the 512 x 512 sheet, first frame)
#   T <type> <overrideLimiter> <sprite,sprite,...>       particle types in registry order (= network id), sprites from assets/minecraft/particles/<type>.json
import zipfile, io, json, re
from PIL import Image
Z = zipfile.ZipFile('G:/minecraftunreal/mc264-data/client-26.4.jar'); A = 'assets/minecraft/'
import os; ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Content', 'MCUnreal'); SIZE = 512
ims = {}
for f in Z.namelist():
    if f.startswith(A + 'textures/particle/') and f.endswith('.png'): ims[f[len(A + 'textures/particle/'):-4]] = Image.open(io.BytesIO(Z.read(f))).convert('RGBA')
sheet = Image.new('RGBA', (SIZE, SIZE)); x = y = rowh = 0; out = []
for n, im in sorted(ims.items(), key=lambda k: (-k[1].height, k[0])):
    if x + im.width > SIZE: x, y, rowh = 0, y + rowh, 0
    assert y + im.height <= SIZE
    sheet.paste(im, (x, y)); rowh = max(rowh, im.height)
    frames = im.height // im.width if A + 'textures/particle/' + n + '.png.mcmeta' in Z.namelist() else 1
    out.append(f"S {n} {x} {y} {im.width} {im.height // frames} {frames} {int(any(0 < a < 255 for a in im.getchannel('A').tobytes()))}"); x += im.width
src = open('G:/minecraftunreal/java-src/m264/net/minecraft/core/particles/ParticleTypes.java', encoding='utf8').read()
types = re.findall(r'=\s*register\(\s*"(\w+)",\s*(true|false)', src)
for t, o in types:
    p = A + f'particles/{t}.json'; tex = [s.split(':')[-1] for s in json.loads(Z.read(p))['textures']] if p in Z.namelist() else []
    for s in tex: assert s in ims, s
    out.append(f"T {t} {int(o == 'true')} {','.join(tex) or '-'}")
sheet.save(os.path.join(ROOT, 'Textures', 'mcparticles.png')); open(os.path.join(ROOT, 'Data', 'mcparticles.txt'), 'w', newline='\n').write('\n'.join(out) + '\n')
print(len(ims), 'sprites', len(types), 'types')
