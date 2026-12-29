"""C1 — Block-state -> model table generator for MCUnreal (Minecraft 26.4).

Reads, from G:/minecraftunreal/mc264-data/client-26.4.jar:
  assets/minecraft/blockstates/*.json   (variants + multipart definitions)
  assets/minecraft/models/**/*.json     (model geometry, #parent chains, texture maps)
and G:/minecraftunreal/mc264-data/blockstatedump.tsv (live Paper 26.4 registry dump:
  stateId \t networkId \t minecraft:name \t Block{minecraft:name}[prop=val,...]).

Semantics implemented 1:1 from the Mojang-mapped client source under
G:/minecraftunreal/java-src/:
  c264/net/minecraft/client/renderer/block/dispatch/BlockStateModelDispatcher.java
      - blockstate JSON = optional "variants" map + optional "multipart" list.
      - multipart states: MultiPartModel collects EVERY selector whose when matches
        (dispatch/multipart/MultiPartModel.java SharedBakedState.selectModels).
      - variants take precedence: instantiate() puts simpleModels first, multipart
        via putIfAbsent (BlockStateModelDispatcher.instantiate).
  c264/.../dispatch/VariantSelector.java
      - variant key "p=v,q=w": comma-separated prop=value pairs, ALL must equal.
  c264/.../dispatch/BlockStateModel.java + WeightedVariants.java + SingleVariant.java
      - variant/apply value = single {model,x,y,z,uvlock,weight?} OR a list of those
        (weighted random pick, weight defaults to 1).
  c264/.../dispatch/multipart/{Selector,Condition,CombinedCondition,KeyValueCondition}.java
      - selector = optional "when" + "apply". when = key-value map (prop -> "a|b",
        "!a", legacy bool/int) or {"AND":[...]}/{"OR":[...]}. Missing when = always.
  c264/net/minecraft/client/resources/model/cuboid/CuboidModel.java
      - model JSON = parent + textures + optional elements.
  c264/.../resources/model/sprite/TextureSlots.java (+ Material.java, MaterialBaker.java)
      - texture map slots: "#ref" reference or Material (sprite id string, or
        {sprite, force_translucent}). Child map overrides parent (resolved chain).
      - face "texture" value: slot lookup (strip leading '#'; a bare name is looked
        up as a slot key too — MaterialBaker.resolveSlot -> TextureSlots.getMaterial).
  c264/.../resources/model/cuboid/CuboidModelElement.java
      - element = from/to (0..16), rotation {origin(*0.0625 -> 0..1), axis+angle or
        x/y/z euler, rescale}, faces map, shade_direction_override, light_emission.
  c264/.../resources/model/cuboid/UnbakedCuboidGeometry.java
      - flat elements skip faces on the degenerate axis (from.x==to.x etc.).
      - cullface null -> unculled quad.
  c264/.../resources/model/cuboid/CuboidFace.java
      - face defaults: tintindex=-1, rotation=0 (Quadrant), cullface=none,
        uv=null -> FaceBakery.defaultFaceUV (c264/.../cuboid/FaceBakery.java).
      - per-vertex uv: getU/getV via Quadrant.rotateVertexIndex (m264/com/mojang/math/Quadrant.java).
  c264/net/minecraft/client/renderer/FaceInfo.java
      - quad vertex order per facing (used for cross-model diagonal quads).
  c264/.../resources/model/cuboid/CuboidRotation.java
      - rescale: per-axis scale = 1/max-component of rotated axis unit; transform
        applied as v' = origin + R * (s componentwise* (v - origin)).

Render types:
  MCRT_CUBE  element geometry.
  MCRT_CROSS model has y-axis 45deg rotated element(s) (block/cross.json,
             block/tinted_cross.json pattern); 2 diagonal quads precomputed
             (per-element plane, FaceInfo vertex order, element rotation baked).
  MCRT_FLUID water/lava/bubble_column: model JSON geometry is empty
             (jar assets/minecraft/models/block/water.json has only "particle");
             geometry is procedural in c264/net/minecraft/client/renderer/block/FluidModel.java
             (same set as Tools/build_model_db.py FLUID_BLOCKS).
  MCRT_VOID  nothing resolved (air etc.).

Output: Source/mcunreal/Public/Generated/MCBlockModels.generated.h
Run: PYTHONIOENCODING=utf-8 python -I Tools/build_block_models.py
"""
import io
import json
import math
import os
import re
import sys
import zipfile
from collections import OrderedDict

from PIL import Image

JAR = r"G:/minecraftunreal/mc264-data/client-26.4.jar"
DUMP = r"G:/minecraftunreal/mc264-data/blockstatedump.tsv"
OUT = r"G:/minecraftunreal/mcunreal/Source/mcunreal/Public/Generated/MCBlockModels.generated.h"

# Mojang-mapped 26.4 java source (occlusion flag extraction — FIDELITY GAP A)
SRC = r"G:/minecraftunreal/java-src/m264/net/minecraft"
SRC_BLOCK = SRC + r"/world/level/block"
SRC_REFS = SRC + r"/references"

FACE_ORDER = ["down", "up", "north", "south", "west", "east"]  # c264 Direction enum order
DIR_IDX = {d: i for i, d in enumerate(FACE_ORDER)}
DIR_NONE = 255
# FaceInfo.java vertex extents per facing: (xFace, yFace, zFace) with MIN/MAX selection
FACE_INFO = {
    "down":  [("minX", "minY", "maxZ"), ("minX", "minY", "minZ"), ("maxX", "minY", "minZ"), ("maxX", "minY", "maxZ")],
    "up":    [("minX", "maxY", "minZ"), ("minX", "maxY", "maxZ"), ("maxX", "maxY", "maxZ"), ("maxX", "maxY", "minZ")],
    "north": [("maxX", "maxY", "minZ"), ("maxX", "minY", "minZ"), ("minX", "minY", "minZ"), ("minX", "maxY", "minZ")],
    "south": [("minX", "maxY", "maxZ"), ("minX", "minY", "maxZ"), ("maxX", "minY", "maxZ"), ("maxX", "maxY", "maxZ")],
    "west":  [("minX", "maxY", "minZ"), ("minX", "minY", "minZ"), ("minX", "minY", "maxZ"), ("minX", "maxY", "maxZ")],
    "east":  [("maxX", "maxY", "maxZ"), ("maxX", "minY", "maxZ"), ("maxX", "minY", "minZ"), ("maxX", "maxY", "minZ")],
}
FLUID_BLOCKS = {"water", "lava", "bubble_column"}  # Tools/build_model_db.py + block/water.json empty geometry

# ColorCollection.registerBlocks / WeatheringCopperCollection.registerBlocks name generation
# (m264/net/minecraft/world/level/block/collections/{ColorCollection,WeatheringCopperCollection}.java;
#  verified against blockstatedump.tsv: white_wool ... black_wool, copper_block/exposed_copper/waxed_copper_block ...)
DYE_COLORS = ["white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
              "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"]
COPPER_PREFIXES = ["", "exposed_", "weathered_", "oxidized_"]

z = zipfile.ZipFile(JAR)
BS_PREFIX = "assets/minecraft/blockstates/"
MD_PREFIX = "assets/minecraft/models/"

_bs_json = {}   # block name -> parsed blockstate json
_md_json = {}   # model path (no namespace, no .json) -> parsed model json or None
_md_raw = {}


def load_blockstate(name):
    if name in _bs_json:
        return _bs_json[name]
    try:
        d = json.loads(z.read(BS_PREFIX + name + ".json").decode("utf-8"))
    except KeyError:
        d = None
    _bs_json[name] = d
    return d


def load_model(path):
    if path in _md_json:
        return _md_json[path]
    try:
        d = json.loads(z.read(MD_PREFIX + path + ".json").decode("utf-8"))
    except KeyError:
        d = None
    _md_json[path] = d
    return d


def strip_ns(s):
    return s[len("minecraft:"):] if isinstance(s, str) and s.startswith("minecraft:") else s


# ---------------------------------------------------------------- texture resolution
def resolve_texmap_slot(texmap, slot, depth=0):
    """TextureSlots.getMaterial semantics: slot value is '#ref' (follow in merged map)
    or a Material (sprite id string / {sprite, force_translucent}). -> (spriteName|None, forceTranslucent)."""
    if depth > 8 or slot not in texmap:
        return None, False
    val = texmap[slot]
    if isinstance(val, dict):
        # VIS2 JOB D fix: Material.FULL_CODEC "sprite" is a namespaced Identifier
        # (e.g. minecraft:block/white_stained_glass), NOT a texmap slot key — resolving it
        # as a slot returned None (face voided to 0xFFFF). '#' still recurses as a slot ref.
        ft = bool(val.get("force_translucent", False))
        sp = val.get("sprite")
        if isinstance(sp, str) and sp.startswith("#"):
            name, ft2 = resolve_texmap_slot(texmap, sp[1:], depth + 1)
        elif isinstance(sp, str):
            name, ft2 = strip_ns(sp), False
        else:
            name, ft2 = None, False
        return name, ft or ft2
    if not isinstance(val, str):
        return None, False
    if val.startswith("#"):
        return resolve_texmap_slot(texmap, val[1:], depth + 1)
    return strip_ns(val), False


