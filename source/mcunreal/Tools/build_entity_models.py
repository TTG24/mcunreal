#!/usr/bin/env python3
"""P4E — entity MODEL GEOMETRY extractor (Track C, QWEN4 playbook §2.2).

Source of truth (decompiled Mojang-mapped MC 26.4 client):
  G:/minecraftunreal/java-src/c264/net/minecraft/client/model/**

26.4 model machinery this script replicates 1:1:
  geom/builders/LayerDefinitions.java   layer registry: model class -> MeshDefinition + tex W,H
  geom/builders/MeshDefinition.java     getRoot()
  geom/builders/PartDefinition.java     addOrReplaceChild(name, CubeListBuilder, PartPose)
  geom/builders/CubeListBuilder.java    .texOffs(x,y) / .mirror(b) / .addBox(...) chain
  geom/builders/CubeDeformation.java    NONE=0.0; single-float ctor grows all 3 axes; extend(f) adds
  geom/PartPose.java                    record(x,y,z,xRot,yRot,zRot,xScale,yScale,zScale), RADIANS
  geom/ModelPart.java                   Cube: maxX=minX+width; grow symmetric min-=g,max+=g;
                                        mirror swaps minX/maxX (ModelPart.java:260-277);
                                        vertex world = value/16 (ModelPart.java:391-401);
                                        pivot translate then rotate ZYX (ModelPart.java:164-173)
  geom/builders/CubeDefinition.java     texOffs float->int cast at bake (CubeDefinition.java:73-74)

Emits:
  Source/mcunreal/Public/Generated/MCEntityModels.generated.h
  namespace MCEntityModels — 11 models (player + 10 mobs), per-cube part rows with
  texOffs, box min/max (MC model units, 1 unit = 1/16 block), mirror, part pivot,
  initial rotation (deg, converted from PartPose radians), inflate (CubeDeformation grow),
  per-model texture size + model scale + baby head scale.
  Every constant carries a // <path>.java:<line> citation computed from the sources below.

Models (26.4 class names):
  player   player/PlayerModel.java + HumanoidModel.java base + player/PlayerCapeModel.java cape
  pig      animal/pig/PigModel.java        (QuadrupedModel.java base, legSize=6)
  cow      animal/cow/CowModel.java
  sheep    animal/sheep/SheepModel.java    (QuadrupedModel.java base, legSize=12)
  chicken  animal/chicken/AdultChickenModel.java
  zombie   HumanoidModel.java via geom/LayerDefinitions.java:520 (humanoidBodyLayer, 64x64)
  skeleton monster/skeleton/SkeletonModel.java (HumanoidModel base + thin limbs)
  creeper  monster/creeper/CreeperModel.java
  spider   monster/spider/SpiderModel.java
  villager npc/VillagerModel.java          (LayerDefinitions.java:195/218 scaling 0.9375)
  wolf     animal/wolf/AdultWolfModel.java

Baby-variant data (not separate models; G2 mob count stays 10):
  zombie baby head scale 0.75 monster/zombie/BabyZombieModel.java:13
  baby pig 32x32 animal/pig/BabyPigModel.java:51, baby cow 64x64 animal/cow/BabyCowModel.java:46,
  baby chicken 16x16 animal/chicken/BabyChickenModel.java:35 — noted in header comments.

Re-runnable: PYTHONIOENCODING=utf-8 python -I Tools/build_entity_models.py
Fails loud (sys.exit) if any expected java pattern stops matching.
No PNG work. No UE build. Writes only the generated header.
"""
import math
import os
import re
import sys

SRC = r"G:/minecraftunreal/java-src"
MDIR = SRC + "/c264/net/minecraft/client/model"
REPO = r"G:/minecraftunreal/mcunreal"
OUT_H = os.path.join(REPO, "Source/mcunreal/Public/Generated/MCEntityModels.generated.h")

FILES = {
    "LayerDefinitions": "geom/LayerDefinitions.java",
    "HumanoidModel": "HumanoidModel.java",
    "QuadrupedModel": "QuadrupedModel.java",
    "PlayerModel": "player/PlayerModel.java",
    "PlayerCapeModel": "player/PlayerCapeModel.java",
    "PigModel": "animal/pig/PigModel.java",
    "BabyPigModel": "animal/pig/BabyPigModel.java",
    "CowModel": "animal/cow/CowModel.java",
    "BabyCowModel": "animal/cow/BabyCowModel.java",
    "SheepModel": "animal/sheep/SheepModel.java",
    "SheepFurModel": "animal/sheep/SheepFurModel.java",
    "AdultChickenModel": "animal/chicken/AdultChickenModel.java",
    "BabyChickenModel": "animal/chicken/BabyChickenModel.java",
    "ZombieModel": "monster/zombie/ZombieModel.java",
    "BabyZombieModel": "monster/zombie/BabyZombieModel.java",
    "SkeletonModel": "monster/skeleton/SkeletonModel.java",
    "CreeperModel": "monster/creeper/CreeperModel.java",
    "SpiderModel": "monster/spider/SpiderModel.java",
    "VillagerModel": "npc/VillagerModel.java",
    "AdultWolfModel": "animal/wolf/AdultWolfModel.java",
    # ---- P4 MOBS roster expansion (26.4 client model classes) ----
    "AbstractEquineModel": "animal/equine/AbstractEquineModel.java",
    "HorseModel": "animal/equine/HorseModel.java",
    "DonkeyModel": "animal/equine/DonkeyModel.java",
    "AdultFelineModel": "animal/feline/AdultFelineModel.java",
    "AdultCatModel": "animal/feline/AdultCatModel.java",
    "AdultFoxModel": "animal/fox/AdultFoxModel.java",
    "AdultRabbitModel": "animal/rabbit/AdultRabbitModel.java",
    "PandaModel": "animal/panda/PandaModel.java",
    "PolarBearModel": "animal/polarbear/PolarBearModel.java",
    "AdultTurtleModel": "animal/turtle/AdultTurtleModel.java",
    "AdultBeeModel": "animal/bee/AdultBeeModel.java",
    "DolphinModel": "animal/dolphin/DolphinModel.java",
    "SquidModel": "animal/squid/SquidModel.java",
    "SlimeModel": "monster/slime/SlimeModel.java",
    "MagmaCubeModel": "monster/slime/MagmaCubeModel.java",
    "IronGolemModel": "animal/golem/IronGolemModel.java",
    "SnowGolemModel": "animal/golem/SnowGolemModel.java",
    "EndermanModel": "monster/enderman/EndermanModel.java",
    "BlazeModel": "monster/blaze/BlazeModel.java",
    "GhastModel": "monster/ghast/GhastModel.java",
    "WitchModel": "monster/witch/WitchModel.java",
    "ZombieVillagerModel": "monster/zombie/ZombieVillagerModel.java",
    "WardenModel": "monster/warden/WardenModel.java",
    "HuskRenderer": "../renderer/entity/HuskRenderer.java",
    "StrayRenderer": "../renderer/entity/StrayRenderer.java",
}

_cache = {}


def jtext(key):
    if key not in _cache:
        path = os.path.join(MDIR, FILES[key])
        if not os.path.isfile(path):
            sys.exit(f"FATAL: missing source file {path}")
        with open(path, encoding="utf-8") as f:
            _cache[key] = f.read()
    return _cache[key]


def line_of(key, pos):
    return jtext(key).count("\n", 0, pos) + 1


def region(key, start_pat, end_pat=None, end_inclusive=True):
    """(text, abs_start, abs_end) for the method region between two regexes."""
    text = jtext(key)
    m = re.search(start_pat, text)
    if not m:
        sys.exit(f"FATAL: region start {start_pat!r} not found in {FILES[key]}")
    a = m.start()
    b = len(text)
    if end_pat:
        m2 = re.search(end_pat, text[a:])
        if not m2:
            sys.exit(f"FATAL: region end {end_pat!r} not found in {FILES[key]}")
        b = a + m2.end() if end_inclusive else a + m2.start()
    return text, a, b


def grab(key, pattern, group=1, cast=float):
    text = jtext(key)
    m = re.search(pattern, text)
    if not m:
        sys.exit(f"FATAL: pattern {pattern!r} not found in {FILES[key]}")
    raw = m.group(group)
    val = float(raw.rstrip("Ff")) if cast is float else int(raw, 0)
    return val, line_of(key, m.start(1) if group else m.start())


def eval_num(s, env):
    s = s.strip()
    s = s.replace("(float)", "")
    s = re.sub(r"(\d)F\b", r"\1", s)
    s = s.replace("Math.PI", "pi")
    try:
        return float(eval(s, {"__builtins__": {}}, dict(env, pi=math.pi)))
    except Exception as e:
        sys.exit(f"FATAL: cannot evaluate expression {s!r}: {e}")


def split_args(s):
    args, depth, cur = [], 0, ""
    for ch in s:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            args.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        args.append(cur.strip())
    return args


def scan_paren(s, i):
    """s[i] == '(' -> index of matching ')'."""
    depth = 0
    while i < len(s):
        if s[i] == "(":
            depth += 1
        elif s[i] == ")":
            depth -= 1
            if depth == 0:
                return i
        i += 1
    sys.exit("FATAL: unbalanced parens")


