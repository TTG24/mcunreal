// Blocks vanilla draws with a BlockEntityRenderer: chests, shulker boxes, heads, banners, decorated pots, bells, books, conduits, copper golem
// statues and the text on signs. Each chunk actor owns one mesh component for its special blocks; the state below is fed by the connection.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCPose;
struct FMCModelMesh; struct FMCCullFrustum;

class UProceduralMeshComponent;
class UMCWorldManager;

enum class EMCSpecial : uint8 { None, Chest, Shulker, Skull, Banner, Pot, Bell, EnchantTable, Lectern, Conduit, Statue, Sign, Beacon, EndPortal, Gateway, Campfire, Shelf, Ticker, Spawner, TrialSpawner, Vault, Brushable, Structure, TestInstance }; // Q324: structure_block / test_instance_block BoundingBoxRenderable gizmos (MCStructureBoxes.h)
struct FMCSpecialBlock { int32 X, Y, Z; uint32 State; EMCSpecial Kind; };

EMCSpecial MCSpecial_KindOf(uint32 StateId); // any thread

namespace MCSpecial
{
	void SetData(int32 X, int32 Y, int32 Z, FNbtTag&& Tag);            // chunk packet and BLOCK_ENTITY_DATA
	void BlockEvent(int32 X, int32 Y, int32 Z, int32 B0, int32 B1);    // BLOCK_EVENT
	void ForgetChunk(int32 CX, int32 CZ);
	const FNbtTag* Data(const FIntVector& At);
	// SpecialModelRenderer.submit for items drawn with block entity models (chests, banners, heads, shields, tridents, ...).
	void EmitItem(const FString& Renderer, const FString& Item, const FMCPose& Pose, const FVector2D& Light, TMap<FString, FMCModelMesh>& Out, const FVector& Origin);
	void ItemBannerData(int32 ItemId, TArray<TPair<FString, int32>>& OutPatterns, int32& OutBaseColor); // Q329: BANNER_PATTERNS / BASE_COLOR of the last stack read of ItemId (side table in MCConnection.cpp, GMCHeadItemSkin precedent :2054); empty / -1 when none recorded
	void Tick(const FVector& Player, const UMCWorldManager* World);   // 20 Hz: lids, bells, books, conduits
	// Rebuilds a chunk's meshes when needed. Vertices are relative to the chunk actor (Unreal units). What stands still lies in Mesh and is built when something about it changes; what moves lies in the mesh Moving
	// gives and is built for every picture. Eye: the camera, Minecraft axes, blocks; Cull: null = also build what is out of sight (the rays see it).
	void Draw(UProceduralMeshComponent* Mesh, TFunctionRef<UProceduralMeshComponent*()> Moving, const TArray<FMCSpecialBlock>& Blocks, int32 CX, int32 CZ, const UMCWorldManager& World, float Partial, bool& bDirty, int32& Sections, int32& MovingSections, const FVector& Eye, const FMCCullFrustum* Cull);
}
