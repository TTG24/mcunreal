#!/usr/bin/env python3
"""Translates the pose code (constructors + setupAnim and helpers) of the 26.4 entity models from Java to C++:
   Source/mcunreal/Private/Entity/MCEntityPoses.generated.cpp, compiled on Entity/MCModelRuntime.h. Checked against Tools/dev_tests/entity_poses.txt."""
import os, re, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.environ.get('MC_C264', 'G:/minecraftunreal/java-src/c264') + '/net/minecraft/client/model'
OUT = os.path.join(ROOT, 'Source/mcunreal/Private/Entity/MCEntityPoses.generated.cpp')
enums, field_enum = {}, {}
for l in open(os.path.join(ROOT, 'Tools/dev_tests/entity_enums.txt'), encoding='utf-8'):
    w = l.split()
    if w[0] == 'ENUM': enums[w[1]] = w[2:]
    else: field_enum[w[1]] = w[2]
SKIP = {'Model', 'EntityModel'}
DROP = re.compile(r'\b(LayerDefinition|MeshDefinition|PartDefinition|CubeListBuilder|MeshTransformer|ArmorModelSet|PoseStack|RenderType|PartNames|ItemStack|HumanoidArm\s+get|Iterable|Matrix)\b')

PRE = [('List.of(', 'ListOf('), ('SwingDescription swing = state.currentSwing;', ''), ('state.currentSwing != null ? state.currentSwing.hand().asArm(state.mainArm) : null', 'state.swingHand >= 0 ? asArm(state.swingHand, state.mainArm) : -1'),
       ('swing != null', 'state.swingHand >= 0'), ('swing.hand().asArm(', 'asArm(state.swingHand, '), ('switch (swing.animation().type())', 'switch (state.swingType)'), ('case WHACK:', 'case SwingAnimationType::WHACK:'), ('case STAB:', 'case SwingAnimationType::STAB:'), ('case NONE:\n\t\t\t\tdefault:', 'default:'),
       ('state.lookAtPosition != null && state.lookDirection != null', 'state.hasLookTarget'), ('Vec3 delta = new Vec3(', 'Vec3 delta = Vec3('), ('viewVector = new Vec3(', 'viewVector = Vec3('), ('PartNames.tentacle(i)', '"tentacle" + i'), ('this.root()', 'this.root'),
       ('state.carriedBlock.isEmpty()', 'state.carriedBlockEmpty'), ('state.bodyItem.isEmpty()', 'state.bodyItemEmpty'), ('state.bodyArmorItem.isEmpty()', 'state.bodyArmorEmpty'), ('GhastModel.animateTentacles', 'GhastModel::animateTentacles'), ('new int[][]', ''),
       ('state.getMainHandItemStack() == ItemStack.EMPTY', 'state.mainHandEmpty'), ('SpearAnimations.', 'SpearAnimations::'), ('final HumanoidModel<T> model', 'final HumanoidModel model')]

def match(s, i, o='{', c='}'):
    d = 0
    while i < len(s):
        ch = s[i]
        if ch == '"':
            i += 1
            while s[i] != '"': i += 2 if s[i] == '\\' else 1
        elif ch == o: d += 1
        elif ch == c:
            d -= 1
            if d == 0: return i
        i += 1
    raise ValueError('unbalanced')

def members(body):
    """top-level members of a class body: list of (header, block or None)"""
    out, i, st = [], 0, 0
    while i < len(body):
        ch = body[i]
        if ch == '"': i = body.index('"', i + 1)
        elif ch == ';' : out.append((body[st:i].strip(), None)); st = i + 1
        elif ch == '(' : i = match(body, i, '(', ')')
        elif ch == '=' :  # field initialiser: to the ; outside braces
            j = i
            while body[j] != ';':
                if body[j] in '{(': j = match(body, j, body[j], {'{': '}', '(': ')'}[body[j]])
                j += 1
            out.append((body[st:j].strip(), None)); st = j + 1; i = j
        elif ch == '{':
            j = match(body, i); out.append((body[st:i].strip(), body[i + 1:j])); st = j + 1; i = j
        i += 1
    return out

