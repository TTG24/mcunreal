"""Short check of the launcher against the stand-in server on this computer. No window opens, nothing is asked on the internet, the game is never started.
python run_tests.py          about half a minute        python run_tests.py full   also gets all files (from this PC) and runs the whole setup, about three minutes"""
import json, os, shutil, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from standin import Standin, P, fresh
fresh()
L = P + '/launcher'; T = L + '/data-test/run'; EXE = f"{L}/{os.environ.get('LAUNCHER_BIN', 'bin')}/MCUnrealLauncher.exe"; bad = 0; said = ''
def check(n, ok, x=''):
    global bad; bad += not ok; print('PASS' if ok else 'FAIL', n, '' if ok else x, flush=True)
shutil.rmtree(T, ignore_errors=True); D, F = T + '/data', T + '/project'; os.makedirs(D); os.makedirs(F + '/mcunreal/Saved/Config/WindowsEditor'); os.makedirs(F + '/mcunreal/Binaries/Win64'); open(F + '/mcunreal/MCUnreal.uproject', 'w').write('{}'); open(F + '/mcunreal/Binaries/Win64/UnrealEditor-MCUnreal.dll', 'w').close()
S = Standin()
def run(what, *a, env=None, project=F, data=D):
    global said; r = subprocess.run([EXE, '--test', S.url, '--project', project, '--data', data, '--check', what, *a], capture_output=True, text=True, encoding='utf-8', timeout=900, env={**os.environ, **(env or {})}); said += r.stdout + r.stderr; return (r.stdout + r.stderr).strip()
def there(p): return os.path.exists(f'{D}/{p}')
def setmode(**k): S.mode.update(dict(pending=0, owns=True, xsts=200, xerr=0, login=200, profile=200, refresh=200, down=False)); S.mode.update(k)

# sign-in
o = run('signin'); check('no app id: nothing is asked', o.startswith('trouble noapp') and not S.seen, o)
open(F + '/mcunreal/Saved/signin_app_id.txt', 'w').write('00000000-0000-0000-0000-000000000001')                  # where signin.py keeps it
for k, kind in ((dict(owns=False), 'notowned'), (dict(xsts=401, xerr=2148916233), 'noxbox'), (dict(xsts=401, xerr=2148916238), 'child'), (dict(login=403), 'notapproved'), (dict(profile=404), 'noprofile'), (dict(down=True), 'network')):
    setmode(**k); o = run('signin'); check(f'refused and explained: {kind}', f'trouble {kind}:' in o and not there('account/account.dat'), o)
o = run('download'); check('without ownership nothing is downloaded', o == 'nobody' and not there('game') and not any(p.startswith(('/meta', '/data', '/res')) for p in S.seen), o)
setmode(pending=1); o = run('signin'); check('sign-in with a code', 'code ABCD-EFGH' in o and 'player Tester ffff' in o, o)
raw = b''.join(open(f'{D}/account/{f}', 'rb').read() for f in os.listdir(D + '/account')); check('the sign-in is sealed', not any(x in raw for x in (b'mc-pass', b'renew-1', b'Tester')))
sys.path.insert(0, P); os.environ['MC_SIGNIN_DIR'] = D + '/account'; import signin
a = signin.load(signin.ACCOUNT); check('signin.py and the game can read it', a['name'] == 'Tester' and a['id'] == 'f' * 32 and a['accessToken'] == 'mc-pass' and a['expires'] > time.time() + 80000 and signin.load(signin.REFRESH)['refresh'] == 'renew-1')
a['expires'] = 1; signin.save(signin.ACCOUNT, a); o = run('resume'); check('an old sign-in is renewed', o == 'player Tester' and signin.load(signin.REFRESH)['refresh'] == 'renew-2', o)
setmode(down=True); o = run('resume'); check('without internet nobody plays', 'trouble network' in o and 'player' not in o, o); o = run('play', '--dry-run'); check('nor is the game started', 'player' not in o and not os.path.exists(D + '/command.txt'), o); setmode(owns=False); o = run('resume'); check('an account that no longer owns the game is out', 'trouble notowned' in o and not there('account/account.dat'), o); setmode(); run('signin')

