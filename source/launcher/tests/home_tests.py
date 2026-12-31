"""A new player's PC, all of it made up: no MCUnreal, no Minecraft Launcher. From the downloaded program over the folder, Mojang's installer, the first sign-in and the downloads to Play; then an update and the removal.
Nothing real is touched: folders in data-test, shortcuts there too, stand-ins for the installer, the Minecraft Launcher, GitHub and Mojang. Two minutes. python home_tests.py"""
import io, json, os, shutil, subprocess, sys, time, zipfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from common import *
from draw_official import draw
shutil.rmtree(T, ignore_errors=True); os.makedirs(T); H = os.path.dirname(os.path.abspath(__file__)).replace('\\', '/'); CSC = 'C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe'
for n in ('installer', 'python'): subprocess.run([CSC, '/nologo', f'/out:{T}/{n}.exe'.replace('/', '\\') if 0 else f'/out:{T}\\{n}.exe', f'{H}/standin_small/{n}.cs'.replace('/', '\\')], check=True, stdout=subprocess.DEVNULL)
S.files['/MinecraftInstaller.exe'] = open(f'{T}/installer.exe', 'rb').read(); G = L + '/data-test/standin_game'
def package(note, odd=None):
    b = io.BytesIO(); z = zipfile.ZipFile(b, 'w', zipfile.ZIP_DEFLATED)
    for f in os.listdir(G): z.write(f'{G}/{f}', 'game/MCUnreal/Binaries/Win64/' + f.replace('standin_game.exe', 'MCUnreal.exe'))
    z.writestr('game/note.txt', note); z.write(f'{T}/python.exe', 'setup/python/python.exe'); z.writestr('setup/setup.bin', b'x'); z.writestr('setup/own/mcownserver.jar', b'x'); z.writestr('setup/needed_files.txt', 'Data/made.bin\n')
    if odd: z.writestr(odd, 'outside')
    z.close(); return b.getvalue()
def go(exe, *a, **k): r = subprocess.run([exe, '--test', S.url, *a], capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=220, env={**os.environ, 'STANDIN_EXIT': '0'}, **k); said[0] += r.stdout + r.stderr; return (r.stdout + r.stderr).strip()
def tidy(): subprocess.run(['pwsh', '-NoProfile', '-File', L + '/tests/tidy.ps1'], capture_output=True)
tree = lambda d: sorted(os.path.relpath(os.path.join(p, f), d).replace('\\', '/') for p, _, F in os.walk(d) for f in F)

# folders
W = os.environ['SystemRoot']; full = f'{T}/full'; os.makedirs(full); open(full + '/other.txt', 'w').close(); bs = lambda p: os.path.abspath(p); o = go(EXE, '--fresh', '--data', T + '/p', '--check', 'place', bs(T + '/new'), bs(full), W + '\\MCUnreal', 'D:\\Spiele\\Übermut', 'G:\\', '\\\\nas\\x\\MCUnreal', bs(T) + '\\' + 'x' * 120).splitlines()
check('an empty or new folder is taken as it is, a full one gets one of our own inside', o[0] == bs(T + '/new') + ' | good' and o[1] == bs(full) + '\\MCUnreal | good', o); check('not into Windows, not with letters Java stumbles over, not on the network, not too long', all(x.split(' | ')[1] != 'good' for x in (o[2], o[3], o[5], o[6])), o); check('the root of a drive gets a folder', o[4].startswith('G:\\MCUnreal |'), o)
o = go(EXE, '--fresh', '--data', T + '/p', '--check', 'signed', 'C:/Program Files/dotnet/dotnet.exe', P + '/dev/release/setup/python/python.exe', f'{T}/installer.exe'); check("only Microsoft's or Mojang's signature counts", o.split() == ['dotnet.exe', 'True', 'python.exe', 'False', 'installer.exe', 'False'], o)

