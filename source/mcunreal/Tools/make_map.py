import unreal

# Create the MCUnreal default map: empty level, MC game mode set in world settings
el = unreal.EditorLevelLibrary
at = unreal.AssetToolsHelpers.get_asset_tools()

path = "/Game/L_Minecraft"
if unreal.EditorAssetLibrary.does_asset_exist(path):
    unreal.EditorAssetLibrary.delete_asset(path)

new_level = el.new_level(path)
unreal.EditorAssetLibrary.save_asset(path)
print("MAP_CREATED:", path, unreal.EditorAssetLibrary.does_asset_exist(path))