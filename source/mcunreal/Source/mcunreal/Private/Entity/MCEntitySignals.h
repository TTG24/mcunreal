// Single moments of an entity that the server sends as a number: hearts, a broken sword, a saving totem. Makes what one sees, hears and feels of them.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;

namespace MCEntitySignals
{
	void Happen(UMCConnection& C, int32 Eid, uint8 Signal);
	float SinceSpearHit(int32 Eid, float Partial); // ticks since it hit something with a charged spear; 0: never
}
