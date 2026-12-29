"""Compares a world before and after its change from Paper's layout into Minecraft's (src/mcunreal/PaperWorld.java), reading the files itself: python check_convert.py BEFORE AFTER [--played]
BEFORE: the world folder or the backup zip. Seed, generator, game rules, weather, clocks, time, spawn, difficulty, default mode, name, every player's inventory, position and health, every chunk's blocks and
block entities, every entity, every other file byte by byte. --played: the server has run on AFTER since then, so times, chunks that changed and new files are only counted, not failed."""
import gzip, io, os, re, struct, sys, zipfile, zlib
SHARED = ['world_gen_settings', 'game_rules', 'weather', 'world_clocks', 'scheduled_events', 'wandering_trader']
def nbt(b):
    p = 0
    def u(f):
        nonlocal p; n = struct.calcsize('>' + f); v = struct.unpack_from('>' + f, b, p)[0]; p += n; return v
    def s():
        nonlocal p; n = u('H'); v = b[p:p + n].decode('utf-8', 'surrogateescape'); p += n; return v
    def t(k):
        nonlocal p
        if k in (1, 2, 3, 4, 5, 6): return u('?bhiqfd'[k])
        if k in (7, 11, 12): n = u('i'); w = {7: 1, 11: 4, 12: 8}[k]; v = b[p:p + n * w]; p += n * w; return v
        if k == 8: return s()
        if k == 9: e = u('b'); return [t(e) for _ in range(u('i'))]
        if k == 10:
            d = {}
            while (e := u('b')): n = s(); d[n] = t(e)
            return d
        raise ValueError(k)
    k = u('b'); s(); return t(k)
class World:
    def __init__(s, path):
        if path.endswith('.zip'): z = zipfile.ZipFile(path); top = z.namelist()[0].split('/')[0] + '/'; s.f = {n[len(top):]: (lambda n=n: z.read(n)) for n in z.namelist() if not n.endswith('/')}
        else: s.f = {os.path.relpath(os.path.join(d, x), path).replace('\\', '/'): (lambda q=os.path.join(d, x): open(q, 'rb').read()) for d, _, fs in os.walk(path) for x in fs}
        s.f.pop('session.lock', None)
    def dat(s, n): return nbt(gzip.decompress(s.f[n]())) if n in s.f else None
    def data(s, n): d = s.dat(n); return d and d['data']
    def chunks(s, n): # region file: position -> chunk
        b = s.f[n](); out = {}
        for i in range(1024 if len(b) >= 8192 else 0):
            o = struct.unpack_from('>I', b, i * 4)[0]
            if not o: continue
            at = (o >> 8) * 4096; size, kind = struct.unpack_from('>IB', b, at); raw = b[at + 5:at + 4 + size]; out[i] = nbt(zlib.decompress(raw) if kind == 2 else gzip.decompress(raw) if kind == 1 else raw)
        return out
def cells(box, n, low): # a paletted container as a list of names with their properties
    def name(e): # a block without properties is a plain string; in a list with others NBT wraps it into a compound under the empty name
        if isinstance(e, dict) and '' in e: e = e['']
        return e if isinstance(e, str) else e['id'] + (str(sorted(e['properties'].items())) if 'properties' in e else '')
    P = [name(e) for e in box['palette']]; d = box.get('data')
    if not d: return [P[0]] * n
    d = d if isinstance(d, (bytes, bytearray)) else bytes(d); bits = max(low, (len(P) - 1).bit_length()); per = 64 // bits; mask = (1 << bits) - 1; out = []
    for i in range(0, len(d), 8):
        v = int.from_bytes(d[i:i + 8], 'big')
        for _ in range(min(per, n - len(out))): out.append(P[v & mask]); v >>= bits
    return out
bad = 0
def ck(ok, name, *x):
    global bad; bad += not ok; print('PASS' if ok else 'FAIL', name, *(str(v)[:700] for v in x))
