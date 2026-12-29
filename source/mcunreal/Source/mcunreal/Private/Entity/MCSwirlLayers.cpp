// Ports of EnergySwirlLayer.java:21-36 (gates in CreeperPowerLayer.java:19-26, WitherArmorLayer.java:20-27),
// BreezeWindLayer.java:24-38 and RenderTypes.java:720-743 (energySwirl / breezeWind offset transforms).
#include "Entity/MCSwirlLayers.h"

#include "Entity/MCVisualCtx.h" // MCVis_Part (the MCMobLayers pattern)

namespace
{
	// RenderTypes.java:737 / :725: OffsetTextureTransform(uOffset, vOffset) = translation matrix on the raw UV
	// (TextureTransform.java:41-42), so Java samples at (u + uOff, v + vOff) with v down. The project emits
	// UV = (u, 1 - v) (MCModelDraw.cpp:71) into a bottom-row-first texture (MCModelDraw.cpp:41), so Java's
	// v + vOff is V - vOff here: U += uOff, V -= vOff, on the vertices MCVis_Part just appended (from Begin on).
	// The "|a" shader wraps out-of-range UV with frac per pixel (MCChunkActor.cpp:277), so plain adding is enough.
	void Swirl_Offset(FMCItemMeshes& Out, const FString& Key, int32 Begin, float UOff, float VOff, const FColor& Tint) // the colour is set again without the light shading: EntityRenderPipelineVariant ENERGY_SWIRL and BREEZE_WIND have Lighting.NONE
	{
		FMCModelMesh& M = Out.FindOrAdd(Key);
		for (int32 i = Begin; i < M.P.Num(); ++i) { FVector2D& UV = M.UV[i]; UV.X += UOff; UV.Y -= VOff; M.C[i] = Tint; }
	}

	// EnergySwirlLayer.submit (:21-36) / BreezeWindLayer.submit (:32-33): pose the baked layer model and emit it
	// with the offset texture; card: key "|a", vertex alpha 255, light C.Light (neither type is emissive; both
	// pass lightCoords with useLightmap, RenderTypes.java:726, :738), lifted 0.0015 blocks.
	void Swirl_Emit(const FMCGearCtx& C, const char* Cl, const char* Ly, const FString& Tex, float UOff, float VOff, const FColor& Tint, bool bAdd, FMCItemMeshes& Out)
	{
		mcm::Model* M = C.Model(Cl, Ly); // CreeperPowerLayer.java:16 CREEPER_ARMOR, WitherArmorLayer.java:17 WITHER_ARMOR, BreezeWindLayer.java:21 BREEZE_WIND
		if (!M) return;
		M->setupAnim(C.S); // ModelFeatureRenderer.java:35 (extra layers are posed here, MCMobLayers.cpp:52)
		const FString Key = Tex + (bAdd ? TEXT("|g") : TEXT("|a")); // ENERGY_SWIRL blends ADDITIVE, BREEZE_WIND TRANSLUCENT
		const int32 Begin = Out.FindOrAdd(Key).P.Num(), T0 = Out.FindOrAdd(Key).T.Num();
		MCVis_Part(*M->root, C.Pose, Key, false, bAdd ? FVector2D(400, 400) : C.Light, Out, Tint, 255, 0.0015); // ENERGY_SWIRL is emissive: no light map (400 = full bright)
		if (!bAdd) { FMCModelMesh& W = Out.FindOrAdd(Key); const int32 NT = W.T.Num(); for (int32 i = T0; i + 2 < NT; i += 3) { const int32 A = W.T[i], B = W.T[i + 1], D = W.T[i + 2]; W.T.Append({ A, D, B }); } } // no back face culling
		// // card: vertex alpha 255, lift 0.0015
		Swirl_Offset(Out, Key, Begin, UOff, VOff, Tint);
	}
}

void MCGear_Swirl(const FMCGearCtx& C, FMCItemMeshes& Out)
{
	const float T = C.S.ageInTicks; // EnergySwirlLayer.java EnergySwirlLayer.java:22
	if (C.Type == TEXT("creeper"))
	{
		// CreeperPowerLayer.java:19-26: gate state.isPowered (:20, wire key at MCEntityRender.cpp:190),
		// xOffset = t * 0.01F (:25); texture :11 textures/entity/creeper/creeper_armor.png.
		// EnergySwirlLayer.java:29-32: uOffset = xOffset % 1, vOffset = t * 0.01 % 1, color -8355712 =
		// 0xFF808080 -> RGB 128 (0.5 grey), alpha byte 255 per the card.
		if (C.S.isPowered) Swirl_Emit(C, "CreeperModel", "creeper#armor", TEXT("mob/creeper/creeper_armor"),
			FMath::Fmod(T * 0.01f, 1.0f), FMath::Fmod(T * 0.01f, 1.0f), FColor(128, 128, 128, 255), true, Out);
	}
	else if (C.Type == TEXT("wither"))
	{
		// WitherArmorLayer.java:20-27: gate state.isPowered (:21; WitherBossRenderer.java:50 = health <= max / 2,
		// wired at MCMobStateF.cpp:52, :101), xOffset = Mth.cos(t * 0.02F) * 3.0F (:26); texture :12 wither_armor.png.
		// Offsets as EnergySwirlLayer.java:29: uOffset = xOffset % 1 (Java float % truncates, Fmod matches),
		// vOffset = t * 0.01 % 1; color -8355712 (:32).
		if (C.S.isPowered) Swirl_Emit(C, "WitherBossModel", "wither#armor", TEXT("mob/wither/wither_armor"),
			FMath::Fmod(mcm::Mth::cos(T * 0.02f) * 3.0f, 1.0f), FMath::Fmod(T * 0.01f, 1.0f), FColor(128, 128, 128, 255), true, Out);
	}
	else if (C.Type == TEXT("breeze"))
	{
		// BreezeWindLayer.java:24-38 (BreezeRenderer.java:16 adds it, no gate): breezeWind texture (:16, :32) with
		// uOffset = xOffset % 1, vOffset 0.0F (:32, :37 xOffset = t * 0.02F); tint -1 white
		// (OrderedSubmitNodeCollector.java:81 default for the 7-arg submitModel at BreezeWindLayer.java:33).
		Swirl_Emit(C, "BreezeModel", "breeze#wind", TEXT("mob/breeze/breeze_wind"),
			FMath::Fmod(T * 0.02f, 1.0f), 0.0f, FColor::White, false, Out);
	}
}