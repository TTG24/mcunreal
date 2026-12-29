"""Build model_db.bin for MCUnreal: resolves every Minecraft 26.4 block state to its
render geometry via the real blockstate/model JSON pipeline from the client jar assets.

Inputs (G:/minecraftunreal/mc264-data/):
  client-assets/blockstates/<name>.json
  client-assets/models/<path>.json
  blockstatedump.tsv          stateId \t netId \t name \t Block{name}[props]
  block_atlas_lookup.json     atlas W/H + texture key -> (x,y,w,h)

Output: model_db.bin (little-endian):
  header: u32 magic 'MCDB', u32 ver=1, u32 stateCount, u32 modelCount, u32 tileCount, u32 atlasW, u32 atlasH
  tiles:  tileCount x (u16 keyLen, keyBytes, u32 x, u32 y, u32 w, u32 h)
  models: per model: u8 renderType (0=CUBE,1=CROSS,2=FLUID,3=VOID), u8 translucent, u16 elemCount
          per elem: 8 corners x 3 f32 (block-local units, post rotation/rescale)
                    6 faces (DOWN,UP,NORTH,SOUTH,WEST,EAST): i8 tintIndex, u8 uvRot, f32 u0,v0,u1,v1 (atlas px), u16 tileIdx (0xFFFF=none)
  states: stateCount x u32 modelIdx
"""
import json, math, os, struct, sys
from collections import OrderedDict

BASE = r"G:/minecraftunreal/mc264-data"
BS_DIR = os.path.join(BASE, "client-assets", "blockstates")
MD_DIR = os.path.join(BASE, "client-assets", "models")
OUT = os.path.join(BASE, "model_db.bin")

CENTER = (8.0, 8.0, 8.0)
FACE_ORDER = ["down", "up", "north", "south", "west", "east"]
FACE_NORMALS = [(0, -1, 0), (0, 1, 0), (0, 0, -1), (0, 0, 1), (-1, 0, 0), (1, 0, 0)]

# ---------------------------------------------------------------- atlas
with open(os.path.join(BASE, "client-assets", "block_atlas_lookup.json")) as f:
    lookup = json.load(f)
ATLAS_W, ATLAS_H = lookup["atlasW"], lookup["atlasH"]
TEX_RECT = lookup["tex"]  # key "block/stone" -> [x,y,w,h]

tile_index = OrderedDict()  # key -> idx
tile_rects = []

def tile_of(key):
    if key not in tile_index:
        if key not in TEX_RECT:
            return None
        tile_index[key] = len(tile_rects)
        tile_rects.append(TEX_RECT[key])
    return tile_index[key]

# ---------------------------------------------------------------- dump
states = []  # (id, shortName, props dict)
with open(os.path.join(BASE, "blockstatedump.tsv"), encoding="utf-8") as f:
    for line in f:
        parts = line.rstrip("\n").split("\t")
        if len(parts) < 3:
            continue
        sid = int(parts[0])
        name = parts[2]
        if name.startswith("minecraft:"):
            name = name[len("minecraft:"):]
        props = {}
        if len(parts) >= 4:
            bs = parts[3]
            i = bs.find("[")
            if i >= 0 and bs.endswith("]"):
                for kv in bs[i + 1:-1].split(","):
                    if "=" in kv:
                        k, v = kv.split("=", 1)
                        props[k] = v
        states.append((sid, name, props))

# ---------------------------------------------------------------- json loading
_model_cache = {}

def load_model(path):
    """path like 'minecraft:block/cube_all' or 'block/cube_all' -> dict or None"""
    if path.startswith("minecraft:"):
        path = path[len("minecraft:"):]
    if path in _model_cache:
        return _model_cache[path]
    p = os.path.join(MD_DIR, path.replace("/", os.sep) + ".json")
    data = None
    if os.path.isfile(p):
        with open(p, encoding="utf-8") as f:
            data = json.load(f)
    _model_cache[path] = data
    return data

def load_blockstate(name):
    p = os.path.join(BS_DIR, name.replace("/", os.sep) + ".json")
    if not os.path.isfile(p):
        return None
    with open(p, encoding="utf-8") as f:
        return json.load(f)

