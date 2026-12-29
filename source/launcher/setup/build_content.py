"""Makes the game's own files (Content/MCUnreal) from the files the launcher got from Mojang, on the player's own computer: nothing of Mojang is given away with MCUnreal.

  python.exe setup.bin --files <launcher game folder> --out <empty folder> --java <java.exe> --own <folder with the parts of MCUnreal itself> [--only name,name]

setup.bin is made by pack_setup.py: this script and the project's own scripts (mcunreal/tools), compiled. They carry fixed paths, which are bent into <out>/stage while they are loaded. Beside it lies dump.jar, small programs
that ask the real game for its values. The Java that runs them is the one the Minecraft Launcher brought along; the Python with Pillow lies in the folder python. The result is <out>/Content/MCUnreal; <out>/report.json says
what was made and what is missing. One line of JSON per step goes to standard output, for the launcher's progress bar.
"""
import argparse, glob, io, json, marshal, os, re, shutil, subprocess, sys, tempfile, time, traceback, types, zipfile

A = argparse.ArgumentParser(); [A.add_argument('--' + n, required=n in ('files', 'out'), default='') for n in ('files', 'out', 'java', 'own', 'only')]; A = A.parse_args()
FILES, OUT = (os.path.abspath(p).replace('\\', '/') for p in (A.files, A.out)); HERE = os.path.dirname(os.path.abspath(sys.argv[0])).replace('\\', '/'); PACK = zipfile.ZipFile(sys.argv[0])
STAGE = OUT + '/stage'; S = STAGE + '/mcunreal'; C = S + '/Content/MCUnreal'; DATA = STAGE + '/mc264-data'; FACTS = STAGE + '/facts.json'
VERSION = '26.4.1'; JAR = f'{FILES}/versions/{VERSION}/client.jar'; HIDE = getattr(subprocess, 'CREATE_NO_WINDOW', 0); STDOUT = sys.stdout

def say(**k): print(json.dumps(k), file=STDOUT, flush=True)
class Missing(Exception): pass
def need(path, what):
    if not os.path.exists(path): raise Missing(what)
def link(src, dst):
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.exists(dst): os.remove(dst)
    shutil.copyfile(src, dst)                                   # a copy, not a link: a script that rewrites it must not change the checked file

# ---- the project's scripts: compiled code whose fixed paths are replaced while it is loaded
FIX = [('G:/minecraftunreal/mcunreal', S), ('G:/minecraftunreal/mc264-data', DATA), ('@facts@', FACTS), ('@store@', STAGE + '/store')]
def bent(v):
    if isinstance(v, str):
        for a, b in FIX: v = v.replace(a, b).replace(a.replace('/', '\\'), b)
        return v
    if isinstance(v, tuple): return tuple(map(bent, v))
    return v.replace(co_consts=bent(v.co_consts)) if isinstance(v, types.CodeType) else v
def code(name): return bent(marshal.loads(PACK.read('s/' + name[:-3])))
class Quiet(io.TextIOWrapper):                                   # what a script says is kept for the report only
    def __init__(s): super().__init__(io.BytesIO(), encoding='utf-8', write_through=True)
def py(name, *args, facts=False, after=()):
    def go():
        if facts: need(FACTS, 'the lists of the game (made by an earlier step)')
        for f in after: need(f'{C}/{f}', f + ' (made by an earlier step)')
        m = types.ModuleType('__main__'); m.__file__ = f'{S}/tools/{name}'; was = sys.argv, sys.stdout, sys.stderr, sys.modules['__main__']; q = Quiet(); sys.argv, sys.stdout, sys.stderr, sys.modules['__main__'] = [m.__file__, *args], q, q, m; os.chdir(S)
        try: exec(code(name), m.__dict__)
        except SystemExit as e:
            if e.code: raise RuntimeError((str(e.code) + ' ' + q.buffer.getvalue().decode('utf-8', 'replace')).strip()[-700:])
        finally: sys.argv, sys.stdout, sys.stderr, sys.modules['__main__'] = was
    return go
def run(cmd, cwd=None):
    r = subprocess.run(cmd, cwd=cwd or S, capture_output=True, text=True, encoding='utf-8', errors='replace', creationflags=HIDE, timeout=900)
    if r.returncode: raise RuntimeError((r.stderr or r.stdout).strip()[-700:])
    return r.stdout

