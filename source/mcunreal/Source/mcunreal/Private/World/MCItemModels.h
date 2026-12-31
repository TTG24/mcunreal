// MCItemModels.h: items as they look in a hand, on the ground, in a frame and in the menus.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelDraw.h"

class UProceduralMeshComponent;

enum class EMCItemContext : uint8 { None, ThirdPersonLeft, ThirdPersonRight, FirstPersonLeft, FirstPersonRight, Head, Gui, Ground, Fixed, OnShelf };

using FMCItemMeshes = TMap<FString, FMCModelMesh>; // key = png below Textures, "|t" suffix = translucent, "|a" = translucent with vertex alpha as opacity, "|s" = the same, both sides and through walls, "|g" = like "|a" but added to the picture (light), both sides; draw with MCWorldTextureMaterial

struct FMCPackItemState; // World/MCPackItems.h
struct FMCItemTints
{
	bool bFoil = false;                              // the shine of enchanted things
	int32 Dye = -1;
	bool bHasPotion = false; int32 PotionColor = -1;
	TArray<int32> FireworkColors;
	int32 Grass = -1;
	int32 Team = -1;
	int32 Cmd = -1;
	TArray<TPair<FString, int32>> BannerPatterns;
	int32 BaseColor = -1;
	FString Trim; TSharedPtr<struct FMCPackComps> Comps; // TRIM material without "minecraft:" and BLOCK_STATE: which of the game's own models the stack has (MCItemModels::ViewOf)
	TSharedPtr<FMCPackItemState> Pack;               // what item definitions of packs ask; null in the plain game
	bool Own() const { return Dye >= 0 || bHasPotion || BaseColor >= 0 || Pack || FireworkColors.Num() || BannerPatterns.Num(); } // its picture is another one than that of a plain item
};

namespace MCItemModels
{
	int32 IdOf(const FString& Name);            // "minecraft:beef" or "beef" -> registry id, -1 when unknown
	const FString& NameOf(int32 ItemId);
	// Items that look another way with some parts have a view of their own: "iron_helmet@=quartz", "bee_nest@=5", "copper_golem_statue@=star", "wolf_armor@=dyed". Id itself when none fits.
	int32 ViewOf(int32 Id, const FString& Trim, int32 Dye, const TSharedPtr<struct FMCPackComps>& Comps);
	bool UsesBlockLight(int32 ItemId, EMCItemContext Ctx, const FMCItemTints* Tint = nullptr);
	bool AskGlint(const FString& Key);          // a kept model with this "glint/..." section is seen in this picture: its shine goes on. false: build the model again
	void TickGlint();                           // once a picture, after everything was handed over
	bool HasFoil(int32 ItemId);                 // the default stack has the enchantment glint
	bool SpritePicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // "block/stone" or "item/apple"
	const TMap<FString, FIntRect>& SpriteRects(); // name -> place in Textures/mcitemsprites.png
	const uint8* SheetView(int32& W, int32& H); // the live sheet, BGRA top-down: the packs' pictures and the frames of now drawn in; MCItemIcon draws the icons from it
	int32 AnimAt(const FString& Tex, double U, double V); // the animated picture at a place of "mcitemsprites" (0..1 from the top) or the one a "pk/<namespace>/<path>" texture shows; -1 = it stands still
	int32 AnimState(int32 Index);       // changes with the pixels of that picture
	const uint8* AnimPixels(const FString& Tex); // the frame of now of an animated "pk/" picture, nullptr = none
	void TickSheet(int64 GameTick);     // once per game tick, beside MCAtlas_TickAnimations
	bool PackPicture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // "ns:item/x": a picture of the packs, or an animated one of the game: the first frame; its animation runs from now on
	void ReloadPackSheet();             // the packs changed: draw the sheet again and refill its world texture; called by MCItemIcon::ReloadPackTextures
	void SetPicture(const FString& Tex, int32 W, int32 H, const TArray<uint8>& BGRA); // the picture of a texture made at run time, for its glint
	bool IsSpecialGlint(int32 ViewId);  // compasses and the clock: their shine does not turn with them
	extern TMap<FString, TArray<FVector2D>>* DecalUV; // while set, Emit writes there where each corner lies on a sheet of paper laid round the block (for that shine on icons)
	FBox GuiBounds(int32 ItemId, const FMCItemTints* Tint); // of the icon of this stack, in blocks
	FBox Bounds(int32 ItemId, EMCItemContext Ctx); // in blocks, Y up
	FMCItemTints TintsOf(int32 Dye, bool bHasPotion, int32 PotionColor, const TArray<int32>& FireworkExplosion, bool bFoil = false, const TArray<TPair<FString, int32>>& BannerPatterns = TArray<TPair<FString, int32>>(), int32 BaseColor = -1);
	void Emit(int32 ItemId, EMCItemContext Ctx, const FMCPose& Pose, const FVector2D& Light, FMCItemMeshes& Out, const FVector& Origin = FVector::ZeroVector, uint8 Overlay = 255, const FMCItemTints* Tint = nullptr, int32 Seed = 0);
	void GlintModel(const mcm::ModelPart& Root, const FMCPose& P, const FString& Texture, uint8 Overlay, double Lift, FMCItemMeshes& Out, float Scale, bool bArmorGlint, const FVector& Origin = FVector::ZeroVector);
	// Creates one section per texture from First on, clears the rest up to Sections, returns the new count.
	int32 Upload(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Meshes, int32 Sections, int32 First = 0, const FVector* GpuAt = nullptr); // GpuAt: solid parts and shadows go to the common mesh of all things (Entity/MCGpuModels.h) at this place of the world
}

namespace MCSpecial
{
	void GlintItem(const FString& R, const FMCPose& P, FMCItemMeshes& Out, const FVector& Origin = FVector::ZeroVector, int32 PatternLayers = -1); // PatternLayers: banner patterns of a shield, -1 = a plain one
}
