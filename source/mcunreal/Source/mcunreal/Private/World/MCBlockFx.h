// MCBlockFx.h: blocks that do something by themselves on the client: pistons, beams of beacons and gateways, the outline of the block one looks at, the stars of the end. And facts about blocks that several places need.
#pragma once
#include "CoreMinimal.h"
#include "World/MCSpecialBlocks.h"

class UMCConnection; class FMCPlayerPhysics; class UMaterialInterface; struct FMCPhysWorld; struct FMCVoxelShape; struct FMCGuiList;
namespace MCBlockFx
{
	enum { ReactionMask = 7, HasBlockEntity = 8, Unbreakable = 16, StopsBeam = 32, BeaconBase = 64, ConduitFrame = 128 }; enum EReaction { Moves, OnlyPushed, Breaks, Stays }; // Reaction: what a piston does with it
	uint8 Facts(uint32 State); uint32 BeamColor(uint32 State); // 0: it does not colour a beam
	const FString& SoundName(int32 RegistryId);
	FIntVector Step(int32 Side); inline int32 AxisOf(int32 Side) { return Side < 2 ? 1 : Side < 4 ? 2 : 0; } // down, up, north, south, west, east

	void Tick(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& W); void Draw(UWorld* W, float Partial);
	bool BlockEvent(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 What, int32 Value); // true: it was for a piston or a gateway
	void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks); void ForgetChunk(int32 CX, int32 CZ);

	// World/MCPistons.cpp
	bool IsMovingPiston(uint32 State); bool AnyPistons(); void PistonShapes(const FIntVector& At, TFunctionRef<void(const FMCVoxelShape&, const FVector&)> Out); // what one bumps into while a block moves
	void StateChanged(int32 X, int32 Y, int32 Z, uint32 NewState);
	void AddTransient(int32 X, int32 Y, int32 Z, uint32 State);                 // draws a block that just appeared until its chunk is built again
	bool PistonEvent(UMCConnection& C, const FIntVector& At, int32 What, int32 Value); void TickPistons(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& W); void DrawPistons(UWorld* W, float Partial); void PistonsMeshed(int32 CX, int32 CZ); void ForgetPistons(int32 CX, int32 CZ);
	// World/MCLightBeams.cpp
	bool GatewayEvent(const FIntVector& At, int32 What); void TickBeams(const UMCConnection& C); void DrawBeams(UWorld* W, float Partial); void BeamsMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks);
	// Render/MCBlockOutline.cpp
	void SetOutline(const FIntVector& At, uint32 State); void DrawOutline(UWorld* W); // At: in this tick
	// Render/MCEndPortal.cpp
	UMaterialInterface* PortalMaterial(bool bGateway); UMaterialInterface* GuiPortalMaterial(); void TickPortals(float Partial); void MCGui_EndPortal(FMCGuiList& L, double W, double H); // the last one: over the whole screen
}
