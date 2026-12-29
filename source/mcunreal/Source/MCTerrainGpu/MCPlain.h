// MCPlain.h: Performance Mode. The world drawn by a few small shaders of our own (Shaders/MCTerrain/MCPlain.usf) straight into the window; Unreal's scene renderer does not run at all. Blocks, water, creatures, items, the hand,
// chests, signs, name tags, cracks and particles are all there, only the way they are drawn is stripped down. Render/MCPlainView.cpp gathers a frame on the game thread, MCPlain_Render draws it.
#pragma once

#include "CoreMinimal.h"
#include "RHIFwd.h"

class UMaterialInterface; class UTexture; class FTextureResource; class FMCTerrainScene; class FMCModelScene; class FRHICommandListImmediate; class FViewport;

struct FMCPlainLook // what is left of a material
{
	FTextureResource* Tex = nullptr; uint32 Flags = 0; // MCPlain.usf PlainFlags
	float Cut = 0.1f; FVector4f Tint = FVector4f(1, 1, 1, 1); bool bClear = false, bTwoSided = true, bThrough = false; // bClear: blended, after everything solid; bThrough: also behind walls
};
MCTERRAINGPU_API bool MCPlain_Look(UMaterialInterface* M, FMCPlainLook& Out); // game thread; false: nothing Performance Mode draws (sky, clouds, stars)

struct FMCPlainVertex { FVector3f P; FVector2f UV; uint32 Color = 0xffffffff, Light = 0; }; // Color RGBA; Light: block | sky << 16, 0..240, above 300 = full light
struct FMCPlainDraw { FMCPlainLook Look; FMatrix44f Place; int32 First = 0, Num = 0, Order = 0; float Far = 0.0f; }; // Place: to Unreal units from the eye; First, Num: indices
struct FMCPlainBlocks { TSharedPtr<FMCTerrainScene, ESPMode::ThreadSafe> Scene; FVector Place; int32 Kinds = 0; bool bSorted = false; };
struct FMCPlainModels { TSharedPtr<FMCModelScene, ESPMode::ThreadSafe> Scene; FVector Place; int32 Order = 0; };
struct FMCPlainFrame
{
	FMatrix ToClip = FMatrix::Identity; FVector Eye = FVector::ZeroVector; FIntPoint Size = FIntPoint::ZeroValue; FTextureResource *Env = nullptr, *Sky = nullptr, *Atlas = nullptr; // ToClip: from Unreal units around the eye
	TArray<FMCPlainVertex> Verts; TArray<uint32> Indices; TArray<FMCPlainDraw> Draws; TArray<FMCPlainBlocks> Blocks; TArray<FMCPlainModels> Models;
};
extern MCTERRAINGPU_API bool GMCPlain; // game thread: this frame is drawn here
MCTERRAINGPU_API void MCPlain_Render(FRHICommandListImmediate& R, FRHITexture* Target, FMCPlainFrame& F);

// ---- the terrain, MCTerrainGpu.cpp; render thread ----
struct FMCPlainTerrain { FRHIShaderResourceView *Verts = nullptr, *Clusters = nullptr, *Visible = nullptr, *Blocks[16] = {}; FRHIBuffer* Args = nullptr; FVector4f Atlas; FIntVector Origin, Eye = FIntVector::ZeroValue; FVector3f Camera; FVector2f Fade; uint32 Kinds = 0; bool bSorted = false; };
void MCTerrain_PlainCull(class FRDGBuilder& G, const FMCPlainFrame& F);                                        // the lists of what is seen
void MCTerrain_PlainList(const FMCPlainBlocks& B, const FVector& Eye, TArray<FMCPlainTerrain>& Out);           // the draws
void MCTerrain_PlainDepth(FRDGBuilder& G, class FRDGTexture* Depth, const FMCPlainFrame& F);                   // what was hidden, for the next frame
FRHIBuffer* MCTerrain_Indices(); FRHIBuffer* MCModel_Indices(); static constexpr int32 GMCModelDraw = 16384;   // quads of one draw: their corners fit into 16 bit indices
// ---- the models, MCModelGpu.cpp ----
struct FMCPlainModel { FRHIShaderResourceView *Fixed = nullptr, *Fresh = nullptr, *Parts = nullptr, *Quads = nullptr; FVector3f Light0, Light1; int32 First = 0, Num = 0; FMCPlainLook Look; };
void MCModel_PlainList(const FMCPlainModels& M, TArray<FMCPlainModel>& Out);