# the whole way of a new player
I, M, D0 = bs(T + '/My Games/MCUnreal'), T + '/minecraft', T + '/fresh'; os.makedirs(M); open(M + '/test_walk.txt', 'w').write('card: Install MCUnreal|first\n'); S.release('1.0.0', package('one'), launcher=open(EXE, 'rb').read())
o = go(EXE, '--fresh', '--data', D0, '--install-to', I, '--minecraft', M, '--walk', D0 + '/pictures'); print('   ', o.replace('\n', '\n    ')); check('the downloaded program installs itself into the chosen folder', 'installed ' + I in o and os.path.exists(I + '/MCUnreal Launcher.exe') and os.path.exists(I + '/mcunreal.home.json'), o)
check('shortcuts in the menu and on the desktop', os.path.exists(D0 + '/menu/MCUnreal.lnk') and os.path.exists(D0 + '/desktop/MCUnreal.lnk')); check('the game is not there before the sign-in', not os.path.exists(I + '/mcunreal/Game') and not any(p.startswith('/releases') for p in S.seen), S.seen)
X, D = I + '\\MCUnreal Launcher.exe', I.replace('\\', '/') + '/launcher/data-t'; os.makedirs(D, exist_ok=True); A = ('--project', I, '--data', D, '--minecraft', M)
open(M + '/test_gives.txt', 'w').write(OFF); json.dump({'java': JAVA, 'name': 'Tester', 'id': ID, 'token': GOOD, 'press': True}, open(M + '/test_player.json', 'w')); f = open(M + '/test_look.txt', 'w')
for i, (t, k) in enumerate(((3, dict(page='signedout')), (30, dict(page='home', row='java')))): draw(**k).save(f'{M}/{i}.png'); f.write(f'{M}/{i}.png|{t}|\n')
f.close(); open(M + '/test_walk.txt', 'w').write('card: First, the Minecraft Launcher|first\n'); o = go(X, *A, '--walk', D + '/pictures'); tidy(); print('   ', o.replace('\n', '\n    ')); lg = open(M + '/test_log.txt').read(); print('   ', lg.replace('\n', '; '))
check("the Minecraft Launcher is missing: Mojang's installer comes, then all goes on by itself", 'act first on card: First, the Minecraft Launcher' in o and lg.startswith('installer ran\nopened\n'), lg); check('the first sign-in there is guided', 'hint SignedOut' in o, o)
check('it closes for a moment and opens again with MCUnreal in its list', lg.count('opened') == 2 and 'play MCUnreal' in lg and 'closed politely' in lg, lg); check('MCUnreal is loaded, set up and starts', 'Getting MCUnreal' in o or 'Play / Everything is ready' in o, o); check('ready at the end, played', 'closed normally' in o, o)
c = open(I + '/standin_called.txt').read() if os.path.exists(I + '/standin_called.txt') else ''; check('the game gets its folders, the Java and no test orders', all(x in c for x in ('-UserDir=', '-mcjava=', 'java.exe', '-mcdata=', '-mcaccount=', 't.MaxFPS 0')) and 'mc.test' not in c and '\\MCUnreal\\mcunreal\\Game\\MCUnreal\\Binaries\\Win64\\' in c, c)
t = tree(I); check('the files lie where the game looks for them, nothing is left over', 'mcunreal/Game/MCUnreal/Content/MCUnreal/Data/made.bin' in t and 'mc264-data/server-26.4.1.jar' in t and not any(x.startswith(('launcher/data-t/game/', 'launcher/data-t/content/', 'launcher/data-t/download/')) for x in t), [x for x in t if 'pictures' not in x])
j = json.load(open(I + '/mcunreal.home.json')); check('it knows its version', j.get('version') == '1.0.0' and j.get('files') == '1', j)