def parse_addbox(args, base_g, env):
    idx = 0
    name = None
    if args[0].startswith('"'):
        name = args[0].strip('"')
        idx = 1
    dims = [eval_num(a, env) for a in args[idx:idx + 6]]
    idx += 6
    rest = args[idx:]
    # F1: NAMED addBox with exactly 2 trailing bare-int args = per-cube texOffs override
    # (e.g. AdultFelineModel.java:33 addBox("nose", ..., g, 0, 24); AdultBeeModel.java:54
    #  addBox("front_legs", ..., 26, 1)). CubeListBuilder.java addBox(String,float x6,int u,int v).
    texoverride = None
    if name is not None and len(rest) >= 2 and re.match(r"^-?\d+$", rest[-1]) and re.match(r"^-?\d+$", rest[-2]):
        texoverride = (int(rest[-2]), int(rest[-1]))
        rest = rest[:-2]
    inflate = base_g
    cube_mirror = None
    texscale = []
    for a in rest:
        if a in ("true", "false"):
            cube_mirror = (a == "true")
        elif "CubeDeformation" in a or ".extend(" in a or a in ("g", "scale"):
            m = re.search(r"CubeDeformation\(\s*([^)]+)\)", a)
            if m:
                inflate = eval_num(m.group(1), env)
            elif "NONE" in a:
                inflate = base_g
            elif ".extend(" in a:
                m2 = re.search(r"extend\(\s*([^)]+)\)", a)
                inflate = base_g + eval_num(m2.group(1), env)
            else:
                inflate = base_g
        elif re.match(r"^[A-Za-z_]\w*$", a) and a in env:
            # F2: bare identifier = local CubeDeformation variable (AdultFelineModel.java:28 tail_g,
            # AdultFoxModel.java:36 fudge, AdultBeeModel.java:43 wingDeformation, SnowGolemModel.java:33 deformation)
            inflate = env[a]
        else:
            texscale.append(eval_num(a, env))
    return name, dims, inflate, cube_mirror, texscale, texoverride


def fold_chain(chain, base_pos, base_g, env):
    """Fold a CubeListBuilder chain into cube dicts. Returns (cubes, startline)."""
    cubes = []
    tex = (0.0, 0.0)
    texpos = None
    mirror = False
    first = True
    for m in re.finditer(r"\.(texOffs|mirror|addBox)\s*\(", chain):
        kind = m.group(1)
        close = scan_paren(chain, m.end() - 1)
        args = split_args(chain[m.end():close])
        pos = base_pos + m.start()
        if kind == "texOffs":
            tex = (eval_num(args[0], env), eval_num(args[1], env))
            texpos = pos
        elif kind == "mirror":
            if args:
                a = args[0]
                if a == "true":
                    mirror = True
                elif a == "false":
                    mirror = False
                else:
                    mirror = bool(env.get(a, False))
            else:
                mirror = True
        else:  # addBox
            name, dims, inflate, cube_mirror, texscale, texoverride = parse_addbox(args, base_g, env)
            x0, y0, z0, w, h, d = dims
            mn = [x0 - inflate, y0 - inflate, z0 - inflate]
            mx = [x0 + w + inflate, y0 + h + inflate, z0 + d + inflate]
            mflag = mirror if cube_mirror is None else cube_mirror
            if mflag:
                mn[0], mx[0] = mx[0], mn[0]
            if texoverride is not None:
                # F1: per-cube texOffs given inline on the addBox call; cite the addBox line.
                # Named addBox with texOffs also UPDATES builder state (CubeListBuilder semantics).
                texu, texv = texoverride
                tex = (float(texu), float(texv))
                texpos = pos
                texline = line_of_from_pos(pos)
            else:
                texu, texv = int(tex[0]), int(tex[1])  # CubeDefinition.java:73-74 int cast
                # F5: chains with no leading .texOffs (AdultFelineModel.java:29-37 head) cite the box line
                texline = line_of_from_pos(texpos) if texpos is not None else line_of_from_pos(pos)
            cubes.append({
                "name": name,
                "texu": texu, "texv": texv,
                "texline": texline,
                "boxline": line_of_from_pos(pos),
                "min": mn, "max": mx,
                "mirror": 1 if mflag else 0,
                "inflate": inflate,
                "texscale": (texscale[0] if len(texscale) > 0 else 1.0,
                             texscale[1] if len(texscale) > 1 else 1.0),
            })
    return cubes


# fold_chain needs the file key for line numbers; set per extraction via global
_cur_key = None


def line_of_from_pos(pos):
    return line_of(_cur_key, pos)


def parse_pose(pose_text, env):
    pose_text = pose_text.strip()
    if pose_text == "PartPose.ZERO":
        return (0.0, 0.0, 0.0, 0.0, 0.0, 0.0)
    m = re.match(r"PartPose\.(\w+)\((.*)\)\s*$", pose_text, re.S)
    if not m:
        sys.exit(f"FATAL: cannot parse pose {pose_text!r}")
    fn = m.group(1)
    vals = [eval_num(a, env) for a in split_args(m.group(2))]
    if fn == "offset":
        return tuple(vals + [0.0, 0.0, 0.0])
    if fn == "rotation":
        return tuple([0.0, 0.0, 0.0] + vals)
    if fn == "offsetAndRotation":
        return tuple(vals)
    sys.exit(f"FATAL: unknown PartPose factory {fn}")


def extract_parts(key, a, b, env, base_g=0.0, keep_last=False):
    """Scan region [a,b) of file `key` for addOrReplaceChild part definitions."""
    global _cur_key
    _cur_key = key
    text = jtext(key)
    reg = text[a:b]
    # F2: local CubeDeformation variables (AdultFelineModel.java:28, AdultFoxModel.java:36,
    # AdultBeeModel.java:43, SnowGolemModel.java:33) resolve to their constructor value in env.
    env = dict(env)
    for m in re.finditer(r"CubeDeformation\s+(\w+)\s*=\s*new CubeDeformation\(([^)]*)\)", reg):
        env[m.group(1)] = eval_num(m.group(2), env)
    builders = {}
    for m in re.finditer(r"CubeListBuilder\s+(\w+)\s*=\s*(CubeListBuilder\.create\(\).*?);", reg, re.S):
        builders[m.group(1)] = (a + m.start(2), a + m.end(2))
    pv = {}
    # F4: RHS may be a chain (DonkeyModel.java:53 root.getChild("head_parts").getChild("head")) —
    # the parent is the LAST string in the chain, not the first.
    for m in re.finditer(r"PartDefinition\s+(\w+)\s*=\s*([^;]+);", reg):
        names = re.findall(r"(?:addOrReplaceChild|getChild)\(\s*\"([^\"]+)\"", m.group(2))
        if names:
            pv[m.group(1)] = names[-1]
    parts = {}
    order = []
    for m in re.finditer(r"(\w+)\.addOrReplaceChild\(\s*\"([^\"]+)\"\s*,\s*", reg, re.S):
        pos = a + m.start()
        recv, name = m.group(1), m.group(2)
        if recv == "root":
            parent = ""
        elif recv in pv:
            parent = pv[recv]
        else:
            sys.exit(f"FATAL: unknown addOrReplaceChild receiver {recv!r} in {FILES[key]}:{line_of(key, pos)}")
        e = a + m.end()
        while text[e] in " \t\n\r":
            e += 1
        if text.startswith("CubeListBuilder.create()", e) or text.startswith("new CubeListBuilder()", e):
            # F3: inline builder literal (ZombieVillagerModel.java:28 new CubeListBuilder().texOffs(...))
            depth = 0
            i = e
            while True:
                ch = text[i]
                if ch == "(":
                    depth += 1
                elif ch == ")":
                    if depth == 0:
                        break
                    depth -= 1
                elif ch == "," and depth == 0:
                    break
                i += 1
            chain, chain_pos = text[e:i], e
        else:
            m2 = re.match(r"(\w+)", text[e:])
            if not m2 or m2.group(1) not in builders:
                sys.exit(f"FATAL: no builder for part {name!r} in {FILES[key]}:{line_of(key, pos)}")
            cs, ce = builders[m2.group(1)]
            chain, chain_pos = text[cs:ce], cs
            i = e + m2.end()
        if text[i] == ",":
            i += 1
        while text[i] in " \t\n\r":
            i += 1
        pm = re.match(r"PartPose\.", text[i:])
        if not pm:
            sys.exit(f"FATAL: no PartPose for part {name!r} in {FILES[key]}:{line_of(key, pos)}")
        j = i + pm.end()
        if text.startswith("ZERO", j):
            pose_text, pose_end = "PartPose.ZERO", j + 4
        else:
            close = scan_paren(text, j)
            pose_text, pose_end = text[i:close + 1], close + 1
        pose = parse_pose(pose_text, env)
        cubes = fold_chain(chain, chain_pos, base_g, env)
        entry = {
            "name": name, "parent": parent, "cubes": cubes, "pose": pose,
            "startline": line_of(key, pos),
            "poseline": line_of(key, i),
            "file": FILES[key],
        }
        if name in parts and keep_last:
            order.remove(name)
        elif name in parts:
            pass  # first definition wins unless keep_last
        else:
            order.append(name)
        parts[name] = entry
    return parts, order


def tex_size(key, pattern):
    text = jtext(key)
    m = re.search(pattern, text)
    if not m:
        sys.exit(f"FATAL: tex size pattern {pattern!r} not found in {FILES[key]}")
    return int(m.group(1)), int(m.group(2)), line_of(key, m.start())


def tex_cite(key, pattern):
    w, h_, ln = tex_size(key, pattern)
    return f"{FILES[key]}:{ln}"


def fmt(v):
    v = round(float(v), 6)
    if v == int(v):
        return f"{int(v)}.0F"
    return f"{v:.6f}".rstrip("0").rstrip(".") + "F"


def fmt_deg(rad):
    deg = round(rad * 180.0 / math.pi, 6)
    return fmt(deg)


class Model:
    def __init__(self, name, texw, texh, texcite, scale=1.0, scalecite="", baby=1.0, babycite=""):
        self.name = name
        self.texw, self.texh, self.texcite = texw, texh, texcite
        self.scale, self.scalecite = scale, scalecite
        self.baby, self.babycite = baby, babycite
        self.parts = {}   # name -> entry
        self.order = []

    def add(self, parts, order, replace_names=()):
        for n in order:
            e = parts[n]
            if n in self.parts and n not in replace_names:
                sys.exit(f"FATAL: duplicate part {n} in model {self.name}")
            if n not in self.parts:
                self.order.append(n)
            self.parts[n] = e

    def override(self, parts, order):
        for n in order:
            if n not in self.parts:
                sys.exit(f"FATAL: override part {n} missing in model {self.name}")
            self.parts[n] = parts[n]


