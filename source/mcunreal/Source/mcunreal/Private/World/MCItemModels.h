// Item models baked by the 26.4 client (Tools/java/DumpItems.java -> Data/mcitemmodels.bin, Tools/build_item_sprites.py -> Textures/mcitemsprites.png):
// ItemStackRenderState.submit for the default stack of every item in every display context.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

class UProceduralMeshComponent;

enum class EMCItemContext : uint8 { None, ThirdPersonLeft, ThirdPersonRight, FirstPersonLeft, FirstPersonRight, Head, Gui, Ground, Fixed, OnShelf }; // ItemDisplayContext

using FMCItemMeshes = TMap<FString, FMCModelMesh>; // key = png below Textures, "|t" suffix = translucent, "|a" = translucent with vertex alpha as opacity, "|s" = the same, both sides and through walls, "|g" = like "|a" but added to the picture (light), both sides; draw with MCWorldTextureMaterial

struct FMCPackItemState; // World/MCPackItems.h
struct FMCItemTints // the stack's ItemTintSource inputs; CuboidItemModelWrapper.java:87-91 resolves one ARGB per source per frame
{
	bool bFoil = false;                              // hasFoil(): the enchantment glint over the icon
	int32 Dye = -1;                                  // DYED_COLOR 0xRRGGBB, -1 none (Dye.java:19 DyedItemColor.getOrDefault)
	bool bHasPotion = false; int32 PotionColor = -1; // POTION_CONTENTS custom_color (Potion.java:25-26, PotionContents.java:125-126); the effect-weighted colour needs the effect list, which the draw path does not carry
	TArray<int32> FireworkColors;                    // FIREWORK_EXPLOSION colors of the first explosion (Firework.java:26-48)
	int32 Grass = -1;                                // GrassColor.get(temperature, downfall) ARGB, -1 = baked default (GrassColorSource.java:27; vanilla items never pass a level, so the baked default stands)
	int32 Team = -1;                                 // owner team color ARGB, -1 none (TeamColor.java:21-31; no vanilla item model uses the team source)
	int32 Cmd = -1;                                  // CUSTOM_MODEL_DATA color at index 0, -1 none (CustomModelDataSource.java:25-30; pack models only)
	TArray<TPair<FString, int32>> BannerPatterns;    // BANNER_PATTERNS layers (pattern name without "minecraft:", DyeColor ordinal 0-15), BannerPatternLayers.java:88-89
	int32 BaseColor = -1;                            // BASE_COLOR component DyeColor ordinal, -1 none (DataComponents.java:326-328; shield item base, ShieldSpecialRenderer.java:52)
	FString Trim; TSharedPtr<struct FMCPackComps> Comps; // TRIM material without "minecraft:" and BLOCK_STATE: which of the game's own models the stack has (MCItemModels::ViewOf)
	TSharedPtr<FMCPackItemState> Pack;               // what item definitions of packs ask; null in the plain game
};

