// MCBlockInteractor.h: which block somebody looks at.
#pragma once
#include "CoreMinimal.h"

class UMCConnection;
struct FMCBlockHit { bool bHit = false; int32 PosX = 0, PosY = 0, PosZ = 0; uint8 Face = 0; float CursorX = 0, CursorY = 0, CursorZ = 0; bool bInside = false; }; // Cursor: where on the block, 0 to 1; Inside: the eye is in it

bool MCRaycastBlocks(const UMCConnection& C, const FVector& Eye, const FVector& Way, float Reach, FMCBlockHit& Hit); // by the shapes of the blocks
bool MCRaycastSeen(const UMCConnection& C, const FVector& Eye, const FVector& Way, float Reach, FMCBlockHit& Hit);   // the same, but from the air into water the look bends as the picture shows it with ULTRA
