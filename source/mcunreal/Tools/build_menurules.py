"""Writes Public/Generated/MCMenuRules.generated.h: tables the inventory rules and the component hashes need.
Source: the decompiled 26.4 sources (first argument, default below), the block state dump and Data/mcitemdefaults.txt (both dumped from the game).
  - names of the fixed registries by network id: block, mob_effect, potion, attribute, block_entity_type, villager_type
  - the default "equippable" component of the items: slot, swappable, allowed entities; the default "repairable" component
  - the enchantment definitions of the vanilla data pack (client jar), as far as the anvil needs them
Run: python Tools/build_menurules.py [sources]"""
import json, os, re, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SRC = sys.argv[1] if len(sys.argv) > 1 else 'G:/minecraftunreal/java-src/m264'
SRC += '/net/minecraft/'
DUMP = os.path.join(PROJ, '..', 'mc264-data', 'blockstatedump.tsv')
DEFAULTS = os.path.join(PROJ, 'Content', 'MCUnreal', 'Data', 'mcitemdefaults.txt')
OUT = os.path.join(PROJ, 'Source', 'mcunreal', 'Public', 'Generated', 'MCMenuRules.generated.h')
JAR = os.path.join(PROJ, '..', 'mc264-data', 'client-26.4.jar')
EQUIPPABLE, REPAIRABLE = 32, 33  # DataComponents.java registration order


def read(p):
    return open(SRC + p, encoding='utf-8').read()


def registered(path, pattern, count=None):
    names = re.findall(pattern, read(path))
    assert names and len(names) == len(set(names)), path
    if count: assert len(names) == count, (path, len(names))
    return names


def constants(path):  # NAME = create("name") style key files
    return dict(re.findall(r'\b([A-Z0-9_]+)\s*=\s*\w+\(\s*"([^"]+)"', read(path)))


blocks = {}
for line in open(DUMP, encoding='utf-8'):
    c = line.rstrip('\n').split('\t')
    blocks.setdefault(int(c[1]), c[2].replace('minecraft:', ''))
assert sorted(blocks) == list(range(len(blocks)))
blocks = [blocks[i] for i in range(len(blocks))]

effects = registered('world/effect/MobEffects.java', r'=\s*register\(\s*"([a-z_0-9]+)"') if re.search(r'=\s*register\(\s*"', read('world/effect/MobEffects.java')) else None
if effects is None:
    ids = constants('world/effect/MobEffectIds.java')
    effects = [ids[k] for k in re.findall(r'=\s*register\(\s*MobEffectIds\.([A-Z0-9_]+)', read('world/effect/MobEffects.java'))]
pids = constants('world/item/alchemy/PotionIds.java')
potions = [pids[k] for k in re.findall(r'=\s*register\(\s*PotionIds\.([A-Z0-9_]+)', read('world/item/alchemy/Potions.java'))]
attributes = registered('world/entity/ai/attributes/Attributes.java', r'=\s*register\(\s*"([a-z_0-9.]+)"')
btext = read('world/level/block/entity/BlockEntityTypes.java')
bids = constants('world/level/block/entity/BlockEntityTypeIds.java')
btypes = [bids[k] for k in re.findall(r'=\s*\w+\(\s*BlockEntityTypeIds\.([A-Z0-9_]+)', btext)]
vtext = read('world/entity/npc/villager/VillagerType.java')
vids = constants('world/entity/npc/villager/VillagerType.java')
vtypes = [vids[k] for k in re.findall(r'\bregister\(registry,\s*([A-Z_]+)\)', vtext)]
for n, l in (('mob_effect', effects), ('potion', potions), ('attribute', attributes), ('block_entity_type', btypes), ('villager_type', vtypes)):
    assert l and len(l) == len(set(l)), n

# ---- equippable ----
SLOT = {'HELMET': 4, 'CHESTPLATE': 3, 'LEGGINGS': 2, 'BOOTS': 1, 'BODY': 6, 'HEAD': 4, 'CHEST': 3, 'OFFHAND': 5, 'SADDLE': 7}  # EquipmentSlot ids
has = [l.split('\t')[0] for l in open(DEFAULTS, encoding='utf-8') if str(EQUIPPABLE) in l.split('\t')[1].split(',')]
items = read('world/item/Items.java')
eq = {}
for st in re.split(r';\s*\n', items):
    m = re.search(r'\b(?:Item|ColorCollection<Item>)\s+([A-Z0-9_]+)\s*=', st)
    if not m: continue
    name = m.group(1).lower(); r = None
    a = re.search(r'\.humanoidArmor\([^,]+,\s*ArmorType\.([A-Z]+)\)', st)
    if a: r = (SLOT[a.group(1)], 1, '')
    elif '.wolfArmor(' in st: r = (6, 1, 'wolf')
    elif '.horseArmor(' in st: r = (6, 1, '#can_wear_horse_armor')
    elif '.nautilusArmor(' in st: r = (6, 1, '#can_wear_nautilus_armor')
    elif 'Equippable.llamaSwag' in st or 'llamaSwag' in st: r = (6, 1, 'llama,trader_llama')
    elif 'Equippable::saddle' in st or 'Equippable.saddle' in st: r = (7, 1, '#can_equip_saddle')
    elif 'Equippable.harness' in st: r = (6, 1, '#can_equip_harness')
    else:
        a = re.search(r'\.equippableUnswappable\(EquipmentSlot\.([A-Z]+)\)', st)
        if a: r = (SLOT[a.group(1)], 0, '')
        else:
            a = re.search(r'Equippable\.builder\(EquipmentSlot\.([A-Z]+)\)', st)
            if a: r = (SLOT[a.group(1)], 0 if 'setSwappable(false)' in st else 1, '')
            else:
                a = re.search(r'\.equippable\(EquipmentSlot\.([A-Z]+)\)', st)
                if a: r = (SLOT[a.group(1)], 1, '')
    if r: eq[name] = r
