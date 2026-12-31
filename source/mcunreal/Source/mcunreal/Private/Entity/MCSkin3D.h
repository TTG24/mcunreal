// The outer layer of a player's skin (hat, jacket, sleeves, trousers) as raised pixels with sides instead of a flat box: the option "3D Skin Layers".
#pragma once

#include "CoreMinimal.h"

namespace mcm { struct PartDef; }

class FMCSkin3D // while it lives, models are drawn with the raised pixels of this skin
{
	const FString* Was; FString Mine;
public:
	FMCSkin3D(const FString& Texture, bool bNear = true); ~FMCSkin3D(); FMCSkin3D(const FMCSkin3D&) = delete; // Texture as below Textures: "mob/skins/skin/<hash>", "mob/player/slim/alex"; others change nothing
	static const mcm::PartDef& Of(const mcm::PartDef& D); // D itself, or the raised one, which stays for ever as D does
};
