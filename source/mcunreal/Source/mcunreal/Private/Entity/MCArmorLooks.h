// MCArmorLooks.h: the pictures that armour, saddles, carpets and wings put on a creature, also those of resource packs, and the trims on them.
#pragma once
#include "CoreMinimal.h"

struct FMCArmorLayer { FString Texture; FColor Tint; bool bPlayerTexture = false, bTranslucent = false; }; // Texture: below Textures/mob; Tint: with alpha 0 the layer is not drawn; bPlayerTexture: wings can show the picture of the player

void MCArmor_Layers(const FString& Asset, const FString& Sort, int32 Dyed, TArray<FMCArmorLayer>& Out); // Asset "iron", "black_carpet"; Sort "humanoid", "humanoid_leggings", "horse_body" ...; Dyed: -1 without a dye
FString MCArmor_TrimTexture(const FString& Asset, const FString& Sort, const FString& Material, const FString& Pattern, const TArray<FMCArmorLayer>& Layers); // Layers: those of the armour, some patterns only show on top of them
FString MCArmor_AssetOfItem(const FString& Item); // "iron_chestplate" -> "iron"; empty: nothing to wear
inline bool MCArmor_UsesInnerModel(const FString& Slot) { return Slot == TEXT("legs"); }
