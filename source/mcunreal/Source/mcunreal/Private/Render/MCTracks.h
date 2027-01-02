// MCTracks.h: what feet leave in snow, sand and leaves (ULTRA): single prints, set down when the leg in the picture stands on the ground, and what is pushed aside round them.
#pragma once
#include "CoreMinimal.h"
namespace MCTracks
{
	void Frame(const FVector& Eye, bool bAnew); // Eye in Unreal units
	FVector2f At(double X, double Z, int32 Level); // x: how deep it is trodden there 0..1, y: what was pushed up there, in blocks
}
