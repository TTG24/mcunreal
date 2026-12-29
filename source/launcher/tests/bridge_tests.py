"""The sign-in through the Minecraft Launcher, all of it made up: a Minecraft folder in data-test, a stand-in for that launcher (its window lies off the screen)
and the stand-in server. The real Minecraft folder is never touched: a test only knows the folder it is given. About a minute. python bridge_tests.py"""
import json, os, shutil, subprocess, sys, time, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from common import *
shutil.rmtree(T, ignore_errors=True)

# the version and the profile
w = new('folder'); F, M, D = w; o = run(w, '--check', 'install'); check('install', o == 'installed True', o); check('nothing else in the lists has changed', all(without(t) == pairs(OTHER) for t in lists(w)), lists(w)[0])
me = json.loads(lists(w)[0])['profiles']['mcunreal']; v = json.load(open(M + '/versions/MCUnreal/MCUnreal.json')); a = v['libraries'][0]['downloads']['artifact']; jar = open(M + '/libraries/' + a['path'], 'rb').read()
check('version and profile', me['lastVersionId'] == 'MCUnreal' and v['inheritsFrom'] == '26.4.1' and v['mainClass'] == 'mcunreal.Bridge' and a['sha1'] == hashlib.sha1(jar).hexdigest() and a['size'] == len(jar)); check('it is the last used one', me['lastUsed'] > '2026-12-20')
b = os.listdir(D + '/backup'); check('a copy was kept first, without account data', len(b) == 2 and all(pairs(open(f'{D}/backup/{x}', encoding='utf-8').read()) == [q for q in pairs(OTHER) if q[0] != 'clientToken'] for x in b))
time.sleep(0.05); o = run(w, '--check', 'install'); t = json.loads(lists(w)[0])['profiles']; check('renew keeps one entry', o == 'installed True' and len(t) == 3 and t['mcunreal']['lastUsed'] > me['lastUsed'] and t['mcunreal']['created'] == me['created'], o)
o = run(w, '--check', 'remove'); check('remove takes out exactly ours', o == 'removed True' and all(pairs(t) == pairs(OTHER) for t in lists(w)) and os.listdir(M + '/versions') == ['26.4.1'] and os.listdir(M + '/libraries') == [], o)
open(M + '/launcher_profiles.json', 'w', encoding='utf-8').write(OTHER[:200]); second = lists(w)[1]; o = run(w, '--check', 'install'); check('a damaged list is refused, nothing is written', 'trouble profiles' in o and lists(w)[0] == OTHER[:200] and lists(w)[1] == second and not os.path.exists(M + '/versions/MCUnreal'), o)

# what is accepted
def accept(name, token, id=ID): return run(w, '--check', 'accept', input=f'{name}\n{id}\n{token}')
o = accept('Tester', GOOD); check('a good token, end time from the token', 'player Tester for 20.0 hours' in o or 'for 19.9 hours' in o, o); shutil.rmtree(D + '/account')
for n, a, kind in (('a wrong token', ('Tester', 'nonsense-token'), 'refused'), ('another name', ('Someone', GOOD), 'mismatch'), ('another id', ('Tester', GOOD, 'a' * 32), 'mismatch'), ('a token run out', ('Tester', OLD), 'late')): o = accept(*a); check(n + ' is refused', f'trouble {kind}' in o and not os.path.exists(D + '/account/account.dat'), o)
S.mode['owns'] = False; o = accept('Tester', GOOD); check('an account without the game is refused', 'trouble notowned' in o and not os.path.exists(D + '/account/account.dat'), o); S.mode['owns'] = True
accept('Tester', GOOD); sys.path.insert(0, P); os.environ['MC_SIGNIN_DIR'] = D + '/account'; import signin
x = signin.load(signin.ACCOUNT); check('kept as the game reads it', x['accessToken'] == GOOD and x['name'] == 'Tester' and abs(x['expires'] - time.time() - 72000) < 60 and signin.load(signin.REFRESH) is None)
check('a good sign-in goes on', run(w, '--check', 'resume') == 'player Tester'); x['expires'] = 1; signin.save(signin.ACCOUNT, x); o = run(w, '--check', 'resume'); check('run out: only the name is left', o == 'player Tester run out', o); n = len(S.seen); o = run(w, '--check', 'play'); check('run out: the game does not start', 'trouble nobody' in o and not os.path.exists(w[0] + '/standin_called.txt'), o)
shutil.rmtree(D + '/account')

