"""Release step, on the maker's computer: puts what a player's computer needs to make the game's files into one folder.
  python pack_setup.py <out folder>
      python/      Python's own small package (dev/release/dl/python) with Pillow from this computer's Python
      setup.bin    build_content.py and the project's scripts, compiled, without comments
      dump.jar     mcunreal/tools/java, compiled against the game
"""
import ast, glob, importlib.util, marshal, os, re, shutil, subprocess, sys, zipfile
P = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))).replace('\\', '/'); O = os.path.abspath(sys.argv[1]).replace('\\', '/'); T = P + '/mcunreal/Tools'; HERE = P + '/launcher/setup'
shutil.rmtree(O, ignore_errors=True); os.makedirs(O)
# ---- scripts
FACTS = "__import__('json').load(open('@facts@', encoding='utf-8'))"
def cut(s, a, b, new): i = s.index(a); j = s.index(b, i); return s[:i] + new + s[j:]
def only_picture(s): m = list(re.finditer(r'^( +)atlas\.save\(OUT_PNG\)\n', s, re.M)); assert len(m) == 1; return s[:m[0].end()] + m[0][1] + 'return\n' + s[m[0].end():]      # the header beside it is for the source code
def fit(name, s):
    if name == 'build_gui_sprites.py': s = only_picture(s); s = s.replace('refs = cross_check_identifiers(imgs)', 'refs = {}').replace('hearts = parse_heart_types()', 'hearts = {}').replace('layout = build_layout_constants()', 'layout = []')
    elif name == 'build_menu_sprites.py': s = only_picture(s).replace('layout = build_layout_constants()', 'layout = []')
    elif name == 'lang_eff_build.py': s = cut(only_picture(s), '    # ---- effect order from', '    # ---- icons: jar', f'    E = {FACTS}["effects"]; order = [e[0] for e in E]; beneficial = [int(e[1]) for e in E]\n')
    elif name == 'build_item_icons.py': s = cut(only_picture(s), '    # ---- item wire ids', '    # ---- texture resolution', f'    wire = [(i, p.upper(), p) for i, p in enumerate({FACTS}["items"])]\n')
    elif name == 'build_atlas.py': s = cut(s, '    # (b) every TexIdx', '    with open(MODELS_H', '    return\n')                                                                                          # the rest checks the source code
    elif name == 'build_particles.py': s = cut(s, "src = open('G:/minecraftunreal/java-src", 'for t, o in types:', f"types = [(t, 'true' if o else 'false') for t, o in {FACTS}['particles']]\n")
    return s.replace('os.path.join(os.environ["APPDATA"], "PrismLauncher")', '"@store@"').replace('G:/minecraftunreal/java-src', 'nowhere')
def bare(src, name):                                             # no texts that are only for the reader
    t = ast.parse(src)
    for n in ast.walk(t):
        if isinstance(n, (ast.Module, ast.FunctionDef, ast.ClassDef)) and n.body and isinstance(n.body[0], ast.Expr) and isinstance(n.body[0].value, ast.Constant) and isinstance(n.body[0].value.value, str): n.body[0:1] = [] if len(n.body) > 1 else [ast.Pass()]
    return compile(t, name, 'exec', dont_inherit=True, optimize=0)
main = open(HERE + '/build_content.py', encoding='utf-8').read(); used = sorted(set(re.findall(r"py\('(\w+\.py)'", main)))
with zipfile.ZipFile(O + '/setup.bin', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    def put(n, b): i = zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)); i.compress_type = zipfile.ZIP_DEFLATED; z.writestr(i, b)
    put('__main__.pyc', importlib.util.MAGIC_NUMBER + bytes(12) + marshal.dumps(bare(main, 'setup')))
    for n in used:
        c = marshal.dumps(bare(fit(n, open(f'{T}/{n}', encoding='utf-8').read()), n[:-3])); put('s/' + n[:-3], c)
    m = re.search(r'GCBTextureNames\[\]\s*=\s*\{(.*?)\};', open(P + '/mcunreal/Source/mcunreal/Public/Generated/MCBlockModels.generated.h', encoding='utf-8').read(), re.S); put('h/MCBlockModels.generated.h', ('GCBTextureNames[] = {' + ','.join(re.findall(r'"[^"]+"', m[1])) + '};').encode())