def mkcube(texu, texv, mn, mx, mirror=0, inflate=0.0, texscale=(1.0, 1.0), name=None, boxline=0, texline=0):
    """Hand-built cube dict identical in shape to fold_chain output (for loop-generated java geometry)."""
    return {"name": name, "texu": int(texu), "texv": int(texv),
            "texline": texline or boxline, "boxline": boxline,
            "min": [float(v) for v in mn], "max": [float(v) for v in mx],
            "mirror": mirror, "inflate": float(inflate), "texscale": (float(texscale[0]), float(texscale[1]))}


def mkpart(name, parent, cubes, pose, startline, poseline, file):
    return {"name": name, "parent": parent, "cubes": cubes, "pose": tuple(pose),
            "startline": startline, "poseline": poseline, "file": file}


def ghast_tentacle_lens():
    """Replicate GhastModel.java:32 RandomSource.createThreadLocalInstance(1660L) + :38 random.nextInt(7)+8.
    LCG: SingleThreadedRandomSource (m264 world/level/levelgen/SingleThreadedRandomSource.java):
      setSeed :29-31  seed = (seed ^ 25214903917) & 281474976710655
      next(bits) :37-41 seed = (seed * 25214903917 + 11) & M; return newSeed >> (48 - bits)
    nextInt(7): BitRandomSource.java:17-33 — 7 not power of 2 -> rejection: sample=next(31),
      modulo=sample%7, retry while sample-modulo+(bound-1)<0."""
    M = 281474976710655
    state = [1660 ^ 25214903917 & M]

    def next31():
        state[0] = (state[0] * 25214903917 + 11) & M
        return state[0] >> 17

    lens = []
    for _ in range(9):
        sample = next31()
        while sample - (sample % 7) + 6 < 0:
            sample = next31()
        lens.append(sample % 7 + 8)
    assert lens == [8, 13, 9, 11, 11, 10, 12, 9, 12], f"ghast tentacle lens {lens}"
    return lens


def part_row_lines(model_name, entry, cube_idx=None):
    """Emit one or more C++ rows for a part entry."""
    cubes = entry["cubes"]
    px, py, pz, xr, yr, zr = entry["pose"]
    f = entry["file"]
    rows = []
    if not cubes:
        rows.append(('\t{ "%s", "%s", 0, 0, 1.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0.0F, 0, '
                     '%s, %s, %s, %s, %s, %s, 0.0F }, // %s:%d empty container part, pose@%d'
                     % (entry["name"], entry["parent"], fmt(px), fmt(py), fmt(pz),
                        fmt_deg(xr), fmt_deg(yr), fmt_deg(zr), f, entry["startline"], entry["poseline"])))
        return rows
    n = len(cubes)
    for i, c in enumerate(cubes):
        if n == 1:
            pid = entry["name"]
        elif c["name"]:
            pid = entry["name"] + "." + c["name"]
        else:
            pid = entry["name"] + "#" + str(i)
        mn, mx = c["min"], c["max"]
        rows.append(('\t{ "%s", "%s", %d, %d, %s, %s, %s, %s, %s, %s, %s, %s, %d, %s, %s, %s, %s, %s, %s, %s }, '
                     '// %s:%d %s box@%d tex@%d pose@%d'
                     % (pid, entry["parent"], c["texu"], c["texv"],
                        fmt(c["texscale"][0]), fmt(c["texscale"][1]),
                        fmt(mn[0]), fmt(mn[1]), fmt(mn[2]), fmt(mx[0]), fmt(mx[1]), fmt(mx[2]),
                        c["mirror"], fmt(px), fmt(py), fmt(pz),
                        fmt_deg(xr), fmt_deg(yr), fmt_deg(zr), fmt(c["inflate"]),
                        f, entry["startline"], pid, c["boxline"], c["texline"], entry["poseline"])))
    return rows


def sym(model_name, suffix):
    return "G" + "".join(w[0].upper() + w[1:] for w in model_name.split("_")) + suffix


def emit_model(h, model):
    arr = sym(model.name, "Parts")
    h.append(f"// --- {model.name} ({model.texw}x{model.texh} texture, {model.name} logical parts) ---")
    h.append(f"static constexpr FMCEntityPart {arr}[] = {{")
    rows = []
    for n in model.order:
        rows.extend(part_row_lines(model.name, model.parts[n]))
    h.extend(rows)
    h.append("};")
    scalenote = f" // model scale {model.scalecite}" if model.scalecite and model.scale != 1.0 else ""
    babynote = f" // baby head scale {model.babycite}" if model.babycite and model.baby != 1.0 else ""
    h.append(f"static constexpr FMCEntityModel {sym(model.name, 'Model')} = "
             f"{{ \"{model.name}\", {model.texw}, {model.texh}, {fmt(model.scale)}, {fmt(model.baby)}, "
             f"{len(rows)}, {arr} }}; // PartCount = cube-row count (logical parts + multi-cube parts); tex {model.texcite}{scalenote}{babynote}")
    h.append("")
    return arr


