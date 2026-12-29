// Block entities that act on the client by themselves: moving pistons (the server only sends "this piston moved"; which blocks move is worked out here,
// PistonStructureResolver), beacon beams, end gateway beams, and the end portal surface. Facts per state come from Data/mcblockfacts.bin.
#pragma once

#include "CoreMinimal.h"
#include "World/MCSpecialBlocks.h"

class UMCConnection;
class FMCPlayerPhysics;
struct FMCPhysWorld;
struct FMCVoxelShape;
struct FMCGuiList;
class UMaterialInterface;

namespace MCBlockFx
{
	enum { ReactionMask = 7, HasBlockEntity = 8, Unbreakable = 16, StopsBeam = 32, BeaconBase = 64, ConduitFrame = 128 };
	uint8 Facts(uint32 State);
	const FString& SoundName(int32 RegistryId);   // minecraft:sound_event by id; empty when unknown

	bool IsMovingPiston(uint32 State);
	bool BlockEvent(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 B0, int32 B1); // true when it was a piston or gateway
	void StateChanged(int32 X, int32 Y, int32 Z, uint32 NewState); // the server changed a block
	void AddTransient(int32 X, int32 Y, int32 Z, uint32 State); // ClientboundAddTransientBlockPacket: standalone block for 1.0s (ClientPacketListener.java:1105-1110)
	void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks);
	void ForgetChunk(int32 CX, int32 CZ);
	void Tick(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& W); // Level.tickBlockEntities: after the player's own tick
	void Draw(UWorld* W, float Partial);
	void SetOutline(const FIntVector& At, uint32 State); // every frame while a block is targeted

	bool AnyPistons();
	void PistonShapes(const FIntVector& At, TFunctionRef<void(const FMCVoxelShape&, const FVector&)> Out); // PistonMovingBlockEntity.getCollisionShape
	UMaterialInterface* PortalMaterial(bool bGateway);

	UMaterialInterface* GuiPortalMaterial();                 // the same picture for a rectangle on the screen (GuiPipeline.END_PORTAL)
	void MCGui_EndPortal(FMCGuiList& L, double W, double H); // the background of the poem and of the loading screen of the end portal
}