classes = {}
for d, _, fs in os.walk(SRC):
    for f in fs:
        if not f.endswith('.java') or f == 'package-info.java' or os.sep + 'geom' in d: continue
        s = open(os.path.join(d, f), encoding='utf-8').read()
        s = re.sub(r'/\*.*?\*/', '', s, flags=re.S); s = re.sub(r'//[^\n]*', '', s)
        s = re.sub(r'@(Override|Nullable|Environment\([^)]*\)|SuppressWarnings\([^)]*\)|VisibleForTesting)', '', s)
        for a, b in PRE: s = s.replace(a, b)
        if f in ('ArmorStandArmorModel.java', 'ArmorStandModel.java'): s = re.sub(r'state\.(\w+Pose)\.', r'state.stand_\1.', s)
        m = re.search(r'\bclass (\w+)', s)
        if not m: continue
        b = s.index('{', m.end()); hdr = s[m.end():b]; e = re.search(r'\bextends ([\w.]+)(?=[^>]*$|<|\s)', re.sub(r'^\s*<.*?>(?=\s*(extends|implements|$))', '', hdr.strip(), flags=re.S))
        classes[m.group(1)] = dict(parent=e.group(1) if e else None, body=s[b + 1:match(s, b)], abstract='abstract class' in s)

def is_model(n):
    while n in classes and n not in SKIP: n = classes[n]['parent']
    return n in SKIP
want = [n for n in classes if n not in SKIP and (is_model(n) or n in ('AnimationUtils',))]
order = []
def visit(n):
    if n in order or n not in want: return
    p = classes[n]['parent']
    if p in want: visit(p)
    order.append(n)
visit('AnimationUtils')
for n in sorted(want): visit(n)

TYPES = {'boolean': 'bool', 'int': 'int32', 'float': 'float', 'double': 'double', 'void': 'void', 'long': 'int64', 'ModelPart': 'ModelPart*', 'KeyframeAnimation': 'KeyframeAnimation', 'AnimationState': 'AnimClock', 'String': 'std::string', 'PartPose': 'PartPose', 'HumanoidArm': 'int32', 'AnimationDefinition': 'const char*', 'InteractionHand': 'int32'}
def ctype(t, params=()):
    t = re.sub(r'\bfinal\b', '', t).strip()
    if t.endswith('[]'): return 'std::vector<%s>' % ctype(t[:-2])
    m = re.match(r'(?:List|ImmutableList|Collection)<(.+)>$', t)
    if m: return 'std::vector<%s>' % ctype(m.group(1))
    if t in TYPES: return TYPES[t]
    if t.startswith('BiConsumer<ModelPart'): return 'void (*)(ModelPart*, float)'
    if t.endswith('RenderState') or t in params or t == 'SkullModelBase.State' or (t == 'State' and CUR[0].startswith('Skull')): return 'const RenderState&'
    if t in enums or any(k.endswith('.' + t) for k in enums): return 'int32'
    return None

def parts_of(n):
    s = set()
    while n in classes:
        s |= {x for m in re.finditer(r'\bModelPart(?:\[\])?\s+(\w+)\b', classes[n]['body']) for x in [m.group(1)]}
        n = classes[n]['parent']
    return s | {'root'}

