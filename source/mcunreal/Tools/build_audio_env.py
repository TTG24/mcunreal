"""Music, ambience and music volume per dimension type and biome from the client jar -> Content/MCUnreal/Data/mcaudioenv.json"""
import json, os, zipfile
P = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
z = zipfile.ZipFile('G:/minecraftunreal/mc264-data/client-26.4.jar'); out = {'dimension_types': {}, 'biomes': {}}
for n in z.namelist():
    for kind, d in (('dimension_types', 'data/minecraft/dimension_type/'), ('biomes', 'data/minecraft/worldgen/biome/')):
        if n.startswith(d) and n.endswith('.json'):
            a = json.loads(z.read(n)).get('attributes', {}); e = {}
            for k in ('audio/background_music', 'audio/ambient_sounds', 'audio/music_volume', 'gameplay/creaking_active', 'audio/firefly_bush_sounds'):
                v = a.get('minecraft:' + k)
                if v is None: continue
                assert not (isinstance(v, dict) and 'modifier' in v), (n, v)
                e[k.split('/')[1]] = v
            if isinstance(e.get('ambient_sounds', {}).get('additions'), dict): e['ambient_sounds']['additions'] = [e['ambient_sounds']['additions']]
            out[kind]['minecraft:' + n[len(d):-5]] = e
json.dump(out, open(P + '/Content/MCUnreal/Data/mcaudioenv.json', 'w'), indent=1, sort_keys=True)
print({k: len(v) for k, v in out.items()}, 'music', sum('background_music' in v for v in out['biomes'].values()), 'ambience', sum('ambient_sounds' in v for v in out['biomes'].values()))
