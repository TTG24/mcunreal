#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/MCChunkMesher.h"
#include "ProceduralMeshComponent.h"
#include "MCChunkActor.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

// P2 render-black bisection: shared runtime unlit red material (built once).
UMaterialInterface* GetDebugRedMaterialForP2();

// Run-39 bisection: the actual chunk block material (MC_SolidMat: unlit masked, atlas*VC),
// exposed so MCWorldManager can put it on an engine-cube reference actor.
UMaterialInterface* GetSolidBlockMaterialForP2();

// The water and glass of one chunk. Unreal draws translucent components from far to near by the middle of their bounds: with the real bounds a chunk with water deep below had its middle far down and was drawn too early or
// too late, and the water of the chunk behind it was painted over its ice (seen by the user on 2026-12-26). So every chunk has the same bounds, the whole column.
UCLASS()
class UMCColumnMeshComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()
public:
	virtual FBoxSphereBounds CalcBounds(const FTransform& T) const override { return FBoxSphereBounds(FBox(FVector(-100.0, -100.0, -12800.0), FVector(1700.0, 1700.0, 51200.0))).TransformBy(T); }
};

// One chunk column = one actor with procedural mesh sections:
//   SolidMesh: opaque + alpha-cut geometry (cubes, cross plants, leaves, lava)
//   SemiMesh:  VIS2 JOB D ChunkSectionLayer.TRANSLUCENT geometry (water, glass, stained
//     glass, ice, slime, honey, tinted glass, tripwire) — alpha-blended like vanilla's
//     TRANSLUCENT layer, sorted far to near.
// Mesh vertices are MC block-local units; the actor sits at the chunk origin in UE units
// (1 block = 100 uu, UE X = MC X, UE Y = -MC Z, UE Z = MC Y).
// Materials + atlas texture are built at runtime (no .uasset dependency). Animated tiles
// (water/lava/fire) re-step their UVs at 20 fps from the GAtlasFrameUV strip frames.
UCLASS()
class AMCChunkActor : public AActor
{
	GENERATED_BODY()

public:
	AMCChunkActor();

	void SetChunkMesh(const FMCChunkMeshData& MeshData);
	// The four meshes are made when a chunk first has something for them. The card draws the terrain itself (MCTerrainGpu), so nearly all chunks have none: 11,300 empty components and 15,000 collision bodies at 32 chunks until 2026-12-28
	UProceduralMeshComponent* Need(TObjectPtr<UProceduralMeshComponent>& M, bool bColumn, int32 Priority);

	// Q261: chunk-section fade-in. Visibility drives the FadeVis material parameter (mix with fog
	// colour); updates stop once faded. Call every frame from UMCWorldManager::TickWorld.
	void TickChunkFade();
	bool FadeDone() const { return bFadeDone || FadeStartSec < 0.0; }

	// Q275: visibility of this chunk (SectionRenderDispatcher.java:224-227 getVisibility): elapsed >= fadeDuration
	// ? 1 : elapsed/fadeDuration. Never-faded (FadeStartSec < 0 == Java uploadedTime 0) counts as 1. On demand only.
	float GetChunkVisibility() const;
	void SetFadeStart(double When) { if (FadeStartSec < 0.0) FadeStartSec = When; } // the chunk may have been there for a while before it needed an object

	// Chests, signs, banners, ... of this chunk: World/MCSpecialBlocks. Called every frame for chunks in view.
	void DrawSpecials(float Partial, const FVector& Cam, const FVector& Fwd);
	static void DrawAllSpecials(class UWorld* W, float Partial);
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SpecialMesh; UPROPERTY() TObjectPtr<UProceduralMeshComponent> SpecialMoving; int32 SpecialMovingSections = 0; // what stands still, what moves
	TArray<TPair<FVector, FVector>> SpecialBoxes; bool bSpecialBoxes = false; // for MCHidden: boxes round neighbouring special blocks; false: one of them reaches further than its block
	bool SpecialsHidden(); // all of them stand behind solid blocks
	TArray<FMCSpecialBlock> Specials; bool bSpecialDirty = false; int32 SpecialSections = 0;
	UProceduralMeshComponent* GetSolidMesh() const { return SolidMesh; }
	UProceduralMeshComponent* GetSemiMesh() const { return SemiMesh; } // glass, ice, slime