out = []
for n in has:
    k = n if n in eq else None
    if k is None:  # one statement for all 16 colours
        for f, key in (('_carpet', ('wool_carpet', 'carpet', 'dyed_carpet')), ('_harness', ('harness',))):
            if n.endswith(f): k = next((x for x in key if x in eq), None) or next((x for x in eq if x.endswith(f[1:])), None)
    assert k, ('no equippable rule found for', n, [x for x in eq if x not in has])
    out.append((n,) + eq[k])
unused = [x for x in eq if x not in has and not any(x in y for y in ('wool_carpet', 'carpet', 'dyed_carpet', 'harness'))]
assert not unused, unused

# ---- repairable (ToolMaterial.java, ArmorMaterials.java, Items.java) ----
itags = dict(re.findall(r'TagKey<Item> ([A-Z0-9_]+) = bind\("([^"]+)"\)', read('tags/ItemTags.java')))
tool = dict(re.findall(r'ToolMaterial ([A-Z]+) = new ToolMaterial\([^;]*ItemTags\.([A-Z_]+)\);', read('world/item/ToolMaterial.java')))
armor = dict(re.findall(r'ArmorMaterial ([A-Z_]+) = new ArmorMaterial\([^;]*?ItemTags\.([A-Z_]+),', read('world/item/equipment/ArmorMaterials.java')))
rep = {}
for st in re.split(r';\s*\n', items):
    m = re.search(r'\bItem\s+([A-Z0-9_]+)\s*=', st)
    if not m: continue
    a = re.search(r'\.repairable\((ItemTags\.)?([A-Z_]+)\)', st)
    if a: rep[m.group(1).lower()] = '#' + itags[a.group(2)] if a.group(1) else a.group(2).lower(); continue
    a = re.search(r'\bToolMaterial\.([A-Z]+)', st)
    if a: rep[m.group(1).lower()] = '#' + itags[tool[a.group(1)]]; continue
    a = re.search(r'\.(?:humanoidArmor|wolfArmor)\(ArmorMaterials\.([A-Z_]+)', st)  # not horseArmor / nautilusArmor (Item.java)
    if a: rep[m.group(1).lower()] = '#' + itags[armor[a.group(1)]]
hasrep = [l.split('\t')[0] for l in open(DEFAULTS, encoding='utf-8') if str(REPAIRABLE) in l.split('\t')[1].strip().split(',')]
assert set(hasrep) == set(rep), (set(hasrep) ^ set(rep))

# ---- enchantments ----
ench = []
with zipfile.ZipFile(JAR) as z:
    for n in sorted(z.namelist()):
        if n.startswith('data/minecraft/enchantment/') and n.endswith('.json'):
            j = json.loads(z.read(n)); s = j['supported_items']; x = j.get('exclusive_set', '')
            assert isinstance(s, str) and isinstance(x, str), n
            ench.append((n[27:-5], j['max_level'], j['anvil_cost'], s.replace('minecraft:', ''), x.replace('minecraft:', ''), 'minecraft:prevent_armor_change' in j.get('effects', {})))


def table(f, name, names):
    f.write('static const char* const %s[%d] = {\n' % (name, len(names)))
    for i in range(0, len(names), 8): f.write('\t' + ' '.join('"%s",' % n for n in names[i:i + 8]) + '\n')
    f.write('};\n\n')


with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('#pragma once\n// Generated by Tools/build_menurules.py from the 26.4 sources - DO NOT EDIT.\n#include <cstdint>\n\nnamespace MCMenuRulesGen {\n// Names (without "minecraft:") by network id of the registries the server does not send.\n')
    table(f, 'GBlocks', blocks); table(f, 'GMobEffects', effects); table(f, 'GPotions', potions); table(f, 'GAttributes', attributes); table(f, 'GBlockEntityTypes', btypes); table(f, 'GVillagerTypes', vtypes)
    f.write('// Default equippable component (Items.java, Item.Properties, Equippable.java). Slot = EquipmentSlot id: 1 feet, 2 legs, 3 chest, 4 head, 5 off hand, 6 body, 7 saddle.\n// Allowed: empty = every entity, "#tag" of entity_type, or names.\nstruct FEquip { const char* Item; uint8_t Slot; bool bSwappable; const char* Allowed; };\n')
    f.write('static const FEquip GEquip[%d] = {\n' % len(out))
    for n, s, w, al in out: f.write('\t{ "%s", %d, %s, "%s" },\n' % (n, s, 'true' if w else 'false', al))
    f.write('};\n\n// Default repairable component: "#tag" or one item.\nstruct FRepair { const char* Item; const char* By; };\nstatic const FRepair GRepair[%d] = {\n' % len(rep))
    for n in hasrep: f.write('\t{ "%s", "%s" },\n' % (n, rep[n]))
    f.write('};\n\n// data/minecraft/enchantment/*.json, for the entries the server only names (known packs). Supported / Exclusive: "#tag".\nstruct FEnchant { const char* Name; uint8_t MaxLevel, AnvilCost; const char* Supported; const char* Exclusive; bool bPreventArmorChange; };\nstatic const FEnchant GEnchants[%d] = {\n' % len(ench))
    for e in ench: f.write('\t{ "%s", %d, %d, "%s", "%s", %s },\n' % (e[:5] + ('true' if e[5] else 'false',)))
    f.write('};\n\n} // namespace MCMenuRulesGen\n')
print('blocks %d effects %d potions %d attributes %d block entities %d villagers %d equippable %d repairable %d enchantments %d' % (len(blocks), len(effects), len(potions), len(attributes), len(btypes), len(vtypes), len(out), len(rep), len(ench)))
