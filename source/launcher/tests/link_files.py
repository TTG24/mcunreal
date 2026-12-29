"""Test help: lays out a launcher game folder from files that already lie on this PC (hard links or copies), so the setup step can be tried without the internet.
python link_files.py <folder>      Reads mc264-data, mc2641-data and the game files (never accounts) the project's own scripts already use."""
import glob, json, os, shutil, sys
P = 'G:/minecraftunreal'; O = sys.argv[1]; R = os.environ['APPDATA'].replace('\\', '/') + '/PrismLauncher/'
def put(a, b):
    b = O + '/' + b; os.makedirs(os.path.dirname(b), exist_ok=True)
    if not os.path.exists(b): shutil.copyfile(a, b)
v = json.load(open(P + '/mc264-data/26.4.json')); v['id'] = '26.4.1'; os.makedirs(O + '/versions/26.4.1', exist_ok=True); json.dump(v, open(O + '/versions/26.4.1/26.4.1.json', 'w'))
put(P + '/mc2641-data/client-26.4.1.jar', 'versions/26.4.1/client.jar'); put(P + '/mc2641-data/server-26.4.1.jar', 'versions/26.4.1/server.jar'); put(P + '/mc264-data/assets-36.json', 'assets/indexes/36.json')
lack = 0
for k, e in json.load(open(P + '/mc264-data/assets-36.json', encoding='utf-8'))['objects'].items():
    h = e['hash']; s = next((f for f in (f'{P}/mc264-data/sounds/{h[:2]}/{h}.ogg', f'{P}/mc264-data/assets36/{k}', f'{R}assets/objects/{h[:2]}/{h}') if os.path.exists(f) and os.path.getsize(f) == e['size']), None)
    if s: put(s, f'assets/objects/{h[:2]}/{h}')
    else: lack += 1
want = {l['downloads']['artifact']['path'] for l in v['libraries']}
for f in glob.glob(R + 'libraries/**/*.jar', recursive=True):
    f = f.replace('\\', '/'); rel = f.split('/libraries/')[1]
    if rel in want or ('/org/lwjgl/' in f and '3.4.3' in f and 'natives-windows' in f and 'arm64' not in f and 'x86' not in f): put(f, 'libraries/' + rel)
print('assets not found', lack)
