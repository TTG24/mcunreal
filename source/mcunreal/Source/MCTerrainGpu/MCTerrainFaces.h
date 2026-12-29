// MCTerrainFaces.h: how a face of the terrain is kept: 8 bytes instead of 64, and nothing is lost. Counted in a real world (3.5 million faces, dev/wip/opt/an1.py): 30,000 different shapes with their places in the atlas and
// 157,000 different sets of colour and light on the four corners. So each of them lies once in a table, and a face is two numbers: which shape in which block of the section, and which shade.
#pragma once

#include "CoreMinimal.h"
#include "RHIFwd.h"
#include "RHIResources.h"

struct FMCGpuVertex; class FRHICommandListImmediate;
struct FMCGpuQuad { uint32 Shape = 0, Shade = 0; }; // Shape: bits 0..19 the shape, 20..23 x, 24..27 y, 28..31 z of the block. In the lists of orders (MCTerrainGpu_PackClear) just two words
struct FMCShape { uint32 W[16] = {}; };  // four corners of: x | y << 16, z | which way the place in the atlas is drawn in << 16, the place in the atlas, the direction of the whole face (octahedral)
struct FMCHue { uint32 W[4] = {}; };     // the colours of the four corners as they came
struct FMCShade { uint32 W[3] = {}; };   // which FMCHue, block light of the four, sky light of the four

namespace MCFaces
{
	uint32 Now();                                         // the half in use: asked once for a whole column
	FMCGpuQuad Pack(const FMCGpuVertex* Four, uint32 Half); // any thread
	bool Valid(const FMCGpuQuad& Q);                      // false: nothing of ours, memory that was read before it was written
	void Unpack(const FMCGpuQuad& Q, FMCGpuVertex* Four); // any thread; the same 64 bytes that went in
	void Upload(FRHICommandListImmediate& R);             // render thread, before columns that use what is new
	FRHIShaderResourceView* Shapes(); FRHIShaderResourceView* Shades(); FRHIShaderResourceView* Hues(); // render thread; never null after Upload
	bool TakeFull();                                      // game thread: once true when one half of a table is full. All columns have to be made anew then: they use the other half, and this one is emptied when nobody needs it
	void Uses(uint32 Half, int32 By);                     // render thread: so many columns more or less stand on this half
	void Release(); FString Report();
}
