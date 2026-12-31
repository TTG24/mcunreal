"""Puts a release together:  python make.py VERSION      (after build.sh, launcher/setup/pack_setup.py and launcher.sh)
AGAIN=1: the same version once more with other files; the line break after the number makes launchers of 1.0.6 see it (later ones compare the build).
assets/MCUnreal-Setup.exe, assets/MCUnreal-game-VERSION.zip, assets/mcunreal.json. Looks into every file for what must not go out: things of Mojang, source code, debug files, places and names of the maker's computer."""
import hashlib, json, os, re, sys, zipfile, glob, time
R = 'G:/minecraftunreal/'; O = R + 'dev/release/'; A = O + 'assets/'; V = sys.argv[1]; G = O + 'pub/Windows/'; files = []
skip = re.compile(r'\.pdb$|VkLayer_|/?Manifest_\w+\.txt$|d3d12SDKLayers\.dll$|^MCUnreal/Content/MCUnreal/|GFSDK_Aftermath|WinPixEvent|^Engine/Extras/', re.I)
for p, _, F in os.walk(G):
    for f in F:
        a = os.path.join(p, f).replace('\\', '/'); r = a[len(G):]
        if not skip.search(r): files.append((a, 'game/' + r))
for p, _, F in os.walk(O + 'setup'):
    for f in F: a = os.path.join(p, f).replace('\\', '/'); files.append((a, 'setup/' + a[len(O + 'setup/'):]))
for f in ('mcownserver.jar', 'mcserverdebug.jar', 'mcshadow.jar'): files.append((R + 'dev/mcunreal/Content/MCUnreal/Data/' + f, 'setup/own/' + f)) # the tested ones
open(O + 'needed_files.txt', 'w', newline='\n').write(open(R + 'launcher/setup/needed_files.txt').read().rstrip() + '\nData/blockstatedump.tsv\n'); files.append((O + 'needed_files.txt', 'setup/needed_files.txt')); files.append((O + 'NOTICES.txt', 'game/NOTICES.txt'))
files.append((R + 'dev/mcunreal/Plugins/NVIDIA/DLSS/Source/ThirdParty/NGX/LICENSE.txt', 'game/Licences/NVIDIA DLSS/LICENSE.txt'))
for a in glob.glob(R + 'dev/pub/mcunreal/Plugins/XeSS/**/*', recursive=True):
    if os.path.isfile(a) and re.search(r'licen[sc]e|third.?party.*\.(txt|pdf)$|notice', os.path.basename(a), re.I): files.append((a.replace('\\', '/'), 'game/Licences/XeSS/' + os.path.basename(a)))
files = list({n: (a, n) for a, n in files}.values()); bad = []
code = re.compile(r'\.(cpp|h|hpp|inl|cs|java|py|usf|ush|sh|bat|ps1|uasset|umap|pdb|lib|exp|ogg|psd)$', re.I); own_ok = {'game/MCUnreal.exe'}
own = json.load(open(O + 'private_words.json')); words = [w.encode() for w in own['ascii']] + [w.encode('utf-16-le') for w in own['both']]      # names, folders and addresses of the maker's computer; the list stays there
mine = {hashlib.sha1(open(f, 'rb').read()).hexdigest() for f in glob.glob(R + 'mcunreal/Content/MCUnreal/**/*', recursive=True) if os.path.isfile(f) and not f.endswith(('mcownserver.jar', 'mcserverdebug.jar', 'mcshadow.jar'))}       # everything made from Minecraft
user, other = own['user'], 'player'; assert len(user) == len(other); home = [((a + user).encode(c), (a + other).encode(c)) for c in ('utf-8', 'utf-16-le') for a in ('C:\\Users\\', 'C:/Users/')]      # paths of the build in the program: the same length, another name
def clean(b):
    for x, y in home: b = b.replace(x, y)
    return b
for a, n in files:
    b = clean(open(a, 'rb').read())
    if code.search(n): bad.append(('kind of file', n))
    if hashlib.sha1(b).hexdigest() in mine: bad.append(('made from Minecraft', n))
    if n.endswith(('nvngx_dlss.dll', 'nvngx_dlssd.dll')) and b == open(glob.glob(R + 'dev/dlss_pkg/**/' + os.path.basename(n), recursive=True)[0], 'rb').read(): continue # NVIDIA's own signed file, byte for byte as downloaded: a short word turns up in its random data by chance
    if n.endswith('Win64/MCUnreal.exe') and 'mcowner'.encode('utf-16-le') in b: bad.append(('Net/MCTestDoor.h is in the program: build without DOOR', n))
    for w in words:
        i = b.lower().find(w)
        if i >= 0: bad.append((w.replace(b'\0', b'').decode(), n, b[max(0, i - 50):i + 60].replace(b'\0', b'').decode('latin1')))
z = A + f'MCUnreal-game-{V}.zip'; os.makedirs(A, exist_ok=True); [os.remove(f) for f in glob.glob(A + 'MCUnreal-game-*.zip')]; t = time.time()
with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as q:
    for a, n in sorted(files, key=lambda x: x[1]): q.writestr(zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)), clean(open(a, 'rb').read()), zipfile.ZIP_DEFLATED, 6)
piece = lambda f: {'file': os.path.basename(f), 'size': os.path.getsize(f), 'sha256': hashlib.sha256(open(f, 'rb').read()).hexdigest()}
news = [l.strip() for l in open(O + 'news.txt', encoding='utf-8') if l.strip()]; assert 0 < len(news) <= 3 and all(len(l) <= 70 for l in news), 'news.txt: one to three lines of at most 70 characters, for the notice in the launcher'
json.dump({'version': V + ('\n' if os.environ.get('AGAIN') else ''), 'tag': 'v' + V, 'news': news, 'files': hashlib.sha256(open(O + 'setup/setup.bin', 'rb').read() + open(O + 'setup/dump.jar', 'rb').read()).hexdigest()[:16], 'game': piece(z), 'launcher': piece(A + 'MCUnreal-Setup.exe')}, open(A + 'mcunreal.json', 'w'), indent=1)
print(len(files), 'files,', sum(os.path.getsize(a) for a, _ in files) // 1048576, 'MB, zip', os.path.getsize(z) // 1048576, 'MB', round(time.time() - t), 's'); print('\n'.join(map(str, bad)) or 'nothing found that must not go out')