# files
v = S.version['downloads']['client']; os.makedirs(D + '/game/versions/26.4.1'); open(D + '/game/versions/26.4.1/client.jar.part', 'wb').write(S.files['/data/client.jar'][:1_000_000])      # left over from an earlier start
snd = S.sound; S.hurt.add(snd); S.cut['/data/server.jar'] = 700_000
o = run('download'); srv = next((n for p, n in S.ranges if p == '/data/server.jar'), 0); check('files arrive', 'fetched' in o and not o.startswith('trouble'), o)
check('goes on where it stopped', ('/data/client.jar', 1_000_000) in S.ranges and 0 < srv <= 700_000, S.ranges); check('a damaged file is fetched again', 'repaired 1' in o and S.seen.count(snd) == 2, o)
check('checksums are right', all(__import__('hashlib').sha1(open(f'{D}/game/{f}', 'rb').read()).hexdigest() == h for f, h in (('versions/26.4.1/client.jar', v['sha1']), ('versions/26.4.1/server.jar', S.version['downloads']['server']['sha1']), ('assets/objects' + snd[4:], snd.split('/')[-1])))); check('no half files stay', not any(f.endswith('.part') for _, _, fs in os.walk(D) for f in fs))
o = run('download'); check('a second check is quick', 'fetched 0' in o and 'hashed 0' in o, o)
f = D + '/game/assets/objects' + snd[4:]; b = bytearray(open(f, 'rb').read()); b[5] ^= 1; open(f, 'wb').write(b); o = run('download'); check('a file damaged on disk is replaced', 'fetched 1' in o and 'repaired 1' in o, o)
u = v['url']; v['url'] = 'http://127.0.0.1:9/evil.jar'; S.publish(); o = run('download'); check('a foreign address is refused', 'trouble address' in o, o); v['url'] = u; S.publish()
check('the pause of the internet is explained', 'trouble network' in (setmode(down=True), run('download'))[1]); setmode()