# ---- parts that are plain copies out of the jar or the asset store
def index(): return json.load(open(f'{FILES}/assets/indexes/{json.load(open(f"{FILES}/versions/{VERSION}/{VERSION}.json", encoding="utf-8"))["assetIndex"]["id"]}.json', encoding='utf-8'))['objects']
def asset(key, dst):
    h = index_()[key]['hash']; p = f'{FILES}/assets/objects/{h[:2]}/{h}'; need(p, 'asset ' + key); link(p, dst)
_i = {}
def index_():
    if not _i: _i.update(index())
    return _i
def jar(prefix, dst, pick=lambda n: True):
    z = zipfile.ZipFile(JAR); n = 0
    for e in z.namelist():
        if e.startswith(prefix) and not e.endswith('/') and pick(e[len(prefix):]):
            p = f'{dst}/{e[len(prefix):]}'; os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(z.read(e)); n += 1
    if not n: raise Missing(prefix + ' in client.jar')
T = 'assets/minecraft/textures/'
def languages():                                                                                     # as ClientLanguage + DeprecatedTranslationsInfo load them; what equals English (en_us.json) is left out
    z = zipfile.ZipFile(JAR); en = json.loads(z.read('assets/minecraft/lang/en_us.json')); old = json.loads(z.read('assets/minecraft/lang/deprecated.json')); o = C + '/Data/lang/'; os.makedirs(o, exist_ok=True)
    def renamed(d):
        for k in old['removed']: d.pop(k, None)
        for a, b in old['renamed'].items():
            v = d.pop(a, None)
            if v is not None: d[b] = v
        return d
    en = renamed(en)
    json.dump(en, open(o + 'en_us.json', 'w', encoding='utf-8'), ensure_ascii=False, separators=(',', ':'))
    for k in index_():
        if not k.startswith('minecraft/lang/'): continue
        h = index_()[k]['hash']; p = f'{FILES}/assets/objects/{h[:2]}/{h}'; need(p, 'asset ' + k); d = renamed(json.load(open(p, encoding='utf-8')))
        json.dump({a: b for a, b in d.items() if en.get(a) != b}, open(o + k[15:], 'w', encoding='utf-8'), ensure_ascii=False, separators=(',', ':'))
    h = index_()['pack.mcmeta']['hash']; m = json.load(open(f'{FILES}/assets/objects/{h[:2]}/{h}', encoding='utf-8'))['language']
    json.dump([[c, m[c]['name'], m[c]['region'], m[c].get('bidirectional', False)] for c in sorted(m)], open(o + 'index.json', 'w', encoding='utf-8'), ensure_ascii=False)
def panorama():
    for k in index_():
        if k.startswith('minecraft/textures/') and 'panorama' in k: asset(k, f'{C}/Textures/gui/{k.split("/")[-1]}')
def packs():
    for k in index_():
        if k.startswith('minecraft/resourcepacks/'): asset(k, f'{C}/ResourcePacks/{k.split("/")[-1]}')
def weather():
    from PIL import Image
    z = zipfile.ZipFile(JAR); img = lambda n: Image.open(io.BytesIO(z.read(T + n + '.png'))).convert('RGBA'); o = C + '/Textures/mcwea_'
    img('environment/rain').save(o + 'rain.png'); img('environment/snow').save(o + 'snow.png'); Image.new('RGBA', (16, 16), (255,) * 4).save(o + 'white.png')
    for kind, n in (('splash', 4), ('generic', 8)):
        a = [img(f'particle/{kind}_{i}') for i in range(n)]; w, h = a[0].size; s = Image.new('RGBA', (w * n, h)); [s.paste(m, (i * w, 0)) for i, m in enumerate(a)]; s.save(f'{o}{kind}.png')
def entity_png():                                                                                    # beside each .raw lies the picture it came from
    from PIL import Image
    import struct
    for f in glob.glob(C + '/Textures/entity/*.raw'):
        b = open(f, 'rb').read(); w, h = struct.unpack('<II', b[:8]); Image.frombytes('RGBA', (w, h), b[8:]).save(f[:-4] + '.png')
def white():
    from PIL import Image
    Image.new('RGBA', (16, 16), (255,) * 4).save(C + '/Textures/misc/white.png')
