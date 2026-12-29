// Client-side movement simulation of projectiles between server packets.
// Ports the client parts of tick() of AbstractArrow / ThrownTrident (world/entity/projectile/AbstractArrow.java),
// ThrowableProjectile (+ subclasses), AbstractHurtingProjectile (+ subclasses), FireworkRocketEntity,
// EyeOfEnder, LlamaSpit, ShulkerBullet, EvokerFangs and Projectile.updateRotation/lerpRotation
// (m264/world/entity/projectile/Projectile.java).
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityMotion.h"
#include "Templates/Function.h"

// Per-entity state Java keeps between ticks that FMCEntityRecord/FMCEntityMotion lack.
// FMCEntityMotion lives in MCEntityMotion.h which this card may not edit, so instances are kept in a
// file-static map keyed by entity id in MCProjectileMotion.cpp.
struct FMCProjectileState
{
	int32 InGroundTime = 0;    // AbstractArrow.inGroundTime (AbstractArrow.java:73, :209/:218)
	bool bDealtDamage = false; // ThrownTrident.dealtDamage (ThrownTrident.java:44, :63-65)
	bool bLeftOwner = false;   // Projectile.leftOwner (Projectile.java:58)
	bool bHit = false;         // this tick reached onHit (Projectile.hitTargetOrDeflectSelf)
};

bool MCProjectileMotion_Handles(const FString& Type);
void MCProjectileMotion_Forget(int32 Eid);
bool MCProjectileMotion_Hit(int32 Eid); // the last tick of this projectile met a block or an entity and called onHit
void MCProjectileMotion_Tick(FMCEntityRecord& E, FMCEntityMotion& M, const FMCPhysWorld& World,
	TFunctionRef<double()> NextDouble, TFunctionRef<double()> NextGaussian, const FVector* PlayerEye = nullptr);