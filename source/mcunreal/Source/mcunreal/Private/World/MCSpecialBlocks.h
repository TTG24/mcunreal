// MCSpecialBlocks.h: blocks that are more than their model: chests, signs, heads, banners, bells, spawners ... What each one knows, how it moves, and the meshes of a chunk.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

struct FMCPose; struct FMCModelMesh; struct FMCCullFrustum; struct FMCItemTints; struct FMCBlockLife; class UProceduralMeshComponent; class UMCWorldManager;

enum class EMCSpecial : uint8 { None, Chest, Shulker, Skull, Banner, Pot, Bell, EnchantTable, Lectern, Conduit, Statue, Sign, Beacon, EndPortal, Gateway, Campfire, Shelf, Ticker, Spawner, TrialSpawner, Vault, Brushable, Structure, TestInstance };
struct FMCSpecialBlock { int32 X, Y, Z; uint32 State; EMCSpecial Kind; };
EMCSpecial MCSpecial_KindOf(uint32 State);

namespace MCSpecial
{
	void SetData(int32 X, int32 Y, int32 Z, FNbtTag&& Tag); const FNbtTag* Data(const FIntVector& At);       // what the server says about one; null: nothing
	void BlockEvent(int32 X, int32 Y, int32 Z, int32 What, int32 Value);                                    // a lid opens, a bell is rung
	void ForgetChunk(int32 CX, int32 CZ); void Tick(const FVector& Player, const UMCWorldManager* World);
	const FMCBlockLife* Life(const FIntVector& At);                                                          // null: it stands still
	void EmitItem(const FString& Renderer, const FString& Item, const FMCPose& Pose, const FVector2D& Light, TMap<FString, FMCModelMesh>& Out, const FVector& Origin, const FMCItemTints* Tint); // items that look like such a block, and shield and trident
	// Mesh: those that stand still, built when bDirty; Moving: a second mesh for the others, made when it is needed
	void Draw(UProceduralMeshComponent* Mesh, TFunctionRef<UProceduralMeshComponent*()> Moving, const TArray<FMCSpecialBlock>& Blocks, int32 CX, int32 CZ, const UMCWorldManager& World, float Partial, bool& bDirty, int32& Sections, int32& MovingSections, const FVector& Eye, const FMCCullFrustum* Cull);
}
