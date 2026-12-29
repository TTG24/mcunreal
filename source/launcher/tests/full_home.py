"""The real release files in a pretend new PC: MCUnreal-Setup.exe (MCTEST=1 bash dev/release/launcher.sh: the released one takes no stand-in), the real game package and all of Minecraft's files (from this PC, through the stand-in server), into a folder of its own. python full_home.py FOLDER     It stays there for looking at; about three minutes."""
import json, os, shutil, sys, time
sys.argv[0] = 'full_home.py'; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
import common; from common import *; from standin import Standin
import subprocess
A = P + '/dev/release/assets'; I = os.path.abspath(sys.argv[1]); shutil.rmtree(T, ignore_errors=True); os.makedirs(T); S = Standin(small=False); S.tokens |= {GOOD}; m = json.load(open(A + '/mcunreal.json')); t0 = time.time()
S.files['/store/m.json'] = A + '/mcunreal.json'; S.turn['/releases/latest/download/mcunreal.json'] = S.url + '/store/m.json'
for k in ('game', 'launcher'): S.files['/store/' + m[k]['file']] = A + '/' + m[k]['file']; S.turn[f'/releases/download/{m["tag"]}/{m[k]["file"]}'] = S.url + '/store/' + m[k]['file']
M = T + '/minecraft'; os.makedirs(M); open(M + '/test_official.txt', 'w').write(OFF); open(M + '/launcher_profiles.json', 'w', encoding='utf-8').write(OTHER)
json.dump({'java': '%USERPROFILE%/AppData/Local/Packages/Microsoft.4297127D64EC6_8wekyb3d8bbwe/LocalCache/Local/runtime/java-runtime-epsilon/windows-x64/java-runtime-epsilon/bin/java.exe', 'name': 'Tester', 'id': ID, 'token': GOOD, 'press': True}, open(M + '/test_player.json', 'w'))
clean = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT', 'TEMP', 'TMP', 'USERPROFILE', 'LOCALAPPDATA', 'APPDATA', 'PROGRAMFILES', 'PROGRAMFILES(X86)', 'SYSTEMDRIVE', 'USERNAME', 'COMPUTERNAME', 'WINDIR', 'PROGRAMDATA', 'HOMEDRIVE', 'HOMEPATH', 'NUMBER_OF_PROCESSORS')} | {'PATH': 'C:\\Windows\\System32;C:\\Windows'}      # no Java, Python or .NET on the way
def go(exe, *a, time=400): r = subprocess.run([exe, '--test', S.url, *a], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=time, env=clean); return (r.stdout + r.stderr).strip()
open(M + '/test_walk.txt', 'w').write('card: Install MCUnreal|first\n'); print(go(P + '/dev/release/testone/MCUnreal-Setup.exe', '--fresh', '--data', T + '/fresh', '--install-to', I, '--minecraft', M, '--walk', T + '/p1')); print('installed after', round(time.time() - t0), 's', flush=True)
X = I + '\\MCUnreal Launcher.exe'; D = I + '\\launcher\\data-t'; os.makedirs(D, exist_ok=True); W = ('--project', I, '--data', D, '--minecraft', M)
print(go(X, *W, '--check', 'accept') if 0 else '', end=''); r = subprocess.run([X, '--test', S.url, *W, '--check', 'accept'], input=f'Tester\n{ID}\n{GOOD}', capture_output=True, text=True, env=clean, timeout=60); print(r.stdout.strip()); open(D + '/java.txt', 'w').write(json.load(open(M + '/test_player.json'))['java'][:-len('/bin/java.exe')])
print(go(X, *W, '--check', 'whole')); print('all there after', round(time.time() - t0), 's'); print(go(X, *W, '--check', 'ready')); print(go(X, *W, '--check', 'command'))
print({d: sum(os.path.getsize(os.path.join(p, f)) for p, _, F in os.walk(os.path.join(I, d)) for f in F) // 1048576 for d in os.listdir(I) if os.path.isdir(os.path.join(I, d))}, 'MB')
