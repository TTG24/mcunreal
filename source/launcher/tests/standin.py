"""Stand-in for Microsoft, Xbox, Minecraft and Mojang's file servers, only on 127.0.0.1. The account is made up; the files are cut from what already lies
in mc264-data and mc2641-data (small=True) or are those files as they are (small=False)."""
import http.server, json, hashlib, os, threading, time, urllib.parse
P = 'G:/minecraftunreal'; V = '26.4.1'; sha = lambda b: hashlib.sha1(b).hexdigest()
def fresh():
    """Never test an older build: it may not know a switch. Ends the test when the last build failed or was forgotten."""
    src = [os.path.join(d, f) for d, _, fs in os.walk(P + '/launcher/src') if 'obj' not in d.replace('\\', '/').split('/') for f in fs]; dll = f"{P}/launcher/{os.environ.get('LAUNCHER_BIN', 'bin')}/MCUnrealLauncher.dll"
    for n in ('standin_game', 'standin_official'):
        e = f'{P}/launcher/data-test/{n}/{n}.dll'
        if not os.path.exists(e) or os.path.getmtime(e) < os.path.getmtime(f'{P}/launcher/tests/{n}/Program.cs'): raise SystemExit(n + ' was not built after its last change; run build.bat tests first.')
    if not os.path.exists(dll) or os.path.getmtime(dll) < max(map(os.path.getmtime, src)): raise SystemExit('The launcher was not built after the last change; run build.bat first.')
def png():                                                          # a made-up 64 x 64 skin: a red-haired face
    import struct, zlib
    px = [[(0, 0, 0, 0)] * 64 for _ in range(64)]
    for y in range(8):
        for x in range(8): px[8 + y][8 + x] = (201, 81, 47, 255) if y < 2 or (y < 4 and x in (0, 7)) else (44, 110, 143, 255) if y == 4 and x in (2, 5) else (233, 178, 124, 255)
    raw = b''.join(b'\0' + b''.join(bytes(c) for c in r) for r in px); ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d)); return b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', 64, 64, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b'')

def own(root, a):                                                   # the same library where this PC keeps it; the native parts lie there under another name and size
    f = root + a['path']
    if not os.path.exists(f): f = f.replace('-natives-windows.jar', '.jar'); d, v, n = f.rsplit('/', 2); f = f'{d}-natives-windows/{v}/{n.replace("-" + v, "-natives-windows-" + v)}'
    if not os.path.exists(f) or 'arm64' in a['path']: return None
    b = open(f, 'rb').read(); a.update(sha1=sha(b), size=len(b)); return f
class Quiet(http.server.ThreadingHTTPServer):
    daemon_threads = True
    def handle_error(s, *a): pass                                   # a launcher that ends closes its lines

