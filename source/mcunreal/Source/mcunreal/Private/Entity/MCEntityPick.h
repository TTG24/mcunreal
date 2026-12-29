// What a look or a flying projectile meets among the entities: ProjectileUtil's entity clips over the store, and the ender dragon's eight parts,
// which are entities of their own in Java (EnderDragonPart) and exist only on the client side of the connection.
#pragma once
#include "CoreMinimal.h"

struct FMCEntityRecord;
class FMCEntityStore;

namespace MCEntityPick
{
	struct FHit { int32 Eid = -1, Owner = -1; FVector Loc = FVector::ZeroVector, Pos = FVector::ZeroVector; double DistSqr = 0; }; // Eid: the id for the server (a dragon part has its own); Owner: the record it belongs to; Pos: position of the entity hit

	bool Look(const FMCEntityStore& Store, const FVector& From, const FVector& Dir, double MaxDist, FHit& Out);
	bool Projectile(const FMCEntityStore& Store, const FMCEntityRecord& Source, int32 TickCount, const FVector& From, const FVector& To, bool& bLeftOwner, FHit& Out);

	constexpr int32 DragonParts = 8;
	void DragonTick(const FMCEntityRecord& E, bool bSitting);
	const FVector* DragonAt(int32 Eid, FVector2f* OutSizes = nullptr); // positions of the parts after the last tick, null before the first; OutSizes: 8 of width, height
	void DragonForget(int32 Eid);
	void PartBox(const FVector& At, const FVector2f& Size, FVector& Lo, FVector& Hi);
}