CUR = ['']
def expr(s, parts):
    s = re.sub(r'Arrays\.setAll\((?:this\.)?(\w+), i -> (.*?)\);\n', r'for (int i = 0; i < \1.length; i++) \1[i] = \2;\n', s)
    s = re.sub(r'(?:this\.)?\b(\w+)\.length\b', r'Len(\1)', s); s = re.sub(r'("\w*") \+ (\w+)', r'std::string(\1) + std::to_string(\2)', s)
    s = re.sub(r'\((\w+), (\w+)\) -> \1\.(\w+) = \1\.\3 \+ \2', r'[](ModelPart* \1, float \2) { \1->\3 += \2; }', s); s = re.sub(r'\baddRotationFunction\.accept\(', 'addRotationFunction(', s)
    s = re.sub(r'state\.getMainHandItemState\(\)\.isEmpty\(\)', 'state.mainHandEmpty', s); s = re.sub(r'state\.(left|right)HandItemState\.isEmpty\(\)', r'state.\1HandEmpty', s); s = re.sub(r'\b(Sample|RenderState::Sample) (\w+) =', r'RenderState::Sample \2 =', s)
    s = re.sub(r'\bfinal\s+', '', s)
    s = re.sub(r'\bsuper\.', 'Super::', s)
    s = re.sub(r'state\.getUseItemStackForArm\([^)]*\)', '0', s); s = re.sub(r'([\w.]+)\.asArm\(', r'asArm(\1, ', s); s = re.sub(r'(state\.(?:getArmPose\([^)]*\)|\w+))\.(isTwoHanded|affectsOffhandPose)\(\)', r'\2(\1)', s)
    s = re.sub(r'([\w.]+) % (\d[\d.]*F)', r'std::fmod(\1, \2)', s)
    s = re.sub(r'(\w+)\.(\w+)\.bake\((\w+)\)', r'KeyframeAnimation("\1.\2", \3)', s)
    s = re.sub(r'(?<![\w.])(\w+)\.bake\((\w+)\)', r'KeyframeAnimation(\1, \2)', s); s = re.sub(r'(?<![\w".])(\w+Animation)\.([A-Z][A-Z_0-9]+)\b', r'"\1.\2"', s)
    s = re.sub(r'\bthis\.', 'this->', s)
    for c in ('Mth', 'Math', 'Ease', 'AnimationUtils'): s = re.sub(r'\b%s\.' % c, c + '::', s)
    for p in sorted(parts, key=len, reverse=True): s = re.sub(r'\b%s((?:\[[^\]]*\])?)\.(?=\w)' % p, r'%s\1->' % p, s)
    for _ in range(3): s = re.sub(r'(getChild\((?:[^()]|\([^()]*\))*\))\.', r'\1->', s)
    s = re.sub(r'\bfor \(ModelPart (\w+) : ', r'for (ModelPart* \1 : ', s)
    s = re.sub(r'\bModelPart (\w+) =', r'ModelPart* \1 =', s)
    s = re.sub(r'\bfloat\[\] (\w+) = \{', r'std::vector<float> \1 = {', s)
    s = re.sub(r'\bnew float\[\]\s*\{', 'std::vector<float>{', s)
    s = re.sub(r'\bnew ModelPart\[(\w+)\]', r'std::vector<ModelPart*>(\1)', s)
    s = re.sub(r'\bnew ModelPart\[\]\s*\{', 'std::vector<ModelPart*>{', s)
    s = re.sub(r'\bboolean\b', 'bool', s); s = re.sub(r'\bint\b', 'int32', s); s = re.sub(r'\blong\b', 'int64', s); s = re.sub(r'\bnull\b', 'nullptr', s)
    s = re.sub(r'(\d)F\b', r'\1f', s); s = re.sub(r'\b(\d+)f\b', r'\1.0f', s) if False else re.sub(r'(?<![\w.])(?<!E-)(\d+)f\b', r'\1.0f', s)
    s = re.sub(r'(\d)L\b', r'\1LL', s)
    for en in enums: s = re.sub(r'(?<![\w.])(?:%s|%s) (\w+)(?= =|;)' % (re.escape(en), en.split('.')[-1]), r'int32 \1', s)
    # enum constants
    for en in sorted(enums, key=len, reverse=True):
        short = en.split('.')[-1]; cid = en.replace('.', '_')
        s = re.sub(r'\b%s\.(?=[A-Z][A-Z_0-9]*\b)' % re.escape(en), cid + '::', s)
        if short != en: s = re.sub(r'(?<![\w:.])%s\.(?=[A-Z][A-Z_0-9]*\b)' % re.escape(short), cid + '::', s)
    def sw(m):
        en = 'ParrotModel.Pose' if m.group(2) == 'pose' and CUR[0] == 'ParrotModel' else 'Pose' if m.group(2) == 'pose' else field_enum.get(m.group(2)); i = m.end(); j = match(s, i - 1); blk = s[i:j]
        if en: blk = re.sub(r'\bcase ([A-Z_0-9]+)\s*:', lambda k: 'case %s::%s:' % (en.replace('.', '_'), k.group(1)), blk)
        segs = re.split(r'(?m)^(\s*(?:case [\w:]+|default):)(?=\s*\n)', blk)  # every label gets its own scope; fall-through still works
        blk = segs[0] + ''.join(segs[k] + (' {' + segs[k + 1].rstrip() + '\n}' if segs[k + 1].strip() else segs[k + 1]) for k in range(1, len(segs), 2))
        return (m.start(), j, m.group(0) + blk + '\n')
    pos = 0
    while True:
        m = re.compile(r'switch \(((?:state\.)?(\w+))\) \{').search(s, pos)
        if not m: break
        a, b, r = sw(m); s = s[:a] + r + s[b:]; pos = a + len('switch (')
    return s

