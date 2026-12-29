#!/usr/bin/env python3
"""Entity type -> model class, layer, texture (adult and baby), shadow: read from the 26.4 renderer sources. Writes Entity/MCEntityLooks.generated.inl;
   rows the sources pick at runtime (variants) get their default here and their rules in MCEntityRender.cpp."""
import glob, os, re, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); S = os.environ.get('MC_C264', 'G:/minecraftunreal/java-src/c264') + '/net/minecraft/client/'
src = {os.path.basename(f)[:-5]: open(f, encoding='utf-8').read() for f in glob.glob(S + 'renderer/entity/*.java') + glob.glob(S + 'renderer/entity/player/*.java')}
layers = {}
for m in re.finditer(r'ModelLayerLocation (\w+) = register\("([^"]+)"(?:, "([^"]+)")?\)', open(S + 'model/geom/ModelLayers.java', encoding='utf-8').read()): layers[m.group(1)] = m.group(2) + '#' + (m.group(3) or 'main')
def texs(c):
    out = {}
    while c in src:
        for m in re.finditer(r'Identifier (\w+) = Identifier\.withDefaultNamespace\(\s*"textures/entity/([^"]+)\.png"', src[c]): out.setdefault(m.group(1), m.group(2))
        m = re.search(r'class \w+(?:<.*?>)?\s+extends (\w+)', src[c], re.S); c = m.group(1) if m else None
    return out
def tex_rule(c):
    while c in src:
        m = re.search(r'getTextureLocation\([^)]*\) \{\s*return (.*?);', src[c], re.S)
        if m: return m.group(1)
        k = re.search(r'class \w+(?:<.*?>)?\s+extends (\w+)', src[c], re.S); c = k.group(1) if k else None