def openal():
    j = [f for f in glob.glob(FILES + '/libraries/org/lwjgl/**/*openal*natives-windows*.jar', recursive=True) if 'arm64' not in f and 'x86' not in f]
    if not j: raise Missing('the lwjgl-openal library')
    z = zipfile.ZipFile(j[0]); n = next(e for e in z.namelist() if e.endswith('OpenAL.dll') and 'arm64' not in e and '/x86/' not in e); os.makedirs(C + '/Native', exist_ok=True); open(C + '/Native/OpenAL.dll', 'wb').write(z.read(n))
def own():
    for f in ('mcownserver.jar', 'mcserverdebug.jar'): need(f'{A.own}/{f}', f + ' (part of MCUnreal itself)'); link(f'{A.own}/{f}', f'{C}/Data/{f}')

# ---- values read out of the running game classes, by the small programs in dump.jar
def dump(main, *args):
    def go():
        need(A.java, 'the Java of the Minecraft Launcher'); libs = glob.glob(FILES + '/libraries/**/*.jar', recursive=True)
        if not libs: raise Missing("the game's libraries")
        cp = ';'.join([HERE + '/dump.jar', JAR] + [l.replace('\\', '/') for l in libs if 'arm64' not in l]); w = STAGE + '/java/' + main; os.makedirs(w, exist_ok=True); open(w + '/cp.txt', 'w', encoding='utf-8').write(f'-cp "{cp}"')
        run([A.java, '--enable-native-access=ALL-UNNAMED', '@' + w + '/cp.txt', main, *args], w)
    return go
D = C + '/Data/'