out = ['// GENERATED by Tools/port_entity_poses.py from the 26.4 client model classes. Do not edit; fix the translator or MCEntityPoses.manual.inl.',
       '#include "Entity/MCModelRuntime.h"', '#undef PI', '#undef min', '#undef max', '#pragma warning(disable : 4456 4457 4458 4459 4244 4305 4189 4505 4996 4702) // Java naming and literals', '', 'namespace mcm', '{', 'namespace', '{']
for e, cs in sorted(enums.items()): out.append('struct %s { enum : int32 { %s }; };' % (e.replace('.', '_'), ', '.join(cs)))
out.append('int32 isTwoHanded(int32 P) { return P == 3 || P == 5 || P == 6; } // HumanoidModel.ArmPose: bow, crossbow charge, crossbow hold\nint32 affectsOffhandPose(int32 P) { return P >= 3 && P <= 6; }')
manual = open(os.path.join(ROOT, 'Source/mcunreal/Private/Entity/MCEntityPoses.manual.inl'), encoding='utf-8').read() if os.path.exists(os.path.join(ROOT, 'Source/mcunreal/Private/Entity/MCEntityPoses.manual.inl')) else ''
mdefs = {(m.group(1), m.group(2)): m.group(3) for m in re.finditer(r'//@ (\w+)\.(\w+)\n(.*?)//@end', manual, re.S)}
report, made = [], []
for n in order:
    CUR[0] = n; c = classes[n]; parent = c['parent'] if c['parent'] in want else ('EntityModel' if n != 'AnimationUtils' else None)
    parts = parts_of(n); body, fields = [], []; tparams = {'T', 'S'}; got_ctor = False
    for h, blk in members(c['body']):
        if not h: continue
        h1 = re.sub(r'\b(public|private|protected|abstract|final|static|synchronized|default)\b', '', h).strip(); static = re.search(r'\bstatic\b', h)
        name = None
        if blk is not None and re.match(r'(class|enum|record|interface)\b', h1): continue
        if blk is None and '(' not in h.split('=')[0]:  # field
            m = re.match(r'([\w.<>\[\], ]+?)\s+(\w+)\s*(?:=\s*(.*))?$', h1, re.S)
            if not m: report.append((n, 'field?', h[:80])); continue
            t = ctype(m.group(1)); init = m.group(3)
            if (n, m.group(2)) in mdefs: body.append('\t' + mdefs[(n, m.group(2))].rstrip()); continue
            if t is None or (init and DROP.search(init)): continue
            fields.append('\t%s%s %s%s;' % ('static inline const ' if static else '', t, m.group(2), ' = ' + expr(init, parts) if init else '{}'))
            continue
        if blk is None: blk = '' if re.search(r'\bvoid\b', h) else ' return {}; '  # abstract
        m = re.match(r'(?:<.*?>\s*)?(?:([\w.<>\[\]]+)\s+)?(\w+)\s*\((.*)\)$', h1, re.S)
        if not m: report.append((n, 'member?', h[:80])); continue
        rt, name, ps = m.groups(); ctor = rt is None and name == n
        if (n, name) in mdefs:
            if mdefs[(n, name)] is not None: body.append(mdefs[(n, name)].rstrip()); mdefs[(n, name)] = None
            got_ctor |= ctor; continue
        if DROP.search(h) or DROP.search(blk): 
            if name == 'setupAnim' or ctor: report.append((n, name, 'uses dropped type'))
            if not ctor: continue
        plist = [p.strip() for p in re.split(r',(?![^<]*>)', ps) if p.strip()]; cps = []; bad = False
        for p in plist:
            pm = re.match(r'(?:final\s+)?(.+?)\s+(\w+)$', p, re.S)
            t = ctype(pm.group(1), tparams)
            if t is None:
                if ctor: continue  # render type function etc.
                bad = True; break
            cps.append('%s %s' % (t, pm.group(2)) if '(*)' not in t else t.replace('(*)', '(*%s)' % pm.group(2)))
        if bad: continue
        if not ctor and any(re.search(r'[*>\w] ?%s(\{\}| =)' % name, x) for x in fields) : continue  # accessor named like its field
        if ctor:
            late = re.search(r'\bsuper\(', blk)
            if late and blk[:late.start()].strip():  # statements before super(): inline them into the arguments
                pre = dict(re.findall(r'ModelPart (\w+) = (.*?);', blk[:late.start()])); a, z = late.end(), match(blk, late.end() - 1, '(', ')'); args = blk[a:z]
                for _ in range(4): args = re.sub(r'\b(\w+)\b(?=\s*(?:,|$|\.))', lambda k: pre.get(k.group(1), k.group(1)), args)
                blk = 'super(' + args + ');' + blk[z + 2:]
            sm = re.match(r'\s*(super|this)\((.*?)\);(?=\s|$)', blk, re.S); rest = blk[sm.end():] if sm else blk
            args = [x.strip() for x in re.split(r',(?![^(]*\))', sm.group(2))] if sm else ['root']
            if sm and sm.group(1) == 'this' and len([x for x in args if '::' not in x]) == len(cps): continue
            args = [expr(x, parts) for x in args if '::' not in x and not re.match(r'(renderType|Render\w+)', x)]
            if any(' ' + 'root' in x for x in cps) or cps: body.append('\t%s(%s) : %s(%s)\n\t{%s}' % (n, ', '.join(cps), parent if sm and sm.group(1) == 'super' or not sm else n, ', '.join(args), expr(rest, parts))); got_ctor = True
            continue
        rtc = ctype(rt, tparams)
        if rtc is None: continue
        if name == 'setupAnim' and re.search(r'\bstate\.\w+ = ', blk): cps = ['const RenderState& state_']; blk = '\n\t\tRenderState state = state_;' + blk
        body.append('\t%s%s %s(%s)\n\t{%s}' % ('static ' if static else 'virtual ', rtc, name, ', '.join(cps), expr(blk, parts)))
    if n == 'AnimationUtils': out.append('struct AnimationUtils\n{\n%s\n};\n' % '\n'.join(body)); continue
    if n == 'HumanoidModel': out.append('struct SpearAnimations\n{\n\tstatic void thirdPersonHandUse(ModelPart* arm, ModelPart* head, int32 holdingArm, int32 item, const RenderState& state);\n\tstatic void thirdPersonAttackHand(struct HumanoidModel* model, float animation, int32 arm);\n};\n')
    out.append('struct %s : %s\n{\n\tusing Super = %s;\n%s\n%s\n};\n' % (n, parent, parent, '\n'.join(fields), '\n'.join(body)))
    if n == 'PlayerModel': out[-1] = out[-1].rstrip()[:-2] + '\n\texplicit PlayerModel(ModelPart* root) : PlayerModel(root, false) {}\n};\n' # slim is chosen by the layer; it only shifts the held item
    if not c['abstract'] and got_ctor: made.append(n)
out.append(re.sub(r'//@ \w+\.\w+\n.*?//@end\n', '', manual, flags=re.S))
out += ['template <class T> std::unique_ptr<Model> Make(ModelPart* R) { return std::unique_ptr<Model>(new T(R)); }', '}', '',
        'std::unique_ptr<Model> MakeModel(const std::string& Class, const std::string& Layer)', '{', '\tusing Fn = std::unique_ptr<Model> (*)(ModelPart*);',
        '\tstatic const std::unordered_map<std::string, Fn> Map = {'] + ['\t\t{ "%s", &Make<%s> },' % (n, n) for n in made] + ['\t};',
        '\tauto C = Map.find(Class); auto L = Layers().find(Layer); if (C == Map.end() || L == Layers().end()) return nullptr;',
        '\tstd::unique_ptr<ModelPart> R(new ModelPart(L->second)); std::unique_ptr<Model> M = C->second(R.get()); M->Owned = std::move(R); return M;', '}', '}', '']
open(OUT, 'w', encoding='utf-8', newline='').write('\n'.join(out))
print(len(order), 'classes,', len(made), 'constructible'); [print('  !', *r) for r in report]
