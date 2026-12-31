// What a chunk has besides its land: chests, signs, banners and the like, and the cracks over blocks that are being mined. The land itself, water and glass too, is drawn by the graphics card (module MCTerrainGpu); only chunks that have something of these get an actor.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/MCChunkMesher.h"
#include "MCChunkActor.generated.h"
class UProceduralMeshComponent;

UCLASS()
class AMCChunkActor : public AActor // stands at the corner of its chunk; a block is 100 long, height is the engine's Z
{
	GENERATED_BODY()
public:
	struct FMCRemoteCrack { int32 X, Y, Z, Stage; bool operator==(const FMCRemoteCrack&) const = default; };

	AMCChunkActor();
	void Take(const TArray<FMCSpecialBlock>& Now); void ShownSince(double When) { if (Since < 0) Since = When; }                                      // after a new mesh of the chunk; when the chunk came into sight
	static void DrawAllSpecials(UWorld* World, float Partial);                                                                                        // once a picture
	void SetDestroyOverlay(bool bShow, int32 X, int32 Y, int32 Z, int32 Stage); void SetRemoteCracks(const TArray<FMCRemoteCrack>& Cracks);          // what the player mines, stage 0 to 9; what others mine
	int32 CrackAt(int32 X, int32 Y, int32 Z) const;                                                                                                   // the highest stage there, -1: none

	UPROPERTY() TObjectPtr<UProceduralMeshComponent> SpecialMesh; UPROPERTY() TObjectPtr<UProceduralMeshComponent> SpecialMoving;                     // what stands still, what moves
private:
	UProceduralMeshComponent* Need(TObjectPtr<UProceduralMeshComponent>& Mesh); void Draw(float Partial, const FVector& Eye, const FVector& Ahead); bool Hidden(); void ShowCracks(); FIntPoint Chunk() const;
	UPROPERTY() TObjectPtr<UProceduralMeshComponent> CrackMesh; double Since = -1; TArray<FMCSpecialBlock> Specials; bool bAnew = false, bGlobal = false, bAlways = false; int32 Sections = 0, MovingSections = 0;
	TArray<FBox> Boxes; bool bBoxes = false; FMCRemoteCrack Own{ 0, 0, 0, -1 }; int32 OwnState = -1; TArray<FMCRemoteCrack> Others;                    // Boxes: round neighbouring special blocks, to ask whether they are hidden; not if one of them reaches further than its block
};
