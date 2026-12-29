"""Does the launcher read the Minecraft Launcher's page correctly, and does a hint go to the right place? Only pictures, no windows. python look_tests.py [folder for pictures]"""
import os, shutil, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from standin import P, fresh
from draw_official import draw
from PIL import Image
fresh(); T = P + '/launcher/data-test/look'; shutil.rmtree(T, ignore_errors=True); os.makedirs(T); bad = 0; jobs = []
def add(name, want, near=None, s=1.0, was='0', im=None, dpi=None, **k):
    f = f'{T}/{len(jobs):02}.png'; (im or draw(s=s, **k)).save(f); jobs.append((name, want, near, s, was, f, dpi or s))
def mid(x, y): return x, y
B = lambda w: ((180 + w) / 2 - 174, 518, 236, 50)
for s in (1.0, 1.25, 1.5, 2.0):
    z = f' at {s:.0%}'; add('ready' + z, 'Ready', B(1280), s); add('another version' + z, 'OtherVersion', (184, 530, 280, 48), s, version='other'); add('home page' + z, 'OtherPage', (0, 128, 180, 56), s, page='home'); add('Bedrock, also with a green Play' + z, 'OtherPage', (0, 128, 180, 56), s, page='bedrock', version='other')
    add('signed out' + z, 'SignedOut', (480, 360, 320, 48), s, page='signedout'); add('notice after ready' + z, 'Notice', (800, 410, 150, 42), s, was='1', dim='notice'); add('download: Play gone, our icon still there' + z, 'Working', None, s, was='1', button=False)
for n, w in (('small', (1000, 640)), ('wide', (1700, 950))): add('ready, ' + n + ' window', 'Ready', B(w[0]), size=w, note=False)
add('other order of the rows', 'OtherPage', (0, 240, 180, 56), page='home', order=('home', 'other', 'bedrock', 'java', 'other')); add('ready with another order', 'Ready', B(1280), order=('home', 'bedrock', 'java', 'other')); add('no answer: a side bar whose rows cannot be read', 'Unsure', order=('java',)); add('mouse on the button, seen before', 'Ready', B(1280), was='1', hover=True)
add('the mouse on Play', 'Ready', B(1280), hover=True); add('the mouse on the Java row', 'OtherPage', (0, 128, 180, 56), page='home', row='java'); add('another game with an orange button, mouse on the Java row', 'OtherPage', (0, 128, 180, 56), page='install', chosen='other', order=('home', 'java', 'bedrock', 'other'), row='java')
for n in range(1, 13): add(f'winter {n}: ready', 'Ready', B(1280), winter=n); add(f'winter {n}: other page, mouse on the row', 'OtherPage', (0, 128, 180, 56), page='home', row='java', winter=n); add(f'winter {n}: another version', 'OtherVersion', (184, 530, 280, 48), version='other', winter=n)
add('a zoom of its own, 110 %', 'Ready', B(1280), 1.1, dpi=1.0)
for n, k in (('an empty page', dict(page='blank')), ('no Java row at all', dict(page='home', order=('home', 'bedrock', 'other', 'other'))), ('Java, page without Play', dict(page='installs')), ('scrolled down', dict(scroll=300, was='1', button=False, version='other')), ('dialog, never seen ready', dict(dim='notice')), ('dialog with two green buttons', dict(dim='two', was='1')), ('dialog without a green button', dict(dim='gray', was='1'))): add('no answer: ' + n, 'Unsure', **k)
r = __import__('random').Random(1); add('no answer: any other picture', 'Unsure', im=Image.effect_noise((1280, 720), 90).convert('RGB')); add('no answer: a green meadow', 'Unsure', im=Image.new('RGB', (1280, 720), (60, 133, 39)))
def ask(lines): p = subprocess.run([f"{P}/launcher/{os.environ.get('LAUNCHER_BIN', 'bin')}/MCUnrealLauncher.exe", '--look'], input='\n'.join(lines) + '\n', capture_output=True, text=True, encoding='utf-8', timeout=200); assert not p.stderr, p.stderr[-900:]; return p.stdout.split('\n')
def was(j): b = B(1280); return '@' + ','.join(str(int(v * j[3])) for v in b) if j[4] == '1' else '0'
hit = lambda a, b: a[0] < b[0] + b[2] and b[0] < a[0] + a[2] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3]; slow = 0; blind = []
for j, o in zip(jobs, ask([f'{j[5]}|{j[6]}|{was(j)}||900|guide' for j in jobs])):
    name, want, near, s, *_ = j; page, at, scale, hint, side, ms, hole, stop = o.split('|'); at = [int(v) for v in at.split(',')]; slow = max(slow, int(ms)); ok = page == want and (want == 'Unsure' or want == 'Notice' or want == 'SignedOut' or abs(float(scale) - s) < 0.03)
    if ok and near: ok = all(abs(a - n * s) <= ((12 if 'winter' in name else 7) if i > 1 else 5) * s for i, (a, n) in enumerate(zip(at, near)))
    if ok and hint != 'none' and at[2]: h = [int(v) for v in hint.split(',')]; ok = not hit(h, at) and (page != 'OtherVersion' or not hit(h, [v * s for v in B(1280)]))
    if ok and at[2]:                                                                          # the opening lets the target through, and "Stop guiding" lies beside it
        o4 = [int(v) for v in hole.split(',')]; ok = o4[0] <= at[0] and o4[1] <= at[1] and o4[0] + o4[2] >= at[0] + at[2] and o4[1] + o4[3] >= at[1] + at[3] and stop != 'none' and not hit([int(v) for v in stop.split(',')], o4)
        if page == 'OtherVersion': ok = ok and o4[1] == 0 and o4[3] == int(720 * s) and not hit(o4, [v * s for v in B(1280)])
    if 'winter' in name and page == 'Unsure': ok = True; blind.append(name)                     # a creature may stand just on a mark: no answer is allowed, a wrong one is not
    ok = ok and hint != 'none'; bad += not ok; print('PASS' if ok else 'FAIL', name, '' if ok else o)
