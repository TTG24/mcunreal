// MCHidden.h: what is wholly behind solid blocks needs no drawing: item frames, chests, heads, signs, mobs, dropped items. Java draws all of it (only whole sections of 16 blocks are left out),
// the picture is the same. Rays from the eye to many points of the box, on a thread of its own; only blocks that fill their whole cube with a solid picture count. Not in the realistic looks: there
// a shadow or a reflection shows what stands behind a wall.
#pragma once

#include "CoreMinimal.h"

class UMCConnection;
class UMCWorldManager;

namespace MCHidden
{
	void Frame(const UMCConnection& C, const UMCWorldManager& W, const FVector& Eye); // once a picture, before anything is asked. Minecraft axes, blocks
	bool Is(uint64 Key, const FVector& Lo, const FVector& Hi);                        // this box, by what the rays of the last pictures found. A new key counts as seen
	int32 Count();                                                                    // how many of those asked in the last picture were hidden
}