manual = {  # type: (model, layer, tex, baby model, baby layer, baby tex, shadow)
 'pig': ('PigModel', 'PIG', 'pig/pig_temperate', 'BabyPigModel', 'PIG_BABY', 'pig/pig_temperate_baby', .7), 'cow': ('CowModel', 'COW', 'cow/cow_temperate', 'BabyCowModel', 'COW_BABY', 'cow/cow_temperate_baby', .7),
 'chicken': ('AdultChickenModel', 'CHICKEN', 'chicken/chicken_temperate', 'BabyChickenModel', 'CHICKEN_BABY', 'chicken/chicken_temperate_baby', .3), 'mooshroom': (0, 0, 'cow/mooshroom_red', 0, 0, 'cow/mooshroom_red_baby', .7),
 'cat': (0, 0, 'cat/cat_tabby', 0, 0, 'cat/cat_tabby_baby', .4), 'wolf': (0, 0, 'wolf/wolf', 0, 0, 'wolf/wolf_baby', .5), 'frog': (0, 0, 'frog/frog_temperate', '', '', '', .3), 'axolotl': (0, 0, 'axolotl/axolotl_lucy', 0, 0, 'axolotl/axolotl_lucy_baby', .5),
 'fox': (0, 0, 'fox/fox', 0, 0, 'fox/fox_baby', .4), 'horse': (0, 0, 'horse/horse_white', 0, 0, 'horse/horse_white_baby', .75), 'rabbit': (0, 0, 'rabbit/rabbit_brown', 0, 0, 'rabbit/rabbit_brown_baby', .3), 'parrot': (0, 0, 'parrot/parrot_red_blue', '', '', '', .3),
 'llama': ('LlamaModel', 'LLAMA', 'llama/llama_creamy', 'BabyLlamaModel', 'LLAMA_BABY', 'llama/llama_creamy_baby', .7), 'trader_llama': ('LlamaModel', 'TRADER_LLAMA', 'llama/llama_creamy', 'BabyLlamaModel', 'TRADER_LLAMA_BABY', 'llama/llama_creamy_baby', .7),
 'panda': (0, 0, 'panda/panda', 0, 0, 'panda/panda_baby', .9), 'bee': (0, 0, 'bee/bee', 0, 0, 'bee/bee_baby', .4), 'shulker': (0, 0, 'shulker/shulker', '', '', '', 0), 'tropical_fish': (0, 0, 'fish/tropical_a', '', '', '', .15), 'copper_golem': (0, 0, 'copper_golem/copper_golem', '', '', '', .5),
 'zombie': ('ZombieModel', 'ZOMBIE', 'zombie/zombie', 'BabyZombieModel', 'ZOMBIE_BABY', 'zombie/zombie_baby', .5), 'husk': ('ZombieModel', 'HUSK', 'zombie/husk', 'BabyZombieModel', 'HUSK_BABY', 'zombie/husk_baby', .5),
 'drowned': ('DrownedModel', 'DROWNED', 'zombie/drowned', 'BabyDrownedModel', 'DROWNED_BABY', 'zombie/drowned_baby', .5), 'frostbite': ('FrostbiteModel', 'FROSTBITE', 'zombie/frostbite', 'BabyFrostbiteModel', 'FROSTBITE_BABY', 'zombie/frostbite_baby', .5),
 'zombie_villager': ('ZombieVillagerModel', 'ZOMBIE_VILLAGER', 'zombie_villager/zombie_villager', 'BabyZombieVillagerModel', 'ZOMBIE_VILLAGER_BABY', 'zombie_villager/zombie_villager_baby', .5),
 'skeleton': ('SkeletonModel', 'SKELETON', 'skeleton/skeleton', '', '', '', .5), 'stray': ('SkeletonModel', 'STRAY', 'skeleton/stray', '', '', '', .5), 'wither_skeleton': ('SkeletonModel', 'WITHER_SKELETON', 'skeleton/wither_skeleton', '', '', '', .5), 'parched': ('SkeletonModel', 'PARCHED', 'skeleton/parched', '', '', '', .5),
 'spider': ('SpiderModel', 'SPIDER', 'spider/spider', '', '', '', .8), 'cave_spider': ('SpiderModel', 'CAVE_SPIDER', 'spider/cave_spider', '', '', '', .56), 'guardian': ('GuardianModel', 'GUARDIAN', 'guardian/guardian', '', '', '', .5), 'elder_guardian': ('GuardianModel', 'ELDER_GUARDIAN', 'guardian/guardian_elder', '', '', '', 1.2),
 'hoglin': ('HoglinModel', 'HOGLIN', 'hoglin/hoglin', 'BabyHoglinModel', 'HOGLIN_BABY', 'hoglin/hoglin_baby', .7), 'zoglin': ('HoglinModel', 'ZOGLIN', 'hoglin/zoglin', 'BabyHoglinModel', 'ZOGLIN_BABY', 'hoglin/zoglin_baby', .7),
 'piglin': ('AdultPiglinModel', 'PIGLIN', 'piglin/piglin', 'BabyPiglinModel', 'PIGLIN_BABY', 'piglin/piglin_baby', .5), 'piglin_brute': ('AdultPiglinModel', 'PIGLIN_BRUTE', 'piglin/piglin_brute', '', '', '', .5), 'zombified_piglin': ('AdultZombifiedPiglinModel', 'ZOMBIFIED_PIGLIN', 'piglin/zombified_piglin', 'BabyZombifiedPiglinModel', 'ZOMBIFIED_PIGLIN_BABY', 'piglin/zombified_piglin_baby', .5),
 'squid': ('SquidModel', 'SQUID', 'squid/squid', 'BabySquidModel', 'SQUID_BABY', 'squid/squid_baby', .7), 'glow_squid': ('SquidModel', 'GLOW_SQUID', 'squid/glow_squid', 'BabySquidModel', 'GLOW_SQUID_BABY', 'squid/glow_squid_baby', .7),
 'donkey': ('DonkeyModel', 'DONKEY', 'horse/donkey', 'BabyDonkeyModel', 'DONKEY_BABY', 'horse/donkey_baby', .75), 'mule': ('DonkeyModel', 'MULE', 'horse/mule', 'BabyDonkeyModel', 'MULE_BABY', 'horse/mule_baby', .75),
 'skeleton_horse': ('HorseModel', 'SKELETON_HORSE', 'horse/horse_skeleton', 'BabyHorseModel', 'SKELETON_HORSE_BABY', 'horse/horse_skeleton_baby', .75), 'zombie_horse': ('HorseModel', 'ZOMBIE_HORSE', 'horse/horse_zombie', 'BabyHorseModel', 'ZOMBIE_HORSE_BABY', 'horse/horse_zombie_baby', .75),
 'ghast': ('GhastModel', 'GHAST', 'ghast/ghast', '', '', '', 1.5), 'strider': (0, 0, 'strider/strider', 'BabyStriderModel', 'STRIDER_BABY', 'strider/strider_baby', .5), 'vex': ('VexModel', 'VEX', 'illager/vex', '', '', '', .3), 'wither': ('WitherBossModel', 'WITHER', 'wither/wither', '', '', '', 1.0),
 'zombie_nautilus': ('NautilusModel', 'ZOMBIE_NAUTILUS', 'nautilus/zombie_nautilus', '', '', '', .7),
 'sulfur_cube': ('SulfurCubeModel', 'SULFUR_CUBE', 'sulfur_cube/sulfur_cube_outer', 'SmallSulfurCubeModel', 'SULFUR_CUBE_SMALL', 'sulfur_cube/sulfur_cube_outer_small', .25),
 'player': ('PlayerModel', 'PLAYER', 'player/wide/steve', '', '', '', .5), 'mannequin': ('PlayerModel', 'PLAYER', 'player/wide/steve', '', '', '', .5), 'ender_dragon': ('EnderDragonModel', 'ENDER_DRAGON', 'enderdragon/dragon', '', '', '', .5), 'giant': (0, 0, 'zombie/zombie', '', '', '', 3.0),
}
rows, todo = [], []
for t, r in re.findall(r'register\(\s*registry,\s*EntityTypes\.(\w+),\s*(.*?)\);', src['EntityRenderers'], re.S):
    t = t.lower(); c = re.search(r'(\w+Renderer)', r).group(1); b = src.get(c, ''); m = re.findall(r'new (\w+Model)(?:<[^>]*>)?\(\s*\w+\.bakeLayer\(\s*ModelLayers\.(\w+)\s*\)', (re.search(r'super\((.*?)\);', b, re.S) or [None, ''])[1])
    man = manual.get(t); model = [man[0], man[1]] if man and man[0] else list(m[0]) if m else None
    if not model: todo.append(t + ':' + c); continue
    tx = texs(c); rule = tex_rule(c) or ''; adult = baby = ''
    k = re.match(r'state\.isBaby \? (\w+) : (\w+)$', rule)
    if k: baby, adult = tx.get(k.group(1), ''), tx.get(k.group(2), '')
    elif rule in tx: adult = tx[rule]
    bm = ['', '']
    if len(m) > 1: bm = list(m[1])
    if man:
        adult = man[2] or adult; baby = man[5] or baby
        if man[3] != 0: bm = [man[3], man[4]]
    sh = man[6] if man else float((re.search(r'super\(.*?([\d.]+)F?\s*\);', b, re.S) or [0, 0.5])[1])
    if not adult or model[1] not in layers or (bm[1] and bm[1] not in layers): todo.append(f'{t}:{c}:{model}:{bm}:{rule[:60]}'); continue
    rows.append(f'{{ "{t}", "{model[0]}", "{layers[model[1]]}", "{adult}", "{bm[0]}", "{layers.get(bm[1], "")}", "{baby}", {float(sh)}f }},')