	// P2 diagnostics: first baked solid vertex (count/pos/uv/color) for render-black debugging.
	void GetDebugVtx(int32& OutNum, FVector3f& OutPos, FVector2f& OutUV, FColor& OutColor) const
	{
		OutNum = DebugNum; OutPos = DebugFirst.Pos; OutUV = DebugFirst.UV; OutColor = DebugNum ? DebugFirst.Color : FColor::Black;
	}

	// Run 18: highest baked solid vertex (surface probe) — pos/uv/color of the max-up vertex
	// (FMCVertex.Pos is y-up: worldY*16, MCChunkMesher.h:16), to tell "light bake produced black
	// surface colors" from "mesh/material/clip fault".
	bool GetDebugMaxYVert(FVector3f& OutPos, FVector2f& OutUV, FColor& OutColor) const
	{
		if (DebugNum == 0) return false;
		OutPos = DebugTop.Pos; OutUV = DebugTop.UV; OutColor = DebugTop.Color;
		return true;
	}

	// Steps animated-tile UV frames; called every frame by UMCWorldManager::TickWorld,
	// self-throttled to 20 fps (vanilla animation clock). Gated by mc.render.animtex (Job 3).
	void AnimateTiles(float WorldTimeSeconds);

	// MESHPOL Job 2 — destroy-stage crack overlay for the block being mined.
	// Stage 0..9 = vanilla destroy_stage_N (ModelBakery.java:50-66 DESTROY_STAGE_COUNT=10;
	// MultiPlayerGameMode.java:560-562 getDestroyStage = progress>0 ? (int)(progress*10) : -1).
	// Q430: built from the baked quads of the block state at that place (LevelRenderer.java:1114-1127
	// submitBlockDestroyAnimation: state model parts, position-seeded like the mesher, plus the state
	// offset :1119), pushed out 0.5 UE units along the face normal instead of Java's depth bias so
	// nothing flickers. Every vertex gets its crack UV from the dominant axis of its normal
	// (SheetedDecalTextureGenerator.setNormal :73-83), U = stage/10 of the mcdestroy.png strip.
	// Multiplicative blend (BLEND_Modulate = vanilla crumbling pipeline RenderPipelines.java:863-889
	// BlendFunction(DST_COLOR, SRC_COLOR, ONE, ZERO); rendertype_crumbling.fsh color = texture *
	// vertexColor, a<0.1 discard — white bg pixels are alpha-1 white so UE multiply-by-white =
	// identity needs no discard). Vertex colors white (full bright, LightCoordsUtil FULL_BRIGHT via
	// SubmitNodeCollection.java:361-374; SheetedDecalTextureGenerator.java:38-41 forces white).
	// Rebuilds only when the block, its state or the stage changes. bShow=false clears the section.
	// BX/BY/BZ are WORLD MC block coords.
	void SetDestroyOverlay(bool bShow, int32 BX, int32 BY, int32 BZ, int32 Stage);

	// Q240: one crack cube per other-player destruction stage; the full per-chunk list is
	// replaced by UMCWorldManager::TickRemoteCracks (ClientLevel.destroyBlockProgress c264 :847-868).
	struct FMCRemoteCrack
	{
		int32 X = INDEX_NONE, Y = 0, Z = 0, Stage = -1;
		bool operator==(const FMCRemoteCrack& O) const { return X == O.X && Y == O.Y && Z == O.Z && Stage == O.Stage; }
	};
	void SetRemoteCracks(const TArray<FMCRemoteCrack>& Cracks);
	void RebuildOverlayMesh(); // re-upload section 0 from the local entry + RemoteCracks

private:
	// SectionKind: 0 = solid (opaque/cutout, lava), 2 = semi (VIS2 JOB D TRANSLUCENT pass, water included).
	void SetSectionMesh(UProceduralMeshComponent* Mesh, const TArray<FMCVertex>& Verts,
		const TArray<int32>& Tris, int32 SectionKind, const TArray<FVector2D>* UVOverride);

	// Q261: per-chunk material instance (derived from the shared kind material) so FadeVis animates
	// per chunk; lazily created on first SetSectionMesh.
	UMaterialInterface* GetFadeMaterial(int32 SectionKind);

	// Q261 fade state: fade starts with the FIRST uploaded mesh (SectionRenderDispatcher.java:325-336
	// setSectionMesh -> updateUploadTime stamps only when uploadedTime == 0), so a rebuilt section of
	// the same chunk does not fade again; bFadeDone stops all updates once visibility reaches 1.
	double FadeStartSec = -1.0;
	bool bFadeDone = false;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FadeMats[3];