for f, want, at4 in (('java_page', 'Ready', (556, 518, 236, 50)), ('hover_1', 'OtherPage', (0, 128, 180, 56)), ('hover_2', 'OtherPage', (0, 128, 180, 56)), ('hover_3', 'OtherPage', (0, 128, 180, 56))):
    f = f'{P}/dev/wip/guide/{f}.png'
    if os.path.exists(f): o = ask([f'{f}|1|0||900|guide'])[0].split('|'); at = [int(v) for v in o[1].split(',')]; ok = o[0] == want and all(abs(a - b) < 5 for a, b in zip(at, at4)) and o[7] != 'none'; bad += not ok; print('PASS' if ok else 'FAIL', 'the real window:', f.split('/')[-1], '|'.join(o))
print('winter pictures without an answer', len(blind), 'of 36', blind); ok = len(blind) <= 5; bad += not ok; print('PASS' if ok else 'FAIL', 'nearly all winter pictures are read')
print('slowest look', slow, 'ms')
if len(sys.argv) > 1:
    F = os.path.abspath(sys.argv[1]).replace('\\', '/'); os.makedirs(F, exist_ok=True); pick = {'20-hint-sign-in': ('signed out at 100%', 0), '21-hint-java-edition': ('home page at 100%', 0), '22-hint-version': ('another version at 100%', 0), '23-hint-play': ('ready at 100%', 0), '24-hint-notice': ('notice after ready at 100%', 0), '25-hint-wait': ('download: Play gone, our icon still there at 100%', 340), '26-hint-not-sure': ('Java, page without Play', 340), '27-hint-play-150-percent': ('ready at 150%', 0)}
    ask([next(f'{j[5]}|{j[6]}|{was(j)}|{F}/{f}.png|{pad}|guide' for j in jobs if j[0].endswith(n)) for f, (n, pad) in pick.items()])
print('bad', bad); sys.exit(bad > 0)