for t in ('player', 'mannequin'):
    if not any(f'"{t}"' in r for r in rows): a = manual[t]; rows.append(f'{{ "{t}", "{a[0]}", "{layers[a[1]]}", "{a[2]}", "", "", "", {a[6]}f }},')
open(os.path.join(ROOT, 'Source/mcunreal/Private/Entity/MCEntityLooks.generated.inl'), 'w', encoding='utf-8', newline='').write('// type, model, layer, texture, baby model, baby layer, baby texture, shadow radius. GENERATED by Tools/build_entity_looks.py.\n' + '\n'.join(rows) + '\n')
import zipfile
z = zipfile.ZipFile(os.environ.get('MC_JAR', 'G:/minecraftunreal/mc264-data/client-26.4.jar')); names = set(z.namelist())
for r in rows:
    for x in re.findall(r'"([^"]*/[^"]*)"', r): 
        if f'assets/minecraft/textures/entity/{x}.png' not in names: print('no texture', x, 'in', r[:40])
if '--textures' in sys.argv:
    n = 0
    for f in names:
        if f.startswith('assets/minecraft/textures/entity/') and f.endswith('.png'):
            o = os.path.join(ROOT, 'Content/MCUnreal/Textures/mob', f[len('assets/minecraft/textures/entity/'):]); os.makedirs(os.path.dirname(o), exist_ok=True); open(o, 'wb').write(z.read(f)); n += 1
    print('textures', n)
print(len(rows), 'rows; without a living model:', ' '.join(todo))
