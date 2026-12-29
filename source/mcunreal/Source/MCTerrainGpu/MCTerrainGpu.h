// MCTerrainGpu.h: draws all chunks with one component. The faces lie packed in the memory of the graphics card, a compute pass picks what is seen and one indirect draw per memory block draws it. Nothing of a
// mesh stays in ordinary memory, and the processor does not look at the columns again after the upload. Layout and design: Shaders/MCTerrain.ush, dev/results/plan-128.md.
#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"
#include "MCTerrainFaces.h"
#include "MCTerrainGpu.generated.h"

struct FMCGpuVertex { uint32 PosXY = 0, PosZLight = 0, UV = 0, Color = 0; };            // MCUnpackVertex
struct FMCGpuCluster { uint32 A[4] = {}; uint32 B[4] = {}; };                            // MCUnpackCluster; A[2]: the first face, counted from the start of the column until the upload
struct FMCGpuColumn { TArray<FMCGpuQuad> Quads; uint32 Half = 0; /* of the tables, MCTerrainFaces.h */ TArray<FMCGpuCluster> Clusters; int32 WaterQuads = 0, WaterClusters = 0, GlassQuads = 0, GlassClusters = 0; bool bWet = false; }; // bWet: a ground column whose partner brings water (mc.test.water); made by a worker, moved to the card, then gone. The four numbers: only what MCTerrainGpu_PackClear makes, water first, then glass, then the orders
struct FMCGpuSourceVertex { FVector3f Pos; FVector2f UV; FColor Color; uint8 BlockLight, SkyLight; uint8 LightColor = 0; }; // Pos: x, z in 1/16 block from the column's corner, y in 1/16 block of the world; UV with the first row on top

struct FMCGpuStats { int64 VertexBytes = 0, TotalBytes = 0; int32 Columns = 0, Clusters = 0, Quads = 0, Pools = 0, Drawn = 0, Refused = 0, Waiting = 0, Closed = 0; int64 FreeBytes = 0; int32 WaterColumns = 0, GlassColumns = 0; }; // Refused: columns that found no room; FreeBytes: in the open pools

struct FMCVideoMemory { int64 Total = 0, Used = 0, Budget = 0; }; // bytes: of the card, of this program, and what Windows grants this program now. Total 0 = not known
MCTERRAINGPU_API FMCVideoMemory MCVideoMemory(); // game thread; asks at most twice a second

// The colour of the block light in 7 bits (0 = the ordinary warm torch light): which channel is the strongest and how much the other two have of it. It travels in the alpha byte of the vertex colour, which
// otherwise only says "alpha test" (255) or "none" (0): 255 - LightColor. The unlit material still reads 1 or 0.
MCTERRAINGPU_API uint8 MCTerrainGpu_LightColor(const FLinearColor& C);
MCTERRAINGPU_API FLinearColor MCTerrainGpu_LightHue(uint8 I); // the way back

// Any thread. Get(i) gives vertex i; four vertices a quad, counter-clockwise from the front in Minecraft axes. AtlasW/H in texels.
MCTERRAINGPU_API TSharedPtr<FMCGpuColumn> MCTerrainGpu_Pack(int32 ChunkX, int32 ChunkZ, int32 NumVerts, TFunctionRef<FMCGpuSourceVertex(int32)> Get, int32 AtlasW, int32 AtlasH);
// The same for all that one looks through: the first NumWater vertices are water, the rest is glass, ice, slime, honey, portals. The column also gets the orders in which the card draws it from far to near, one for each
// corner of the world the eye can be in (MCTerrain.ush, "orders"): nothing has to be sorted when the eye moves, and the picture is right from everywhere.
MCTERRAINGPU_API TSharedPtr<FMCGpuColumn> MCTerrainGpu_PackClear(int32 ChunkX, int32 ChunkZ, int32 NumVerts, int32 NumWater, TFunctionRef<FMCGpuSourceVertex(int32)> Get, int32 AtlasW, int32 AtlasH);

UCLASS()
class MCTERRAINGPU_API UMCTerrainGpuComponent : public UPrimitiveComponent
{
	GENERATED_BODY()
public:
	UMCTerrainGpuComponent();
	void SetTerrainMaterial(UMaterialInterface* M, int32 AtlasW, int32 AtlasH);
	void SetColumn(int64 Key, TSharedPtr<FMCGpuColumn> Column, double FadeStart = -1.0); // replaces the one there was; an empty one removes it. FadeStart: FPlatformTime::Seconds() of its first mesh
	void RemoveColumn(int64 Key);
	void Clear();
	void SetDrawDistance(float Blocks, float FadeSeconds = 0.0f); // every frame
	void SetOrigin(FIntVector Sections); // the actor must stand at Sections * 16 blocks
	void SetPools(int32 Most, bool bCloseOne); // the most memory blocks there may be; bCloseOne: the emptiest one is emptied into the others and given back
	void SetLit(bool bLit, FVector LightDir = FVector(0, 0, -1)); // LightDir: the way the light goes, every frame; // the realistic look: the terrain casts shadows (lists of its own for the shadow cascades); the material must be one of MCLit.h
	void Sorted(bool bWater, bool bGlass); // this component draws columns of MCTerrainGpu_PackClear from far to near, face by face, all memory blocks in one draw: water, glass or both
	void WaterOf(UMCTerrainGpuComponent* Clear); // draws the water of that component's columns in any order: for a look whose water is not blended
	void Together(UMCTerrainGpuComponent* Clear); // a column of this one appears in the same picture as the column of the other one with the same key, never one without the other
	void SetRole(int32 Role); // for ULTRA (MCUltra.h): 1 solid blocks, 2 water, 4 glass and ice. Once, after which the rays see this component
	static int64 PoolBytes(); static bool FacesFull(); // once true: every column has to be made anew (MCFaces::TakeFull)
	FMCGpuStats Stats() const; void Plain(struct FMCPlainFrame& F) const; // Performance Mode (MCPlain.h): puts this component into the frame

	virtual FPrimitiveSceneProxy* CreateSceneProxy() override;
	virtual FBoxSphereBounds CalcBounds(const FTransform& T) const override;
	virtual UMaterialInterface* GetMaterial(int32) const override { return Material; }
	virtual int32 GetNumMaterials() const override { return 1; }
	virtual void GetUsedMaterials(TArray<UMaterialInterface*>& Out, bool) const override { if (Material) Out.Add(Material); }
	virtual void BeginDestroy() override;
private:
	UPROPERTY() TObjectPtr<UMaterialInterface> Material;
	int32 Kinds = 0; bool bSorted = false; // Kinds: 1 water, 2 glass, 0 everything (solid blocks)
	TSharedPtr<class FMCTerrainScene, ESPMode::ThreadSafe> Scene; // lives longer than a proxy: the faces stay when Unreal makes the proxy anew
};
