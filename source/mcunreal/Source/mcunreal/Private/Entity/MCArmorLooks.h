// Armor / equipment looks, ported from the client's equipment json assets (assets/minecraft/equipment/*.json in client-26.4.jar)
// and the layer renderer: EquipmentLayerRenderer.renderLayers + getColorForLayer, HumanoidArmorLayer.usesInnerModel.
// The static table in MCArmorLooks.cpp holds every equipment asset from the jar, generated once from the json files.
#pragma once

#include "CoreMinimal.h"

struct FMCArmorLayer
{
	FString Texture;               // under Content/MCUnreal/Textures/mob, no .png; path rule: EquipmentClientInfo.Layer.getTextureLocation
	FColor Tint;                   // ARGB as drawn; A == 0 means MC skips the layer (EquipmentLayerRenderer.java:82)
	bool bPlayerTexture = false;   // use_player_texture: the elytra shows the player's own elytra or cape picture
	bool bTranslucent = false;     // all equipment layers draw with armorCutoutNoCull (EquipmentLayerRenderer.java:86)
};

// Layers of one equipment asset ("iron", "leather", "black_carpet", ...) for one LayerType
// ("humanoid", "humanoid_leggings", "humanoid_baby", "wings", "horse_body", "llama_body", ... — lower case as in
// EquipmentClientInfo.LayerType, EquipmentClientInfo.java:121-139). DyedColor = the item's DyedItemColor as ARGB,
// or -1 when the item has none (MC uses 0 for "no dye", EquipmentLayerRenderer.java:73,110).
void MCArmor_Layers(const FString& EquipmentAsset, const FString& LayerType, int32 DyedColor, TArray<FMCArmorLayer>& Out);

// True when the armor slot uses the inner (legs) model: HumanoidArmorLayer.usesInnerModel is slot == LEGS
// (HumanoidArmorLayer.java:87-89); slot names are EquipmentSlot.getName(), lower case ("legs", EquipmentSlot.java:14).
bool MCArmor_UsesInnerModel(const FString& Slot);

// Trim texture of a worn armour piece (EquipmentLayerRenderer.TrimTextureKey.getOrPrepareTexture, :119-134), as MCMob_Material takes it.
// Pattern and material may come from a data pack, their pictures and palettes and the armour's trim_overrides from a resource pack; the ready made
// "trims/<layertype>/<pattern>_<palette>" of Content/MCUnreal/Textures/mob serve as long as nothing of that is the case. LayerType is "humanoid"/"humanoid_leggings".
// Layers: the armour's own ones; a "decal" pattern shows only on their opaque pixels (RenderTypes.armorTrim).
FString MCArmor_TrimTexture(const FString& Asset, const FString& LayerType, const FString& Material, const FString& Pattern, const TArray<FMCArmorLayer>& Layers);

// Item name -> equipment asset id, e.g. "iron_chestplate" -> "iron", "" when the item is not armour.
// Humanoid armour: Items.java:1637-1695 via ArmorMaterials (leather/copper/chainmail/iron/gold/diamond/netherite);
// turtle_helmet -> turtle_scute (Items.java:1545), wolf_armor -> armadillo_scute (Items.java:1549),
// elytra (Items.java:1497,1504), saddle (Items.java:1472, Equippable.java:102), horse armor (Items.java:2337-2344),
// nautilus armor (Items.java:2561-2563).
FString MCArmor_AssetOfItem(const FString& ItemName);