def main(before, after, played):
    a, b = World(before), World(after); over = 'dimensions/minecraft/overworld/data/'; own = a.data(over + 'paper/level_overrides.dat'); la, lb = a.dat('level.dat')['Data'], b.dat('level.dat')['Data']
    ck(own is not None, "BEFORE is in Paper's layout"); ck(over + 'paper/level_overrides.dat' not in b.f and over + 'minecraft/world_gen_settings.dat' not in b.f, "AFTER is not")
    ga, gb = a.data(over + 'minecraft/world_gen_settings.dat'), b.data('data/minecraft/world_gen_settings.dat'); ck(ga == gb, 'seed, structures and generators', ga['seed'], gb and gb['seed'])
    ra, rb = a.data(over + 'minecraft/game_rules.dat'), b.data('data/minecraft/game_rules.dat'); ck(ra == rb, 'game rules', len(ra), {k: (v, rb.get(k)) for k, v in ra.items() if rb.get(k) != v})
    for n in ('weather', 'scheduled_events', 'wandering_trader'):
        x, y = a.data(over + f'minecraft/{n}.dat'), b.data(f'data/minecraft/{n}.dat'); played and n != 'scheduled_events' or ck(x == y, n, x, y)
    ca, cb = a.data(over + 'minecraft/world_clocks.dat')['minecraft:overworld'], b.data('data/minecraft/world_clocks.dat')['minecraft:overworld']; ck(ca == cb or played and cb['total_ticks'] >= ca['total_ticks'], 'time of day', ca, cb)
    end = a.data('dimensions/minecraft/the_end/data/minecraft/world_clocks.dat')
    if end: e = b.data('data/minecraft/world_clocks.dat')['minecraft:the_end']; ck(e == end['minecraft:the_end'] or played, "the End's clock", end['minecraft:the_end'], e)
    ck(own['game_time'] == lb['Time'] or played and lb['Time'] >= own['game_time'], 'game time', own['game_time'], lb['Time'])
    dim = la.get('paperSpawnDimension', 'minecraft:overworld'); so = a.data('dimensions/' + dim.replace(':', '/') + '/data/paper/level_overrides.dat')['spawn']; ck({**so, 'dimension': dim} == lb['spawn'], 'spawn', lb['spawn'])
    ck(own['difficulty_settings'] == lb['difficulty_settings'], 'difficulty, lock, hardcore', lb['difficulty_settings']); ck(la['GameType'] == lb['GameType'], 'default game mode', lb['GameType']); ck(own['initialized'] == lb['initialized'], 'initialized')
    text = lambda n, d: a.f[n]().decode('utf-8-sig').strip() if n in a.f else d
    ck(text('mcunreal_name.txt', la['LevelName']) == lb['LevelName'], 'name', lb['LevelName']); c = text('mcunreal_allow_commands.txt', None); ck(int(c) == lb['allowCommands'] if c else la['allowCommands'] == lb['allowCommands'], 'allow commands', lb['allowCommands'])
    ck([p for p in la['DataPacks']['Enabled'] if p != 'paper'] == lb['DataPacks']['Enabled'], 'data packs', lb['DataPacks']['Enabled'])
    names = sorted(n for n in a.f if re.fullmatch(r'players/data/[0-9a-f-]{36}\.dat', n))
    for n in names:
        x, y = a.dat(n), b.dat(n); keys = ['Inventory', 'EnderItems', 'equipment', 'Pos', 'Rotation', 'Dimension', 'Health', 'foodLevel', 'XpLevel', 'XpTotal', 'playerGameType', 'respawn', 'recipeBook', 'active_effects', 'attributes']
        ck(y is not None and all(x.get(k) == y.get(k) for k in keys[:12 if played else 15] if not (played and k in ('Rotation', 'recipeBook'))) and (played or x == y), 'player ' + n[13:21], f"{len(x['Inventory'])} stacks, at {[round(v, 1) for v in x['Pos']]}")
    print(len(names), 'players')
    regions = sorted(n for n in a.f if n.endswith('.mca')); total = same = lost = 0; kinds = {}
    for n in regions:
        if n not in b.f: ck(False, 'region file ' + n); continue
        if not played: x = a.f[n]() == b.f[n](); same += x; total += 1; x or ck(False, 'region file ' + n); continue
        x, y = a.chunks(n), b.chunks(n)
        for i, c in x.items():
            total += 1; d = y.get(i)
            if d is None: lost += '/region/' in n; continue # an entity or poi list may be empty now
            if '/region/' not in n: same += 1; continue
            sec = lambda q: {s['Y']: (s['block_states'], s.get('biomes')) for s in q.get('sections', []) if 'block_states' in s}
            p, r = sec(c), sec(d); equal = True
            for k, v in p.items():
                w = r.get(k)
                if v == w: continue
                m, o = (cells(v[0], 4096, 4), cells(w[0], 4096, 4)) if w else ([], [None]) # a saved section numbers its blocks anew: only the blocks themselves count
                if m == o and (not v[1] or cells(v[1], 64, 1) == cells(w[1], 64, 1)): continue
                equal = False
                for f, g in zip(m, o):
                    if f != g: kinds[(f.split('[')[0], g.split('[')[0])] = kinds.get((f.split('[')[0], g.split('[')[0]), 0) + 1
            same += equal
    ck(not lost and (played or same == total) and (not played or same > total * .8), 'chunks' if played else 'region, entity and poi files', f'{same} of {total} the same, {lost} lost', 'blocks that changed: ' + ', '.join(f'{n} x {f[10:]} -> {g[10:]}' for (f, g), n in sorted(kinds.items(), key=lambda e: -e[1])[:12]))
    rest = [n for n in a.f if n not in b.f and not n.endswith('level_overrides.dat') and not any(n.startswith('dimensions/') and n.endswith(f'/data/minecraft/{s}.dat') for s in SHARED)]; ck(not rest, 'no other file is missing', rest)
    if not played: diff = [n for n in a.f if n in b.f and n != 'level.dat' and not (n.startswith('data/minecraft/') and n[15:-4] in SHARED) and a.f[n]() != b.f[n]()]; ck(not diff, 'every other file is the same', diff)
    print('bad', bad)
if __name__ == '__main__': main(sys.argv[1], sys.argv[2], '--played' in sys.argv); sys.exit(bad > 0)
