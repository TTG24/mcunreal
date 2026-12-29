"""The guide over the Minecraft Launcher: the real watcher, bubble, shade and "Stop guiding", over the stand-in's window off the screen. Two minutes. python guide_tests.py"""
import json, os, shutil, subprocess, sys, time, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); sys.dont_write_bytecode = True
from common import *
shutil.rmtree(T, ignore_errors=True)

# the hints: the real watcher and the real hint window, over the stand-in's window off the screen
from draw_official import draw
def guided(name, steps, jobs=(), help='guide'):
    w = new(name); json.dump({**json.load(open(w[2] + '/settings.json')), 'Help': help}, open(w[2] + '/settings.json', 'w')); f = open(w[1] + '/test_look.txt', 'w'); open(w[1] + '/test_walk.txt', 'w').write('\n'.join(jobs))
    for i, (t, l, k) in enumerate(steps): draw(**k).save(f'{w[1]}/{i}.png'); f.write(f'{w[1]}/{i}.png|{t}|{l}\n')
    f.close(); o = walk(w); h = [x.split('| hint ')[1].split(' |')[0] for x in o.split('\n') if '| hint ' in x and 'card:' in x]; do = {x.split(' on ')[0][3:]: x for x in o.split('\n') if x.startswith('do ')}; print('   ', name, h, *do.values(), sep='\n      '); return w, o, h, do
def inorder(want, h): i = iter(h); return all(x in i for x in want)
w, o, h, do = guided('guide', [(2.8, '', dict(page='signedout')), (2.6, 'login', dict(page='signedout')), (4, '', dict(page='home', row='java')), (3.4, 'move', dict(version='other')), (7, '', dict(page='installs')), (3.2, '', {}), (2.8, '', dict(dim='notice'))], ['OtherPage shade|press'])
check('guided: shade and opening on each known page, in order', inorder(['SignedOut shade HOLDS', 'Login', 'OtherPage shade HOLDS', 'OtherVersion shade HOLDS', 'card', 'Ready shade HOLDS', 'Notice shade HOLDS'], h), h); check('no shade while Microsoft may ask, or on an unknown page', 'Login shade' not in o and 'card shade' not in o)
check('only the opening lets clicks through, also after moving the window', 'LEAKS' not in o, o); check('a click on the shade: the bubble nods, nothing else', 'nods 1 -> OtherPage shade HOLDS' in do.get('press', ''), do); check('never active', 'ACTIVE' not in o and 'TOUCHABLE' not in o)
check('all gone after the sign-in', all('hint none' in x for x in o.split('\n') if 'card:' not in x and '| hint' in x) and 'closed normally' in o, o); check('no picture is kept', not any(f.endswith(('.png', '.bmp')) for d, _, fs in os.walk(w[2]) for f in fs if not d.endswith('pictures') and f != 'skin.png'))
w, o, h, do = guided('guards', [(6.5, '', dict(page='home')), (6.5, '', dict(version='other')), (5, '', {})], ['OtherPage shade|pause', 'OtherVersion shade|hang', 'Ready shade|stop'])
check('without fresh looks the shade goes', do.get('pause', '').endswith('-> none') and 'at first OtherPage shade' in do['pause'], do); check('when our launcher hangs the shade goes', do.get('hang', '').endswith('-> none') and 'at first OtherVersion shade' in do['hang'], do)
check('and both come back', 'OtherVersion shade HOLDS' in h and 'Ready shade HOLDS' in o, h); check('"Stop guiding": no shade any more, the three steps stay', 'stopped True -> stopped' in do.get('stop', '') and 'shade' not in do['stop'].split('->')[-1] and 'closed normally' in o, do)
w, o, h, do = guided('hintsonly', [(2.8, '', dict(page='home')), (2.8, '', {})], help='hints'); check('only hints: no shade', inorder(['OtherPage', 'Ready'], h) and 'shade' not in o, h)
w, o, h, do = guided('off', [(2.5, '', {})], help='off'); check('switched off: nothing', 'closed normally' in o and all('hint none' in x for x in o.split('\n') if '| hint' in x), o)
print('bad', bad[0]); sys.exit(bad[0] > 0)
