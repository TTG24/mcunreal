// Which creature or thing the crosshair or something that flies meets first, and the eight parts of an ender dragon, each of which can be hit by itself.
#pragma once
#include "CoreMinimal.h"
struct FMCEntityRecord; class FMCEntityStore;

namespace MCEntityPick
{
	struct FHit { int32 Eid = -1, Owner = -1; FVector Loc = FVector::ZeroVector, Pos = FVector::ZeroVector; double DistSqr = 0; }; // Eid: what the server calls it, a part of a dragon has a number of its own; Owner: the record it belongs to; Loc: where it was hit; Pos: where it stands
	bool Look(const FMCEntityStore& Store, const FVector& From, const FVector& Dir, double MaxDist, FHit& Out);
	bool Projectile(const FMCEntityStore& Store, const FMCEntityRecord& Source, int32 Age, const FVector& From, const FVector& To, bool& bLeftOwner, FHit& Out); // bLeftOwner: it has been clear of who shot it, from then on it may hit them; stays true

	constexpr int32 DragonParts = 8; // head, neck, body, three pieces of the tail, two wings
	void DragonTick(const FMCEntityRecord& Dragon, bool bSits); void DragonForget(int32 Eid);
	const FVector* DragonAt(int32 Eid, FVector2f* Sizes = nullptr); // where they were after the last tick, null before the first; Sizes: 8 times width and height
	void PartBox(const FVector& At, const FVector2f& Size, FVector& Lo, FVector& Hi); // a box that stands on At
}