STEPS = [ # name, words for the player, what to do, files it makes
 ('facts', 'Asking the game', dump('DumpFacts', FACTS, C + '/Data/blockstatedump.tsv'), ['Data/blockstatedump.tsv']),
 ('sounds', 'Sorting the sounds', py('build_sounds.py'), ['Data/mcsounds.bin', 'SoundsOgg/']),
 ('languages', 'Unpacking the languages', languages, ['Data/lang/']),
 ('texts', 'Unpacking the texts', lambda: (jar('assets/minecraft/texts/', C + '/Data/texts'), jar('assets/minecraft/', C + '/Data/texts', lambda n: n == 'regional_compliancies.json')), ['Data/texts/']),
 ('packs', 'Unpacking the built-in packs', packs, ['ResourcePacks/']),
 ('panorama', 'Unpacking the title picture', panorama, ['Textures/gui/panorama_0.png']),
 ('states', 'Reading the blocks', py('build_blockstates_txt.py'), ['Data/mcblockstates.txt']),
 ('modeltext', 'Reading the blocks', py('build_models_txt.py'), ['Data/mcmodels.txt']),
 ('itemtext', 'Reading the items', py('build_items_txt.py'), ['Data/mcitemdefs.txt']),
 ('colors', 'Mixing the colours of grass and leaves', py('build_colormaps.py'), ['Data/mccolormaps.bin']),
 ('environment', 'Preparing the sky', py('build_environment.py'), ['Data/mcenv.json']),
 ('audioenv', 'Preparing the music', py('build_audio_env.py'), ['Data/mcaudioenv.json']),
 ('skyenv', 'Preparing the sky', py('build_sky_env.py'), ['Textures/mcskyenv.png']),
 ('sky', 'Preparing the sky', py('sky_build.py'), ['Textures/mcsky.png']),
 ('weather', 'Preparing the weather', weather, ['Textures/mcwea_%s.png' % n for n in ('rain', 'snow', 'splash', 'generic', 'white')]),
 ('destroy', 'Preparing the blocks', py('meshpol_destroy.py'), ['Textures/mcdestroy.png']),
 ('blockpics', 'Preparing the blocks', lambda: jar(T + 'block/', C + '/Textures/block', lambda n: n in ('birch_planks.png', 'fire_0.png', 'fire_1.png', 'glow_item_frame.png', 'item_frame.png')), ['Textures/block/']),
 ('mobs', 'Dressing the animals and monsters', lambda: jar(T + 'entity/', C + '/Textures/mob', lambda n: n.endswith('.png')), ['Textures/mob/']),
 ('trims', 'Colouring the armour', py('trims_build.py'), ['Textures/mob/trims/']),
 ('oldmobs', 'Dressing the animals and monsters', lambda: (py('build_entity_textures.py')(), entity_png()), ['Textures/entity/pig.raw']),
 ('paintings', 'Hanging up the paintings', lambda: jar(T + 'painting/', C + '/Textures/painting', lambda n: n.endswith('.png')), ['Textures/painting/']),
 ('maps', 'Drawing the maps', lambda: jar(T + 'map/', C + '/Textures/map', lambda n: n.endswith('.png')), ['Textures/map/']),
 ('misc', 'Preparing the pictures', lambda: (jar(T + 'misc/', C + '/Textures/misc', lambda n: n in ('forcefield.png', 'shadow.png')), white(), jar(T + 'environment/', C + '/Textures/mob/environment', lambda n: n == 'end_sky.png'),
  jar(T + 'misc/', C + '/Textures/gui', lambda n: n == 'underwater.png'), jar(T + 'block/', C + '/Textures/gui', lambda n: n == 'nether_portal.png'), jar(T + 'item/', C + '/Textures/gui', lambda n: 'bundle_open' in n)), ['Textures/misc/']),
 ('gui', 'Preparing the menus', py('build_gui_atlas.py'), ['Data/mcguiatlas.bin', 'Textures/mcguiatlas.png']),
 ('containers', 'Preparing the menus', py('build_container_sprites.py'), ['Textures/mccontainers.png']),
 ('cont2', 'Preparing the menus', py('cont2_build.py'), ['Textures/mccont2.png']),
 ('cont3', 'Preparing the menus', py('cont3_build.py'), ['Textures/mccont3.png']),
 ('font', 'Preparing the writing', py('build_font.py'), ['Textures/mcfont.png']),
 ('unifont', 'Preparing the writing', py('build_unifont.py'), ['Data/unifont.bin']),
 ('hud', 'Preparing the menus', py('build_gui_sprites.py', facts=True), ['Textures/mcgui.png']),
 ('menu', 'Preparing the menus', py('build_menu_sprites.py', facts=True), ['Textures/mcmenu.png']),
 ('effects', 'Preparing the menus', py('lang_eff_build.py', facts=True), ['Textures/mclangeff.png']),
 ('itemicons', 'Drawing the items', py('build_item_icons.py', facts=True), ['Textures/mcitems.png']),
 ('itemraw', 'Drawing the items', py('bake_item_atlas.py', after=['Textures/mcitems.png']), ['Textures/entity/items.raw']),
 ('atlas', 'Drawing the blocks', py('build_atlas.py'), ['Textures/mcblocks.png']),
 ('particles', 'Mixing the particles', py('build_particles.py', facts=True), ['Data/mcparticles.txt', 'Textures/mcparticles.png']),
 ('openal', 'Preparing the sound program', openal, ['Native/OpenAL.dll']),
 ('own', 'Adding the parts of MCUnreal', own, ['Data/mcownserver.jar', 'Data/mcserverdebug.jar']),
 ('models', 'Building the blocks', dump('DumpModels', D + 'mcmodels.bin'), ['Data/mcmodels.bin']),
 ('itemmodels', 'Building the items', dump('DumpItems', D + 'mcitemmodels.bin'), ['Data/mcitemmodels.bin']),
 ('itemsprites', 'Drawing the items', py('build_item_sprites.py', after=['Data/mcitemmodels.bin']), ['Data/mcitemsprites.bin', 'Textures/mcitemsprites.png']),
 ('blockfacts', 'Reading the rules of the blocks', dump('DumpBlockFacts', D + 'mcblockfacts.bin'), ['Data/mcblockfacts.bin']),
 ('blocksounds', 'Reading the rules of the blocks', dump('DumpBlockSounds', D + 'mcblocksounds.bin', D + 'mcblocksoundsets.txt'), ['Data/mcblocksounds.bin', 'Data/mcblocksoundsets.txt']),
 ('entities', 'Building the animals and monsters', dump('DumpEntities', D + 'mcentities.bin', JAR), ['Data/mcentities.bin']),
 ('itemdefaults', 'Reading the rules of the items', dump('DumpItemDefaults', D + 'mcitemdefaults.txt'), ['Data/mcitemdefaults.txt']),
 ('itemuse', 'Reading the rules of the items', dump('DumpItemUse', D + 'mcitemuse.bin'), ['Data/mcitemuse.bin']),
 ('light', 'Reading the rules of light', dump('DumpLight', D + 'mclight.bin'), ['Data/mclight.bin']),
 ('particlelooks', 'Mixing the particles', dump('DumpParticles', D + 'mcparticlelooks.bin'), ['Data/mcparticlelooks.bin']),
 ('physics', 'Reading the rules of movement', dump('DumpPhysics', D + 'mcphysics.bin'), ['Data/mcphysics.bin']),
 ('gameplay', 'Reading the rules of the game', dump('DumpGameplay', D + 'mcgameplay.bin'), ['Data/mcgameplay.bin']),
]

