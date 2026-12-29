// Makes, moves and draws all particles. What the kinds look like: World/Motes/MCMoteKinds.cpp. Coordinates: Minecraft blocks. Game thread only.
#pragma once
#include "World/Motes/MCMote.h"

class FMCReader;
class UMCConnection;
class UWorld;

struct FMCExplosionParticle { FMCMoteSpec Particle; float Scaling = 1, Speed = 1; int32 Weight = 1; }; // one of the kinds an explosion throws about; Weight: how often compared with the others

namespace MCParticles
{
	bool Read(FMCReader& R, FMCMoteSpec& Out, UMCConnection& Conn); // a spec as the server writes it; false: the rest of the packet cannot be read
	void Packet(FMCReader& R, UMCConnection& Conn);                 // the server wants particles somewhere

	void Add(const FMCMoteSpec& Spec, const FVector& Pos, const FVector& Vel = FVector::ZeroVector, bool bAnyway = false, bool bImportant = false); // by the player's setting and distance; bAnyway: always, bImportant: sometimes even at Minimal
	void Add(const FString& Kind, const FVector& Pos, const FVector& Vel = FVector::ZeroVector);
	bool Make(const FMCMoteSpec& Spec, const FVector& Pos, const FVector& Vel, FMCMote& Out);     // only made, not in the world yet
	void Put(FMCMote&& M);                                                                        // into the world with the next tick
	void Emitter(int32 Eid, const FMCMoteSpec& Spec, int32 Ticks = 3);                            // a cloud around an entity for some ticks
	void DestroyBlock(const FIntVector& At, uint32 State);
	void HitBlock(const FIntVector& At, int32 Face, uint32 State);
	void Brush(const FVector& At, int32 Face, uint32 State, const FVector& View, bool bRightArm);
	void Explosion(const FVector& Center, float Radius, int32 Blocks, const TArray<FMCExplosionParticle>& Particles);
	void PickupItem(int32 ItemEid, int32 TakerEid);                                               // the item flies to whoever took it; call before the entity goes
	void Firework(const FVector& Pos, const FVector& Vel, const TArray<FMCFireworkExplosion>& Stars);

	void Tick(UWorld* World, UMCConnection* Conn); // 20 times a second
	void Draw(UWorld* World, float Partial);       // every frame
	void Clear();
	int32 Count(); int32 Count(EMCMoteGroup Group);
	FString SpriteName(uint32 State);              // "block/dirt": the picture a block's crumbs are cut from; empty when it has none
}
void MCParticles_AtlasChanged(); // the block pictures moved within their sheet
