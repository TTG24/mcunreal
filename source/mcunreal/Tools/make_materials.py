"""Create the MCUnreal chunk materials in the editor:
  /Game/MC/M_ChopBlock  — unlit, alpha-masked, atlas texture x vertex color (baked light/tint/AO)
  /Game/MC/M_ChopLiquid — unlit, translucent, same wiring (water/lava/glass)

Run: UnrealEditor-CMD MCUnreal.uproject -run=pythonscript -script=tools/make_materials.py
"""
import unreal

mel = unreal.MaterialEditingLibrary
at = unreal.AssetToolsHelpers.get_asset_tools()


def get_or_create(path, name, factory=unreal.MaterialFactoryNew):
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        return unreal.EditorAssetLibrary.load_asset(path)
    return at.create_asset(name, "/Game/MC", unreal.Material, factory())


def wire(mat, liquid_opacity=None):
    # Fresh graph: AtlasTex (texture parameter) * VertexColor -> Base Color
    try:
        mel.delete_all_material_expressions(mat)
    except Exception:
        for e in mel.get_material_expressions(mat):
            try:
                mel.delete_material_expression(mat, e)
            except Exception:
                pass

    tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureObjectParameter, -400, 0)
    tex.set_editor_property("parameter_name", "AtlasTex")
    vc = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -400, 200)
    mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 0)

    mel.connect_material_expressions(tex, "TextureSample", mul, "A")
    mel.connect_material_expressions(vc, "Color", mul, "B")
    mel.connect_material_property(mul, "Output", unreal.MaterialProperty.MP_BASE_COLOR)

    if liquid_opacity is not None:
        # UMaterial.Opacity is protected in 5.9 — drive the Opacity property with a constant instead.
        const = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 200)
        const.set_editor_property("r", liquid_opacity)
        mel.connect_material_property(const, "Output", unreal.MaterialProperty.MP_OPACITY)
    return tex, mul


def build(path, name, blend, two_sided, opacity=None):
    mat = get_or_create(path, name)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("blend_mode", blend)
    mat.set_editor_property("two_sided", two_sided)
    if opacity is not None:
        wire(mat, liquid_opacity=opacity)
    else:
        wire(mat)
    try:
        mat.validate_sources()
    except Exception:
        pass
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("MATERIAL_OK:", path, "blend=", blend, "two_sided=", two_sided)
    return mat


try:
    m_block = build("/Game/MC/M_ChopBlock", "M_ChopBlock", unreal.BlendMode.BLEND_MASKED, True)
    m_liq = build("/Game/MC/M_ChopLiquid", "M_ChopLiquid", unreal.BlendMode.BLEND_TRANSLUCENT, True, opacity=0.82)
    print("MAKE_MATERIALS_DONE")
except Exception:
    import traceback
    traceback.print_exc()
    print("MAKE_MATERIALS_FAILED")