# ---------------------------------------------------------------- texture resolution
def resolve_texture(val, textures, depth=0):
    """Texture-map value: '#ref' | 'ns:path' | dict {sprite,...} -> (atlasKey|None, forceTranslucent)."""
    if depth > 8:
        return None, False
    if isinstance(val, dict):
        ft = bool(val.get("force_translucent", False))
        key, ft2 = resolve_texture(val.get("sprite"), textures, depth + 1)
        return key, ft or ft2
    if not isinstance(val, str):
        return None, False
    if val.startswith("#"):
        return resolve_texture(textures.get(val[1:]), textures, depth + 1)
    if val.startswith("minecraft:"):
        val = val[len("minecraft:"):]
    if val == "particle" or val.endswith("/particle"):
        return None, False
    return val, False

def resolve_face_texture(val, textures, depth=0):
    """Face texture value: '#ref' | bare textures-map key | 'ns:path' sprite | dict {sprite, force_translucent}."""
    if depth > 8:
        return None, False
    if isinstance(val, dict):
        ft = bool(val.get("force_translucent", False))
        key, ft2 = resolve_face_texture(val.get("sprite"), textures, depth + 1)
        return key, ft or ft2
    if not isinstance(val, str):
        return None, False
    if val.startswith("#"):
        return resolve_texture(textures.get(val[1:]), textures, depth + 1)
    # 26.4 models may reference a textures-map key bare (e.g. heavy_core "texture": "all")
    if val in textures:
        return resolve_texture(textures[val], textures, depth + 1)
    if val.startswith("minecraft:"):
        val = val[len("minecraft:"):]
    if val == "particle" or val.endswith("/particle"):
        return None, False
    return val, False