print(len(used), 'scripts', os.path.getsize(O + '/setup.bin') // 1024, 'KB')
# ---- Java programs
JDK = next(h for h in [os.environ.get('JAVA_HOME', '')] + sorted(glob.glob('C:/Program Files/*/jdk*25*'), reverse=True) + glob.glob(os.environ['LOCALAPPDATA'] + '/Programs/*/jdk-25*') if h and os.path.exists(h + '/bin/javac.exe') and 'JAVA_VERSION="25' in open(h + '/release').read())
R = os.environ['APPDATA'].replace('\\', '/') + '/.minecraft/'; cp = ';'.join([P + '/mc2641-data/client-26.4.1.jar'] + glob.glob(R + 'libraries/**/*.jar', recursive=True)); cls = O + '/classes'; os.makedirs(cls)
open(O + '/arg.txt', 'w').write('-cp "' + cp.replace('\\', '/') + '"'); names = ['DumpTags'] + sorted(set(re.findall(r"dump\('(\w+)'", main)))
subprocess.run([JDK + '/bin/javac.exe', '-encoding', 'UTF-8', '-nowarn', '-g:none', '-proc:none', '@' + O + '/arg.txt', '-d', cls, *[f'{T}/java/{n}.java' for n in names]], check=True)
subprocess.run([JDK + '/bin/jar.exe', '--create', '--file', O + '/dump.jar', '--date', '2026-01-01T00:00:00Z', '-C', cls, '.'], check=True); shutil.rmtree(cls); os.remove(O + '/arg.txt'); print(len(names), 'Java programs')
# ---- Python with Pillow
shutil.copytree(P + '/dev/release/dl/python/x', O + '/python')
for f in ('_asyncio.pyd', '_multiprocessing.pyd', '_overlapped.pyd', '_queue.pyd', '_socket.pyd', '_sqlite3.pyd', '_ssl.pyd', '_uuid.pyd', '_wmi.pyd', '_zoneinfo.pyd', 'libcrypto-3.dll', 'libssl-3.dll', 'sqlite3.dll', 'winsound.pyd', 'pythonw.exe', 'python.cat', '_decimal.pyd', '_hashlib.pyd'):
    if f != '_hashlib.pyd' and f != 'libcrypto-3.dll' and f != '_socket.pyd': os.remove(f'{O}/python/{f}') if os.path.exists(f'{O}/python/{f}') else None
import PIL; q = os.path.dirname(PIL.__file__); os.makedirs(O + '/python/lib/PIL')
for f in glob.glob(q + '/*.py') + [x for x in glob.glob(q + '/*.pyd') if os.path.basename(x).split('.')[0] in ('_imaging', '_imagingmath', '_imagingmorph')]:
    b = os.path.basename(f)
    if f.endswith('.py'): open(f'{O}/python/lib/PIL/{b}c', 'wb').write(importlib.util.MAGIC_NUMBER + bytes(12) + marshal.dumps(compile(open(f, encoding='utf-8').read(), 'PIL/' + b, 'exec', dont_inherit=True)))
    else: shutil.copy(f, O + '/python/lib/PIL')
lic = [f for f in glob.glob(os.path.dirname(q) + '/pillow-*.dist-info/**/LICENSE*', recursive=True) if os.path.isfile(f)]; shutil.copy(lic[0], O + '/python/lib/PIL/LICENSE.txt'); open(O + '/python/python313._pth', 'w').write('python313.zip\n.\nlib\n')
n = sum(os.path.getsize(os.path.join(a, f)) for a, _, F in os.walk(O) for f in F); print('all', n // 1048576, 'MB')