namespace MCItemModels
{
	int32 IdOf(const FString& Name);            // "minecraft:beef" or "beef" -> registry id, -1 when unknown
	const FString& NameOf(int32 ItemId);
	// The entry of the model that the components choose (SelectItemModel trim_material and block_state, ConditionalItemModel has_component dyed_color): "iron_helmet@=quartz",
	// "bee_nest@=5", "copper_golem_statue@=star", "wolf_armor@=dyed"; Id itself without such a component or for a view of another kind.
	int32 ViewOf(int32 Id, const FString& Trim, int32 Dye, const TSharedPtr<struct FMCPackComps>& Comps);
	bool UsesBlockLight(int32 ItemId, EMCItemContext Ctx, const FMCItemTints* Tint = nullptr);
	bool AskGlint(const FString& Key);          // a kept model with this "glint/..." section is seen in this picture: its shine goes on. false: build the model again
	void TickGlint();                           // once a picture, after everything was handed over
	bool HasFoil(int32 ItemId);                 // the default stack has the enchantment glint
	bool SpritePicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // one sprite of the baked models, "block/stone" or "item/apple"; when no item model uses it, the same name from the block atlas (mcatlas.png via GMCAtlas::GAtlasRects)
	const TMap<FString, FIntRect>& SpriteRects(); // name -> place in Textures/mcitemsprites.png
	const uint8* SheetView(int32& W, int32& H); // the live sheet, BGRA top-down: the packs' pictures and the frames of now drawn in; MCItemIcon draws the icons from it
	int32 AnimAt(const FString& Tex, double U, double V); // the animated picture at a place of "mcitemsprites" (0..1 from the top) or the one a "pk/<namespace>/<path>" texture shows; -1 = it stands still
	int32 AnimState(int32 Index);       // changes with the pixels of that picture
	const uint8* AnimPixels(const FString& Tex); // the frame of now of an animated "pk/" picture, nullptr = none
	void TickSheet(int64 GameTick);     // once per game tick, beside MCAtlas_TickAnimations
	bool PackPicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // "ns:item/x": a picture of the packs, or an animated one of the game: the first frame; its animation runs from now on
	void ReloadPackSheet();             // the packs changed: draw the sheet again and refill its world texture; called by MCItemIcon::ReloadPackTextures
	void SetPicture(const FString& Tex, int32 W, int32 H, const TArray<uint8>& BGRA); // the picture of a texture made at run time, for its glint
	bool IsSpecialGlint(int32 ViewId);  // FoilType.SPECIAL: compasses and the clock
	extern TMap<FString, TArray<FVector2D>>* DecalUV; // while set, Emit writes the uv3 of SheetedDecalTextureGenerator there for every vertex of the item pictures (GUI only)
	FBox GuiBounds(int32 ItemId, const FMCItemTints* Tint); // getModelBoundingBox of the icon of this stack, blocks
	FBox Bounds(int32 ItemId, EMCItemContext Ctx); // getModelBoundingBox: Minecraft axes, blocks
	FMCItemTints TintsOf(int32 Dye, bool bHasPotion, int32 PotionColor, const TArray<int32>& FireworkExplosion, bool bFoil = false, const TArray<TPair<FString, int32>>& BannerPatterns = TArray<TPair<FString, int32>>(), int32 BaseColor = -1); // wire fields -> FMCItemTints (definition MCItemModels::TintsOf in MCItemModels.cpp); Q337: the stack's own BANNER_PATTERNS / BASE_COLOR
	void Emit(int32 ItemId, EMCItemContext Ctx, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, const FVector& Origin = FVector::ZeroVector, uint8 Overlay = 255, const FMCItemTints* Tint = nullptr, int32 Seed = 0);
	// Seed = the position seed vanilla feeds ItemModelResolver.updateForTopItem (ShelfRenderer.java:47,53 seed = HashCommon.long2int(blockPos.asLong()), updateForTopItem(..., seed + slot));
	// it reaches ItemModel.update for SelectItemModel variant resolution (ItemModelResolver.java:64). The baked mcitemmodels.bin dump carries one resolved layer set per item + context, so the seed is a pass-through here.
	// Q316: a worn/held model's triangles a second time into "glint/<Texture with / -> _>|g", white, full light, uv unchanged;
	// Scale from TextureTransform.java:31-38, bArmorGlint picks enchanted_glint_armor.png vs enchanted_glint_item.png (ItemFeatureRenderer.java:16-17).
	void GlintModel(const mcm::ModelPart& Root, const FMCPose& P, const FString& Texture, uint8 Overlay, double Lift, FMCItemMeshes& Out, float Scale, bool bArmorGlint, const FVector& Origin = FVector::ZeroVector);
	// Creates one section per texture from First on, clears the rest up to Sections, returns the new count.
	int32 Upload(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Meshes, int32 Sections, int32 First = 0, const FVector* GpuAt = nullptr); // GpuAt: solid parts and shadows go to the common mesh of all things (Entity/MCGpuModels.h) at this place of the world
}

// Q316: the held shield/trident special model's glint (TridentSpecialRenderer.java:32-37, ShieldSpecialRenderer.java:54-66);
// declared here because MCSpecialBlocks.h is not edited by this card, defined as MCSpecial::GlintItem in MCSpecialBlocks.cpp.
namespace MCSpecial
{
	void GlintItem(const FString& R, const FMCPose& P, FMCItemMeshes& Out, const FVector& Origin = FVector::ZeroVector, int32 PatternLayers = -1); // PatternLayers: banner patterns of a shield, -1 = a plain one
	void SetItemBannerData(int32 ItemId, const TArray<TPair<FString, int32>>& Pats, int32 BaseColor); // Q337: per-stack BANNER_PATTERNS / BASE_COLOR feed, called by MCItemModels::Emit from the stack's FMCItemTints right before EmitItem (defined MCConnection.cpp, MCSpecialBlocks.h not edited by this card)
}
