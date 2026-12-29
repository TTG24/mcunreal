// FMCObjectVisual: state Java keeps between ticks plus the per-frame emit of the projectile-class objects (card Q48),
// porting the c264 client/renderer/entity projectile renderers (extractRenderState + submit) and the client-side
// parts of the entity classes (AbstractArrow shake, EvokerFangs warmup, EndCrystal time, ShulkerBullet rotation).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCObjectVisual
{
	std::unique_ptr<mcm::Model> Model;  // Built lazily in Emit: mcm::MakeModel(Class, Look.ModelLayer + "#main"), null when unknown
	int32 ShakeTime = 0;                // AbstractArrow.java:71 shakeTime; set to 7 (SHAKE_TIME :55) on the IN_GROUND wire edge (:166-168)
	bool bFirstTick = true;             // Entity.java:258 firstTick, cleared at the end of the first tick (Entity.java:577)
	bool bWasInGround = false;          // Previous IN_GROUND flag; the false->true edge stands in for onSyncedDataUpdated (AbstractArrow.java:163-169)
	int32 LifeTicks = 22;               // EvokerFangs.java:28 lifeTicks = 22
	bool bAttackStarted = false;        // EvokerFangs.java:29 clientSideAttackStarted; set by entity event 4 (:127-128)
	int32 CrystalTime = 0;              // EndCrystal.java:29 time, ++ every tick (:55); the ctor random (:34) is an unsynced phase offset, we start at 0 (no per-entity RNG here)

	static bool Handles(const FString& Type);
	void Tick(const FMCEntityRecord& R); // 20 Hz: the client tick of the entity class that changes what is drawn
	void Event(uint8 Id);                // handleEntityEvent of the entity class
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out); // extractRenderState + submit of the renderer
};