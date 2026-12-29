# Recolours the armour trim pictures of the client jar with every trim palette (PalettedTextureManager), as png files below Textures/mob/trims.
import io, os, sys, zipfile
from PIL import Image
JAR='G:/minecraftunreal/mc264-data/client-26.4.jar'
OUT=[a for a in sys.argv[1:]] or ['G:/minecraftunreal/mcunreal/Content/MCUnreal/Textures/mob/trims']
z=zipfile.ZipFile(JAR); T='assets/minecraft/textures/'
def img(p): return Image.open(io.BytesIO(z.read(p))).convert('RGBA')
key=[p[:3] for p in img(T+'palettes/trim_base.png').getdata()]
pals={n.split('/')[-1][:-4]:list(img(n).getdata()) for n in z.namelist() if n.startswith(T+'palettes/trim/') and n.endswith('.png')}
done=0
for n in z.namelist():
    if not n.startswith(T+'trims/') or not n.endswith('.png'): continue
    rel=n[len(T+'trims/'):-4].replace('entity/',''); src=img(n); px=list(src.getdata())
    for pal,cols in pals.items():
        m={k:cols[i] for i,k in reversed(list(enumerate(key)))}
        q=[(0,0,0,0) if a==0 else ((*m[(r,g,b)][:3],a*m[(r,g,b)][3]//255) if (r,g,b) in m else (r,g,b,a)) for r,g,b,a in px]
        im=Image.new('RGBA',src.size); im.putdata(q)
        for o in OUT:
            f=f'{o}/{rel}_{pal}.png'; os.makedirs(os.path.dirname(f),exist_ok=True); im.save(f)
        done+=1
print(done,'pictures,',len(pals),'palettes, key',len(key))

# The uncoloured pictures and the palettes themselves, for patterns, materials and pictures that come from data and resource packs (Entity/MCArmorLooks.cpp MCArmor_TrimTexture)
kept=0
for n in z.namelist():
    if not n.endswith('.png'): continue
    if n.startswith(T+'trims/entity/'): rel='base/'+n[len(T+'trims/entity/'):]
    elif n.startswith(T+'palettes/'): rel=n[len(T):]
    else: continue
    for o in OUT: f=f'{o}/{rel}'; os.makedirs(os.path.dirname(f),exist_ok=True); open(f,'wb').write(z.read(n))
    kept+=1
print(kept,'originals')