# an update: only when the player wants it
os.makedirs(I + '/mcunreal/Saved/BundledServer/world'); open(I + '/mcunreal/Saved/BundledServer/world/level.dat', 'w').write('my world'); made = open(I + '/mcunreal/Game/MCUnreal/Content/MCUnreal/Data/made.bin').read(); S.release('1.1.0', package('two'), launcher=open(EXE, 'rb').read() + b'\0'); n = len(S.seen)
o = go(X, *A, '--walk', D + '/p2'); tidy(); check('a new version is only named', 'MCUnreal 1.1.0 is here' in o and open(I + '/mcunreal/Game/note.txt').read() == 'one', o)
S.cut['/store/v1.1.0.zip'] = 40000; S.crawl['/store/v1.1.0.zip'] = 2; S.hurt.add('/store/v1.1.0.zip') if 0 else None; open(M + '/test_walk.txt', 'w').write('Play / MCUnreal 1.1.0 is here|later\n'); o = go(X, *A, '--walk', D + '/p3'); tidy(); check('Later: only the small line is left', 'act later' in o and 'MCUnreal 1.1.0 is out.' in o, o); lst = I + '/mcunreal/Saved/MCServerList.ini'; open(lst, 'w').write('my servers'); open(M + '/test_walk.txt', 'w').write('Play / MCUnreal 1.1.0 is here|update\n'); o = go(X, *A, '--walk', D + '/p4'); tidy(); check('the button in the notice updates', 'act update' in o and open(I + '/mcunreal/Game/note.txt').read() == 'two', o); check('the server list stays', open(lst).read() == 'my servers'); o = go(X, *A, '--check', 'update'); check('crawling lines are left for a new one', S.crawl['/store/v1.1.0.zip'] == 0, S.crawl); check('the update comes, also over a broken line', o == 'version 1.1.0' and open(I + '/mcunreal/Game/note.txt').read() == 'two' and any(p == '/store/v1.1.0.zip' and 0 < a <= 40000 for p, a in S.ranges), (o, S.ranges))
check("worlds and Minecraft's files stay", open(I + '/mcunreal/Saved/BundledServer/world/level.dat').read() == 'my world' and open(I + '/mcunreal/Game/MCUnreal/Content/MCUnreal/Data/made.bin').read() == made); check('the launcher itself was renewed', open(X, 'rb').read()[-1:] == b'\0' and os.path.exists(X + '.old'), os.listdir(I))
shutil.copy(EXE, X); H = I + '/mcunreal.home.json'; mark = lambda: json.load(open(H)); MB = I + '/mcunreal/Game/MCUnreal/Content/MCUnreal/Data/made.bin'
# an update that brings new files too, cut off after its first half: that must be finished, not played (1.0.8 let people play with the old ones)
S.release('1.1.5', package('twofive'), files='2', launcher=open(EXE, 'rb').read()); o = go(X, *A, '--check', 'update'); check('cut off after the first half: the new program, still the old files, and it is noted', mark().get('due') == '2' and mark()['files'] == '1' and mark()['version'] == '1.1.5', mark()); o = go(X, *A, '--check', 'ready'); check('not ready to play', 'the last update is not finished' in o, o)
open(MB, 'w').write('old'); open(M + '/test_walk.txt', 'w').write(''); o = go(X, *A, '--walk', D + '/p5'); tidy(); check('opened again, the launcher finishes it by itself', 'due' not in mark() and mark()['files'] == '2' and open(MB).read() != 'old', (mark(), o))
# the same, left behind by a launcher that did not note it
j = mark(); j['files'] = '1'; json.dump(j, open(H, 'w')); open(MB, 'w').write('old'); o = go(X, *A, '--check', 'ready'); check('an older launcher noted nothing: looks ready', o.endswith('ready'), o); o = go(X, *A, '--walk', D + '/p6'); tidy(); check('but it is seen with a look at GitHub, and finished', 'due' not in mark() and mark()['files'] == '2' and open(MB).read() != 'old', (mark(), o)); S.seen.clear(); o = go(X, *A, '--walk', D + '/p7'); tidy(); check('and then it stays quiet', not any(x.startswith('/store') and x.endswith('.zip') for x in S.seen) and mark()['files'] == '2', S.seen)
for v, z, want in (('1.2.0', package('three', 'game/../../../evil.txt'), 'trouble damaged'), ('1.2.1', b'no zip at all', 'trouble')): S.release(v, z, files='2'); o = go(X, *A, '--check', 'update'); check(f'{v}: a bad package changes nothing', want in o and open(I + '/mcunreal/Game/note.txt').read() == 'twofive' and not os.path.exists(T + '/evil.txt') and not os.path.exists(T + '/Games/evil.txt'), o)
S.release('1.3.0', package('four')); S.files['/store/v1.3.0.zip'] = package('five'); o = go(X, *A, '--check', 'update'); check('a file that does not match its checksum is refused', 'trouble' in o and open(I + '/mcunreal/Game/note.txt').read() == 'twofive', o)
S.turn['/releases/download/v1.3.0/game-1.3.0.zip'] = 'http://127.0.0.1:9/game.zip'; o = go(X, *A, '--check', 'update'); check('a download that leads elsewhere is refused', 'trouble address' in o, o)

# removing
o = go(EXE, *A, '--check', 'scene'); check('nothing in the background flickers', int(o.split()[-1]) <= 5, o)
o = go(EXE, *A, '--check', 'place', T + '/x/.minecraft', T + '/x/.minecraft/games/MCUnreal'); check('never into the Minecraft folder', o.count('folder of Minecraft: Java Edition') == 2, o)
open(I + '/mine.txt', 'w').write('not ours'); o = go(EXE, *A, '--check', 'unhome', 'keep'); check('removing keeps worlds and foreign files', o == 'gone' and tree(I) == sorted(['MCUnreal Launcher.exe', *[x for x in tree(I) if x.startswith(('MCUnrealLauncher.', 'MCUnreal Launcher.exe.', 'standin_called'))], 'mcunreal/Saved/BundledServer/world/level.dat', *[x for x in tree(I) if x.startswith('mcunreal/Saved/') and 'level.dat' not in x], 'mine.txt']), (o, tree(I)))
o = go(EXE, '--fresh', '--data', D0, '--install-to', I, '--minecraft', M, '--check', 'place', I); check('and it can come back', o.endswith('good'), o)
print('bad', bad[0]); sys.exit(bad[0] > 0)
