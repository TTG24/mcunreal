// Q280: the enchantment glint scroll offsets of TextureTransform.java:31-38 (setupGlintTexturing),
// driven by options.glintSpeed (MCOptions.cpp:50, Options.java:872-879).
#pragma once
#include "CoreMinimal.h" // int64 (UE global typedef, CoreTypes.h)

struct FMCGlintState
{
	float O0 = 0.0F, O1 = 0.0F; // layerOffset0 / layerOffset1, both [0,1) (TextureTransform.java:35-36)
};

// The three glint scales of TextureTransform.java:13-15; the item one is the 8.0 multiplier of :33.
namespace MCGlintScale
{
	inline constexpr float Item = 8.0F;   // GLINT_TEXTURING (:13)
	inline constexpr float Entity = 0.5F; // ENTITY_GLINT_TEXTURING (:14)
	inline constexpr float Armor = 0.16F; // ARMOR_ENTITY_GLINT_TEXTURING (:15)
}

void MCGlint_Offsets(int64 NowMs, FMCGlintState& Out); // NowMs = Util.getMillis(), see TextureTransform.java:33