	// Destroy-overlay material: runtime unlit BLEND_Modulate material sampling mcdestroy.png
	// (sRGB hardware, nearest). Built once per process, rooted.
public:
	static UMaterialInterface* GetDestroyMaterial();
private:

	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> SolidMesh;

	// VIS2 JOB D: ChunkSectionLayer.TRANSLUCENT second pass (water/glass/ice/slime/honey/...), one mesh so that water and glass sort against each other.
	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> SemiMesh;

	// MESHPOL Job 2: third section for the destroy-stage overlay (translucent modulate).
	UPROPERTY(VisibleAnywhere, Category = "MCUnreal")
	TObjectPtr<UProceduralMeshComponent> OverlayMesh;

public: // Q323: MCSpecialBlocks.cpp reads these by offsetof, so they must be accessible there.
	// Last overlay block (world MC coords) + stage + block state id, for skip-if-unchanged (Q430:
	// rebuild only when the block, its state or the stage changes).
	int32 OverlayBX = INDEX_NONE, OverlayBY = INDEX_NONE, OverlayBZ = INDEX_NONE, OverlayStage = -1;
	int32 OverlayState = -1;

	// Q240: other players' crack stages drawn in this chunk alongside the local overlay.
	TArray<FMCRemoteCrack> RemoteCracks;

private:
	// Q347: translucent quad sort by camera distance. Vanilla sorts every TRANSLUCENT section's
	// quads by distance from the camera (SectionCompiler.java:126-127 mesh.sortQuads; centroids +
	// descending distance order VertexSorting.java:20-33; index rewrite MeshData.java:139-147),
	// re-sorted when the camera enters another block (LevelRenderer.java:1308-1324 scheduleResort)
	// and done async (SectionRenderDispatcher.java:275-281 resortTransparency). We reorder only the
	// Semi index list: a worker sorts by the quad centres kept since the mesh was built, the game thread
	// applies the new index buffer via AsyncTask, at most 8 sections per frame, stale results dropped when
	// the mesh was rebuilt meanwhile.
	void RequestTranslucentSort(const FVector& CamWorld);
	void ApplyTranslucentSort(uint32 Build, TArray<int32> NewTris);
	struct FSortQuads { TArray<int32> Tris; TArray<FVector3f> Centres; }; // six indices per quad in mesher order; quad centres in block units x 16
	TSharedPtr<const FSortQuads> SortQuads; // Java transparencyState: every sort starts from the built order; made by the first sort
	uint32 SemiMeshBuild = 0;      // bumped by every SetChunkMesh; a sort result with an old Build is dropped
	bool bSortScheduled = false;   // one in-flight worker sort per chunk (Java currentResortTask)
	FIntVector LastSortCamBlock = FIntVector(INDEX_NONE, INDEX_NONE, INDEX_NONE); // camera block at last request (Java blockPosChanged gate)

	// Cached mesh inputs for the 20 fps animation re-bake.
	int32 DebugNum = 0; FMCVertex DebugFirst, DebugTop; // of the last mesh; the arrays below are empty again after the upload
	TArray<FMCVertex> SolidVerts;
	TArray<int32> SolidTris;
	TArray<FMCVertex> SemiVerts;   // VIS2 JOB D: TRANSLUCENT pass cache, water behind the blocks
	TArray<int32> SemiTris;
	bool bHasAnimatedTiles = false;
	TMap<uint16, FVector2f> Frame0Origin; // Tile -> frame-0 atlas origin (normalized UV)
	double LastAnimTime = -1e9;
};

void MCAtlas_TickAnimations(int64 GameTick); // once per game tick

// texture x vertex colour x live lightmap, then fog (terrain.vsh/.fsh); shared by terrain, mobs and dropped items.
// Mesh needs uv0 with v flipped (textures are stored bottom row first) and uv1 = light coordinates (block, sky) x 16.
class UMaterialInterface* MCMakeWorldMaterial(const TCHAR* Name, class UTexture2D* Tex, bool bTranslucent, bool bTwoSided, bool bVertexAlpha = false, bool bMasked = false, bool bThrough = false, bool bGlow = false); // bThrough: no depth test
// Vertex alpha: 255 = plain, 179 = hurt overlay; with bVertexAlpha it is opacity instead. The result is an instance of a shared material: never edit its graph.
class UMaterialInterface* MCTerrainMaterial(int32 Kind); // block atlas: 0 solid and cutout, 1 fluids, 2 translucent
