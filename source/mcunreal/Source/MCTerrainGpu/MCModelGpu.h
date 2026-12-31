// MCModelGpu.h: everything that moves (mobs, dropped items, boats, particles, rain) in one component. The boxes of a model go to the graphics card once; per frame only a matrix, a tint and the light of each part do,
// and the card places, lights and grows them (Shaders/MCTerrain/MCModelVertexFactory.ush). One draw per texture instead of one component, one buffer and one draw per mob and layer.
#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "MCModelGpu.generated.h"

struct FMCGpuModelVertex { FVector3f P; uint32 N = 0; FVector2f UV; uint32 Color = 0xffffffff, Light = 0; };                 // fixed: model units, normal 3 x 8 bit; fresh: place from the origin, colour, light
struct FMCGpuModelPart { FVector4f X, Y, Z; uint32 Tint = 0xffffffff, Light = 0; float Lift = 0.0f; uint32 Pad = 0; };        // rows of the matrix from model units to Unreal units from the origin
struct FMCGpuModelFrame
{
	FVector Origin = FVector::ZeroVector; FVector3f Light0, Light1; // Unreal's axes
	TArray<int32> Before;                                           // realistic look: which part of the frame before each part was, -1 = none; empty = the same places as before if the number is the same
	TArray<FMCGpuModelPart> Parts; TArray<FMCGpuModelVertex> Fresh; bool bMobs = false; /* the layer of the mobs: its frame says whether there is an own body for the rays */ TArray<FMCGpuModelVertex> Me; /* only for the rays: the own body, which no other pass draws with the mobs */ TArray<FMCGpuModelVertex> Cut; /* only for the rays: pictures with holes, cut out along their pixels */ TArray<FVector3f> FreshBefore; // realistic look: where each fresh vertex was in the last frame; empty = they stood still
	TMap<UMaterialInterface*, FVector4f> Sheet;                     // ULTRA: where the picture of a material lies in the sheet of the skins (MCUltra.h)
	TMap<UMaterialInterface*, TArray<FUintVector2>> Quads;          // by material: first vertex | 0x80000000 for a fresh one, part
};
struct FMCModelGpuStats { int32 Parts = 0, Quads = 0, Draws = 0, Fixed = 0; };

UCLASS()
class MCTERRAINGPU_API UMCModelGpuComponent : public UPrimitiveComponent
{
	GENERATED_BODY()
public:
	UMCModelGpuComponent();
	int32 AddFixed(const TArray<FMCGpuModelVertex>& Quads); // four vertices a quad; returns the first vertex. For ever.
	void Show(FMCGpuModelFrame&& Frame);                     // once a frame; what is not in it is gone
	void SetLit(bool bLit, bool bShadow = true); bool bMoves = false; // bMoves: tells the engine how things move, against ghosts in the anti-aliasing
	// the realistic look: casts shadows; the materials must be those of MCLit.h. FMCGpuModelPart::Pad is the colour of the light then (MCTerrainGpu_LightColor), for fresh vertices bits 16-22 of Light
	FMCModelGpuStats Stats() const { return Last; } void Plain(struct FMCPlainFrame& F) const; // Performance Mode (MCPlain.h)

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& T) const override;
	virtual void BeginDestroy() override;
private:
	TSharedPtr<class FMCModelScene, ESPMode::ThreadSafe> Scene; int32 NumFixed = 0; FMCModelGpuStats Last;
};
