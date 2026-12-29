// Client entity-event bytes: m264/net/minecraft/world/entity/Entity.java:2742 (53), Mob.java:349 (20),
// LivingEntity.java:2085 (2,3,46-52,54,55,60,65,67,68), every handleEntityEvent override (grep), plus
// c264/net/minecraft/client/multiplayer/ClientPacketListener.java:1130 (21,35,63 intercepted before the entity).
// Type = entity registry name (Entity/MCEntityTypeIds.generated.h), e.g. "sheep". Positions/velocities are
// Minecraft block coordinates (1.0 = 1 block). Random calls are issued in exact source order: NextDouble =
// random.nextFloat()/nextDouble() ([0,1), cast to float where the source math is float), NextGaussian =
// random.nextGaussian(). Sound ids: m264/sounds/SoundEvents.java. Particle ids: m264/core/particles/ParticleTypes.java.
#pragma once

#include "CoreMinimal.h"

struct FMCEntityAction
{
	enum class EKind : uint8 { Sound, Particle, State };
	EKind Kind;
	FString Name;        // sound event id / particle id; State: flag or timer name
	FVector Pos, Vel;    // spawn position and velocity (block coords); State: delta applied by the Java code
	float Volume = 1.0f, Pitch = 1.0f;
	int32 Value = 0;     // State: start value (e.g. eatAnimationTick = 40, Sheep.java:121)
};

// LivingEntity.getTicksSinceLastKineticHitFeedback (LivingEntity.java:2156-2158): 0 when the entity has not hit anything with a kinetic weapon yet.
float MCKineticHit_Ticks(int32 Eid, float Partial);

// One ClientboundEntityEventPacket byte. Event 0-255 per EntityEvent.Value; dispatch follows the Java class chain
// of Type (specific override first, then Animal/TamableAnimal/Mob/LivingEntity/Entity fallbacks).
void MCEntityEvent_Run(const FString& Type, uint8 Event, const FVector& Pos, float Width, float Height, float EyeHeight,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, TArray<FMCEntityAction>& Out);