def main():
    # ------------------------------------------------------------------ shared bases
    HUM_START = r"public static MeshDefinition createMesh"
    hum_text, hum_a, hum_b = region("HumanoidModel", HUM_START,
                                    r"public static LayerDefinition createBodyLayerWithCustom", end_inclusive=False)
    hum_env = {"yOffset": 0.0}  # HumanoidModel.createMesh(g, 0.0F) callers: PlayerModel.java:44, SkeletonModel.java:23, LayerDefinitions.java:175
    hum_parts, hum_order = extract_parts("HumanoidModel", hum_a, hum_b, hum_env)
    assert hum_order == ["head", "hat", "body", "right_arm", "left_arm", "right_leg", "left_leg"], hum_order

    quad_text, quad_a, quad_b = region("QuadrupedModel", r"public static MeshDefinition createBodyMesh",
                                       r"public void setupAnim", end_inclusive=False)

    # ------------------------------------------------------------------ player
    pm_text, pm_a, pm_b = region("PlayerModel", r"public static MeshDefinition createMesh",
                                 r"public static ArmorModelSet", end_inclusive=False)
    pm_parts, pm_order = extract_parts("PlayerModel", pm_a, pm_b, {"yOffset": 0.0}, keep_last=True)
    cape_text, cape_a, cape_b = region("PlayerCapeModel", r"public static LayerDefinition createCapeLayer",
                                       r"return LayerDefinition")
    cape_parts, cape_order = extract_parts("PlayerCapeModel", cape_a, cape_b, {})
    assert cape_order == ["cape"], cape_order

    PAT_PLAYER_TEX = r"ModelLayers\.PLAYER, LayerDefinition\.create\(PlayerModel\.createMesh\(CubeDeformation\.NONE, false\), (\d+), (\d+)\)"
    player = Model("player", *tex_size("LayerDefinitions", PAT_PLAYER_TEX)[:2],
                   texcite=tex_cite("LayerDefinitions", PAT_PLAYER_TEX))
    player.add(hum_parts, hum_order)
    player.override(pm_parts, ["left_arm", "left_leg"])
    for n in ["jacket", "left_sleeve", "right_sleeve", "left_pants", "right_pants"]:
        if n not in player.parts:
            player.order.append(n)
            player.parts[n] = pm_parts[n]
    player.order.extend(["jacket", "left_sleeve", "right_sleeve", "left_pants", "right_pants"])
    # reorder to canonical skin-layout order
    player.order = ["head", "hat", "body", "jacket", "right_arm", "right_sleeve",
                    "left_arm", "left_sleeve", "right_leg", "right_pants",
                    "left_leg", "left_pants", "cape"]
    player.parts["cape"] = cape_parts["cape"]
    assert set(player.parts) == set(player.order), (set(player.parts) ^ set(player.order))

    # ------------------------------------------------------------------ pig
    pig_call = re.search(r"QuadrupedModel\.createBodyMesh\((\d+),\s*(true|false),\s*(true|false),\s*g\)", jtext("PigModel"))
    if not pig_call:
        sys.exit("FATAL: PigModel createBodyMesh call not found")
    pig_legsize = int(pig_call.group(1))
    quad_parts, quad_order = extract_parts("QuadrupedModel", quad_a, quad_b,
                                           {"legSize": pig_legsize,
                                            "mirrorLeftLeg": pig_call.group(2) == "true",
                                            "mirrorRightLeg": pig_call.group(3) == "true"})
    pig_text, pig_a, pig_b = region("PigModel", r"protected static MeshDefinition createBasePigModel", r"return mesh;")
    pig_parts, pig_order = extract_parts("PigModel", pig_a, pig_b, {"legSize": pig_legsize})
    PAT_PIG_TEX = r"LayerDefinition\.create\(createBasePigModel\(g\), (\d+), (\d+)\)"
    pig = Model("pig", *tex_size("PigModel", PAT_PIG_TEX)[:2], texcite=tex_cite("PigModel", PAT_PIG_TEX))
    pig.add(quad_parts, quad_order)
    pig.override(pig_parts, pig_order)
    pig.order = ["head", "body", "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg"]

    # ------------------------------------------------------------------ cow
    cow_text, cow_a, cow_b = region("CowModel", r"public static MeshDefinition createBaseCowModel", r"return mesh;")
    cow_parts, cow_order = extract_parts("CowModel", cow_a, cow_b, {})
    PAT_COW_TEX = r"LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    cow = Model("cow", *tex_size("CowModel", PAT_COW_TEX)[:2], texcite=tex_cite("CowModel", PAT_COW_TEX))
    cow.add(cow_parts, cow_order)
    cow.order = ["head", "body", "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg"]

    # ------------------------------------------------------------------ sheep
    sheep_call = re.search(r"QuadrupedModel\.createBodyMesh\((\d+),\s*(true|false),\s*(true|false),\s*CubeDeformation\.NONE\)", jtext("SheepModel"))
    if not sheep_call:
        sys.exit("FATAL: SheepModel createBodyMesh call not found")
    sheep_legsize = int(sheep_call.group(1))
    quad_parts2, quad_order2 = extract_parts("QuadrupedModel", quad_a, quad_b,
                                             {"legSize": sheep_legsize,
                                              "mirrorLeftLeg": sheep_call.group(2) == "true",
                                              "mirrorRightLeg": sheep_call.group(3) == "true"})
    sheep_text, sheep_a, sheep_b = region("SheepModel", r"public static LayerDefinition createBodyLayer",
                                          r"public void setupAnim", end_inclusive=False)
    sheep_parts, sheep_order = extract_parts("SheepModel", sheep_a, sheep_b, {"legSize": sheep_legsize})
    PAT_SHEEP_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    sheep = Model("sheep", *tex_size("SheepModel", PAT_SHEEP_TEX)[:2], texcite=tex_cite("SheepModel", PAT_SHEEP_TEX))
    sheep.add(quad_parts2, quad_order2)
    sheep.override(sheep_parts, sheep_order)
    sheep.order = ["head", "body", "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg"]
    # wool layer inflate constants (SheepFurModel.createFurLayer) for the renderer
    fur_head, fur_head_line = grab("SheepFurModel", r"addBox\(-3\.0F, -4\.0F, -4\.0F, 6\.0F, 6\.0F, 6\.0F, new CubeDeformation\(([\d.]+)F\)\)")
    fur_body, fur_body_line = grab("SheepFurModel", r"addBox\(-4\.0F, -10\.0F, -7\.0F, 8\.0F, 16\.0F, 6\.0F, new CubeDeformation\(([\d.]+)F\)\)")
    fur_leg, fur_leg_line = grab("SheepFurModel", r"addBox\(-2\.0F, 0\.0F, -2\.0F, 4\.0F, 6\.0F, 4\.0F, new CubeDeformation\(([\d.]+)F\)\)")

    # ------------------------------------------------------------------ chicken
    chick_text, chick_a, chick_b = region("AdultChickenModel", r"protected static MeshDefinition createBaseChickenModel", r"return mesh;")
    chick_parts, chick_order = extract_parts("AdultChickenModel", chick_a, chick_b, {})
    PAT_CHICKEN_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    chicken = Model("chicken", *tex_size("AdultChickenModel", PAT_CHICKEN_TEX)[:2], texcite=tex_cite("AdultChickenModel", PAT_CHICKEN_TEX))
    chicken.add(chick_parts, chick_order)
    chicken.order = ["head", "beak", "red_thing", "body", "right_leg", "left_leg", "right_wing", "left_wing"]

    # ------------------------------------------------------------------ zombie (humanoidBodyLayer)
    PAT_ZOMBIE_TEX = r"humanoidBodyLayer = LayerDefinition\.create\(HumanoidModel\.createMesh\(CubeDeformation\.NONE, 0\.0F\), (\d+), (\d+)\)"
    zombie = Model("zombie", *tex_size("LayerDefinitions", PAT_ZOMBIE_TEX)[:2],
                   texcite=tex_cite("LayerDefinitions", PAT_ZOMBIE_TEX))
    zombie.add(hum_parts, hum_order)
    zombie.order = ["head", "hat", "body", "right_arm", "left_arm", "right_leg", "left_leg"]
    zombie.baby, zb_line = grab("BabyZombieModel", r"CUSTOM_HEAD_LAYER_SCALE = ([\d.]+)F")
    zombie.babycite = f"monster/zombie/BabyZombieModel.java:{zb_line}"

    # ------------------------------------------------------------------ skeleton (humanoid base + thin limbs)
    PAT_SKEL_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    skeleton = Model("skeleton", *tex_size("SkeletonModel", PAT_SKEL_TEX)[:2], texcite=tex_cite("SkeletonModel", PAT_SKEL_TEX))
    skeleton.add(hum_parts, hum_order)
    skel_text, skel_a, skel_b = region("SkeletonModel", r"protected static void createDefaultSkeletonMesh",
                                       r"public static LayerDefinition createSingleModelDualBodyLayer", end_inclusive=False)
    skel_parts, skel_order = extract_parts("SkeletonModel", skel_a, skel_b, {})
    skeleton.override(skel_parts, skel_order)
    skeleton.order = ["head", "hat", "body", "right_arm", "left_arm", "right_leg", "left_leg"]

    # ------------------------------------------------------------------ creeper
    creep_text, creep_a, creep_b = region("CreeperModel", r"public static LayerDefinition createBodyLayer",
                                          r"return LayerDefinition\.create\(mesh, \d+, \d+\);")
    creep_parts, creep_order = extract_parts("CreeperModel", creep_a, creep_b, {})
    PAT_CREEP_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    creeper = Model("creeper", *tex_size("CreeperModel", PAT_CREEP_TEX)[:2], texcite=tex_cite("CreeperModel", PAT_CREEP_TEX))
    creeper.add(creep_parts, creep_order)
    creeper.order = ["head", "body", "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg"]

    # ------------------------------------------------------------------ spider
    spider_text, spider_a, spider_b = region("SpiderModel", r"public static LayerDefinition createSpiderBodyLayer",
                                             r"return LayerDefinition\.create\(mesh, \d+, \d+\);")
    spider_parts, spider_order = extract_parts("SpiderModel", spider_a, spider_b, {})
    PAT_SPIDER_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    spider = Model("spider", *tex_size("SpiderModel", PAT_SPIDER_TEX)[:2], texcite=tex_cite("SpiderModel", PAT_SPIDER_TEX))
    spider.add(spider_parts, spider_order)
    spider.order = ["head", "body0", "body1",
                    "right_hind_leg", "left_hind_leg",
                    "right_middle_hind_leg", "left_middle_hind_leg",
                    "right_middle_front_leg", "left_middle_front_leg",
                    "right_front_leg", "left_front_leg"]

    # ------------------------------------------------------------------ villager
    vill_text, vill_a, vill_b = region("VillagerModel", r"public static MeshDefinition createBodyModel",
                                       r"public static MeshDefinition createNoHatModel", end_inclusive=False)
    vill_parts, vill_order = extract_parts("VillagerModel", vill_a, vill_b, {})
    m = re.search(r"MeshTransformer villagerLikeScale = MeshTransformer\.scaling\(([\d.]+)F\)", jtext("LayerDefinitions"))
    if not m:
        sys.exit("FATAL: villagerLikeScale not found")
    vill_scale = float(m.group(1))
    PAT_VILL_TEX = r"villagerBodyLayer = LayerDefinition\.create\(VillagerModel\.createBodyModel\(\), (\d+), (\d+)\)"
    villager = Model("villager", *tex_size("LayerDefinitions", PAT_VILL_TEX)[:2],
                    texcite=tex_cite("LayerDefinitions", PAT_VILL_TEX),
                    scale=vill_scale, scalecite=f"geom/LayerDefinitions.java:{line_of('LayerDefinitions', m.start())}")
    villager.add(vill_parts, vill_order)
    villager.order = ["head", "hat", "hat_rim", "nose", "body", "jacket", "arms", "right_leg", "left_leg"]

    # ------------------------------------------------------------------ wolf
    wolf_text, wolf_a, wolf_b = region("AdultWolfModel", r"public static MeshDefinition createBodyLayer", r"return mesh;")
    wolf_parts, wolf_order = extract_parts("AdultWolfModel", wolf_a, wolf_b, {})
    PAT_WOLF_TEX = r"wolfBodyLayer = LayerDefinition\.create\(AdultWolfModel\.createBodyLayer\(CubeDeformation\.NONE\), (\d+), (\d+)\)"
    wolf = Model("wolf", *tex_size("LayerDefinitions", PAT_WOLF_TEX)[:2],
                 texcite=tex_cite("LayerDefinitions", PAT_WOLF_TEX))
    wolf.add(wolf_parts, wolf_order)
    wolf.order = ["head", "real_head", "body", "upper_body",
                  "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg",
                  "tail", "real_tail"]

    # ================================================================== P4 MOBS roster expansion
    def clone_model(src, name, scale=None, scalecite=None, texcite=None):
        m = Model(name, src.texw, src.texh, texcite or src.texcite,
                  scale=src.scale if scale is None else scale,
                  scalecite=src.scalecite if scalecite is None else scalecite)
        m.parts = dict(src.parts)
        m.order = list(src.order)
        m.baby, m.babycite = src.baby, src.babycite
        return m

    def ln(key, pat):
        m = re.search(pat, jtext(key))
        if not m:
            sys.exit(f"FATAL: cite pattern {pat!r} not found in {FILES[key]}")
        return line_of(key, m.start())

    # ------------------------------------------------------------------ horse (+ donkey/mule base)
    eq_text, eq_a, eq_b = region("AbstractEquineModel", r"public static MeshDefinition createBodyMesh",
                                 r"public void setupAnim", end_inclusive=False)
    eq_parts, eq_order = extract_parts("AbstractEquineModel", eq_a, eq_b, {})
    assert eq_order == ["body", "head_parts", "head", "mane", "upper_mouth",
                        "left_hind_leg", "right_hind_leg", "left_front_leg", "right_front_leg",
                        "tail", "left_ear", "right_ear"], eq_order
    PAT_HORSE_TEX = r"horseBodyLayer = LayerDefinition\.create\(AbstractEquineModel\.createBodyMesh\(CubeDeformation\.NONE\), (\d+), (\d+)\)"
    horse_scale, horse_scale_line = grab("LayerDefinitions", r"MeshTransformer livingHorseScale = MeshTransformer\.scaling\(([\d.]+)F\)")
    horse = Model("horse", *tex_size("LayerDefinitions", PAT_HORSE_TEX)[:2],
                  texcite=tex_cite("LayerDefinitions", PAT_HORSE_TEX),
                  scale=horse_scale, scalecite=f"geom/LayerDefinitions.java:{horse_scale_line} livingHorseScale, HORSE :{ln('LayerDefinitions', r'ModelLayers\.HORSE,')}")
    horse.add(eq_parts, eq_order)
    horse.order = eq_order

    don_text, don_a, don_b = region("DonkeyModel", r"private static void modifyMesh",
                                    r"public void setupAnim", end_inclusive=False)
    don_parts, don_order = extract_parts("DonkeyModel", don_a, don_b, {})
    assert don_order == ["left_chest", "right_chest", "left_ear", "right_ear"], don_order
    PAT_DONKEY_TEX = r"return LayerDefinition\.create\(AbstractEquineModel\.createBodyMesh\(CubeDeformation\.NONE\), (\d+), (\d+)\)"
    donkey_scale, donkey_scale_line = grab("DonkeyModel", r"DONKEY_SCALE = ([\d.]+)F")
    mule_scale, mule_scale_line = grab("DonkeyModel", r"MULE_SCALE = ([\d.]+)F")
    donkey_cite = (f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.DONKEY,')} DONKEY / "
                   f":{ln('LayerDefinitions', r'ModelLayers\.MULE,')} MULE; scale animal/equine/DonkeyModel.java:{donkey_scale_line}/{mule_scale_line}")
    donkey = clone_model(horse, "donkey", scale=donkey_scale, scalecite=donkey_cite,
                         texcite=tex_cite("DonkeyModel", PAT_DONKEY_TEX))
    donkey.add(don_parts, ["left_chest", "right_chest"])
    donkey.override(don_parts, ["left_ear", "right_ear"])
    donkey.order = ["body", "left_chest", "right_chest", "head_parts", "head", "mane", "upper_mouth",
                    "left_hind_leg", "right_hind_leg", "left_front_leg", "right_front_leg",
                    "tail", "left_ear", "right_ear"]
    mule = clone_model(donkey, "mule", scale=mule_scale, scalecite=donkey_cite,
                       texcite=donkey.texcite)

    # ------------------------------------------------------------------ cat (feline base, 0.8 scale)
    fel_text, fel_a, fel_b = region("AdultFelineModel", r"public static MeshDefinition createBodyMesh",
                                    r"public void setupAnim", end_inclusive=False)
    fel_parts, fel_order = extract_parts("AdultFelineModel", fel_a, fel_b, {})
    assert fel_order == ["head", "body", "tail1", "tail2",
                         "left_hind_leg", "right_hind_leg", "left_front_leg", "right_front_leg"], fel_order
    PAT_FELINE_TEX = r"felineBodyLayer = LayerDefinition\.create\(AdultFelineModel\.createBodyMesh\(CubeDeformation\.NONE\), (\d+), (\d+)\)"
    cat_scale, cat_scale_line = grab("AdultCatModel", r"CAT_TRANSFORMER = MeshTransformer\.scaling\(([\d.]+)F\)")
    cat = Model("cat", *tex_size("LayerDefinitions", PAT_FELINE_TEX)[:2],
                texcite=tex_cite("LayerDefinitions", PAT_FELINE_TEX),
                scale=cat_scale,
                scalecite=f"animal/feline/AdultCatModel.java:{cat_scale_line} CAT_TRANSFORMER; geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.CAT,')}")
    cat.add(fel_parts, fel_order)
    cat.order = fel_order

    # ------------------------------------------------------------------ villager profession variants (5)
    # Geometry identical to villager (LayerDefinitions.java:218 villagerBodyLayer, 0.9375 scale :195);
    # texture = npc/villager/villager.png base + npc/villager/profession/<jar>.png robe-layer composite
    # (jar entity/<mob>/<prof>.png; priest->cleric, smith->toolsmith — 26.4 jar names).
    vill_layer_line = ln("LayerDefinitions", r"villagerBodyLayer = LayerDefinition\.create")
    prof_map = [("farmer", "farmer"), ("librarian", "librarian"), ("priest", "cleric"),
                ("smith", "toolsmith"), ("butcher", "butcher")]
    villager_profs = []
    for prof, jar in prof_map:
        vm = clone_model(villager, "villager_" + prof)
        vm.texcite = (f"geom/LayerDefinitions.java:{vill_layer_line} villagerBodyLayer 64x64 + "
                      f"profession overlay entity/npc/villager/profession/{jar}.png composited on entity/npc/villager/villager.png")
        villager_profs.append(vm)

    # ------------------------------------------------------------------ fox
    fox_text, fox_a, fox_b = region("AdultFoxModel", r"public static LayerDefinition createBodyLayer",
                                    r"return LayerDefinition", end_inclusive=False)
    fox_parts, fox_order = extract_parts("AdultFoxModel", fox_a, fox_b, {})
    assert fox_order == ["head", "right_ear", "left_ear", "nose", "body",
                         "right_hind_leg", "left_hind_leg", "right_front_leg", "left_front_leg", "tail"], fox_order
    PAT_FOX_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    fox = Model("fox", *tex_size("AdultFoxModel", PAT_FOX_TEX)[:2], texcite=tex_cite("AdultFoxModel", PAT_FOX_TEX))
    fox.add(fox_parts, fox_order)
    fox.order = fox_order

    # ------------------------------------------------------------------ rabbit
    rab_text, rab_a, rab_b = region("AdultRabbitModel", r"public static LayerDefinition createBodyLayer",
                                    r"return LayerDefinition", end_inclusive=False)
    rab_parts, rab_order = extract_parts("AdultRabbitModel", rab_a, rab_b, {})
    assert rab_order == ["body", "tail", "head", "left_ear", "right_ear", "frontlegs",
                         "right_front_leg", "left_front_leg", "backlegs",
                         "right_hind_leg", "right_haunch", "left_hind_leg", "left_haunch"], rab_order
    PAT_RAB_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    rabbit = Model("rabbit", *tex_size("AdultRabbitModel", PAT_RAB_TEX)[:2], texcite=tex_cite("AdultRabbitModel", PAT_RAB_TEX))
    rabbit.add(rab_parts, rab_order)
    rabbit.order = rab_order

    # ------------------------------------------------------------------ panda
    pan_text, pan_a, pan_b = region("PandaModel", r"public static LayerDefinition createBodyLayer",
                                    r"return LayerDefinition", end_inclusive=False)
    pan_parts, pan_order = extract_parts("PandaModel", pan_a, pan_b, {})
    assert pan_order == ["head", "body", "right_hind_leg", "left_hind_leg",
                         "right_front_leg", "left_front_leg"], pan_order
    PAT_PAN_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    panda = Model("panda", *tex_size("PandaModel", PAT_PAN_TEX)[:2], texcite=tex_cite("PandaModel", PAT_PAN_TEX))
    panda.add(pan_parts, pan_order)
    panda.order = pan_order

    # ------------------------------------------------------------------ polar bear (1.2 scale)
    pb_text, pb_a, pb_b = region("PolarBearModel", r"public static LayerDefinition createBodyLayer",
                                 r"public void setupAnim", end_inclusive=False)
    pb_parts, pb_order = extract_parts("PolarBearModel", pb_a, pb_b, {})
    assert pb_order == ["head", "body", "right_hind_leg", "left_hind_leg",
                        "right_front_leg", "left_front_leg"], pb_order
    PAT_PB_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    pb_scale, pb_scale_line = grab("PolarBearModel", r"MeshTransformer\.scaling\(([\d.]+)F\)\);")
    polar_bear = Model("polar_bear", *tex_size("PolarBearModel", PAT_PB_TEX)[:2],
                       texcite=tex_cite("PolarBearModel", PAT_PB_TEX),
                       scale=pb_scale, scalecite=f"animal/polarbear/PolarBearModel.java:{pb_scale_line}")
    polar_bear.add(pb_parts, pb_order)
    polar_bear.order = pb_order

    # ------------------------------------------------------------------ turtle
    tur_text, tur_a, tur_b = region("AdultTurtleModel", r"public static LayerDefinition createBodyLayer",
                                    r"return LayerDefinition", end_inclusive=False)
    tur_parts, tur_order = extract_parts("AdultTurtleModel", tur_a, tur_b, {})
    assert tur_order == ["head", "body", "egg_belly", "right_hind_leg", "left_hind_leg",
                         "right_front_leg", "left_front_leg"], tur_order
    PAT_TUR_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    turtle = Model("turtle", *tex_size("AdultTurtleModel", PAT_TUR_TEX)[:2], texcite=tex_cite("AdultTurtleModel", PAT_TUR_TEX))
    turtle.add(tur_parts, tur_order)
    turtle.order = tur_order

    # ------------------------------------------------------------------ bee
    bee_text, bee_a, bee_b = region("AdultBeeModel", r"public static LayerDefinition createBodyLayer",
                                    r"return LayerDefinition", end_inclusive=False)
    bee_parts, bee_order = extract_parts("AdultBeeModel", bee_a, bee_b, {})
    assert bee_order == ["bone", "body", "stinger", "left_antenna", "right_antenna",
                         "right_wing", "left_wing", "front_legs", "middle_legs", "back_legs"], bee_order
    PAT_BEE_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    bee = Model("bee", *tex_size("AdultBeeModel", PAT_BEE_TEX)[:2], texcite=tex_cite("AdultBeeModel", PAT_BEE_TEX))
    bee.add(bee_parts, bee_order)
    bee.order = bee_order

    # ------------------------------------------------------------------ dolphin
    dol_text, dol_a, dol_b = region("DolphinModel", r"public static LayerDefinition createBodyLayer",
                                    r"public void setupAnim", end_inclusive=False)
    dol_parts, dol_order = extract_parts("DolphinModel", dol_a, dol_b, {})
    assert dol_order == ["body", "back_fin", "left_fin", "right_fin", "tail", "tail_fin", "head", "nose"], dol_order
    PAT_DOL_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    dolphin = Model("dolphin", *tex_size("DolphinModel", PAT_DOL_TEX)[:2], texcite=tex_cite("DolphinModel", PAT_DOL_TEX))
    dolphin.add(dol_parts, dol_order)
    dolphin.order = dol_order

    # ------------------------------------------------------------------ squid (+ glow_squid clone)
    sq_text, sq_a, sq_b = region("SquidModel", r"public static LayerDefinition createBodyLayer",
                                 r"return LayerDefinition", end_inclusive=False)
    sq_parts, sq_order = extract_parts("SquidModel", sq_a, sq_b, {})
    assert sq_order == ["body"], sq_order  # tentacle0-7 loop-generated (createTentacleName(i), :22-24)
    PAT_SQ_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    sq_loop = ln("SquidModel", r"for \(int i = 0; i < 8; i\+\+\)")
    sq_rod = ln("SquidModel", r"CubeListBuilder tentacle =")
    squid = Model("squid", *tex_size("SquidModel", PAT_SQ_TEX)[:2], texcite=tex_cite("SquidModel", PAT_SQ_TEX))
    squid.add(sq_parts, sq_order)
    squid.order = ["body"]
    for i in range(8):
        ang = i * math.pi * 2.0 / 8.0
        x = math.cos(ang) * 5.0
        z = math.sin(ang) * 5.0
        yrot = i * math.pi * -2.0 / 8.0 + math.pi / 2.0  # SquidModel.java:41 angle = i*PI*-2/8 + PI/2
        squid.parts[f"tentacle{i}"] = mkpart(
            f"tentacle{i}", "",
            [mkcube(48, 0, (-1.0, 0.0, -1.0), (1.0, 18.0, 1.0), boxline=sq_rod, texline=sq_rod)],  # :33
            (x, 15.0, z, 0.0, yrot, 0.0), sq_loop, sq_loop, "animal/squid/SquidModel.java")
        squid.order.append(f"tentacle{i}")
    glow_squid = clone_model(squid, "glow_squid",
                             texcite=f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.GLOW_SQUID,')} GLOW_SQUID = squidBodyLayer (:{ln('LayerDefinitions', r'squidBodyLayer = ')})")

    # ------------------------------------------------------------------ slime (outer+inner merged, size via cvar)
    sl_o_text, sl_oa, sl_ob = region("SlimeModel", r"public static LayerDefinition createOuterBodyLayer",
                                     r"public static LayerDefinition createInnerBodyLayer", end_inclusive=False)
    sl_o_parts, sl_o_order = extract_parts("SlimeModel", sl_oa, sl_ob, {})
    assert sl_o_order == ["cube"], sl_o_order
    sl_i_text, sl_ia, sl_ib = region("SlimeModel", r"public static LayerDefinition createInnerBodyLayer",
                                     r"\}", end_inclusive=False)
    sl_i_parts, sl_i_order = extract_parts("SlimeModel", sl_ia, sl_ib, {})
    assert sl_i_order == ["cube", "right_eye", "left_eye", "mouth"], sl_i_order
    slime = Model("slime", 64, 32,
                  texcite=f"monster/slime/SlimeModel.java:{ln('SlimeModel', r'createOuterBodyLayer')} outer + "
                          f":{ln('SlimeModel', r'createInnerBodyLayer')} inner (both 64x32); "
                          f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.SLIME,')}-:{ln('LayerDefinitions', r'ModelLayers\.SLIME_OUTER,')}")
    eo = dict(sl_o_parts["cube"]); eo["name"] = "outer_cube"
    eo["cubes"] = [dict(c, name="outer_cube") for c in eo["cubes"]]
    slime.parts["outer_cube"] = eo
    slime.order.append("outer_cube")
    for n in sl_i_order:
        e = dict(sl_i_parts[n])
        if n == "cube":
            e["name"] = "inner_cube"
            e["cubes"] = [dict(c, name="inner_cube") for c in e["cubes"]]
        slime.parts[e["name"]] = e
        slime.order.append(e["name"])

    # ------------------------------------------------------------------ magma cube (loop-generated cube0-7)
    mg_loop = ln("MagmaCubeModel", r"for \(int i = 0; i < 8; i\+\+\)")
    mg_add = ln("MagmaCubeModel", r"addBox\(-4\.0F, 16 \+ i")
    mg_inside = ln("MagmaCubeModel", r'"inside_cube"')
    magma_cube = Model("magma_cube", *tex_size("MagmaCubeModel", r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)")[:2],
                       texcite=tex_cite("MagmaCubeModel", r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"))
    for i in range(8):
        u, v = 0, 0
        if 0 < i < 4:
            v = 9 * i          # MagmaCubeModel.java:33-35
        elif i > 3:
            u, v = 32, 9 * i - 36  # :36-38
        magma_cube.parts[f"cube{i}"] = mkpart(
            f"cube{i}", "",
            [mkcube(u, v, (-4.0, 16.0 + i, -4.0), (4.0, 17.0 + i, 4.0), boxline=mg_add, texline=mg_add)],
            (0.0, 0.0, 0.0, 0.0, 0.0, 0.0), mg_loop, mg_loop, "monster/slime/MagmaCubeModel.java")
        magma_cube.order.append(f"cube{i}")
    magma_cube.parts["inside_cube"] = mkpart(
        "inside_cube", "",
        [mkcube(24, 40, (-2.0, 18.0, -2.0), (2.0, 22.0, 2.0), boxline=mg_inside, texline=mg_inside)],
        (0.0, 0.0, 0.0, 0.0, 0.0, 0.0), mg_inside, mg_inside, "monster/slime/MagmaCubeModel.java")
    magma_cube.order.append("inside_cube")

    # ------------------------------------------------------------------ iron golem
    ig_text, ig_a, ig_b = region("IronGolemModel", r"public static LayerDefinition createBodyLayer",
                                 r"return LayerDefinition", end_inclusive=False)
    ig_parts, ig_order = extract_parts("IronGolemModel", ig_a, ig_b, {})
    assert ig_order == ["head", "body", "right_arm", "left_arm", "right_leg", "left_leg"], ig_order
    PAT_IG_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    iron_golem = Model("iron_golem", *tex_size("IronGolemModel", PAT_IG_TEX)[:2], texcite=tex_cite("IronGolemModel", PAT_IG_TEX))
    iron_golem.add(ig_parts, ig_order)
    iron_golem.order = ig_order

    # ------------------------------------------------------------------ snow golem (local deformation var :33)
    sg_text, sg_a, sg_b = region("SnowGolemModel", r"public static LayerDefinition createBodyLayer",
                                 r"return LayerDefinition", end_inclusive=False)
    sg_parts, sg_order = extract_parts("SnowGolemModel", sg_a, sg_b, {})
    assert sg_order == ["head", "left_arm", "right_arm", "upper_body", "lower_body"], sg_order
    PAT_SG_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    snow_golem = Model("snow_golem", *tex_size("SnowGolemModel", PAT_SG_TEX)[:2], texcite=tex_cite("SnowGolemModel", PAT_SG_TEX))
    snow_golem.add(sg_parts, sg_order)
    snow_golem.order = sg_order

    # ------------------------------------------------------------------ husk (zombie geometry, 1.0625 scale)
    husk_scale, husk_scale_line = grab("LayerDefinitions", r"MeshTransformer huskScale = MeshTransformer\.scaling\(([\d.]+)F\)")
    husk = clone_model(zombie, "husk", scale=husk_scale,
                       scalecite=f"geom/LayerDefinitions.java:{husk_scale_line} huskScale, HUSK :{ln('LayerDefinitions', r'ModelLayers\.HUSK,')}",
                       texcite=f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.HUSK,')} HUSK = humanoidBodyLayer.apply(huskScale) 64x64; "
                               f"texture client/renderer/entity/HuskRenderer.java:{ln('HuskRenderer', r'zombie/husk\.png')}")

    # ------------------------------------------------------------------ drowned (humanoid + custom left arm/leg)
    dr_text, dr_a, dr_b = region("HumanoidModel", r"public static LayerDefinition createBodyLayerWithCustomLeftArmsAndLegs",
                                 r"public static ArmorModelSet", end_inclusive=False)
    dr_parts, dr_order = extract_parts("HumanoidModel", dr_a, dr_b, {})
    assert dr_order == ["left_arm", "left_leg"], dr_order
    drowned = Model("drowned", 64, 64,
                    texcite=f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'drownedBodyLayer = DrownedModel')} drownedBodyLayer = "
                            f"DrownedModel.createBodyLayerWithCustomLeftArmsAndLegs; HumanoidModel.java:{ln('HumanoidModel', r'createBodyLayerWithCustomLeftArmsAndLegs')} "
                            f"- :{ln('HumanoidModel', r'return LayerDefinition\.create\(mesh, 64, 64\);\s*\}\s*public static ArmorModelSet')} 64x64 (createMesh(g, 0.0F))")
    drowned.add(hum_parts, hum_order)
    drowned.override(dr_parts, dr_order)
    drowned.order = ["head", "hat", "body", "right_arm", "left_arm", "right_leg", "left_leg"]

    # ------------------------------------------------------------------ stray (skeleton clone, 64x32)
    stray = clone_model(skeleton, "stray",
                        texcite=f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.STRAY,')} STRAY = skeletonBodyLayer (:217) 64x32; "
                                f"texture client/renderer/entity/StrayRenderer.java:{ln('StrayRenderer', r'skeleton/stray\.png')}")

    # ------------------------------------------------------------------ zombie villager
    zv_text, zv_a, zv_b = region("ZombieVillagerModel", r"public static LayerDefinition createBodyLayer",
                                 r"public static LayerDefinition createNoHatLayer", end_inclusive=False)
    zv_parts, zv_order = extract_parts("ZombieVillagerModel", zv_a, zv_b, {})
    assert zv_order == ["head", "hat", "hat_rim", "body", "right_arm", "left_arm", "right_leg", "left_leg"], zv_order
    PAT_ZV_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    zombie_villager = Model("zombie_villager", *tex_size("ZombieVillagerModel", PAT_ZV_TEX)[:2],
                            texcite=tex_cite("ZombieVillagerModel", PAT_ZV_TEX))
    zombie_villager.add(zv_parts, zv_order)
    zombie_villager.order = zv_order

    # ------------------------------------------------------------------ witch (villager merge: replaced head/hat keep
    # villager hat_rim + nose via PartDefinition.addOrReplaceChild putAll semantics, PartDefinition.java:29-36)
    wt_text, wt_a, wt_b = region("WitchModel", r"public static LayerDefinition createBodyLayer",
                                 r"public void setupAnim", end_inclusive=False)
    wt_parts, wt_order = extract_parts("WitchModel", wt_a, wt_b, {})
    assert wt_order == ["head", "hat", "hat2", "hat3", "hat4", "mole"], wt_order
    PAT_WT_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    witch = clone_model(villager, "witch",
                        scalecite=f"geom/LayerDefinitions.java:{ln('LayerDefinitions', r'ModelLayers\.WITCH,')} apply villagerLikeScale (:195)")
    witch.override(wt_parts, ["head", "hat"])
    witch.add(wt_parts, ["hat2", "hat3", "hat4", "mole"])
    witch.order = ["head", "hat", "hat_rim", "hat2", "hat3", "hat4", "nose", "mole",
                   "body", "jacket", "arms", "right_leg", "left_leg"]
    witch.texw, witch.texh = tex_size("WitchModel", PAT_WT_TEX)[:2]
    witch.texcite = tex_cite("WitchModel", PAT_WT_TEX)

    # ------------------------------------------------------------------ enderman (all parts defined in-file;
    # createMesh(NONE, -14.0F) base overridden except hat, which EndermanModel redefines inline :25-27)
    en_text, en_a, en_b = region("EndermanModel", r"public static LayerDefinition createBodyLayer",
                                 r"public void setupAnim", end_inclusive=False)
    en_parts, en_order = extract_parts("EndermanModel", en_a, en_b, {})
    assert en_order == ["head", "hat", "body", "right_arm", "left_arm", "right_leg", "left_leg"], en_order
    PAT_EN_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    enderman = Model("enderman", *tex_size("EndermanModel", PAT_EN_TEX)[:2], texcite=tex_cite("EndermanModel", PAT_EN_TEX))
    enderman.add(en_parts, en_order)
    enderman.order = en_order

    # ------------------------------------------------------------------ blaze (head + 12 orbiting rods, loops :36-62)
    bz_text, bz_a, bz_b = region("BlazeModel", r"public static LayerDefinition createBodyLayer",
                                 r"return LayerDefinition", end_inclusive=False)
    bz_parts, bz_order = extract_parts("BlazeModel", bz_a, bz_b, {})
    assert bz_order == ["head"], bz_order
    PAT_BZ_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    blaze = Model("blaze", *tex_size("BlazeModel", PAT_BZ_TEX)[:2], texcite=tex_cite("BlazeModel", PAT_BZ_TEX))
    blaze.add(bz_parts, bz_order)
    blaze.order = ["head"]
    bz_rod = ln("BlazeModel", r"CubeListBuilder rod =")
    bz_loops = [ln("BlazeModel", r"for \(int i = 0; i < 4; i\+\+\)"),
                ln("BlazeModel", r"for \(int i = 4; i < 8; i\+\+\)"),
                ln("BlazeModel", r"for \(int i = 8; i < 12; i\+\+\)")]
    angle = 0.0
    idx = 0
    for r, ybase in ((9.0, -2.0), (7.0, 2.0), (5.0, 11.0)):
        for i in range(idx, idx + 4):
            x = math.cos(angle) * r
            y = ybase + math.cos(i * 2 * 0.25) if r != 5.0 else ybase + math.cos(i * 1.5 * 0.5)
            z = math.sin(angle) * r
            blaze.parts[f"part{i}"] = mkpart(
                f"part{i}", "",
                [mkcube(0, 16, (0.0, 0.0, 0.0), (2.0, 8.0, 2.0), boxline=bz_rod, texline=bz_rod)],
                (x, y, z, 0.0, 0.0, 0.0), bz_loops[idx // 4], bz_loops[idx // 4], "monster/blaze/BlazeModel.java")
            blaze.order.append(f"part{i}")
            angle += math.pi / 2.0
        idx += 4
    # loop3 angle re-seed 0.47123894F (BlazeModel.java:54) happens before i=8; emulate:
    # angles for i=8..11 must start at 0.47123894, not carry 3*PI/2 from loop2.
    angle = 0.47123894
    for i in range(8, 12):
        x = math.cos(angle) * 5.0
        y = 11.0 + math.cos(i * 1.5 * 0.5)
        z = math.sin(angle) * 5.0
        e = blaze.parts[f"part{i}"]
        e["pose"] = (x, y, z, 0.0, 0.0, 0.0)
        angle += math.pi / 2.0

    # ------------------------------------------------------------------ ghast (body + 9 tentacles, LCG lens)
    gh_text, gh_a, gh_b = region("GhastModel", r"public static LayerDefinition createBodyLayer",
                                 r"return LayerDefinition", end_inclusive=False)
    gh_parts, gh_order = extract_parts("GhastModel", gh_a, gh_b, {})
    assert gh_order == ["body"], gh_order  # tentacle0-8 loop-generated (PartNames.tentacle(i))
    PAT_GH_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    ghast_scale, ghast_scale_line = grab("GhastModel", r"apply\(MeshTransformer\.scaling\(([\d.]+)F\)\)")
    ghast = Model("ghast", *tex_size("GhastModel", PAT_GH_TEX)[:2],
                  texcite=tex_cite("GhastModel", PAT_GH_TEX),
                  scale=ghast_scale, scalecite=f"monster/ghast/GhastModel.java:{ghast_scale_line}")
    ghast.add(gh_parts, gh_order)
    ghast.order = ["body"]
    gh_loop = ln("GhastModel", r"for \(int i = 0; i < 9; i\+\+\)")
    gh_lens = ghast_tentacle_lens()
    for i, length in enumerate(gh_lens):
        xo = ((i % 3 - (i // 3) % 2 * 0.5 + 0.25) / 2.0 * 2.0 - 1.0) * 5.0   # GhastModel.java:35
        yo = ((i // 3) / 2.0 * 2.0 - 1.0) * 5.0                                # GhastModel.java:36
        ghast.parts[f"tentacle{i}"] = mkpart(
            f"tentacle{i}", "",
            [mkcube(0, 0, (-1.0, 0.0, -1.0), (1.0, float(length), 1.0), boxline=gh_loop, texline=gh_loop)],
            (xo, 24.6, yo, 0.0, 0.0, 0.0), gh_loop, gh_loop, "monster/ghast/GhastModel.java")
        ghast.order.append(f"tentacle{i}")

    # ------------------------------------------------------------------ warden
    wd_text, wd_a, wd_b = region("WardenModel", r"public static LayerDefinition createBodyLayer",
                                 r"public static LayerDefinition createTendrilsLayer", end_inclusive=False)
    wd_parts, wd_order = extract_parts("WardenModel", wd_a, wd_b, {})
    assert wd_order == ["bone", "body", "right_ribcage", "left_ribcage", "head",
                        "right_tendril", "left_tendril", "right_arm", "left_arm",
                        "right_leg", "left_leg"], wd_order
    PAT_WD_TEX = r"return LayerDefinition\.create\(mesh, (\d+), (\d+)\)"
    warden = Model("warden", *tex_size("WardenModel", PAT_WD_TEX)[:2], texcite=tex_cite("WardenModel", PAT_WD_TEX))
    warden.add(wd_parts, wd_order)
    warden.order = wd_order

    # ------------------------------------------------------------------ roster
    models = [player, pig, cow, sheep, chicken, zombie, skeleton, creeper, spider, villager, wolf,
              horse, donkey, mule, cat,
              villager_profs[0], villager_profs[1], villager_profs[2], villager_profs[3], villager_profs[4],
              fox, rabbit, panda, polar_bear, turtle, bee, dolphin, squid, glow_squid, slime, magma_cube,
              iron_golem, snow_golem, husk, drowned, stray, zombie_villager, witch, enderman,
              blaze, ghast, warden]
    assert len(models) == 42, len(models)
    mob_models = models[1:]
    assert len(mob_models) == 41, len(mob_models)

    # ------------------------------------------------------------------ G2 checks
    expected_player = ["head", "hat", "body", "jacket", "right_arm", "right_sleeve",
                       "left_arm", "left_sleeve", "right_leg", "right_pants",
                       "left_leg", "left_pants", "cape"]
    assert player.order == expected_player, player.order
    for mdl in models:
        for n in mdl.order:
            e = mdl.parts[n]
            assert e["startline"] > 0 and e["file"], (mdl.name, n)

    # ------------------------------------------------------------------ G3 hand cross-checks
    def find_part(mdl, name):
        return mdl.parts[name]

    def cube0(mdl, name):
        return find_part(mdl, name)["cubes"][0]

    g3_expected = [
        # (label, extracted, expected, source cite)
        ("player.head", cube0(player, "head"),
         dict(texu=0, texv=0, mn=(-4.0, -8.0, -4.0), mx=(4.0, 0.0, 4.0), inflate=0.0, mirror=0),
         "HumanoidModel.java:93-95 head texOffs(0,0).addBox(-4,-8,-4,8,8,8,g) PartPose.offset(0,0+yOffset=0,0)"),
        ("player.head pivot", find_part(player, "head")["pose"],
         dict(pivot=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0)),
         "HumanoidModel.java:94 PartPose.offset(0.0F, 0.0F + yOffset, 0.0F), yOffset=0 (PlayerModel.java:44)"),
        ("pig.body", cube0(pig, "body"),
         dict(texu=28, texv=8, mn=(-5.0, -10.0, -7.0), mx=(5.0, 6.0, 1.0), inflate=0.0, mirror=0),
         "QuadrupedModel.java:44-48 body texOffs(28,8).addBox(-5,-10,-7,10,16,8,g); maxX=-5+10=5, maxY=-10+16=6, maxZ=-7+8=1"),
        ("pig.body pivot", find_part(pig, "body")["pose"],
         dict(pivot=(0.0, 11.0, 2.0), rot=(90.0, 0.0, 0.0)),
         "QuadrupedModel.java:47 offsetAndRotation(0, 17-legSize=17-6=11, 2, PI/2, 0, 0); legSize=6 PigModel.java:23"),
        ("spider.right_hind_leg", cube0(spider, "right_hind_leg"),
         dict(texu=18, texv=0, mn=(-15.0, -1.0, -1.0), mx=(1.0, 1.0, 1.0), inflate=0.0, mirror=0),
         "SpiderModel.java:50 rightLeg texOffs(18,0).addBox(-15,-1,-1,16,2,2); maxX=-15+16=1, maxY=-1+2=1, maxZ=-1+2=1"),
        ("spider.right_hind_leg pose", find_part(spider, "right_hind_leg")["pose"],
         dict(pivot=(-4.0, 15.0, 2.0), rot=(0.0, 45.0, -45.0)),
         "SpiderModel.java:54 offsetAndRotation(-4,15,2, 0, PI/4=45deg, -PI/4=-45deg)"),
    ]
    print("G3 — 3-cuboid hand cross-check (extracted vs hand math from 26.4 source):")
    g3_ok = True
    for label, got, exp, cite in g3_expected:
        if "pivot" in label or "pose" in label:
            ok = (all(abs(got[i] - exp["pivot"][i]) < 1e-6 for i in range(3))
                  and all(abs(got[3 + i] - math.radians(exp["rot"][i])) < 1e-6 for i in range(3)))
            gvals = f"pivot=({got[0]:g},{got[1]:g},{got[2]:g}) rot=({math.degrees(got[3]):g},{math.degrees(got[4]):g},{math.degrees(got[5]):g})"
        else:
            ok = (got["texu"] == exp["texu"] and got["texv"] == exp["texv"]
                  and all(abs(got["min"][i] - exp["mn"][i]) < 1e-6 for i in range(3))
                  and all(abs(got["max"][i] - exp["mx"][i]) < 1e-6 for i in range(3))
                  and abs(got["inflate"] - exp["inflate"]) < 1e-6
                  and got["mirror"] == exp["mirror"])
            gvals = f"tex=({got['texu']},{got['texv']}) min=({got['min'][0]:g},{got['min'][1]:g},{got['min'][2]:g}) max=({got['max'][0]:g},{got['max'][1]:g},{got['max'][2]:g}) inflate={got['inflate']:g} mirror={got['mirror']}"
        status = "PASS" if ok else "FAIL"
        g3_ok = g3_ok and ok
        print(f"  [{status}] {label}: extracted {gvals}")
        print(f"         expected {exp}  // {cite}")
    if not g3_ok:
        sys.exit("FATAL: G3 cross-check failed")
    print("G3 PASS")

    # ------------------------------------------------------------------ emit header
    h = []
    h.append("// MCEntityModels.generated.h — GENERATED by Tools/build_entity_models.py — do not edit by hand.")
    h.append("// Standalone-compilable (C++17): CoreMinimal.h dependency only; constexpr arrays for static_assert smoke tests.")
    h.append("//")
    h.append("// Entity MODEL GEOMETRY from decompiled MC 26.4 client (Mojang mappings):")
    h.append("//   G:/minecraftunreal/java-src/c264/net/minecraft/client/model/**")
    h.append("// Citations below are <path under .../client/model>/File.java:<line>, computed by the extractor.")
    h.append("//")
    h.append("// UNITS: MC model units. 1 MC unit = 1/16 block (ModelPart.Vertex worldX/Y/Z = value/16,")
    h.append("//   geom/ModelPart.java:391-401). Axes: +X right/east, +Y DOWN, +Z south/back (Java entity space).")
    h.append("//   UE conversion (divide by 16, Y-up flip) is a renderer-side concern.")
    h.append("// BOX semantics: addBox(x0,y0,z0,w,h,d,grow) -> min=(x0-grow,...), max=(x0+w+grow,...) symmetric grow")
    h.append("//   (geom/ModelPart.java:260-277 Cube ctor); Mirror swaps minX/maxX (UV flip).")
    h.append("// TexOffs: float->int cast at bake (geom/builders/CubeDefinition.java:73-74). TexScaleU/V default 1.0")
    h.append("//   (cape uses 1.0/0.5, player/PlayerCapeModel.java:27).")
    h.append("// PIVOT: PartPose offset/rotation, RADIANS in source, emitted here in DEGREES (InitRotXDeg/Y/Z).")
    h.append("//   Render order: translate pivot, rotate ZYX, then scale (geom/ModelPart.java:164-173 translateAndRotate).")
    h.append("// INFLATE: CubeDeformation grow added symmetrically to all 3 box axes (geom/builders/CubeDeformation.java:4-25).")
    h.append("//   All 26.4 layers here are built with CubeDeformation.NONE (grow 0) unless a literal/extend says otherwise.")
    h.append("// Baby variants (data, not separate models): baby zombie head scale 0.75F (monster/zombie/BabyZombieModel.java:13);")
    h.append("//   baby pig layer 32x32 (animal/pig/BabyPigModel.java:51), baby cow 64x64 (animal/cow/BabyCowModel.java:46),")
    h.append("//   baby chicken 16x16 (animal/chicken/BabyChickenModel.java:35).")
    h.append("// Sheep wool layer (animal/sheep/SheepFurModel.java:18-35, 64x32): head inflate 0.6F (:22),")
    h.append(f"//   body inflate {fur_body:g}F (:{fur_body_line}), leg inflate {fur_leg:g}F (:{fur_leg_line}); head box (-3,-4,-4,6,6,6).")
    h.append("// Walk-anim pivots = each part's Pivot (legs/arms rotate about their PartPose offset; head pivot per model).")
    h.append("#pragma once")
    h.append("")
    h.append("#include \"CoreMinimal.h\"")
    h.append("")
    h.append("namespace MCEntityModels {")
    h.append("")
    h.append("struct FMCEntityPart {")
    h.append("\tconst char* PartId;      // unique within model; '<part>' or '<part>.<cubeName>' / '<part>#<i>' for multi-cube parts")
    h.append("\tconst char* ParentId;    // parent part id, \"\" = model root")
    h.append("\tint32 TexOffsU;          // cube texture origin in layer texels (int-cast from source float)")
    h.append("\tint32 TexOffsV;")
    h.append("\tfloat TexScaleU;         // per-cube tex scale (1.0 unless source says otherwise, e.g. cape)")
    h.append("\tfloat TexScaleV;")
    h.append("\tfloat MinX, MinY, MinZ;  // box min, MC model units (1 unit = 1/16 block), grow applied")
    h.append("\tfloat MaxX, MaxY, MaxZ;  // box max; Mirror already swapped X")
    h.append("\tuint8 Mirror;            // 1 = mirrored (minX/maxX swapped at bake)")
    h.append("\tfloat PivotX, PivotY, PivotZ;   // part pivot (PartPose offset), MC model units")
    h.append("\tfloat InitRotXDeg, InitRotYDeg, InitRotZDeg;  // initial part rotation, degrees (source radians)")
    h.append("\tfloat Inflate;           // CubeDeformation grow added to all box axes")
    h.append("};")
    h.append("")
    h.append("struct FMCEntityModel {")
    h.append("\tconst char* ModelName;")
    h.append("\tint32 TexWidth;          // per-model texture size (texWidth/texHeight of the 26.4 LayerDefinition)")
    h.append("\tint32 TexHeight;")
    h.append("\tfloat ModelScale;        // whole-model MeshTransformer scale (1.0 unless layer applies one)")
    h.append("\tfloat BabyHeadScale;     // custom baby head layer scale (1.0 unless source defines one)")
    h.append("\tuint32 PartCount;")
    h.append("\tconst FMCEntityPart* Parts;")
    h.append("};")
    h.append("")

    for mdl in models:
        emit_model(h, mdl)

    h.append(f"// Registry: player + {len(mob_models)} mobs (G2: mob count == {len(mob_models)}).")
    names = []
    for mdl in models:
        sym = "G" + "".join(w[0].upper() + w[1:] for w in mdl.name.split("_")) + "Model"
        names.append("&" + sym)
    h.append("static constexpr const FMCEntityModel* GEntityModels[] = { " + ", ".join(names) + " };")
    h.append(f"static constexpr uint32 GEntityModelCount = {len(models)};")
    h.append(f"static constexpr uint32 GMobModelCount = {len(mob_models)};")
    h.append("")
    h.append(f"// Total part rows: {sum(len(m.order) for m in models)} parts across {len(models)} models.")
    h.append("")
    h.append("} // namespace MCEntityModels")

    os.makedirs(os.path.dirname(OUT_H), exist_ok=True)
    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(h))
    print(f"Wrote {OUT_H}")
    print(f"Models: {len(models)} (player + {len(mob_models)} mobs); part rows: {sum(len(m.order) for m in models)}")
    for mdl in models:
        print(f"  {mdl.name:9s} tex {mdl.texw}x{mdl.texh}  parts {len(mdl.order)}  scale {mdl.scale:g}  babyHead {mdl.baby:g}")


if __name__ == "__main__":
    main()