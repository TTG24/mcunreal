// FireworkParticles.java and ElderGuardianParticle.java with ElderGuardianParticleGroup.java: the firework rocket's particles, 1:1.
#pragma once
#include "World/Particles/MCFireworkExplosion.h" // FMCFireworkExplosion: one star of a rocket (world/item/component/FireworkExplosion.java)
#include "World/Particles/MCParticleCore.h"
void MCPart_CreateFireworks(mcp::ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, const TArray<FMCFireworkExplosion>& Explosions, TFunctionRef<void(mcp::Particle*)> AddToEngine); // ClientLevel.createFireworks (ClientLevel.java:757-774): an empty list spawns poof
void MCPart_RegisterFireworks(mcp::FRegister Reg); // ParticleResources.java:107, 121, 130: elder_guardian, firework, flash
void MCPart_Add(mcp::Particle* P); // defined by the orchestrator: ParticleEngine.add, for a particle a particle made itself