class Standin:
    def __init__(s, small=True):
        s.mode = dict(pending=1, owns=True, xsts=200, xerr=0, login=200, profile=200, refresh=200, down=False); s.crash = 204; s.crashes = []; s.tokens = {'mc-pass'}; s.seen = []; s.ranges = []; s.hurt = set(); s.cut = {}; s.crawl = {}; s.files = {}; s.turn = {}; s.httpd = Quiet(('127.0.0.1', 0), s.handler()); s.url = f'http://127.0.0.1:{s.httpd.server_port}'
        s.catalog(small); threading.Thread(target=s.httpd.serve_forever, daemon=True).start()
    def catalog(s, small):
        v = json.load(open(P + '/mc264-data/26.4.json')); v['id'] = V; index = json.load(open(P + '/mc264-data/assets-36.json', encoding='utf-8')); cl, sv = P + '/mc2641-data/client-26.4.1.jar', P + '/mc2641-data/server-26.4.1.jar'
        def put(path, data): s.files[path] = data; return s.url + path                             # bytes, or the name of a file
        read = lambda f, n: open(f, 'rb').read(n) if n else open(f, 'rb').read()
        for k, f, n in (('client', cl, 3_000_000), ('server', sv, 2_000_000)): b = read(f, n if small else 0); v['downloads'][k] = {'sha1': sha(b), 'size': len(b), 'url': put(f'/data/{k}.jar', b)}
        R = os.environ['APPDATA'].replace('\\', '/') + '/PrismLauncher/'; o = index['objects']      # game files the project's own scripts use too, no accounts
        if small:
            o = {k: o[k] for i, k in enumerate(o) if (k.startswith('minecraft/sounds/') and o[k]['size'] < 60000 and i % 60 == 0) or k in ('minecraft/lang/de_de.json', 'minecraft/sounds.json', 'pack.mcmeta', 'icons/icon_16x16.png')}; v['libraries'] = []
        else:
            for l in v['libraries']: a = l['downloads']['artifact']; f = own(R + 'libraries/', a); a['url'] = put('/lib/' + a['path'], f) if f else ''
            v['libraries'] = [l for l in v['libraries'] if l['downloads']['artifact']['url']]
        for k, e in o.items():
            h = e['hash']; s.files[f'/res/{h[:2]}/{h}'] = next(f for f in (f'{P}/mc264-data/sounds/{h[:2]}/{h}.ogg', f'{P}/mc264-data/assets36/{k}', f'{R}assets/objects/{h[:2]}/{h}') if os.path.exists(f) and os.path.getsize(f) == e['size'])
        s.sound = next(f"/res/{o[k]['hash'][:2]}/{o[k]['hash']}" for k in o if k.startswith('minecraft/sounds/')); b = json.dumps({'objects': o}).encode(); v['assetIndex'].update(sha1=sha(b), size=len(b), url=put('/meta/36.json', b)); s.version = v; s.publish()
    def release(s, version, zipped, files='1', launcher=b'launcher'):
        """A release as GitHub shows it: the newest one under latest, each download sent on once."""
        h = lambda b: hashlib.sha256(b).hexdigest(); tag = 'v' + version; m = {'version': version, 'tag': tag, 'files': files, 'game': {'file': f'game-{version}.zip', 'size': len(zipped), 'sha256': h(zipped)}, 'launcher': {'file': 'MCUnreal-Setup.exe', 'size': len(launcher), 'sha256': h(launcher)}}
        s.files[f'/store/{tag}.json'] = json.dumps(m).encode(); s.files[f'/store/{tag}.zip'] = zipped; s.files[f'/store/{tag}.exe'] = launcher; s.turn['/releases/latest/download/mcunreal.json'] = f'{s.url}/store/{tag}.json'; s.turn[f'/releases/download/{tag}/game-{version}.zip'] = f'{s.url}/store/{tag}.zip'; s.turn[f'/releases/download/{tag}/MCUnreal-Setup.exe'] = f'{s.url}/store/{tag}.exe'; return m
    def publish(s):
        b = json.dumps(s.version).encode(); s.files[f'/meta/{V}.json'] = b; s.files['/meta/version_manifest_v2.json'] = json.dumps({'versions': [{'id': V, 'type': 'release', 'url': f'{s.url}/meta/{V}.json', 'sha1': sha(b)}]}).encode()
    def handler(s):
        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = 'HTTP/1.1'
            def log_message(*a): pass
            def out(h, c, o): b = o if isinstance(o, bytes) else json.dumps(o).encode(); h.send_response(c); h.send_header('Content-Length', str(len(b))); h.end_headers(); h.wfile.write(b)
            def do_GET(h):
                p = h.path.split('?')[0]; s.seen.append(p); m = s.mode; ok = h.headers.get('Authorization', '')[7:] in s.tokens
                if m['down']: h.close_connection = True; h.connection.close(); return
                if p == '/mc/entitlements/license': return h.out(200 if ok else 401, {'items': [{'name': 'product_minecraft'}, {'name': 'game_minecraft'}] if m['owns'] else []})
                if p == '/mc/minecraft/profile': return h.out(m['profile'] if ok else 401, {'id': 'f' * 32, 'name': 'Tester', 'skins': [{'state': 'ACTIVE', 'url': s.url + '/skin.png'}]})
                if p == '/skin.png': return h.out(200, png())
                if p in s.turn: h.send_response(302); h.send_header('Location', s.turn[p]); h.send_header('Content-Length', '0'); h.end_headers(); return      # GitHub sends downloads on
                d = s.files.get(p)
                if d is None: return h.out(404, {})
                if isinstance(d, str): d = open(d, 'rb').read()
                at = 0; r = h.headers.get('Range')
                if r: at = int(r[6:].split('-')[0]); s.ranges.append((p, at))
                if p in s.hurt: s.hurt.discard(p); d = d[:-1] + bytes([d[-1] ^ 1])                    # arrives damaged once
                h.send_response(206 if at else 200); h.send_header('Content-Length', str(len(d) - at)); h.send_header('Content-Range', f'bytes {at}-{len(d) - 1}/{len(d)}') if at else None; h.end_headers()
                if s.crawl.get(p, 0) > 0:                                                              # a line that crawls, as some of GitHub's do
                    s.crawl[p] -= 1
                    try:
                        for i in range(at, len(d), 400): h.wfile.write(d[i:i + 400]); h.wfile.flush(); time.sleep(.2)
                    except OSError: h.close_connection = True
                    return
                if p in s.cut: n = s.cut.pop(p); h.wfile.write(d[at:at + n]); h.wfile.flush(); h.close_connection = True; h.connection.close(); return      # the line breaks once
                h.wfile.write(d[at:])
            def do_POST(h):
                b = h.rfile.read(int(h.headers['Content-Length'])).decode(); p = h.path; s.seen.append(p); m = s.mode
                if m['down']: h.close_connection = True; h.connection.close(); return
                if p == '/api/crash': s.crashes.append((dict(h.headers), b)); h.send_response(s.crash); h.send_header('Content-Length', '0'); h.end_headers(); return
                if p == '/ms/devicecode': return h.out(200, {'device_code': 'dc-secret', 'user_code': 'ABCD-EFGH', 'verification_uri': 'https://www.microsoft.com/link', 'expires_in': 60, 'interval': 1})
                if p == '/ms/token':
                    f = urllib.parse.parse_qs(b)
                    if f['grant_type'][0] == 'refresh_token': return h.out(m['refresh'], {'access_token': 'ms-pass', 'refresh_token': 'renew-2'} if m['refresh'] == 200 else {'error': 'invalid_grant'})
                    if m['pending'] > 0: m['pending'] -= 1; return h.out(400, {'error': 'authorization_pending'})
                    return h.out(200, {'access_token': 'ms-pass', 'refresh_token': 'renew-1'})
                if p == '/xbl': return h.out(200 if json.loads(b)['Properties']['RpsTicket'] == 'd=ms-pass' else 400, {'Token': 'x1'})
                if p == '/xsts': return h.out(m['xsts'], {'Token': 'x2', 'DisplayClaims': {'xui': [{'uhs': 'u'}]}} if m['xsts'] == 200 else {'XErr': m['xerr']})
                if p == '/mc/authentication/login_with_xbox': return h.out(m['login'], {'access_token': 'mc-pass', 'expires_in': 86400} if json.loads(b)['identityToken'] == 'XBL3.0 x=u;x2' else {})
                h.out(404, {})
        return H
