"""Packs the 26.4 environment data (dimension types, timelines, biomes) from the client jar into Content/MCUnreal/Data/mcenv.json.
The server does not send these: they belong to the minecraft:core pack the client claims to know. What a data pack of the server adds or changes
comes in the registry packets instead and goes through the same reader (FMCEnvironment::SyncRegistries)."""
import json, os, zipfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
z = zipfile.ZipFile(os.path.join(os.path.dirname(ROOT), 'mc264-data/client-26.4.jar'))
def load(folder):
    p = f'data/minecraft/{folder}/'
    return {'minecraft:' + n[len(p):-5]: json.loads(z.read(n)) for n in sorted(z.namelist()) if n.startswith(p) and n.endswith('.json')}
KEEP = ('minecraft:visual/', 'minecraft:gameplay/sky_light_level', 'minecraft:gameplay/fast_lava', 'minecraft:gameplay/water_evaporates', 'minecraft:gameplay/piglins_zombify', 'minecraft:gameplay/creaking_active', 'minecraft:audio/firefly_bush_sounds')
def attrs(d): return {k: v for k, v in d.items() if k.startswith(KEEP)}
tags = load('tags/timeline')
def tag(n): return [x for v in tags[n]['values'] for x in (tag(v[1:]) if v.startswith('#') else [v])]
def norm(e):  # attribute entry: plain value = override
    return e if isinstance(e, dict) and 'modifier' in e and 'argument' in e else {'modifier': 'override', 'argument': e}
dims = {k: {**{f: v[f] for f in ('min_y', 'height', 'has_skylight', 'has_ceiling', 'ambient_light', 'skybox', 'cardinal_light', 'default_clock', 'coordinate_scale') if f in v},
            'attributes': {a: norm(x) for a, x in attrs(v.get('attributes', {})).items()}, 'timelines': tag(v['timelines'][1:]) if v.get('timelines', '').startswith('#') else []}
        for k, v in load('dimension_type').items()}
tl = {k: {'clock': v.get('clock', 'minecraft:overworld'), 'period': v.get('period_ticks', 0), 'tracks': {a: {'ease': t.get('ease', 'linear'), 'modifier': t.get('modifier', 'override'),
          'keyframes': [[q['ticks'], q['value']] for q in t['keyframes']]} for a, t in attrs(v.get('tracks', {})).items()}} for k, v in load('timeline').items()}
bio = {k: {'temperature': v['temperature'], 'downfall': v['downfall'], 'precipitation': v.get('has_precipitation', False), 'frozen': v.get('temperature_modifier') == 'frozen',
           'effects': v.get('effects', {}), 'attributes': {a: norm(x) for a, x in attrs(v.get('attributes', {})).items()}} for k, v in load('worldgen/biome').items()}
out = os.path.join(ROOT, 'Content/MCUnreal/Data/mcenv.json'); os.makedirs(os.path.dirname(out), exist_ok=True)
json.dump({'dimension_types': dims, 'timelines': tl, 'biomes': bio}, open(out, 'w'), separators=(',', ':'))
print(len(dims), 'dimension types', len(tl), 'timelines', len(bio), 'biomes', os.path.getsize(out), 'bytes')
print(sorted({x['modifier'] for d in (*dims.values(), *bio.values()) for x in d['attributes'].values()} | {t['modifier'] for v in tl.values() for t in v['tracks'].values()}))
print({k: {a: (t['ease'], t['modifier'], len(t['keyframes'])) for a, t in v['tracks'].items()} for k, v in tl.items() if v['tracks']})
