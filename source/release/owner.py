"""Tries to get past the check of the account.   python owner.py EXE [door]      door: the program was built with DOOR=1, so it asks the stand-in below instead of Mojang; without it only the cases that
end before anything is asked are tried (a made-up token is never sent to Mojang). The window is on a desktop nobody sees. Right: every case but the last ends by itself without a title, a world or a connection."""
import ctypes as C, ctypes.wintypes as W, http.server, json, os, subprocess, sys, tempfile, threading, time, shutil
sys.path.insert(0, 'G:/minecraftunreal/dev/online'); import account, socket, concurrent.futures
EXE = os.path.abspath(sys.argv[1]).replace('\\', '/'); DOOR = 'door' in sys.argv; T = tempfile.mkdtemp(prefix='mcowner_').replace('\\', '/'); bad = 0
ME = account.java_uuid('Tester')
def standin(mode): # one for every case: they run side by side
    asked, joined = [], []
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(s, *a): pass
        def out(s, code, o): b = json.dumps(o).encode(); s.send_response(code); s.send_header('Content-Length', str(len(b))); s.end_headers(); s.wfile.write(b)
        def do_GET(s):
            asked.append(s.path.split('?')[0])
            if s.path.startswith('/entitlements/license'): return s.out(mode.get('code', 200), {'items': [{'name': n} for n in mode.get('items', [])]})
            if s.path == '/minecraft/profile': return s.out(mode.get('profile', 200), {'id': mode.get('id', ME), 'name': mode.get('who', 'Tester')})
            s.out(404, {})
        def do_POST(s): asked.append(s.path); s.rfile.read(int(s.headers.get('Content-Length') or 0)); s.out(404, {})
    srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); threading.Thread(target=srv.serve_forever, daemon=True).start()
    game = socket.socket(); game.bind(('127.0.0.1', 0)); game.listen(5)
    def door():
        while True: c, _ = game.accept(); joined.append(1); c.close()
    threading.Thread(target=door, daemon=True).start(); return f'http://127.0.0.1:{srv.server_port}', game.getsockname()[1], asked, joined
K = C.WinDLL('kernel32', use_last_error=True); U = C.WinDLL('user32', use_last_error=True); U.CreateDesktopW.restype = W.HANDLE; U.CreateDesktopW('mcowner', None, None, 0, 0x10000000, None)
def run(name, acc, extra='', want='no', secs=20, host=None, **m):
    global bad; url, port, asked, joined = standin(m); host = host or url; extra = extra.replace('PORT', str(port)); D = f'{T}/' + ''.join(ch for ch in name if ch.isalpha()); os.makedirs(D + '/Saved'); open(D + '/Saved/options.txt', 'w').write('soundCategory_master:0.0\nmaxFps:30\npauseOnLostFocus:false\n'); a = D + '/account.dat'
    if acc == 'good': account.write('Tester', a, 'made-up-token')
    elif acc == 'none': pass
    elif acc == 'garbage': open(a, 'wb').write(os.urandom(300))
    elif acc == 'old': open(a, 'wb').write(account.seal(json.dumps({'name': 'Tester', 'id': ME, 'accessToken': 'made-up-token', 'expires': int(time.time()) - 60}).encode()))
    elif acc == 'notoken': open(a, 'wb').write(account.seal(json.dumps({'name': 'Tester', 'id': ME, 'accessToken': '', 'expires': int(time.time()) + 9999}).encode()))
    L = D + '/log.txt'; cmd = f'"{EXE}" -UserDir="{D}/" -windowed -ResX=640 -ResY=360 -unattended -mc.username=Cheater ' + (f'-mcaccount="{a}" ' if acc != 'missing' else '') + (f'-mcowner -mcserviceshost={host} -mcsessionhost={host} ' if DOOR else '') + extra + f' -abslog="{L}"'
    si = subprocess.STARTUPINFO(); si.lpDesktop = 'WinSta0\\mcowner'
    class SI(C.Structure): _fields_ = [('cb', W.DWORD), ('r', W.LPWSTR), ('desk', W.LPWSTR), ('title', W.LPWSTR)] + [(f'd{i}', W.DWORD) for i in range(8)] + [('show', W.WORD), ('cb2', W.WORD), ('r2', C.c_void_p), ('a', W.HANDLE), ('b', W.HANDLE), ('c', W.HANDLE)]
    class PI(C.Structure): _fields_ = [('p', W.HANDLE), ('t', W.HANDLE), ('pid', W.DWORD), ('tid', W.DWORD)]
    s = SI(); s.cb = C.sizeof(SI); s.desk = 'WinSta0\\mcowner'; p = PI(); assert K.CreateProcessW(None, C.create_unicode_buffer(cmd), None, None, False, 0, None, D, C.byref(s), C.byref(p)); K.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
    t = time.time(); text = lambda: open(L, encoding='utf-8', errors='replace').read() if os.path.exists(L) else ''; alive = lambda: K.WaitForSingleObject(p.p, 0) == 258
    while alive() and time.time() - t < secs and not (want == 'yes' and 'menu widget created' in text()): time.sleep(.3)
    x = text(); title = 'menu widget created' in x; ended = not alive(); K.TerminateProcess.argtypes = [W.HANDLE, W.UINT]
    if not ended: K.TerminateProcess(p.p, 1)                       # only the program started just above
    why = [l.split('OWNER: ')[1][:110] for l in x.splitlines() if 'OWNER: ' in l]; world = 'P6M own server' in x or 'Connecting to' in x
    ok = (title and 'yes' in why and not joined) if want == 'yes' else (ended and not title and not world and not joined); bad += not ok
    print('PASS' if ok else 'FAIL', name, '|', f'ended {ended} title {title} world/connection {world or bool(joined)}', '|', why[:2], '| asked', asked[:3], flush=True); return x
pool = concurrent.futures.ThreadPoolExecutor(4); jobs = []
def case(*a, **k): jobs.append(pool.submit(run, *a, **k))
JOIN = 'mc.connect.host=127.0.0.1 mc.connect.port=PORT "-ExecCmds=mc.net.autojoin 1,mc.username Cheater"'
case('no account at all', 'missing'); case('an account file that is not there', 'none'); case('a file full of nonsense', 'garbage'); case('a sign-in without a token', 'notoken'); case('a sign-in that has run out', 'old', JOIN)
if DOOR and 'owner' not in sys.argv:
    case('Mojang does not know the token', 'good', code=401); case('an account without the game', 'good', items=['product_minecraft_bedrock', 'game_minecraft_bedrock']); case('Game Pass or demo names only', 'good', JOIN, items=['game_minecraft_demo'])
    case('an empty answer', 'good'); case('no internet', 'good', JOIN, host='http://127.0.0.1:9'); case('Mojang is broken', 'good', code=503, items=['game_minecraft']); case('the token of another player', 'good', items=['game_minecraft'], id='a' * 32)
    case('no player name yet', 'good', items=['game_minecraft'], profile=404)
if DOOR: case('an owner', 'good', want='yes', items=['product_minecraft', 'game_minecraft'], who='RealName', secs=60)
[j.result() for j in jobs]; shutil.rmtree(T, ignore_errors=True); print('bad', bad); sys.exit(bad > 0)