# the whole way, window and all
w = new('open'); o = walk(w); print('   ', o.replace('\n', '\n    ')); check('window open: from Sign in to Play', 'Press Play once' in o and 'Play / ' in o and 'closed normally' in o and 'in front True' not in o, o); check('the Minecraft Launcher was opened once and closed politely', log(w).split('\n')[:4] == ['opened', 'play MCUnreal', 'game ended 0 ', 'closed politely'], log(w)); c = open(w[0] + '/standin_called.txt').read(); check('the game gets name and file, not the token', '-mc.username=Tester' in c and GOOD not in c)
w = new('shut'); run(w, '--check', 'install'); r = subprocess.Popen([OFF, w[1]]); ok = until(lambda: os.path.exists(w[2] + '/account/account.dat')); until(lambda: 'game ended' in log(w)); time.sleep(1); check('no window open: a new one takes over', ok and 'game ended 0' in log(w), log(w)); until(lambda: r.poll() is not None); check('opened by the player: closed too after Play', 'closed politely' in log(w), log(w))
subprocess.run(['taskkill', '/F', '/PID', open(w[2] + '/window_pid.txt').read()], capture_output=True); open(w[1] + '/test_quit.txt', 'w').close(); r.wait(20)
w = new('before', press=False); run(w, '--check', 'install'); r = subprocess.Popen([OFF, w[1]]); until(lambda: 'opened' in log(w)); o = walk(w); check('open before, all in place: used and closed after Play', 'closed normally' in o and 'Please close' not in o and 'closed politely' in log(w), o + log(w)); open(w[1] + '/test_quit.txt', 'w').close(); r.wait(20)
w = new('early', press=False); r = subprocess.Popen([OFF, w[1]]); until(lambda: 'opened' in log(w)); json.dump({**json.load(open(w[1] + '/test_player.json')), 'press': True}, open(w[1] + '/test_player.json', 'w')); g = subprocess.Popen(base(*w) + ['--walk', w[2] + '/pictures'], stdout=subprocess.PIPE, text=True, encoding='utf-8'); time.sleep(5); untouched = lists(w)[0] == OTHER; open(w[1] + '/test_quit.txt', 'w').close(); o = g.communicate(timeout=200)[0]; check('open before, ours missing: waits until it is closed', untouched and 'Please close the Minecraft Launcher' in o and 'closed normally' in o, o)
w = new('gone'); run(w, '--check', 'install'); f = w[1] + '/versions/MCUnreal/MCUnreal.json'; t = open(f).read(); open(f, 'w').write(t.replace('/MCUnrealLauncher.exe', '/NotThere.exe')); r = subprocess.Popen([OFF, w[1]]); until(lambda: 'game ended' in log(w)); check('our launcher missing: a clear message', 'game ended 1 MCUnreal: The MCUnreal launcher was not found' in log(w), log(w)); open(w[1] + '/test_quit.txt', 'w').close(); r.wait(20)

# files the Minecraft Launcher already has
w = new('files'); F, M, D = w; keep = {}
for p, d in S.files.items():
    d = open(d, 'rb').read() if isinstance(d, str) else d
    if p.startswith('/res/'): keep[M + '/assets/objects' + p[4:]] = d
    elif p == '/data/client.jar': keep[M + '/versions/26.4.1/26.4.1.jar'] = d
hurt = M + '/assets/objects' + S.sound[4:]; keep[hurt] = keep[hurt][:-1] + b'!'
for f, d in keep.items(): os.makedirs(os.path.dirname(f), exist_ok=True); open(f, 'wb').write(d)
accept('Tester', GOOD); n = len(S.seen); o = run(w, '--check', 'download'); got = [p for p in S.seen[n:] if p.startswith(('/data', '/res'))]; check('files already there are used, only the missing and the damaged one are fetched', 'fetched 2 ' in o and sorted(got) == sorted(['/data/server.jar', S.sound]), (o, got)); check('and they stay as they were', all(open(f, 'rb').read() == d for f, d in keep.items()))
raw = b''.join(open(os.path.join(d, f), 'rb').read() for n in os.listdir(T) for d, _, fs in os.walk(f'{T}/{n}/data') for f in fs if not d.endswith('pictures')); check('no token and no account file of the other launcher anywhere', not any(x in raw for x in (GOOD.encode(), b'SECRET-ACCOUNT', b'keep-me')) and GOOD not in said[0])
print('bad', bad[0]); sys.exit(bad[0] > 0)