def face_texture_name(texmap, texval):
    """Face 'texture' string -> slot lookup (strip '#') -> (sprite name, forceTranslucent).
    VIS2 JOB D: the per-slot force_translucent flag (Material.java FULL_CODEC) drives
    FaceBakery.computeMaterialTransparency (:38-49) — kept per-face, not collapsed to
    the model-level FCBModel.Tr."""
    if not isinstance(texval, str):
        return None, False
    slot = texval[1:] if texval.startswith("#") else texval
    name, ft = resolve_texmap_slot(texmap, slot)
    return name, ft


# ---------------------------------------------------------------- geometry helpers
def rot_matrix(axis, deg):
    r = math.radians(deg)
    c, s = math.cos(r), math.sin(r)
    if axis == "x":
        return [[1, 0, 0], [0, c, -s], [0, s, c]]
    if axis == "y":
        return [[c, 0, s], [0, 1, 0], [-s, 0, c]]
    return [[c, -s, 0], [s, c, 0], [0, 0, 1]]  # z


def mat_vec(m, v):
    return [m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
            m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
            m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]]


def elem_rotation(elem):
    """-> dict(mode 0=none/1=axis/2=euler, axis, angle, euler[3], origin[3] in 0..1, rescale)."""
    rot = elem.get("rotation")
    if not rot:
        return {"mode": 0, "axis": "y", "angle": 0.0, "euler": [0.0, 0.0, 0.0],
                "origin": [0.5, 0.5, 0.5], "rescale": False}
    org = rot.get("origin", [8, 8, 8])
    origin = [o * 0.0625 for o in org]  # CuboidModelElement.Deserializer: origin.mul(0.0625F)
    rescale = bool(rot.get("rescale", False))
    if "axis" in rot or "angle" in rot:
        return {"mode": 1, "axis": rot.get("axis", "y").lower(), "angle": float(rot.get("angle", 0)),
                "euler": [0.0, 0.0, 0.0], "origin": origin, "rescale": rescale}
    # EulerXYZRotation (CuboidRotation.java): rotationZYX(z, y, x) degrees
    return {"mode": 2, "axis": "y", "angle": 0.0,
            "euler": [float(rot.get("x", 0)), float(rot.get("y", 0)), float(rot.get("z", 0))],
            "origin": origin, "rescale": rescale}


def euler_matrix(e):
    """CuboidRotation.EulerXYZRotation: new Matrix4f().rotationZYX(zRad, yRad, xRad).
    joml rotationZYX = Rz * Ry * Rx (applied Rx first)."""
    x, y, z = (math.radians(a) for a in e)
    cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
    # Rz*Ry*Rx
    return [
        [cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx],
        [sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx],
        [-sy, cy * sx, cy * cx],
    ]


def apply_elem_rotation(point, rot):
    """FaceBakery.rotateVertexBy + CuboidRotation rescale: v' = origin + M * (s * (v - origin)),
    M = rotation (axis+angle or euler), s = per-axis rescale scales (CuboidRotation.computeRescale)."""
    if rot["mode"] == 0 or rot["mode"] == 2 and all(a == 0 for a in rot["euler"]):
        return point
    o = rot["origin"]
    v = [point[i] - o[i] for i in range(3)]
    if rot["mode"] == 1:
        M = rot_matrix(rot["axis"], rot["angle"])
    else:
        M = euler_matrix(rot["euler"])
    if rot["rescale"]:
        # CuboidRotation.computeRescale: scale_i = 1 / max|component| of M * axisUnit_i
        s = []
        for i in range(3):
            unit = [0.0, 0.0, 0.0]
            unit[i] = 1.0
            tv = mat_vec(M, unit)
            s.append(1.0 / max(abs(tv[0]), abs(tv[1]), abs(tv[2]), 1e-6))
        v = [v[i] * s[i] for i in range(3)]
    rv = mat_vec(M, v)
    return [rv[i] + o[i] for i in range(3)]


def default_face_uv(frm, to, facing):
    """FaceBakery.defaultFaceUV — uv rect (minU,minV,maxU,maxV) in 0..16 tile space
    when the model JSON face omits 'uv'."""
    fx, fy, fz = frm
    tx, ty, tz = to
    if facing == "down":
        return [fx, 16.0 - tz, tx, 16.0 - fz]
    if facing == "up":
        return [fx, fz, tx, tz]
    if facing == "north":
        return [16.0 - tx, 16.0 - ty, 16.0 - fx, 16.0 - fy]
    if facing == "south":
        return [fx, 16.0 - ty, tx, 16.0 - fy]
    if facing == "west":
        return [fz, 16.0 - ty, tz, 16.0 - fy]
    return [16.0 - tz, 16.0 - ty, 16.0 - fz, 16.0 - fy]  # east


def quadrant_of(deg):
    """Quadrant.parseJson (m264/com/mojang/math/Quadrant.java): 0/90/180/270 -> 0..3."""
    d = int(deg) % 360
    if d < 0:
        d += 360
    return {0: 0, 90: 1, 180: 2, 270: 3}[d]


def face_vertex_uv(uv, q, index):
    """CuboidFace.getU/getV + Quadrant.rotateVertexIndex. Returns (u,v) in 0..16 tile space."""
    src = (index + q) % 4
    minU, minV, maxU, maxV = uv
    u = minU if src in (0, 1) else maxU
    v = minV if src in (0, 3) else maxV
    return u, v


# ---------------------------------------------------------------- model resolution
_model_cache = {}


def resolve_model(path, depth=0):
    """-> dict {elements:[...], texmap:{}, translucent:bool, cross:bool, ok:bool} or None."""
    if path in _model_cache:
        return _model_cache[path]
    if depth > 12:
        return None
    data = load_model(path)
    if data is None:
        _model_cache[path] = None
        return None
    parent = data.get("parent")
    parent_res = resolve_model(strip_ns(parent), depth + 1) if parent else None

    # TextureSlots merge: root -> leaf, child overrides parent slots.
    texmap = {}
    chain = []
    cur = data
    while cur is not None:
        chain.append(cur)
        p = cur.get("parent")
        cur = load_model(strip_ns(p)) if p else None
    for m in reversed(chain):
        for k, v in (m.get("textures") or {}).items():
            texmap[k] = v

    # elements: leaf-most model that defines them (CuboidModel.geometry null -> parent's).
    elements = None
    for m in chain:
        if "elements" in m:
            elements = m["elements"]
            break

    translucent = False
    for m in chain:
        for v in (m.get("textures") or {}).values():
            if isinstance(v, dict) and v.get("force_translucent"):
                translucent = True

    out = {"texmap": texmap, "elements": elements or [], "translucent": translucent, "path": path}
    _model_cache[path] = out
    return out


def parse_element(elem, texmap):
    frm = [float(v) for v in elem.get("from", [0, 0, 0])]
    to = [float(v) for v in elem.get("to", [16, 16, 16])]
    rot = elem_rotation(elem)
    cross = rot["mode"] == 1 and rot["axis"] == "y" and abs(rot["angle"]) == 45.0
    faces_json = elem.get("faces", {})
    # UnbakedCuboidGeometry flat-element axis skip
    draw = {"X": True, "Y": True, "Z": True}
    if frm[0] == to[0]:
        draw["Y"] = draw["Z"] = False
    if frm[1] == to[1]:
        draw["X"] = draw["Z"] = False
    if frm[2] == to[2]:
        draw["X"] = draw["Y"] = False
    axis_of = {"down": "Y", "up": "Y", "north": "Z", "south": "Z", "west": "X", "east": "X"}
    faces = []
    for fname in FACE_ORDER:
        fdata = faces_json.get(fname)
        present = fdata is not None and draw[axis_of[fname]]
        if fdata is None:
            faces.append(None)
            continue
        if isinstance(fdata, str):
            texval = fdata
            tint, uv, q, cull = -1, None, 0, None
        else:
            texval = fdata.get("texture")
            tint = int(fdata.get("tintindex", -1))
            uv = fdata.get("uv")
            q = quadrant_of(int(fdata.get("rotation", 0)))
            c = fdata.get("cullface")
            cull = DIR_IDX[c] if c in DIR_IDX else None
        uv = [float(v) for v in uv] if uv else default_face_uv(frm, to, fname)
        tname, tforce = face_texture_name(texmap, texval)
        faces.append({
            "tex": tname, "force": tforce,
            "tint": tint, "uv": uv, "q": q, "cull": cull,
        })
    return {
        "from": frm, "to": to, "rot": rot, "faces": faces,
        "shade": elem.get("shade_direction_override"),
        "light": int(elem.get("light_emission", 0)),
        "cross": cross,
    }


