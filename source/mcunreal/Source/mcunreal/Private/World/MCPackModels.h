// MCPackModels.h — Q515 part 2: resource-pack model JSON read into finished quads, as the 26.4 client bakes them
// (CuboidModel.java deserializer, UnbakedCuboidGeometry.bake, FaceBakery.bakeQuad, ItemModelGenerator, ItemTransforms,
// ResolvedModel parent-chain rules). Part 1 keeps the json text in GMCServerPackModelJson (Net/MCServerPacks); part 3 draws.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h" // EMCItemContext

// Number of display contexts (EMCItemContext None..OnShelf = ItemDisplayContext ids 0-9, ItemDisplayContext.java:9-18).
static constexpr int32 MCPackMCtxCount = (int32)EMCItemContext::OnShelf + 1;

// One baked face quad (FaceBakery.bakeQuad, FaceBakery.java:76-115). P = 4 verts x 3, 0..1 block units
// (FaceBakery.java:133: corner select(from,to)/16, then the element rotation); U, V = 4 verts, 0..1 inside the
// texture (CuboidFace.getU/getV CuboidFace.java:18-24 divide the 0..16 uv rect by 16); Dir = final facing after the
// rotation, snapped to the closest axis (FaceBakery.calculateFacing :173-196), Direction ordinal in the MCDIR order
// DOWN, UP, NORTH, SOUTH, WEST, EAST (MCBlockRegistry.cpp:121-124); Tint = tintindex, -1 = none (CuboidFace.java:27);
// Emission = the element's light_emission 0..15 (CuboidModelElement.java:60-70); bShade = no shade_direction_override
// on the element, so the renderer shades by Dir (CuboidModelElement.java:75-87); bTranslucent = a fully transparent
// (alpha 0) pixel inside the uv rect (FaceBakery.computeMaterialTransparency :38-49 via sprite.isTransparent,
// ItemModelGenerator.java:270-272); Texture = the resolved texture slot value, lowercase "ns:path" below textures/.
struct FMCPackModel
{
	struct FQuad
	{
		uint8 Dir = 0;            // FaceBakery.java:112
		int8 Tint = -1;           // tintindex, -1 = untinted (CuboidFace.java:16,27)
		uint8 Emission = 0;       // light_emission 0..15 (CuboidModelElement.java:27,60-70)
		bool bTranslucent = false;
		bool bShade = true;       // false = shade_direction_override given (CuboidModelElement.java:75-87)
		float P[12] = {};         // 4 verts x x,y,z in 0..1 block units
		float U[4] = {};          // per-vertex u, 0..1 inside the texture
		float V[4] = {};          // per-vertex v, 0..1 inside the texture
		int8 Cull = -1, ShadeDir = -1; // blocks: the turned cullface; the element's shade_direction_override
		bool bForce = false;      // force_translucent
		float Part[4] = { 0, 0, 1, 1 }; // the piece of the texture the face shows, before it is turned: what its transparency is taken from
		FString Texture;          // resolved slot value "ns:path" below textures/, empty = the slot is missing (MaterialBaker logs and bakes the missing sprite)
	};

	TArray<FQuad> Quads;
	bool bAO = true;              // ambientocclusion of the topmost model that has it
	bool bBlockLight = true;      // the top gui_light lightLikeBlock(): default SIDE -> true (ResolvedModel.java:15,54-64; UnbakedModel.java:56-58; ModelBakery.java:194 usesBlockLight)

	// Per-context display transforms (ItemTransform.java:50-58): R = rotation degrees, T = translation (x0.0625,
	// clamped +-5), S = scale (clamped +-4); the first context entry present from the top of the parent chain wins
	// (ResolvedModel.findTopTransform :100-114). apply() order and the left-hand fix stay with the draw path
	// (ItemTransform.apply :19-41, MCItemModels.cpp:87-91 does the same).
	float R[MCPackMCtxCount][3];
	float T[MCPackMCtxCount][3];
	float S[MCPackMCtxCount][3];

	FMCPackModel() { for (int32 i = 0; i < MCPackMCtxCount; ++i) { R[i][0] = R[i][1] = R[i][2] = 0; T[i][0] = T[i][1] = T[i][2] = 0; S[i][0] = S[i][1] = S[i][2] = 1; } } // ItemTransform.NO_TRANSFORM (ItemTransform.java:17)
};

// Find the finished model for a model id ("ns:path" or "path", Identifier.parse). Pack models come from
// GMCServerPackModelJson; a parent no pack has falls back to the built-in item/generated, item/handheld and
// block/cube shapes (ItemModelGenerator.java:25; the vanilla flat-item templates, ModelTemplates.java:214,216).
// Cached; MCPackModels_Clear empties the cache when the packs change. A broken or missing model logs once and
// gives nullptr (the Java load error log, ModelManager.java:162-164). Positions run 0..1, U, V 0..1 in the texture.
const FMCPackModel* MCPackModel_Find(const FString& Id);

// The same for a block state: turned by quarter turns X, Y, Z (Variant.SimpleModelState), with uvlock. Not cached. False = broken or missing.
bool MCPackModel_BakeBlock(const FString& Id, int32 X, int32 Y, int32 Z, bool bUvLock, FMCPackModel& Out);
TSet<FString> MCPackModels_Changed(); // every model id a pack changes, itself or through a parent

// Drop the model cache and the logged-once set; called by FMCGMCServerPacks::ApplyPackTextures (MCServerPacks.cpp).
void MCPackModels_Clear();