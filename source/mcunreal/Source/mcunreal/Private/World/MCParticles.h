// ParticleEngine and the ClientLevel calls that make particles. Coordinates: Minecraft blocks. Game thread only.
#pragma once

#include "World/Particles/MCParticleCore.h"

class FMCReader;
struct FNbtTag;
class UMCConnection;
class UWorld;

struct FMCExplosionParticle { mcp::ParticleOptions Particle; float Scaling = 1, Speed = 1; int32 Weight = 1; }; // Weighted<ExplosionParticleInfo>

namespace MCParticles
{
	// ParticleTypes.STREAM_CODEC. false = the packet cannot be read any further.
	bool Read(FMCReader& R, mcp::ParticleOptions& Out, UMCConnection& Conn);

	void Add(const mcp::ParticleOptions& Options, const FVector& Pos, const FVector& Vel = FVector::ZeroVector, bool bOverrideLimiter = false, bool bAlwaysShow = false); // ClientLevel.addParticle
	void Add(const FString& Type, const FVector& Pos, const FVector& Vel = FVector::ZeroVector);
	mcp::Particle* Create(const mcp::ParticleOptions& Options, const FVector& Pos, const FVector& Vel); // ParticleEngine.createParticle: no distance rule; may be null
	void AddRaw(mcp::Particle* P);                                                                      // ParticleEngine.add; takes ownership
	void Emitter(int32 Eid, const mcp::ParticleOptions& Options, int32 LifeTime = 3);                    // createTrackingEmitter
	void DestroyBlock(const FIntVector& At, uint32 State);                                               // addDestroyBlockEffect
	void Brush(const FVector& At, int32 Face, uint32 State, const FVector& View, bool bRightArm);        // BrushItem.spawnDustParticles
	void HitBlock(const FIntVector& At, int32 Face, uint32 State);                                       // addBreakingParticles
	void Explosion(const FVector& Center, float Radius, int32 Blocks, const TArray<FMCExplosionParticle>& Particles); // trackExplosionEffects
	void PickupItem(int32 ItemEid, int32 TakerEid);                                                      // ItemPickupParticle; call before the entity goes
	void Packet(FMCReader& R, UMCConnection& Conn);                                                      // ClientboundLevelParticles

	void Tick(UWorld* World, UMCConnection* Conn);  // 20 Hz
	void Draw(UWorld* World, float Partial);        // every frame
	void Clear();
	int32 Count(); int32 Count(mcp::ParticleRenderType Group);
	FString SpriteName(uint32 State); // "block/dirt": the name of getParticleMaterial(state).sprite(); empty when there is none
	mcp::ClientLevel& Level();
}

void MCParticles_AtlasChanged(); // the block atlas was stitched again: the particle sprites in it moved