def main():
    need(JAR, 'client.jar'); os.makedirs(OUT, exist_ok=True); only = set(filter(None, A.only.split(',')))
    if not only and os.path.isdir(STAGE): shutil.rmtree(STAGE)
    for d in ('Data', 'Textures/entity', 'Textures/gui', 'Textures/block', 'SoundsOgg'): os.makedirs(f'{C}/{d}', exist_ok=True)
    for n in ('26.4', VERSION): link(JAR, f'{DATA}/client-{n}.jar')                                   # the scripts still ask for 26.4; the pictures of both are the same
    link(f'{FILES}/versions/{VERSION}/{VERSION}.json', STAGE + '/store/meta/net.minecraft/26.4.json')
    if not os.path.exists(STAGE + '/store/assets'): os.makedirs(STAGE + '/store', exist_ok=True); subprocess.run(['cmd', '/c', 'mklink', '/J', (STAGE + '/store/assets').replace('/', '\\'), (FILES + '/assets').replace('/', '\\')], capture_output=True, creationflags=HIDE)
    for n in PACK.namelist():                                                                         # lists of names some scripts read
        if n.startswith('h/'): p = f'{S}/Source/mcunreal/Public/Generated/{n[2:]}'; os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(PACK.read(n))
    os.makedirs(S + '/Source/mcunreal/Public/Generated', exist_ok=True); os.makedirs(S + '/Source/mcunreal/Private/Generated', exist_ok=True); os.makedirs(S + '/tools', exist_ok=True)
    try:                                                                                              # the writing's hex files: from the asset store, their lists from the jar
        for k in index_():
            if k.startswith('minecraft/font/'): asset(k, f'{DATA}/fontassets/{k[15:]}')
    except Missing: pass
    rep = {'version': VERSION, 'made': [], 'missing': [], 'failed': []}; todo = [s for s in STEPS if not only or s[0] in only]
    for i, (name, words, go, made) in enumerate(todo):
        say(step=name, words=words, done=i, of=len(todo)); t = time.time()
        try:
            go(); lack = [m for m in made if not os.path.exists(f'{C}/{m}') or (m.endswith('/') and not os.listdir(f'{C}/{m}'))]
            if lack: raise RuntimeError('not made: ' + ', '.join(lack))
            rep['made'].append({'step': name, 'files': made, 'seconds': round(time.time() - t, 1)})
        except Missing as e: rep['missing'].append({'step': name, 'files': made, 'needs': str(e)})
        except Exception as e: rep['failed'].append({'step': name, 'files': made, 'error': (type(e).__name__ + ': ' + str(e))[-700:], 'where': traceback.format_exc()[-900:]})
    os.chdir(OUT); final = OUT + '/Content/MCUnreal'
    if os.path.isdir(final): shutil.rmtree(final)
    os.makedirs(os.path.dirname(final), exist_ok=True); shutil.move(C, final) if not only else shutil.copytree(C, final)
    if not only:
        subprocess.run(['cmd', '/c', 'rmdir', (STAGE + '/store/assets').replace('/', '\\')], capture_output=True, creationflags=HIDE)   # the junction only, not what it points to
        if not os.path.exists(STAGE + '/store/assets'): shutil.rmtree(STAGE, ignore_errors=True)
    rep['complete'] = not rep['missing'] and not rep['failed']; json.dump(rep, open(OUT + '/report.json', 'w'), indent=1)
    say(step='end', words='Done', done=len(todo), of=len(todo), complete=rep['complete'], missing=[m['needs'] for m in rep['missing']], failed=[m['step'] for m in rep['failed']])
main()
