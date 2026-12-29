// MCAmbientParticles.h: what blocks give off by themselves: smoke of torches, drops under water, leaves, sparks, bubbles.
#pragma once
#include "World/MCSpecialBlocks.h"

class UMCConnection; class UMCWorldManager;
namespace MCAmbientParticles
{
	void Animate(UMCConnection& C, UMCWorldManager* Map, int32 X, int32 Y, int32 Z, uint32 State); // for places near the player that are picked by chance, many in every tick
	void Tick(UMCConnection& C, UMCWorldManager* Map);                                             // for blocks that never rest: campfires, spawners, vaults, geysers
	void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks); void Clear();
	void BlockEvent(int32 X, int32 Y, int32 Z);                                                    // a note block sounds, a geyser starts
	void BlockUse(int32 X, int32 Y, int32 Z, uint32 State);                                        // the player pulls a lever, touches ore, lights a fire
	bool IsReplaceable(uint32 State); bool IsFlammable(uint32 State);                              // a block can be put into its place; fire eats it
}
