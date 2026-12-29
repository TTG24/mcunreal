// Client-side per-tick state and render-state extraction for the twelve Q50c6 types: the ender dragon's flap timer, flight history and
// dragonDeathTime, the wither's head rots / invulnerability / isPowered, the sulfur cube's fuse and squish, the witch's hand flags, the
// illagers' isRiding and the base LivingEntityRenderer isFullyFrozen — what each renderer's extractRenderState adds on top of
// FMCLivingVisual::Extract (MCEntityRender.cpp:132). One instance per entity; Tick mirrors the Java tick order, Extract runs after the
// common fields are set.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

struct FMCEntityRecord;

struct FMCMobStateF
{
	static bool Handles(const FString& Type); // the Q50c6 types without the "minecraft:" prefix, like MCEntityRender.cpp:109
	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float WalkSpeed);
	void Extract(const FString& Type, float Partial, float AgeInTicks, mcm::RenderState& S) const;

private:
	float OFlapTime = 0, FlapTime = 0;           // EnderDragon.oFlapTime / flapTime (EnderDragon.java:76-77), aiStep :167-183
	int32 DragonDeathTime = 0;                   // EnderDragon.dragonDeathTime (:79), ++ every tickDeath (:503)
	bool bDying = false;                         // LivingEntity.isDeadOrDying: synced health <= 0 (LivingEntity.java:1167-1169)
	bool bHurt = false;                          // LivingEntity.hurtTime > 0, the ender dragon hasRedOverlay (EnderDragonRenderer.java:199)
	int32 Phase = 10;                            // EnderDragon synced DATA_PHASE (EnderDragon.java:57), default HOVERING id 10 (:143)
	int32 FlightHead = -1;                       // DragonFlightHistory.head, -1 = nothing recorded yet (DragonFlightHistory.java:10)
	mcm::RenderState::Sample FlightHistory[64];  // DragonFlightHistory.samples (:9), all Sample(0.0, 0.0F) at construction (:12-14)
	double DistToEgg = 0;                        // egg.distToCenterSqr(position) (EnderDragonRenderer.java:211-212), cached at Tick
	int32 NearestCrystalEid = 0;                 // EnderDragon.nearestCrystal (:81), the checkCrystals rescan (:339-363); 0 = null
	int32 CrystalTime = 0;                       // mirror of EndCrystal.time — not synced (EndCrystal.java:29, defineSynchedData :48-51 only beam target/show bottom), ++ per tick (:55); project convention starts crystal visuals at 0 (MCObjectVisual.h:17)
	bool bDragonPosInit = false;                 // first Tick: seed the position caches below
	FVector DragonPosO, DragonPos;               // previous/current entity position for the getPosition(partialTicks) lerp (EnderDragonRenderer.java:205)
	FVector CrystalPosO, CrystalPos;             // same for nearestCrystal.getPosition (:203), reset when NearestCrystalEid changes
	float YRotHeads[2] = {}, XRotHeads[2] = {};  // WitherBoss.yRotHeads / xRotHeads (WitherBoss.java:68-69), aiStep :186-208
	float XRotOHeads[2] = {}, YRotOHeads[2] = {}; // WitherBoss.xRotOHeads / yRotOHeads (:70-71), copied from the current rots every aiStep tick (:181-184); the renderer copies xRotHeads / yRotHeads directly (WitherBossRenderer.java:48-49)
	int32 InvulnTicks = 0;                       // WitherBoss synced DATA_ID_INV (WitherBoss.java:65, default 0 :114), never decremented client-side
	bool bPowered = false;                       // WitherBoss.isPowered: health <= getMaxHealth / 2 (WitherBoss.java:535-537, MAX_HEALTH 300 :504)
	int32 Size = 1;                              // AbstractCubeMob synced ID_SIZE (AbstractCubeMob.java:43, default 1 :75)
	int32 Fuse = -1, LastFuseSeen = -2;          // SulfurCube.fuse (:106) and the last synced MAX_FUSE seen (:108, default -1 :128)
	float Squish = 0, SquishO = 0, TargetSquish = 0; bool bWasOnGround = false; // AbstractCubeMob squish state (:48-51), tick :120-147
	int32 EntityId = 0;                          // Witch: cached entity.getId() (WitchRenderer.java:32)
	bool bHoldingItem = false, bHoldingPotion = false; // WitchRenderer.java:34-35, cached from the main-hand stack
	bool bRiding = false;                        // IllagerRenderer.java:20 isRiding = entity.isPassenger()
	bool bFrozen = false;                        // Entity.isFullyFrozen: synced DATA_TICKS_FROZEN >= 140 (Entity.java:2926-2932)
};