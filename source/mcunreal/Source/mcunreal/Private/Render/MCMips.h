// The smaller sizes of a picture, for things that are far away. Bytes lie as blue, green, red, alpha.
#pragma once
#include "CoreMinimal.h"

struct FMCMipLook { enum EHow : uint8 { Auto, Mean, Cutout, Strict, Dark }; EHow How = Auto; float Bias = 0; }; // Cutout: as much of it stays visible as before; Strict: also where it is thin; Dark: gets darker, as leaves in the distance do; Bias: added to the alpha
void MCMips_Spread(TArray<uint8>& Px, int32 W, int32 H); // empty pixels get the colour of the nearest one, so that no edge shows
void MCMips_Shade(TArray<uint8>& Px, int32 W, int32 H); // or a dark one that suits all
void MCMips_Make(const TArray<uint8>& From, int32 FromW, const FIntRect& Part, bool bHoles, const FMCMipLook& Look, int32 Levels, TArray<TArray<uint8>>& Out); // Out[0]: the part itself; bHoles: it has empty pixels
