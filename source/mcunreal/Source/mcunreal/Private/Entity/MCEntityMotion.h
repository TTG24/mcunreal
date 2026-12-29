// Client-side movement simulation between server packets: the non-living ItemEntity / PrimedTnt /
// FallingBlockEntity / ExperienceOrb (m264/world/entity/item/*.java, world/entity/ExperienceOrb.java),
// the client Strider tick (m264/world/entity/monster/Strider.java:312-352 + LivingEntity.aiStep),
// and Entity.move (world/entity/Entity.java:730-807).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Player/MCPhysics.h"
#include "Templates/Function.h"

// Per-entity state Java keeps between ticks that FMCEntityRecord lacks.
struct FMCEntityMotion
{
	int32 TickCount = 0; // Entity.tickCount, incremented in commonTick (Entity.java:530)
	bool bHorizontalCollision = false, bVerticalCollision = false, bVerticalCollisionBelow = false; // Entity.java:774-781; Entity.onGround itself is FMCEntityRecord::bOnGround
	bool bHasSupport = false; // mainSupportingBlockPos present (checkSupportingBlock, Entity.java:704-724)
	bool bOnGroundNoBlocks = false; // Entity.onGroundNoBlocks (checkSupportingBlock, Entity.java:717)
	FIntVector Support = FIntVector::ZeroValue; // mainSupportingBlockPos
	float BelowOffset = 0.500001f; // getBlockPosBelowThatAffectsMyMovement: Entity default getOnPos(0.500001F) (Entity.java:1077-1079); ItemEntity/ExperienceOrb override with 0.999999F
	double Gravity = 0.04; // getDefaultGravity: ItemEntity.java:107-109, PrimedTnt.java:94-96, FallingBlockEntity.java:141-143; ExperienceOrb.java:100-102 is 0.03
	FRandomStream OrbRandom = FRandomStream(0); // ExperienceOrb.synchronizedRandom = RandomSource.create(0L) (ExperienceOrb.java:48), LegacyRandomSource = java.util.Random
	bool bFirstTick = true; // Entity.firstTick (Entity.java:577); ExperienceOrb.tick skips its whole body on the first client tick (ExperienceOrb.java:106-108)
};

// EntityFluidInteraction.Tracker replica (EntityFluidInteraction.java:329-370).
struct FMCMotionFluid
{
	bool bPresent = false;
	double Height = 0.0;      // max(fluidTop - box.minY) (EntityFluidInteraction.java:81)
	bool bEyesInside = false; // eyesInside (EntityFluidInteraction.java:74-79)
	double SurfaceY = 0.0;    // top of the last block of this fluid that was met (getFluidPos + getHeight)
};

bool MCEntityMotion_Handles(const FString& Type);
void MCEntityMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, const FVector* PlayerEye = nullptr);

// Entity.move for a box without step-up (Entity.java:730-807): FMCPlayerPhysics::CollideBox, collision
// flags, bOnGround, blocked axes zeroed, slime bounce (restituteMovementAfterCollisions :815-857) and
// block speed factors (:803-804). Size = FMCGameplayData::EntitySize (width X, height Y); the box stands on E.Pos.
void MCMotion_Move(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World, FVector2f Size);

// EntityFluidInteraction.update (EntityFluidInteraction.java:28-98) over the physics dump. Box = getFluidInteractionBox, FeetY = the
// bottom of the bounding box, Eye = the eye position.
void MCMotion_FluidsInBox(const FMCPhysWorld& World, const FBox3d& Box, double FeetY, const FVector& Eye, FMCMotionFluid& Water, FMCMotionFluid& Lava);
// The same for a free entity standing at Pos (bounding box deflated by 0.001, Entity.java:4230-4239).
void MCMotion_UpdateFluids(const FMCPhysWorld& World, const FVector& Pos, float Width, float Height,
	FMCMotionFluid& Water, FMCMotionFluid& Lava, float EyeHeight = 0.0f);

// Entity.getOnPos(offset) (Entity.java:1085-1102) using M.bHasSupport / M.Support.
FIntVector MCMotion_OnPos(const FMCPhysWorld& World, const FMCEntityMotion& M, const FVector& Pos, float Offset);