def build_cross_quads(pelems):
    """Precompute diagonal quads for cross models: per element, per present face,
    FaceInfo vertex order (c264 FaceInfo.java), element rotation baked (0..1 units),
    per-vertex uv via CuboidFace.getU/getV + Quadrant.rotateVertexIndex."""
    quads = []
    for e in pelems:
        frm, to = e["from"], e["to"]
        mins = [v / 16.0 for v in frm]
        maxs = [v / 16.0 for v in to]
        for fi, fname in enumerate(FACE_ORDER):
            f = e["faces"][fi]
            if f is None:
                continue
            verts = []
            uvs = []
            for (ex, ey, ez) in FACE_INFO[fname]:
                p = [mins[0] if ex == "minX" else maxs[0],
                     mins[1] if ey == "minY" else maxs[1],
                     mins[2] if ez == "minZ" else maxs[2]]
                verts.append(apply_elem_rotation(p, e["rot"]))
                u, v = face_vertex_uv(f["uv"], f["q"], len(verts) - 1)
                uvs.append((u, v))
            quads.append({"verts": verts, "uvs": uvs, "tex": f["tex"], "force": f.get("force", False), "tint": f["tint"]})
    return quads


# ---------------------------------------------------------------- blockstate evaluation
def match_variant_key(key, props):
    """VariantSelector.predicate: all 'p=v' pairs (comma-separated) must equal."""
    if key == "":
        return 0
    n = 0
    for pair in key.split(","):
        if "=" not in pair:
            return -1
        k, v = pair.split("=", 1)
        if props.get(k) != v:
            return -1
        n += 1
    return n


def match_terms(terms_val, prop_val):
    """KeyValueCondition.Terms: 'a|b', '!a', legacy bool/int. Property passes if ANY
    term matches: (propVal == term) XOR negated."""
    if isinstance(terms_val, bool):
        terms_val = "true" if terms_val else "false"
    terms_val = str(terms_val)
    any_match = False
    for t in terms_val.split("|"):
        negated = t.startswith("!")
        tv = t[1:] if negated else t
        if tv == "":
            continue
        if (prop_val == tv) != negated:
            any_match = True
            break
    return any_match


def match_when(when, props):
    """Condition: KeyValueCondition map, or CombinedCondition {"AND"/"OR": [conds]}."""
    if when is None:
        return True
    if isinstance(when, list):
        return any(match_when(w, props) for w in when)
    if not isinstance(when, dict):
        return False
    if "AND" in when:
        return all(match_when(c, props) for c in when["AND"])
    if "OR" in when:
        return any(match_when(c, props) for c in when["OR"])
    for k, v in when.items():
        if k not in props:
            return False
        if not match_terms(v, props[k]):
            return False
    return True


def variant_value_to_parts(val):
    """BlockStateModel.Unbaked.CODEC: single variant or weighted list -> [(spec, weight)]."""
    if isinstance(val, list):
        return [(spec, int(spec.get("weight", 1))) for spec in val]
    return [(val, 1)]


def resolve_state(name, props):
    """-> (parts, note). parts = [(modelPath, x, y, z, uvlock, weight)]."""
    bs = load_blockstate(name)
    if bs is None:
        return [], "no blockstate json"
    variants = bs.get("variants")
    multipart = bs.get("multipart")
    if variants:
        best_key, best_n, best_val = None, -1, None
        for key, val in variants.items():  # JSON order; later key wins ties
            n = match_variant_key(key, props)
            if n >= 0 and n >= best_n:
                best_key, best_n, best_val = key, n, val
        if best_val is not None:
            return variant_value_to_parts(best_val), None
    if multipart:
        parts = []
        for sel in multipart:
            if match_when(sel.get("when"), props):
                apply = sel.get("apply")
                if apply is None:
                    continue
                for spec, w in variant_value_to_parts(apply):
                    parts.append((spec, w))
        if parts:
            return parts, None
        # MultiPartModel.selectModels returns an empty list when no selector matches
        # (e.g. wall up=false with no sides) -> empty baked model, renders nothing.
        # This is a valid resolved state (PartCount=0), not an error.
        return [], "EMPTY_OK"
    return [], "blockstate has neither variants nor multipart"


