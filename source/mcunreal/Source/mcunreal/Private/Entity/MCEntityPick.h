// What a look or a flying projectile meets among the entities: ProjectileUtil's entity clips over the store, and the ender dragon's eight parts,
// which are entities of their own in Java (EnderDragonPart) and exist only on the client side of the connection.
#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;
class FMCEntityStore;

namespace MCEntityPick
{
	struct FHit { int32 Eid = -1, Owner = -1; FVector Loc = FVector::ZeroVector, Pos = FVector::ZeroVector; double DistSqr = 0; }; // Eid: the id for the server (a dragon part has its own); Owner: the record it belongs to; Pos: position of the entity hit

	// ProjectileUtil.getEntityHitResult(except, from, to, box, CAN_BE_PICKED, maxValue) (:97-146) for the own player's eye; false = nothing nearer than MaxDist
	bool Look(const FMCEntityStore& Store, const FVector& From, const FVector& Dir, double MaxDist, FHit& Out);
	// ProjectileUtil.getEntityHitResult(level, source, from, to, box, canHitEntity, margin) (:157-184) with Projectile.canHitEntity (:399-406)
	bool Projectile(const FMCEntityStore& Store, const FMCEntityRecord& Source, int32 TickCount, const FVector& From, const FVector& To, bool& bLeftOwner, FHit& Out);

	constexpr int32 DragonParts = 8; // EnderDragon.subEntities (:101): head, neck, body, tail1..3, wing1, wing2; part i has the id of the dragon + i + 1 (:848)
	void DragonTick(const FMCEntityRecord& E, bool bSitting); // the flight history and the parts of EnderDragon.aiStep (:190, :252-310), once per game tick
	const FVector* DragonAt(int32 Eid, FVector2f* OutSizes = nullptr); // positions of the parts after the last tick, null before the first; OutSizes: 8 of width, height
	void DragonForget(int32 Eid);
	void PartBox(const FVector& At, const FVector2f& Size, FVector& Lo, FVector& Hi);
}