# ---------------------------------------------------------------- geometry helpers
def rot_axis(px, py, pz, cx, cy, cz, axis, deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    x, y, z = px - cx, py - cy, pz - cz
    if axis == "x":
        y, z = y * c - z * s, y * s + z * c
    elif axis == "y":
        x, z = x * c + z * s, -x * s + z * c
    else:
        x, y = x * c - y * s, x * s + y * c
    return x + cx, y + cy, z + cz

def rot_dir(dx, dy, dz, axis, deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    if axis == "x":
        dy, dz = dy * c - dz * s, dy * s + dz * c
    elif axis == "y":
        dx, dz = dx * c + dz * s, -dx * s + dz * c
    else:
        dx, dy = dx * c - dy * s, dx * s + dy * c
    return dx, dy, dz

def apply_block_rotation(corner, rx, ry, rz):
    x, y, z = corner
    if rx:
        x, y, z = rot_axis(x, y, z, *CENTER, "x", rx)
    if ry:
        x, y, z = rot_axis(x, y, z, *CENTER, "y", ry)
    if rz:
        x, y, z = rot_axis(x, y, z, *CENTER, "z", rz)
    return (x, y, z)

def resolve_element(elem, textures):
    """-> dict {corners: 8x(x,y,z), faces: [6 x {tint, uvrect(4 floats in 0..16 tile space), tileKey}]}"""
    frm = elem.get("from", [0, 0, 0])
    to = elem.get("to", [16, 16, 16])
    corners = []
    for i in range(8):
        corners.append((
            to[0] if (i & 1) else frm[0],
            to[1] if (i & 2) else frm[1],
            to[2] if (i & 4) else frm[2],
        ))
    # element rotation (cross plants: y 45 around origin, rescale)
    rot = elem.get("rotation")
    if rot:
        ax = rot.get("axis", "y")
        ang = float(rot.get("angle", 0))
        org = rot.get("origin", [8, 8, 8])
        rescale = bool(rot.get("rescale", False))
        # bbox before rotation
        bx = (min(c[0] for c in corners), max(c[0] for c in corners))
        bz = (min(c[2] for c in corners), max(c[2] for c in corners))
        by = (min(c[1] for c in corners), max(c[1] for c in corners))
        corners = [rot_axis(c[0], c[1], c[2], org[0], org[1], org[2], ax, ang) for c in corners]
        if rescale and ang:
            # scale the two axes perpendicular to rotation axis so extents are preserved
            s = 1.0 / max(abs(math.cos(math.radians(ang))), 1e-6)
            if ax == "y":
                corners = [(org[0] + (c[0] - org[0]) * s, c[1], org[2] + (c[2] - org[2]) * s) for c in corners]
            elif ax == "x":
                corners = [(c[0], org[1] + (c[1] - org[1]) * s, org[2] + (c[2] - org[2]) * s) for c in corners]
            else:
                corners = [(org[0] + (c[0] - org[0]) * s, org[1] + (c[1] - org[1]) * s, c[2]) for c in corners]
    faces = elem.get("faces", {})
    out_faces = []
    for fi, fname in enumerate(FACE_ORDER):
        fdata = faces.get(fname)
        key, tint = None, -1
        uv = None
        fret = 0
        if fdata is not None:
            if isinstance(fdata, str):
                key, _ = resolve_face_texture(fdata, textures)
            else:
                tval = fdata.get("texture")
                key, _ = resolve_face_texture(tval, textures)
                tint = int(fdata.get("tintindex", -1))
                uv = fdata.get("uv")
                fret = int(fdata.get("rotation", 0)) % 360
        # uv rect in 0..16 tile space -> normalize to [0,1] fractions of the tile
        if uv is None:
            uv = [0, 0, 16, 16]
        # face normal (direction), rotated by element rotation
        nx, ny, nz = FACE_NORMALS[fi]
        if rot:
            nx, ny, nz = rot_dir(nx, ny, nz, rot.get("axis", "y"), float(rot.get("angle", 0)))
        out_faces.append({"tint": tint, "uv": [u / 16.0 for u in uv], "key": key, "rot": fret,
                          "n": (round(nx), round(ny), round(nz))})
    return {"corners": corners, "faces": out_faces, "shadeOverride": elem.get("shade_direction_override")}

def resolve_model(path, textures_override=None, depth=0):
    """-> (elements list [resolved], translucent bool, isCross). Parent chain merged."""
    if depth > 12:
        return [], False, False
    data = load_model(path)
    if data is None:
        return [], False, False
    textures = dict(data.get("textures", {}))
    if textures_override:
        textures.update(textures_override)
    elems_raw = []
    translucent = False
    is_cross = False
    parent = data.get("parent")
    if parent:
        pe, pt, pc = resolve_model(parent, textures, depth + 1)
        elems_raw.extend(pe)
        translucent = translucent or pt
        is_cross = is_cross or pc
    for elem in data.get("elements", []):
        r = resolve_element(elem, textures)
        elems_raw.append(r)
        if r.get("shadeOverride") == "up":
            is_cross = True
        rot = elem.get("rotation")
        if rot and rot.get("axis") == "y" and abs(float(rot.get("angle", 0))) == 45.0:
            is_cross = True
    # force_translucent anywhere in the texture map
    for tval in textures.values():
        if isinstance(tval, dict) and tval.get("force_translucent"):
            translucent = True
    if data.get("render_type") in ("minecraft:translucent", "translucent"):
        translucent = True
    return elems_raw, translucent, is_cross

# ---------------------------------------------------------------- blockstate resolution
def match_variant(key, props):
    """key like 'facing=north,half=top' or ''. All listed props must match."""
    if key == "":
        return True
    for pair in key.split(","):
        if "=" not in pair:
            return False
        k, v = pair.split("=", 1)
        if props.get(k) != v:
            return False
    return True

def match_when(when, props):
    """multipart 'when': {prop: val|[vals]} or list of such dicts (OR)."""
    if isinstance(when, list):
        return any(match_when(w, props) for w in when)
    if not isinstance(when, dict):
        return False
    for k, v in when.items():
        if k == "AND" or k == "OR":
            continue
        if isinstance(v, list):
            if props.get(k) not in v:
                return False
        else:
            if props.get(k) != v:
                return False
    return True

def spec_to_elements(spec, textures_base):
    """spec: {model, x?,y?,z?,uvlock?} -> resolved elements with blockstate rotation applied."""
    mp = spec.get("model")
    if not mp:
        return [], False, False
    elems, trans, cross = resolve_model(mp)
    rx, ry, rz = spec.get("x", 0), spec.get("y", 0), spec.get("z", 0)
    if rx or ry or rz:
        for e in elems:
            e["corners"] = [apply_block_rotation(c, rx, ry, rz) for c in e["corners"]]
            nf = []
            for f in e["faces"]:
                nx, ny, nz = f["n"]
                if rx:
                    nx, ny, nz = rot_dir(nx, ny, nz, "x", rx)
                if ry:
                    nx, ny, nz = rot_dir(nx, ny, nz, "y", ry)
                if rz:
                    nx, ny, nz = rot_dir(nx, ny, nz, "z", rz)
                f["n"] = (round(nx), round(ny), round(nz))
                nf.append(f)
            e["faces"] = nf
    return elems, trans, cross

def resolve_block_state(name, props):
    bs = load_blockstate(name)
    all_elems = []
    translucent = False
    is_cross = False
    if bs:
        variants = bs.get("variants")
        if variants:
            for key, val in variants.items():
                if match_variant(key, props):
                    specs = val if isinstance(val, list) else [val]
                    for spec in specs:
                        elems, tr, cr = spec_to_elements(spec, None)
                        all_elems.extend(elems)
                        translucent = translucent or tr
                        is_cross = is_cross or cr
                    break
        for part in bs.get("multipart", []):
            if match_when(part.get("when", {}), props):
                apply = part.get("apply")
                specs = apply if isinstance(apply, list) else [apply]
                for spec in specs:
                    elems, tr, cr = spec_to_elements(spec, None)
                    all_elems.extend(elems)
                    translucent = translucent or tr
                    is_cross = is_cross or cr
    if not all_elems:
        # no blockstate or no match: try model directly
        elems, tr, cr = resolve_model("block/" + name)
        if not elems:
            elems, tr, cr = resolve_model(name)
        all_elems, translucent, is_cross = elems, tr, cr
    return all_elems, translucent, is_cross

# ---------------------------------------------------------------- tint table (from c264 BlockColors.createDefault, 26.4)
# block short name -> list of layers; layer -> ("grass"|"foliage"|"water"|"dry"|(r,g,b) constant|None blank)
GRASS = ("grass",)
FOLIAGE = ("foliage",)
def const(r, g, b):
    return (r, g, b)

TINT_BLOCKS = {
    "grass_block": [GRASS],
    "fern": [GRASS], "short_grass": [GRASS], "potted_fern": [GRASS], "bush": [GRASS],
    "tall_grass": [GRASS], "large_fern": [GRASS],
    "pink_petals": [None, GRASS], "wildflowers": [None, GRASS],
    "oak_leaves": [FOLIAGE], "jungle_leaves": [FOLIAGE], "acacia_leaves": [FOLIAGE],
    "dark_oak_leaves": [FOLIAGE], "mangrove_leaves": [FOLIAGE], "vine": [FOLIAGE],
    "spruce_leaves": [const(97, 153, 97)],
    "birch_leaves": [const(128, 167, 85)],
    "leaf_litter": [("dry",)],
    "water_cauldron": [("water",)],
    "water": [("water",)], "bubble_column": [("water",)],
    "redstone_wire": [("redstone",)],
    "sugar_cane": [("sugarcane",)],
    "attached_melon_stem": [const(224, 199, 28)], "attached_pumpkin_stem": [const(224, 199, 28)],
    "melon_stem": [("stem",)], "pumpkin_stem": [("stem",)],
    "lily_pad": [const(113, 195, 92), const(32, 128, 48)],
}

# banner cloth tints (approx vanilla dye colors)
BANNER_COLORS = {
    "white": (233, 236, 237), "orange": (240, 132, 29), "magenta": (189, 80, 161),
    "light_blue": (58, 175, 217), "yellow": (249, 197, 39), "lime": (112, 185, 32),
    "pink": (213, 101, 142), "gray": (62, 62, 64), "light_gray": (142, 142, 145),
    "cyan": (21, 119, 136), "purple": (121, 42, 172), "blue": (53, 61, 153),
    "brown": (114, 78, 43), "green": (84, 140, 32), "red": (160, 39, 34), "black": (27, 27, 32),
}
for _bn, _rgb in BANNER_COLORS.items():
    TINT_BLOCKS[_bn + "_banner"] = [const(*_rgb)]
    TINT_BLOCKS[_bn + "_wall_banner"] = [const(*_rgb)]
FLUID_BLOCKS = {"water", "lava", "bubble_column"}

# default biome tints (plains)
TINT_COLORS = {
    "grass": (0x91, 0xBD, 0x59),
    "foliage": (0x77, 0xAB, 0x2F),
    "water": (0x3F, 0x76, 0xE4),
    "dry": (0x87, 0x87, 0x4A),
    "redstone": (0xFF, 0x00, 0x00),
    "sugarcane": (0x00, 0x8A, 0x00),
    "stem": (0x00, 0x96, 0x00),
}

def face_tint_color(name, layer):
    layers = TINT_BLOCKS.get(name)
    if not layers or layer < 0 or layer >= len(layers):
        return None
    src = layers[layer]
    if src is None:
        return None
    if isinstance(src, tuple) and len(src) == 3 and isinstance(src[0], int):
        return src
    kind = src[0]
    return TINT_COLORS.get(kind)

# ---------------------------------------------------------------- synthetic models for code-built (virtual) geometry families
def F(key, tint=-1, rot=0, uv=(0, 0, 1, 1), n=(0, -1, 0)):
    return {"tint": tint, "uv": list(uv), "key": key, "rot": rot, "n": n}

def box_elems(frm, to, faces_by_dir):
    """faces_by_dir: dict dir -> face dict; missing dirs -> void faces."""
    corners = []
    for i in range(8):
        corners.append((
            to[0] if (i & 1) else frm[0],
            to[1] if (i & 2) else frm[1],
            to[2] if (i & 4) else frm[2],
        ))
    fl = []
    for fi, fname in enumerate(FACE_ORDER):
        fl.append(faces_by_dir.get(fname, F(None, n=FACE_NORMALS[fi])))
    return {"corners": corners, "faces": fl, "shadeOverride": None}

SKULLS = {"skeleton_skull", "wither_skeleton_skull", "zombie_head", "player_head", "creeper_head", "dragon_head", "piglin_head"}

def synth_elements(name):
    """Returns list of elements for virtual-geometry blocks, or None."""
    base = name.split("[")[0]
    if base == "moving_piston":
        elems, _, _ = resolve_model("block/piston_base")
        return elems or None
    if base in SKULLS or base.endswith("_wall_head") or base.endswith("_wall_skull"):
        allf = F("block/soul_sand")
        return [box_elems((4, 0, 4), (12, 8, 12), {d: allf for d in FACE_ORDER})]
    if base == "copper_golem_statue" or base.endswith("_copper_golem_statue"):
        allf = F("block/copper_block")
        return [box_elems((4, 0, 4), (12, 12, 12), {d: allf for d in FACE_ORDER})]
    if base == "shulker_box" or base.endswith("_shulker_box"):
        allf = F("block/" + base)
        return [box_elems((0, 0, 0), (16, 16, 16), {d: allf for d in FACE_ORDER})]
    if base == "leaf_litter":
        allf = F("block/leaf_litter")
        return [box_elems((0, 0, 0), (16, 2, 16), {d: allf for d in FACE_ORDER})]
    if base.endswith("_banner") or base.endswith("_wall_banner"):
        pole = F("block/oak_planks")
        cloth = F("entity/banner/banner_base")
        e1 = box_elems((7, 0, 7), (9, 16, 9), {d: pole for d in FACE_ORDER})
        e2 = box_elems((4, 3, 7.4), (12, 15, 7.6), {d: cloth for d in FACE_ORDER})
        return [e1, e2]
    if base == "chest" or base == "trapped_chest" or base == "copper_chest" or base.endswith("_copper_chest"):
        planks = F("block/copper_block") if "copper" in base else F("block/oak_planks")
        return [box_elems((1, 0, 1), (15, 9, 15), {d: planks for d in FACE_ORDER})]
    if base == "ender_chest":
        dark = F("block/black_concrete")
        return [box_elems((1, 0, 1), (15, 9, 15), {d: dark for d in FACE_ORDER})]
    return None

# ---------------------------------------------------------------- build
model_list = []  # each: {"renderType":u8, "translucent":bool, "elems":[{corners, faces:[{tint,uv,key}]}]}
model_dedup = {}
state_model = []

missing_tex = {}
void_states = []

def add_model(render_type, translucent, elems, block_name):
    key = (render_type, translucent, json.dumps(elems, sort_keys=True, default=str))
    if key in model_dedup:
        return model_dedup[key]
    mid = len(model_list)
    model_dedup[key] = mid
    model_list.append({"rt": render_type, "tr": translucent, "elems": elems})
    return mid

for sid, name, props in states:
    base_name = name.split("[")[0]
    if base_name in FLUID_BLOCKS:
        rt = 2  # FLUID
        mid = add_model(rt, False, [], name)
        state_model.append(mid)
        continue
    elems, translucent, is_cross = resolve_block_state(name, props)
    if not elems:
        synth = synth_elements(name)
        if synth:
            elems = synth
    if not elems:
        void_states.append((sid, name))
        mid = add_model(3, False, [], name)
        state_model.append(mid)
        continue
    rt = 1 if is_cross else 0
    # resolve texture keys -> tile idx; bake uv rect (atlas px) per face
    out_elems = []
    for e in elems:
        faces_out = []
        for fi, f in enumerate(e["faces"]):
            key = f["key"]
            if key is None:
                faces_out.append((f["tint"], f.get("rot", 0), f["n"][0], f["n"][1], f["n"][2], 0.0, 0.0, 0.0, 0.0, 0xFFFF))
                continue
            tidx = tile_of(key)
            if tidx is None:
                missing_tex[key] = missing_tex.get(key, 0) + 1
                faces_out.append((f["tint"], f.get("rot", 0), f["n"][0], f["n"][1], f["n"][2], 0.0, 0.0, 0.0, 0.0, 0xFFFF))
                continue
            x, y, w, h = tile_rects[tidx]
            u0, v0, u1, v1 = f["uv"]
            faces_out.append((f["tint"], f.get("rot", 0), f["n"][0], f["n"][1], f["n"][2],
                              x + u0 * w, y + v0 * h, x + u1 * w, y + v1 * h, tidx))
        out_elems.append({"corners": e["corners"], "faces": faces_out})
    mid = add_model(rt, translucent, out_elems, name)
    state_model.append(mid)

# ---------------------------------------------------------------- write
buf = bytearray()
buf += struct.pack("<IIIIIII", 0x4D434442, 1, len(states), len(model_list), len(tile_rects), ATLAS_W, ATLAS_H)
for key in tile_index:
    kb = key.encode("utf-8")
    x, y, w, h = tile_rects[tile_index[key]]
    buf += struct.pack("<H", len(kb)) + kb + struct.pack("<IIII", x, y, w, h)
for m in model_list:
    buf += struct.pack("<BBH", m["rt"], 1 if m["tr"] else 0, len(m["elems"]))
    for e in m["elems"]:
        for c in e["corners"]:
            buf += struct.pack("<fff", c[0], c[1], c[2])
        for (tint, rot, nx, ny, nz, u0, v0, u1, v1, tidx) in e["faces"]:
            buf += struct.pack("<bbbbbffffH", tint, (rot // 90) & 3, nx, ny, nz, u0, v0, u1, v1, tidx)
for mid in state_model:
    buf += struct.pack("<I", mid)

with open(OUT, "wb") as f:
    f.write(buf)

print(f"states={len(states)} models={len(model_list)} tiles={len(tile_rects)} atlas={ATLAS_W}x{ATLAS_H} -> {OUT} ({len(buf)//1024} KiB)")
print(f"void states: {len(void_states)}")
if void_states[:20]:
    print("  sample void:", void_states[:20])
rt_count = {}
for m in model_list:
    rt_count[m["rt"]] = rt_count.get(m["rt"], 0) + 1
print("renderTypes:", rt_count, "(0=cube 1=cross 2=fluid 3=void)")
if missing_tex:
    top = sorted(missing_tex.items(), key=lambda kv: -kv[1])[:20]
    print("missing textures:", top)