# ---------------------------------------------------------------- vanilla occlusion flags (FIDELITY GAP A)
# Extracted from the Mojang-mapped 26.4 source under SRC (m264 = server/common):
#   world/level/block/Blocks.java            — every registration: factory class(es) + Properties chain
#   world/level/block/state/BlockBehaviour.java
#       getShape default = Shapes.block()            (line ~319)
#       getOcclusionShape default = state.getShape   (line ~283)
#       propagatesSkylightDown = !isShapeFullBlock(getShape) && fluidState.isEmpty (line 403-405)
#       initCache: occlusionShape = canOcclude ? getOcclusionShape : Shapes.empty() (line ~514)
#   world/level/block/Block.java
#       shouldRenderFace (line 303-334): occluder = neighbor.getFaceOcclusionShape(dir.getOpposite());
#         occluder == Shapes.block() -> cull; neighbor.skipRendering -> cull; occluder empty -> render;
#         else cull iff Shapes.joinIsNotEmpty(state.getFaceOcclusionShape(dir), occluder, ONLY_FIRST).
#       isShapeFullBlock (line 90-97): shape == Shapes.block().
#   world/level/block/{HalfTransparentBlock,IceBlock,LeavesBlock,LiquidBlock,AirBlock}.java — skipRendering
#       / getRenderShape overrides.
# NOTE: Properties.isViewBlocking governs ENTITY view-blocking (isSuffocating default, BlockBehaviour.java
#       ~1046), NOT face culling — face culling is fully governed by the shape/skipRendering rules above.
def read_java(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def match_paren(txt, i):
    """txt[i] == '(' -> index of matching ')' or -1."""
    d = 0
    while i < len(txt):
        c = txt[i]
        if c == "(":
            d += 1
        elif c == ")":
            d -= 1
            if d == 0:
                return i
        i += 1
    return -1


def match_brace(txt, i):
    d = 0
    while i < len(txt):
        c = txt[i]
        if c == "{":
            d += 1
        elif c == "}":
            d -= 1
            if d == 0:
                return i
        i += 1
    return -1


def parse_block_ids():
    """BlockItemIds.java / BlockIds.java: CONST -> registry name.
    Forms: BlockItemId.create("name"[, item]), createSimpleColored("base") (ColorCollection),
    createSimpleCopper("base") (WeatheringCopperCollection), prefixWithState(...ByState("base",...))."""
    ids = {}
    colstate = {}  # collection CONST -> [fresh, exposed, weathered, oxidized] base names (ByState)
    for fn in ("BlockItemIds.java", "BlockIds.java"):
        txt = read_java(os.path.join(SRC_REFS, fn))
        for m in re.finditer(r'(\w+)\s*=\s*(?:[\w.]+\.)?create\w*\("([^"]+)"', txt):
            ids[m.group(1)] = m.group(2)
        bystate = dict(re.findall(r'(\w+)\s*=\s*new [\w.]*ByState<>\(\s*"([^"]+)"', txt))
        bystate_all = {}
        for m in re.finditer(r'(\w+)\s*=\s*new [\w.]*ByState<>\(([^)]*)\)', txt):
            strs = re.findall(r'"([^"]+)"', m.group(2))
            if strs:
                bystate_all[m.group(1)] = strs
        for m in re.finditer(r'(\w+)\s*=\s*(?:[\w.]+\.)?prefixWithState\s*\(', txt):
            pe = match_paren(txt, m.end() - 1)
            seg = txt[m.end():pe if pe > 0 else m.end() + 400]
            nm = re.search(r'"([^"]+)"', seg)
            if nm:
                ids[m.group(1)] = nm.group(1)
            else:
                for tok in re.findall(r'\b(\w+)\b', seg):
                    if tok in bystate_all:
                        ids[m.group(1)] = bystate_all[tok][0]
                        colstate[m.group(1)] = bystate_all[tok]
                        break
    return ids, colstate


def find_method_body(txt, meth):
    """Body of a method DEFINITION (skips calls: a '.' before the name)."""
    for m in re.finditer(r'\b%s\s*\(' % meth, txt):
        j = m.start() - 1
        while j >= 0 and txt[j] in " \t\r\n":
            j -= 1
        if j >= 0 and txt[j] == ".":
            continue
        pe = match_paren(txt, m.end() - 1)
        if pe < 0:
            continue
        k = pe + 1
        while k < len(txt) and txt[k] in " \t\r\n":
            k += 1
        if k < len(txt) and txt[k] == "{":
            be = match_brace(txt, k)
            if be >= 0:
                return txt[k:be + 1]
    return None


def scan_block_classes():
    """Every .java under world/level/block: extends link + shape/skip/render method bodies."""
    classes = {}
    for root, _dirs, files in os.walk(SRC_BLOCK):
        for fn in files:
            if not fn.endswith(".java"):
                continue
            name = fn[:-5]
            txt = read_java(os.path.join(root, fn))
            info = {"extends": None, "methods": {}, "text": txt}
            m = re.search(r'class\s+%s\b[^{]*?extends\s+([\w.]+)' % re.escape(name), txt)
            if m:
                info["extends"] = m.group(1).split(".")[-1]
            for meth in ("getShape", "getOcclusionShape", "skipRendering", "getRenderShape"):
                body = find_method_body(txt, meth)
                if body is not None:
                    info["methods"][meth] = body
            classes[name] = info
    return classes


def parse_blocks_java():
    """Blocks.java field -> (callname, args). Also field -> create("name") base."""
    txt = read_java(os.path.join(SRC_BLOCK, "Blocks.java"))
    create_names = {}
    for m in re.finditer(r'(\w+)\s*=\s*(?:[\w.]+\.)?create\w*\("([^"]+)"', txt):
        create_names[m.group(1)] = m.group(2)
    field_args = {}
    pat = re.compile(
        r'public static final [^=;]+?\s+(\w+)\s*=\s*((?:[\w.]+\.)?register(?:LegacyStair|Stair|Slab|Wall|Blocks)?'
        r'|(?:[\w.]+\.)?zipMap)\s*\(')
    for m in pat.finditer(txt):
        field, callname = m.group(1), m.group(2)
        pe = match_paren(txt, m.end() - 1)
        if pe >= 0:
            field_args[field] = (callname, txt[m.end():pe])
    return create_names, field_args


def resolve_call_names(callname, args, ids, create_names, field_args, depth=0, colstate=None):
    """Registered block names for one register*/registerBlocks/zipMap statement."""
    colstate = colstate or {}
    if callname.endswith("registerBlocks") or callname.endswith("zipMap"):
        m = re.search(r'(?:BlockItemIds|BlockIds)\.(\w+)', args)
        base = ids.get(m.group(1)) if m else None
        if base is None:
            m2 = re.match(r'\s*(\w+)', args)
            if m2:
                base = create_names.get(m2.group(1))
                if base is None and m2.group(1) in field_args and depth < 3:
                    cn, cargs = field_args[m2.group(1)]
                    sub = resolve_call_names(cn, cargs, ids, create_names, field_args, depth + 1, colstate)
                    base = sub[0] if sub else None
        if base is None:
            return []
        if "ColorCollection" in callname:
            return [c + "_" + base for c in DYE_COLORS]
        # WeatheringCopperCollection: ByState(unaffected, exposed, weathered, oxidized) bases;
        # names = state prefix + base, e.g. copper_block -> copper_block, exposed_copper,
        # weathered_copper, oxidized_copper (+ waxed_ variants). WeatheringCopperCollection.java:23-24,130.
        if m and m.group(1) in colstate:
            bases = colstate[m.group(1)]
            names = [COPPER_PREFIXES[i] + bases[i] for i in range(min(4, len(bases)))]
            return names + ["waxed_" + n for n in names]
        return [waxed + p + base for waxed in ("", "waxed_") for p in COPPER_PREFIXES]
    names = []
    for m in re.finditer(r'(?:BlockItemIds|BlockIds)\.(\w+)', args):
        if m.group(1) in ids:
            names.append(ids[m.group(1)])
    return names


HELPER_CLASSES = (("registerLegacyStair", "StairBlock"), ("registerStair", "StairBlock"),
                  ("registerSlab", "SlabBlock"), ("registerWall", "WallBlock"))


def resolve_call_classes(args, callname=""):
    """Factory class(es) named in a registration: `new X(` / `X::new`.
    Helper calls (registerSlab(id, base) etc.) name the class themselves; default = Block."""
    cls = []
    for m in re.finditer(r'new\s+(\w+)\s*\(|(\w+)::new', args):
        c = m.group(1) or m.group(2)
        if c not in cls:
            cls.append(c)
    if not cls:
        for helper, klass in HELPER_CLASSES:
            if helper in callname or re.search(r'\b%s\s*\(' % helper, args):
                cls.append(klass)
                break
    return cls or ["Block"]


PROP_PATS = (("noOcclusion", r'\.noOcclusion\(\)'), ("noCollision", r'\.noCollision\(\)'),
             ("dynamic", r'\.dynamicShape\(\)'), ("liquid", r'\.liquid\(\)'),
             ("air", r'\.air\(\)'), ("replaceable", r'\.replaceable\(\)'))


def resolve_call_props(args, field_args, skip_field=None, depth=0):
    """Properties chain flags. ofFullCopy/ofLegacyCopy(BASE) merges BASE's own chain
    (registerStair/registerSlab/registerWall pass the base block as 2nd arg)."""
    props = set()
    for key, pat in PROP_PATS:
        if re.search(pat, args):
            props.add(key)
    if depth < 3:
        for m in re.finditer(r'\b(\w+)\b', args):
            f = m.group(1)
            if f in field_args and f != skip_field:
                props |= resolve_call_props(field_args[f][1], field_args, f, depth + 1)
    return props


def chain_of(cls, classes):
    out, seen = [], set()
    cur = cls
    while cur and cur not in seen:
        seen.add(cur)
        out.append(cur)
        if cur == "BlockBehaviour":
            break
        cur = classes.get(cur, {}).get("extends")
    return out


AABB_NUM = re.compile(r'-?\d+(?:\.\d+)?[Ff]?')


def parse_aabbs(text):
    boxes = []
    for m in re.finditer(r'new AABB\(([^)]*)\)', text):
        nums = [float(x.rstrip("Ff")) for x in AABB_NUM.findall(m.group(1))]
        if len(nums) >= 6:
            boxes.append(nums[:6])
    return boxes


def touch_mask(boxes):
    """MCDIR-order face planes an AABB set reaches: 1=down 2=up 4=north 8=south 16=west 32=east.
    north = -Z, south = +Z, west = -X, east = +X (net.minecraft.core.Direction)."""
    mask = 0
    eps = 1e-3
    for b in boxes:
        x1, y1, z1, x2, y2, z2 = b
        if max(x1, y1, z1, x2, y2, z2) > 1.5:  # 0..16 block space -> 0..1
            x1, y1, z1, x2, y2, z2 = [v / 16.0 for v in b]
        if y1 <= eps:
            mask |= 1
        if y2 >= 1 - eps:
            mask |= 2
        if z1 <= eps:
            mask |= 4
        if z2 >= 1 - eps:
            mask |= 8
        if x1 <= eps:
            mask |= 16
        if x2 >= 1 - eps:
            mask |= 32
    return mask


def classify_shape(body, file_text):
    """-> (kind, union touchmask). kind: full / empty / partial.
    full/empty only for a whole-body simple return (SlabBlock switches half->DOUBLE->Shapes.block()
    is a partial per-state shape). partial: union of every `new AABB(...)` literal in the shape
    method + defining class file (Slab/Stair/Wall keep their shapes in static SHAPE_* fields)."""
    norm = re.sub(r'\s+', ' ', body).strip()
    if re.fullmatch(r'\{\s*return\s+Shapes\.block\(\)\s*;\s*\}', norm):
        return "full", 0x3F
    if re.fullmatch(r'\{\s*return\s+Shapes\.empty\(\)\s*;\s*\}', norm):
        return "empty", 0
    boxes = parse_aabbs(body) + parse_aabbs(file_text)
    return "partial", touch_mask(boxes) if boxes else 0


DYN_PATS = ("state.getValue", "state.is(", "level.getBlockState", "neighborState",
            "connections", "apply(state", "context.")


def body_dynamic(body):
    return any(p in body for p in DYN_PATS)


def skip_category(chain, classes):
    """Nearest skipRendering override in the class chain -> category (GCBStateSkip bits 0-2)."""
    for c in chain:
        m = classes.get(c, {}).get("methods", {})
        if "skipRendering" not in m:
            continue
        b = m["skipRendering"]
        if "FACE_OCCLUDING_ICE_BLOCKS" in b:
            return 2  # IceBlock.java:32-34 — neighbor in BlockTags.FACE_OCCLUDING_ICE_BLOCKS
        if "instanceof LeavesBlock" in b:
            return 3  # LeavesBlock.java:46-48 — !cutoutLeaves && neighbor is LeavesBlock
        if "getFluidState().is(this.fluid)" in b:
            return 4  # LiquidBlock.java:117-119 — same fluid
        if "neighborState.is(this)" in b:
            return 1  # HalfTransparentBlock.java:19-21 — same block (glass/pane)
        norm = re.sub(r'\s+', ' ', b)
        if "return false" in norm or "super.skipRendering" in norm:
            return 0  # BlockBehaviour default / pure super delegation
        return 5
    return 0


def dyn_family(chain):
    """Same-family dynamic culling group (GCBStateSkip bits 3-5)."""
    for c in chain:
        if "FenceGate" in c:
            return 5
        if "Pane" in c:
            return 1
        if "Fence" in c:
            return 2
        if "Wall" in c:
            return 3
        if "Bars" in c:
            return 4
        if "Stair" in c:
            return 7
    return 0


def build_block_info(cls_list, props, classes):
    info = {"can_occlude": not ("noOcclusion" in props or "noCollision" in props),
            "fluid": ("liquid" in props or "air" in props),
            "dyn_prop": "dynamic" in props,
            "shape": "full", "mask": 0x3F, "dyn": False,
            "invisible": False, "leaves": False, "skip": 0, "fam": 0,
            "_shape_body": None, "_shape_src": ""}
    chain0 = chain_of(cls_list[0], classes)
    for cls in cls_list:
        chain = chain_of(cls, classes)
        if "LeavesBlock" in chain:
            info["leaves"] = True
        if not info["invisible"]:
            for c in chain:
                body = classes.get(c, {}).get("methods", {}).get("getRenderShape")
                if body and "INVISIBLE" in body:
                    info["invisible"] = True
                    break
        for c in chain:
            m = classes.get(c, {}).get("methods", {})
            body = m.get("getOcclusionShape")
            # BlockBehaviour.getOcclusionShape default is a pure delegation to getShape (~:283)
            if body and "getShape" in body and not re.search(r'Shapes\.|AABB', body):
                body = None
            if not body:
                body = m.get("getShape")
            if body:
                kind, mask = classify_shape(body, classes[c]["text"])
                info["shape"], info["mask"] = kind, mask
                info["dyn"] = body_dynamic(body)
                info["_shape_body"], info["_shape_src"] = body, classes[c]["text"]
                break
    info["skip"] = skip_category(chain0, classes)
    info["fam"] = dyn_family(chain0)
    return info


def state_shape_mask(info, props):
    """Per-state touch mask: when the shape method switches on a property whose value matches
    a case label (SlabBlock: half=top/bottom/double -> SHAPE_TOP/SHAPE_BOTTOM/Shapes.block()),
    use that branch's mask; else the class union."""
    body = info.get("_shape_body")
    if not body or info["shape"] != "partial":
        return info["mask"]
    cases = dict(re.findall(r'case\s+(\w+)\s*->\s*(SHAPE_\w+|Shapes\.block\(\))', body))
    if not cases:
        return info["mask"]
    fmap = {}
    for m in re.finditer(r'(SHAPE_\w+)\s*=\s*([^;]*);', info["_shape_src"]):
        boxes = parse_aabbs(m.group(2))
        if boxes:
            fmap[m.group(1)] = touch_mask(boxes)
    for pval in props.values():
        for label, target in cases.items():
            if pval.lower() == label.lower():
                if target == "Shapes.block()":
                    return 0x3F
                if target in fmap:
                    return fmap[target]
    return info["mask"]


# ---------------------------------------------------------------- header emission
def fmt_f(v):
    if v == int(v):
        return "%d.0f" % int(v)
    return repr(round(v, 6)) + "f"


def main():
    states = []  # (stateId, name, props)
    with open(DUMP, encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split("\t")
            if len(p) < 3:
                continue
            sid = int(p[0])
            name = strip_ns(p[2])
            props = {}
            if len(p) >= 4:
                i = p[3].find("[")
                if i >= 0 and p[3].endswith("]"):
                    for kv in p[3][i + 1:-1].split(","):
                        if "=" in kv:
                            k, v = kv.split("=", 1)
                            props[k] = v
            states.append((sid, name, props))

    textures = OrderedDict()  # name -> idx
    models = []       # FCBModel dicts + elem/quads appended to flat arrays
    elems_out = []    # FCBElement
    quads_out = []    # FCBCrossQuad
    parts_out = []    # FCBPart
    state_parts = []  # per stateId: (partCount, partStart)
    model_dedup = {}
    unresolved = []
    missing_tex = {}
    missing_model = {}
    n_resolved_states = 0

    for sid, name, props in states:
        parts_spec, note = resolve_state(name, props)
        base = name.split("[")[0]
        if not parts_spec and base in FLUID_BLOCKS:
            parts_spec = [({"model": "minecraft:block/" + base}, 1)]
            note = None
        if not parts_spec and note is None:
            note = "no parts resolved"
        part_refs = []
        for spec, weight in parts_spec:
            mp = strip_ns(spec.get("model", ""))
            if not mp:
                continue
            rm = resolve_model(mp)
            if rm is None:
                missing_model[mp] = missing_model.get(mp, 0) + 1
                continue
            pelems = [parse_element(e, rm["texmap"]) for e in rm["elements"]]
            is_cross = any(e["cross"] for e in pelems)
            if not pelems and not is_cross:
                # empty geometry (e.g. water/lava particle-only models) -> fluid if applicable
                if base in FLUID_BLOCKS:
                    rtype = 2
                else:
                    rtype = 3
                key = ("E", rtype, rm["translucent"])
            else:
                rtype = 1 if is_cross else 0
                key = ("M", rtype, rm["translucent"], json.dumps(
                    [{"f": e["from"], "t": e["to"], "r": e["rot"], "s": e["shade"], "l": e["light"],
                      "faces": e["faces"]} for e in pelems], sort_keys=True))
            if key not in model_dedup:
                mid = len(models)
                model_dedup[key] = mid
                elem_start = len(elems_out)
                quad_start = len(quads_out)
                if rtype == 1:
                    cq = build_cross_quads(pelems)
                    for q in cq:
                        quads_out.append(q)
                for e in pelems:
                    elems_out.append(e)
                models.append({"rt": rtype, "tr": 1 if rm["translucent"] else 0,
                               "n_elem": len(pelems) if rtype == 0 else 0,
                               "n_quad": len(quads_out) - quad_start if rtype == 1 else 0,
                               "elem_start": elem_start, "quad_start": quad_start})
            else:
                mid = model_dedup[key]
            part_refs.append((mid, quadrant_of(int(spec.get("x", 0))), quadrant_of(int(spec.get("y", 0))),
                              quadrant_of(int(spec.get("z", 0))), bool(spec.get("uvlock", False)), weight))
        start = len(parts_out)
        for (mid, x, y, z, uvl, w) in part_refs:
            parts_out.append((mid, x, y, z, 1 if uvl else 0, w))
        if note == "EMPTY_OK":
            # multipart evaluated, no selector matched -> empty model (PartCount=0),
            # exactly what MultiPartModel.selectModels produces. Resolved.
            n_resolved_states += 1
        elif not part_refs:
            unresolved.append((sid, name, note))
        else:
            n_resolved_states += 1
        state_parts.append((len(part_refs), start))

    # ---------------------------------------------------------------- VIS2 JOB D: translucent layer
    # ChunkSectionLayer.byTransparency (c264 .../renderer/chunk/ChunkSectionLayer.java:30-36):
    #   hasTranslucent -> TRANSLUCENT, else hasTransparent -> CUTOUT, else SOLID.
    # Per-face (cuboid/FaceBakery.java:38-49 computeMaterialTransparency): slot
    # force_translucent -> TRANSLUCENT directly; else the sprite pixel class over the face
    # uv rect (texture/SpriteContents.java:224-252: uv/16 -> px rect via floor/ceil, OR over
    # every unique frame; full 0..1 rect -> whole-sprite cached class, SpriteContents.java:83).
    # Pixel class (blaze3d/platform/NativeImage.java:490-505): alpha==0 -> hasTransparent,
    # 0<alpha<255 -> hasTranslucent. A state gets MCOF_TRANSLUCENT when ANY face of ANY
    # resolved part is translucent (vanilla buckets per quad; the mesher routes per state —
    # equivalent for glass/ice/slime/honey, coarser for mixed models like redstone dust).
    TEXDIR = "assets/minecraft/textures/"
    # main's local `z` is rebound by the part loop (`for (mid, x, y, z, uvl, w)`, the Z-quadrant
    # int) — reach the module-level jar ZipFile explicitly instead of closing over it.
    JARZ = main.__globals__["z"]
    _tile_cache = {}    # name -> (px, W, H, fw, fh, nfx, nfy, frames_idx|None)

    def _tile_geom(name):
        if name in _tile_cache:
            return _tile_cache[name]
        key = TEXDIR + name + ".png"
        if key not in JARZ.namelist():
            _tile_cache[name] = None
            return None
        im = Image.open(io.BytesIO(JARZ.read(key))).convert("RGBA")
        W, H = im.size
        fw, fh = W, H
        frames_idx = None
        mkey = key + ".mcmeta"
        if mkey in JARZ.namelist():
            try:
                anim = json.loads(JARZ.read(mkey).decode("utf-8")).get("animation")
                if anim:
                    fw = int(anim.get("width", fw)) or fw
                    fh = int(anim.get("height", fh)) or fh
                    raw = anim.get("frames")
                    if isinstance(raw, list):  # AnimationFrame records / plain ints
                        frames_idx = [int(fr["index"] if isinstance(fr, dict) else fr) for fr in raw]
            except Exception:
                pass
        if fw <= 0 or fh <= 0 or fw > W or fh > H:
            fw, fh = W, H
        g = (im.load(), W, H, fw, fh, max(1, W // fw), max(1, H // fh), frames_idx)
        _tile_cache[name] = g
        return g

    def _rect_has_translucent(px, W, H, x0, y0, x1, y1):
        """NativeImage.computeTransparency rect scan: any 0<alpha<255 pixel.
        Rect clamped to the strip image (mcmeta frame indices can exceed the grid)."""
        x0 = max(0, min(x0, W)); x1 = max(0, min(x1, W))
        y0 = max(0, min(y0, H)); y1 = max(0, min(y1, H))
        for yy in range(y0, y1):
            for xx in range(x0, x1):
                a = px[xx, yy][3]
                if a != 0 and a != 255:
                    return True
        return False

    _face_tr_cache = {}

    def face_translucent(tname, uv, force):
        """FaceBakery.computeMaterialTransparency -> bool (TRANSLUCENT layer?)."""
        if force:
            return True
        if not tname:
            return False
        ck = (tname, uv[0], uv[1], uv[2], uv[3])
        if ck in _face_tr_cache:
            return _face_tr_cache[ck]
        g = _tile_geom(tname)
        res = False
        if g:
            px, W, H, fw, fh, nfx, nfy, frames_idx = g
            u0, v0, u1, v1 = uv[0] / 16.0, uv[1] / 16.0, uv[2] / 16.0, uv[3] / 16.0
            if u0 == 0.0 and v0 == 0.0 and u1 == 1.0 and v1 == 1.0:
                # whole sprite incl. every strip cell (SpriteContents.java:83 cached class)
                res = _rect_has_translucent(px, W, H, 0, 0, nfx * fw, nfy * fh)
            else:
                x0 = int(math.floor(u0 * fw))
                y0 = int(math.floor(v0 * fh))
                x1 = min(int(math.ceil(u1 * fw)), fw)
                y1 = min(int(math.ceil(v1 * fh)), fh)
                if x0 < x1 and y0 < y1:
                    idxs = frames_idx if frames_idx else range(nfx * nfy)
                    for idx in idxs:
                        fx, fy = idx % nfx, idx // nfx
                        if _rect_has_translucent(px, W, H, fx * fw + x0, fy * fh + y0,
                                                 fx * fw + x1, fy * fh + y1):
                            res = True
                            break
        _face_tr_cache[ck] = res
        return res

    def state_is_translucent(si):
        nparts, start = state_parts[si]
        for pi in range(start, start + nparts):
            m = models[parts_out[pi][0]]
            for ei in range(m["elem_start"], m["elem_start"] + m["n_elem"]):
                for f in elems_out[ei]["faces"]:
                    if f and f["tex"] and face_translucent(f["tex"], f["uv"], f.get("force", False)):
                        return True
            for qi in range(m["quad_start"], m["quad_start"] + m["n_quad"]):
                q = quads_out[qi]
                if q["tex"]:
                    us = [t for (t, v) in q["uvs"]]
                    vs = [v for (t, v) in q["uvs"]]
                    if face_translucent(q["tex"], [min(us), min(vs), max(us), max(vs)],
                                        q.get("force", False)):
                        return True
        return False

    # ---------------------------------------------------------------- vanilla occlusion flags
    ids, colstate = parse_block_ids()
    classes = scan_block_classes()
    create_names, field_args = parse_blocks_java()
    block_info = {}
    for field, (callname, args) in field_args.items():
        names = resolve_call_names(callname, args, ids, create_names, field_args, colstate=colstate)
        if not names:
            continue
        cls_list = resolve_call_classes(args, callname)
        props = resolve_call_props(args, field_args, skip_field=field)
        for nm in names:
            if nm not in block_info:
                block_info[nm] = build_block_info(cls_list, props, classes)
    block_index = {n: i for i, n in enumerate(sorted(block_info))}

    state_flags = []   # per stateId: (flags, touchmask, blockIdx, skipByte)
    n_unmatched = 0
    unmatched_names = {}
    for sid, name, props in states:
        info = block_info.get(name)
        if info is None:
            n_unmatched += 1
            unmatched_names[name] = unmatched_names.get(name, 0) + 1
            # conservative default: solid full-cube occluder (BlockBehaviour.getShape default)
            state_flags.append((1 | 2, 0x3F, 0, 0))
            continue
        fluid = info["fluid"] or name in FLUID_BLOCKS
        flags = 0
        if info["can_occlude"]:
            flags |= 1    # MCOF_CAN_OCCLUDE
        shape = info["shape"]
        if shape == "full":
            flags |= 2    # MCOF_FULL
            mask = 0x3F
        elif shape == "empty":
            flags |= 128  # MCOF_EMPTY_SHAPE
            mask = 0
        else:
            flags |= 4    # MCOF_PARTIAL
            mask = state_shape_mask(info, props)
        if info["dyn"] or info["dyn_prop"]:
            flags |= 8    # MCOF_DYNAMIC
        if fluid:
            flags |= 16   # MCOF_FLUID
        if info["invisible"]:
            flags |= 32   # MCOF_INVISIBLE
        # propagatesSkylightDown = !isShapeFullBlock(getShape) && fluidState.isEmpty.
        # A partial-dyn state whose refined per-state mask is full (e.g. DOUBLE slab) has a
        # full shape for that state -> no skylight propagation.
        if shape != "full" and mask != 0x3F and not fluid:
            flags |= 64   # MCOF_SKY_DOWN (BlockBehaviour.java:403-405)
        skipb = (info["skip"] & 7) | (info["fam"] << 3) | (64 if info["leaves"] else 0)
        # VIS2 JOB D: ChunkSectionLayer.TRANSLUCENT routing bit (any translucent face).
        if state_is_translucent(len(state_flags)):
            flags |= 256  # MCOF_TRANSLUCENT
        state_flags.append((flags, mask, block_index.get(name, 0), skipb))

    # texture name table: collect from resolved models
    tex_idx = {}
    for e in elems_out:
        for f in e["faces"]:
            if f and f["tex"] and f["tex"] not in tex_idx:
                tex_idx[f["tex"]] = len(tex_idx)
    for q in quads_out:
        if q["tex"] and q["tex"] not in tex_idx:
            tex_idx[q["tex"]] = len(tex_idx)
    for mid, m in enumerate(models):
        pass
    # also faces of models referenced: iterate elems_out covers all cube models; quads cover cross.

    # VIS2 JOB B: fluid flowing sprites (FluidModel.java flowingMaterial / FluidRenderer.java
    # :295 sides + :152-166 flowing top). Fluids render procedurally so these never appear in
    # block-model JSON; appended AFTER collection so existing tex_idx values stay stable.
    # MCChunkMesher.cpp looks tiles up by key ("block/water_flow"/"block/lava_flow").
    for _t in ("block/water_flow", "block/lava_flow"):
        if _t not in tex_idx:
            tex_idx[_t] = len(tex_idx)

    def tref(name):
        if name is None:
            return "0xFFFF"
        if name not in tex_idx:
            missing_tex[name] = missing_tex.get(name, 0) + 1
            return "0xFFFF"
        return str(tex_idx[name])

    # ---------------------------------------------------------------- write header
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    L = []
    A = L.append
    A("// MCBlockModels.generated.h — GENERATED by Tools/build_block_models.py — do not edit by hand.")
    A("//")
    A("// Origin data (G:/minecraftunreal/mc264-data/client-26.4.jar):")
    A("//   assets/minecraft/blockstates/*.json  (variants + multipart, evaluated against each")
    A("//   state's property values from blockstatedump.tsv — live Paper 26.4 registry dump)")
    A("//   assets/minecraft/models/**/*.json    (#parent chains + #texture slot refs resolved)")
    A("// Semantics (G:/minecraftunreal/java-src/):")
    A("//   c264/net/minecraft/client/renderer/block/dispatch/BlockStateModelDispatcher.java (variants/multipart instantiate)")
    A("//   c264/net/minecraft/client/renderer/block/dispatch/VariantSelector.java (variant key matching)")
    A("//   c264/net/minecraft/client/renderer/block/dispatch/WeightedVariants.java (weighted variant lists)")
    A("//   c264/net/minecraft/client/renderer/block/dispatch/multipart/{Selector,Condition,CombinedCondition,KeyValueCondition}.java (when)")
    A("//   c264/net/minecraft/client/resources/model/cuboid/{CuboidModel,CuboidModelElement,CuboidFace,CuboidRotation,FaceBakery,UnbakedCuboidGeometry}.java")
    A("//   c264/net/minecraft/client/resources/model/sprite/{TextureSlots,Material,MaterialBaker}.java (#refs)")
    A("//   c264/net/minecraft/client/renderer/FaceInfo.java (quad vertex order)")
    A("//   m264/com/mojang/math/Quadrant.java (uv rotation vertex shift)")
    A("//   c264/net/minecraft/client/renderer/block/FluidModel.java (procedural fluid geometry)")
    A("// Occlusion flags (FIDELITY GAP A), from G:/minecraftunreal/java-src/m264/:")
    A("//   net/minecraft/world/level/block/Blocks.java (every registration: factory class + Properties chain)")
    A("//   net/minecraft/world/level/block/Block.java (shouldRenderFace :303-334, isShapeFullBlock :90-97)")
    A("//   net/minecraft/world/level/block/state/BlockBehaviour.java (getShape :319, propagatesSkylightDown :403-405, initCache :514)")
    A("//   net/minecraft/world/level/block/{HalfTransparentBlock,IceBlock,LeavesBlock,LiquidBlock,AirBlock}.java (skipRendering/getRenderShape)")
    A("#pragma once")
    A("")
    A("#include \"CoreMinimal.h\"")
    A("")
    A("namespace GMCBlockModels {")
    A("")
    A("// Direction order = net.minecraft.core.Direction (DOWN,UP,NORTH,SOUTH,WEST,EAST).")
    A("enum { MCDIR_DOWN = 0, MCDIR_UP = 1, MCDIR_NORTH = 2, MCDIR_SOUTH = 3, MCDIR_WEST = 4, MCDIR_EAST = 5, MCDIR_NONE = 255 };")
    A("// Render types. MCRT_FLUID: water/lava/bubble_column — jar model JSON geometry is empty")
    A("// (assets/minecraft/models/block/water.json); geometry is procedural (c264 FluidModel.java).")
    A("enum { MCRT_CUBE = 0, MCRT_CROSS = 1, MCRT_FLUID = 2, MCRT_VOID = 3 };")
    A("// Element rotation mode (CuboidRotation.java): none / single axis+angle / euler xyz.")
    A("enum { MCROT_NONE = 0, MCROT_AXIS = 1, MCROT_EULER = 2 };")
    A("")
    A("struct FCBFace")
    A("{")
    A("\tuint16 TexIdx;        // index into GCBTextureNames; 0xFFFF = no texture (void face)")
    A("\tfloat U0, V0, U1, V1; // uv rect in 0..16 tile space (model 'uv', else FaceBakery.defaultFaceUV tile bounds)")
    A("\tuint8 UVRot;          // Quadrant 0..3 = 0/90/180/270 deg (per-vertex uv shift: (i+UVRot)%4, CuboidFace.getU/getV)")
    A("\tint8 TintIndex;       // -1 = none (CuboidFace.NO_TINT)")
    A("\tuint8 Cullface;       // MCDIR_* or MCDIR_NONE (unculled quad)")
    A("\tuint8 bPresent;       // face exists after flat-element axis skip (UnbakedCuboidGeometry.bake)")
    A("};")
    A("")
    A("struct FCBElement")
    A("{")
    A("\tfloat From[3];        // 0..16 block units")
    A("\tfloat To[3];")
    A("\tuint8 RotMode;        // MCROT_NONE/AXIS/EULER")
    A("\tuint8 RotAxis;        // MCDIR index of axis for MCROT_AXIS (0=x,1=y,2=z use 0/1/2)")
    A("\tfloat RotAngle;       // degrees")
    A("\tfloat RotEuler[3];    // degrees, MCROT_EULER (rotationZYX)")
    A("\tfloat RotOrigin[3];   // 0..1 units (json origin * 0.0625)")
    A("\tuint8 bRescale;")
    A("\tuint8 ShadeOverride;  // MCDIR_* or MCDIR_NONE (shade_direction_override)")
    A("\tuint8 LightEmission;  // 0..15")
    A("\tFCBFace Faces[6];     // DOWN, UP, NORTH, SOUTH, WEST, EAST")
    A("};")
    A("")
    A("struct FCBCrossQuad")
    A("{")
    A("\tfloat Verts[12];      // 4 verts x (x,y,z), 0..1 units, element rotation baked (FaceInfo vertex order)")
    A("\tfloat UVs[8];         // per-vertex (u,v) in 0..16 tile space")
    A("\tuint16 TexIdx;")
    A("\tint8 TintIndex;")
    A("};")
    A("")
    A("struct FCBModel")
    A("{")
    A("\tuint8 RenderType;     // MCRT_*")
    A("\tuint8 Translucent;    // force_translucent anywhere in merged texture map (Material.java)")
    A("\tuint8 ElemCount;      // MCRT_CUBE elements")
    A("\tuint8 QuadCount;      // MCRT_CROSS quads (2 diagonal planes x faces)")
    A("\tuint32 ElemStart;     // index into GCBElems")
    A("\tuint32 QuadStart;     // index into GCBCrossQuads")
    A("};")
    A("")
    A("struct FCBPart")
    A("{")
    A("\tuint16 ModelIdx;")
    A("\tuint8 XRot, YRot, ZRot; // Variant.SimpleModelState quadrants 0..3")
    A("\tuint8 bUVLock;")
    A("\tuint16 Weight;        // weighted variant pick (WeightedVariants.java); 1 = always")
    A("};")
    A("")
    A("// Occlusion / culling flags (FCBState.Flags). Semantics: Block.shouldRenderFace")
    A("// (m264/net/minecraft/world/level/block/Block.java:303-334) + BlockBehaviour.java")
    A("// (getShape default Shapes.block() ~:319, propagatesSkylightDown :403-405,")
    A("//  initCache occlusionShape = canOcclude ? getOcclusionShape : Shapes.empty() ~:514).")
    A("enum {")
    A("\tMCOF_CAN_OCCLUDE = 1,   // Properties canOcclude (default true); noOcclusion()/noCollision() -> false")
    A("\tMCOF_FULL        = 2,   // occlusion shape == Shapes.block() (isShapeFullBlock, Block.java:90-97)")
    A("\tMCOF_PARTIAL     = 4,   // static non-full shape (AABB literals in getShape/getOcclusionShape)")
    A("\tMCOF_DYNAMIC     = 8,   // Properties.dynamicShape() or property/neighbor-dependent getShape")
    A("\tMCOF_FLUID       = 16,  // LiquidBlock factory or .liquid() property (Blocks.java WATER/LAVA/BUBBLE_COLUMN)")
    A("\tMCOF_INVISIBLE   = 32,  // getRenderShape == RenderShape.INVISIBLE (AirBlock, LiquidBlock)")
    A("\tMCOF_SKY_DOWN    = 64,  // propagatesSkylightDown = !isShapeFullBlock(getShape) && fluid empty (BlockBehaviour.java:403)")
    A("\tMCOF_EMPTY_SHAPE = 128, // Shapes.empty() occlusion shape")
    A("\tMCOF_TRANSLUCENT = 256  // VIS2 JOB D: any face of the state bakes to ChunkSectionLayer.TRANSLUCENT")
    A("                          // (FaceBakery.java:38-49: slot force_translucent, else sprite pixels with")
    A("                          //  0<alpha<255 in the face uv rect — NativeImage.java:490-505;")
    A("                          //  ChunkSectionLayer.byTransparency :30-36). Mesher routes these faces to the")
    A("                          //  semi-transparent second pass (alpha blending), like vanilla's TRANSLUCENT layer.")
    A("};")
    A("// TouchMask: face planes (MCDIR bits 1..32) the occlusion shape reaches — a FULL/PARTIAL")
    A("// neighbor culls this state's face on direction D only when its mask has D's bit set")
    A("// (Shapes.joinIsNotEmpty(faceShape, occluder) reduces to plane contact for axis-aligned shapes).")
    A("struct FCBState")
    A("{")
    A("\tuint16 PartCount;")
    A("\tuint16 Flags;        // MCOF_* above (VIS2 JOB D: bit 256 needs >8 bits)")
    A("\tuint8 TouchMask;     // MCDIR face-plane bits")
    A("\tuint32 PartStart;     // index into GCBParts")
    A("};")
    A("")
    A("// GCBStateSkip, per state: bits 0-2 = skipRendering category of the block whose face is")
    A("// rendered (Block.java:303-334 `neighborState.skipRendering` branch):")
    A("enum {")
    A("\tMCSKIP_NONE = 0,")
    A("\tMCSKIP_SAME_BLOCK = 1, // HalfTransparentBlock.java:19-21 — cull iff neighbor is the SAME block (glass)")
    A("\tMCSKIP_ICE = 2,        // IceBlock.java:32-34 — cull iff neighbor in BlockTags.FACE_OCCLUDING_ICE_BLOCKS")
    A("\tMCSKIP_LEAVES = 3,     // LeavesBlock.java:46-48 — cull iff neighbor block is a LeavesBlock (fancy leaves)")
    A("\tMCSKIP_SAME_FLUID = 4, // LiquidBlock.java:117-119 — cull iff neighbor fluid == this fluid")
    A("\tMCSKIP_CUSTOM = 5")
    A("};")
    A("// FACE_OCCLUDING_ICE_BLOCKS (jar data/minecraft/tags/block/face_occluding_ice_blocks.json):")
    A("//   minecraft:ice, minecraft:brittle_ice, minecraft:frosted_ice")
    A("// bits 3-5 = dynamic family (<< 3): same-family dynamic shapes connect -> cull")
    A("enum { MCFAM_NONE = 0, MCFAM_PANE = 1, MCFAM_FENCE = 2, MCFAM_WALL = 3, MCFAM_BARS = 4,")
    A("\tMCFAM_GATE = 5, MCFAM_OTHER = 6, MCFAM_STAIR = 7 };")
    A("// bit 6 = block class chain contains LeavesBlock (test data for MCSKIP_LEAVES).")
    A("")
    A("// Per-state block index (unique registered block name; for MCSKIP_SAME_BLOCK equality).")
    A("static const uint16 GCBStateBlock[] = {")
    for i in range(0, len(state_flags), 16):
        A("\t%s," % ", ".join(str(sf[2]) for sf in state_flags[i:i + 16]))
    A("};")
    A("")
    A("static const uint8 GCBStateSkip[] = {")
    for i in range(0, len(state_flags), 16):
        A("\t%s," % ", ".join(str(sf[3]) for sf in state_flags[i:i + 16]))
    A("};")
    A("")
    A("static const uint16 GCBNumTextures = %d;" % len(tex_idx))
    A("static const char* const GCBTextureNames[] = {")
    for name in sorted(tex_idx, key=lambda k: tex_idx[k]):
        A('\t"%s",' % name)
    A("};")
    A("")
    A("static const FCBModel GCBModels[] = {")
    for m in models:
        A("\t{ %d, %d, %d, %d, %d, %d }," % (m["rt"], m["tr"], m["n_elem"], m["n_quad"], m["elem_start"], m["quad_start"]))
    A("};")
    A("")
    A("static const FCBElement GCBElems[] = {")
    for e in elems_out:
        A("\t{ { %s, %s, %s }, { %s, %s, %s }, %d, %d, %s, { %s, %s, %s }, { %s, %s, %s }, %d, %d, %d, {" % (
            fmt_f(e["from"][0]), fmt_f(e["from"][1]), fmt_f(e["from"][2]),
            fmt_f(e["to"][0]), fmt_f(e["to"][1]), fmt_f(e["to"][2]),
            1 if e["rot"]["mode"] else 0,
            {"x": 0, "y": 1, "z": 2}[e["rot"]["axis"]] if e["rot"]["mode"] == 1 else 0,
            fmt_f(e["rot"]["angle"]),
            fmt_f(e["rot"]["euler"][0]), fmt_f(e["rot"]["euler"][1]), fmt_f(e["rot"]["euler"][2]),
            fmt_f(e["rot"]["origin"][0]), fmt_f(e["rot"]["origin"][1]), fmt_f(e["rot"]["origin"][2]),
            1 if e["rot"]["rescale"] else 0,
            DIR_IDX[e["shade"]] if e["shade"] in DIR_IDX else DIR_NONE,
            e["light"]))
        face_strs = []
        for f in e["faces"]:
            if f is None:
                face_strs.append("{ 0xFFFF, 0, 0, 0, 0, 0, 0, 0 }")
            else:
                face_strs.append("{ %s, %s, %s, %s, %s, %d, %d, %d, %d }" % (
                    tref(f["tex"]), fmt_f(f["uv"][0]), fmt_f(f["uv"][1]), fmt_f(f["uv"][2]), fmt_f(f["uv"][3]),
                    f["q"], f["tint"], f["cull"] if f["cull"] is not None else DIR_NONE, 1))
        A("\t\t%s } }," % ", ".join(face_strs))
    A("};")
    A("")
    A("static const FCBCrossQuad GCBCrossQuads[] = {")
    for q in quads_out:
        vs = ", ".join(fmt_f(v) for vert in q["verts"] for v in vert)
        uvs = ", ".join(fmt_f(u) + ", " + fmt_f(v) for u, v in q["uvs"])
        A("\t{ { %s }, { %s }, %s, %d }," % (vs, uvs, tref(q["tex"]), q["tint"]))
    A("};")
    A("")
    A("static const FCBPart GCBParts[] = {")
    for (mid, x, y, z, uvl, w) in parts_out:
        A("\t{ %d, %d, %d, %d, %d, %d }," % (mid, x, y, z, uvl, w))
    A("};")
    A("")
    A("// Indexed by block-state id (blockstatedump.tsv column 0, %d states)." % len(state_parts))
    A("static const FCBState GCBStates[] = {")
    for base in range(0, len(state_parts), 8):
        row = ", ".join("{ %d, %d, %d, %d }" % (c, state_flags[k][0], state_flags[k][1], s)
                        for k, (c, s) in enumerate(state_parts[base:base + 8], base))
        A("\t%s," % row)
    A("};")
    A("")
    A("FORCEINLINE const FCBModel* GCBModelOfPart(const FCBPart& P)")
    A("{")
    A("\treturn &GCBModels[P.ModelIdx];")
    A("}")
    A("")
    A("FORCEINLINE const FCBState* GCBStateOf(uint32 StateId)")
    A("{")
    A("\treturn (StateId < %d) ? &GCBStates[StateId] : nullptr;" % len(state_parts))
    A("}")
    A("")
    A("} // namespace GMCBlockModels")
    A("")

    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(L))

    # ---------------------------------------------------------------- summary
    print("states processed: %d (resolved %d, unresolved %d)" % (len(states), n_resolved_states, len(unresolved)))
    print("models resolved (deduped): %d" % len(models))
    print("elements emitted: %d, cross quads: %d, parts: %d" % (len(elems_out), len(quads_out), len(parts_out)))
    print("textures referenced: %d" % len(tex_idx))
    rt = {}
    for m in models:
        rt[m["rt"]] = rt.get(m["rt"], 0) + 1
    print("render types: %s (0=cube 1=cross 2=fluid 3=void)" % rt)
    fl = {}
    for (flags, mask, bidx, skipb) in state_flags:
        for bit, nm in ((1, "canOccl"), (2, "full"), (4, "partial"), (8, "dyn"),
                        (16, "fluid"), (32, "invis"), (64, "skyDown"), (128, "emptyShape"),
                        (256, "translucent")):
            if flags & bit:
                fl[nm] = fl.get(nm, 0) + 1
    print("occlusion flag stats (states): %s" % fl)
    print("blocks with java info: %d; states without registration match: %d %s"
          % (len(block_info), n_unmatched, sorted(unmatched_names)[:15]))
    if unresolved:
        print("unresolved states: %d" % len(unresolved))
        from collections import Counter
        reasons = Counter(n for _, _, n in unresolved)
        for r, c in reasons.most_common():
            print("  %4d x %s" % (c, r))
        print("  sample:", unresolved[:10])
    if missing_model:
        print("missing model jsons:", sorted(missing_model.items())[:20])
    if missing_tex:
        print("faces with unresolvable texture slot:", sorted(missing_tex.items())[:20])
    print("header: %s (%.1f KiB)" % (OUT, os.path.getsize(OUT) / 1024.0))


if __name__ == "__main__":
    main()
    # RULE (TASK-VIS3 2026-12-21): MCBlockModels.generated.h and mcatlas.png/MCAtlas.generated.h
    # belong together. The atlas packs textures in GCBTextureNames order; regenerating the model
    # header without repacking the atlas silently shifts every index (VIS2 16:20 run: 1271 textures
    # vs a 1232-texture atlas -> everything above index 122 drew the wrong picture). Always repack.
    import subprocess
    import sys as _sys
    _here = os.path.dirname(os.path.abspath(__file__))
    _rc = subprocess.call([_sys.executable, os.path.join(_here, "build_atlas.py")])
    if _rc != 0:
        print("build_atlas.py FAILED rc=%d — atlas is now out of sync with the model header!" % _rc)
        _sys.exit(_rc)