# start
exe = L + '/data-test/standin_game/standin_game.exe'; W = json.dumps({'Engine': exe, 'WorldRam': 8, 'Window': '1600x900'}); open(D + '/settings.json', 'w').write(W); mark = F + '/mcunreal/Saved/vulkan_starting'
opt = F + '/mcunreal/Saved/options.txt'; os.makedirs(os.path.dirname(opt), exist_ok=True); [os.remove(opt) if os.path.exists(opt) else None]; lines = lambda: open(opt, encoding='utf-8').read().splitlines()
check('without options it is DirectX 12', run('graphics') == 'dx12 dx12'); check('Performance before the first start', run('graphics', 'performance') == 'performance dx12' and 'performanceMode:true' in lines(), lines())
open(opt, 'w', encoding='utf-8', newline='\n').write('version:5136\nlang:"de_de"\npreferredGraphicsBackend:"default"\npreferDXGIPresent:true\nlastServer:a:b\n'); o = run('graphics', 'vulkan'); check('Vulkan is written into the game\'s own options, the rest stays', o == 'vulkan vulkan' and lines() == ['version:5136', 'lang:"de_de"', 'preferredGraphicsBackend:vulkan', 'preferDXGIPresent:false', 'lastServer:a:b', 'performanceMode:false'], (o, lines()))
open(opt, 'w', newline='\n').write('performanceMode:true\npreferredGraphicsBackend:"vulkan"\n'); check('a choice made in the game is shown', run('graphics') == 'performance vulkan'); check('back to DirectX 12', run('graphics', 'dx12') == 'dx12 dx12'); run('graphics', 'vulkan')
o = run('play', '--dry-run'); c = open(D + '/command.txt', encoding='utf-8').read(); print('   ', c); check('dry run', 'Dry run' in o and not os.path.exists(F + '/standin_called.txt') and not os.path.exists(mark), o)
check('the command line', all(x in c for x in ('/mcunreal/MCUnreal.uproject" -game -vulkan -windowed -ResX=1600 -ResY=900 -mc.username=Tester', '-mcaccount="', '-mc.world.ram=8', '"-ExecCmds=mc.test.cmdfile.path mc_cmd_Player.txt,t.MaxFPS 0"', '"-LogCmds=LogMCNoise off"', '-abslog="')) and 'pass' not in c)
o = run('play', env={'STANDIN_EXIT': '0'}); check('the game ends normally', 'ended 0' in o and os.path.exists(F + '/standin_called.txt'), o); check('Vulkan leaves its mark', os.path.exists(mark))
o = run('play', env={'STANDIN_EXIT': '3'}); check('a crash is noticed', 'crashed 3' in o, o); check('after a failed Vulkan start DirectX 12 is used', 'uses DirectX 12' in o and '-dx12' in open(F + '/standin_called.txt').read() and not os.path.exists(mark), o)
sv = F + '/mcunreal/Saved'; os.makedirs(sv + '/ModTables', exist_ok=True); od = 'ab' * 16 + '.order'; open(sv + '/ModTables/' + od, 'w').write('x'); ag = sv + '/again.txt'
def again(text): os.path.exists(ag + '.calls') and os.remove(ag + '.calls'); o = run('play', env={'STANDIN_EXIT': '0', 'STANDIN_AGAIN': ag + '\n' + text}); return o, open(ag + '.calls').read().strip().split('\n')
o, c = again(f'-mcorder="C:/elsewhere/{od}" -quickPlayMultiplayer="play.example.org:25565"'); check('a server with other numbers: the game starts once more', 'ended 0' in o and len(c) == 2 and sv.replace('\\', '/').lower() in c[1].replace('\\', '/').lower() and '-quickPlayMultiplayer=play.example.org:25565' in c[1].replace('"', '') and 'elsewhere' not in c[1], c)
o, c = again(f'-mcorder="C:/x/{od}" -quickPlayMultiplayer="a" -exec="evil"'); check('nothing else is taken from that file', len(c) == 1 and not os.path.exists(ag), c)
o = run('ready', project=P); check('the real game folder is complete', o == 'ready', o)
setmode(refresh=400); a = signin.load(signin.ACCOUNT); a['expires'] = 1; signin.save(signin.ACCOUNT, a); o = run('resume'); check('an ended sign-in asks to sign in again', 'trouble again' in o and not there('account/account.dat'), o)
setmode(); run('signin'); run('signout'); check('sign out removes everything', not os.listdir(D + '/account'), os.listdir(D + '/account')); check('no pass was ever printed', not any(x in said for x in ('mc-pass', 'ms-pass', 'renew-', 'dc-secret', 'x2')))

if 'full' in sys.argv:
    S = Standin(small=False); E = T + '/full'; os.makedirs(E); open(E + '/app_id.txt', 'w').write('00000000-0000-0000-0000-000000000001'); run('signin', project=P, data=E); t = time.time(); o = run('download', project=P, data=E); print('   ', o, f'{time.time() - t:.0f} s'); check('all files', o.startswith('fetched'), o)
    t = time.time(); o = run('setup', project=P, data=E); print('   ', o.splitlines()[-1], f'{time.time() - t:.0f} s'); check('the setup ends and installs nothing', 'installed 0' in o, o); r = json.load(open(E + '/content/report.json')); print('    made', len(r['made']), 'missing', r['missing'], 'failed', [x['step'] for x in r['failed']])
    need = [l.strip().split('|') for l in open(L + '/setup/needed_files.txt') if not l.startswith('#')]; lack = [n[0] for n in need if not os.path.exists(f'{E}/content/Content/MCUnreal/{n[0]}')]; check('everything the game needs was made', not lack, lack)
print('bad', bad); sys.exit(bad > 0)
