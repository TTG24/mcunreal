"""What bridge_tests.py and guide_tests.py share: a made-up project, a made-up Minecraft folder, the stand-ins."""
import base64, hashlib, json, os, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from standin import Standin, P, fresh
fresh(); L = P + '/launcher'; T = L + '/data-test/' + os.path.basename(sys.argv[0]).split('_')[0]; EXE = f"{L}/{os.environ.get('LAUNCHER_BIN', 'bin')}/MCUnrealLauncher.exe"; JAVA = 'C:/java/jdk-25/bin/java.exe'; OFF = L + '/data-test/standin_official/standin_official.exe'; bad = [0]; said = ['']
def check(n, ok, x=''):
    bad[0] += not ok; print('PASS' if ok else 'FAIL', n, '' if ok else x, flush=True)
def jwt(hours): e = lambda o: base64.urlsafe_b64encode(json.dumps(o).encode()).decode().rstrip('='); return e({'alg': 'none'}) + '.' + e({'exp': int(time.time() + hours * 3600), 'sub': 'made-up'}) + '.c2lnbmF0dXJl'
S = Standin(); GOOD, OLD = jwt(20), jwt(-1); S.tokens |= {GOOD, OLD}; ID = 'f' * 32
OTHER = '{\n "clientToken" : "keep-me",\n "profiles" : { "abc": { "name": "Mein Profil ü \\u00e9 <&>", "lastUsed": "2026-12-20T10:00:00.000Z", "lastVersionId": "26.4.1", "memory": 1.50, "big": 12345678901234567890, "javaArgs": "-Xmx4G" }, "MCUnreal": {"name":"MCUnreal", "lastUsed":"2020-01-01T00:00:00.000Z", "lastVersionId":"1.8"} },\n "settings": {"keepLauncherOpen": false, "x": null}, "version": 3 }'
pairs = lambda t: json.loads(t, object_pairs_hook=lambda p: p, parse_float=str, parse_int=str)
def new(name, press=True, token=GOOD, who='Tester', need='# nothing needed\n'):
    """A made-up project, a made-up Minecraft folder and an empty data folder."""
    b = f'{T}/{name}'; F, M, D = b + '/project', b + '/minecraft', b + '/data'
    for d in ('/mcunreal/Binaries/Win64', '/launcher/setup', '/mc264-data'): os.makedirs(F + d)
    os.makedirs(M + '/versions/26.4.1'); os.makedirs(D)
    for f in ('/mcunreal/Binaries/Win64/UnrealEditor-MCUnreal.dll', '/mc264-data/server-26.4.1.jar', '/mcunreal/MCUnreal.uproject'): open(F + f, 'w').close()
    open(F + '/launcher/setup/needed_files.txt', 'w').write(need); shutil.copy(L + '/setup/build_content.py', F + '/launcher/setup')
    for f in ('launcher_profiles.json', 'launcher_profiles_microsoft_store.json'): open(f'{M}/{f}', 'w', encoding='utf-8').write(OTHER)
    open(M + '/launcher_accounts.json', 'w').write('{"secret":"SECRET-ACCOUNT"}'); open(M + '/test_official.txt', 'w').write(OFF); json.dump({'java': JAVA, 'name': who, 'id': ID, 'token': token, 'press': press}, open(M + '/test_player.json', 'w')); json.dump({'Engine': L + '/data-test/standin_game/standin_game.exe'}, open(D + '/settings.json', 'w')); return F, M, D
def base(F, M, D): return [EXE, '--test', S.url, '--project', F, '--data', D, '--minecraft', M]
def run(w, *a, **k):
    r = subprocess.run(base(*w) + list(a), capture_output=True, text=True, encoding='utf-8', timeout=200, **k); said[0] += r.stdout + r.stderr; return (r.stdout + r.stderr).strip()
def log(w): p = w[1] + '/test_log.txt'; return open(p).read() if os.path.exists(p) else ''
def lists(w): return [open(f'{w[1]}/{f}', encoding='utf-8').read() for f in ('launcher_profiles.json', 'launcher_profiles_microsoft_store.json')]
def until(f, s=40):
    end = time.time() + s
    while time.time() < end:
        if f(): return True
        time.sleep(0.2)
    return False
def without(t): return [(k, [q for q in v if q[0] != 'mcunreal'] if k == 'profiles' else v) for k, v in pairs(t)]

def walk(w, **e):
    try: return run(w, '--walk', w[2] + '/pictures', env={**os.environ, 'STANDIN_EXIT': '0', **e})
    finally: subprocess.run(['pwsh', '-NoProfile', '-File', L + '/tests/tidy.ps1'], capture_output=True)
