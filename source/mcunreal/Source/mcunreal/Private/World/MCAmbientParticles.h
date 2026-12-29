// The particles of ClientLevel.animateTick (Block.animateTick, Fluid.animateTick, drips, biome particles) and of the block entities that tick on the
// client: campfires, spawners, trial spawners, vaults, conduits, potent sulfur. Sounds of animateTick are in Sound/MCBlockAmbience.cpp.
#pragma once

#include "Render/MCWeather.h"
#include "World/MCSpecialBlocks.h"

class UMCConnection;
class UMCWorldManager;

namespace MCAmbientParticles
{
	void Animate(UMCConnection& C, UMCWorldManager* WM, FMCWeaRandom& R, int32 X, int32 Y, int32 Z, uint32 State); // one doAnimateTick position, air too
	void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks);
	void ForgetChunk(int32 CX, int32 CZ);
	void Tick(UMCConnection& C, UMCWorldManager* WM); // Level.tickBlockEntities, 20 Hz
	void Clear();
	void BlockEvent(int32 X, int32 Y, int32 Z); // PotentSulfurBlock.triggerEvent: the eruption starts over; NoteBlock.triggerEvent :142-167: the note particle
	bool IsReplaceable(uint32 State); // BlockState.canBeReplaced(): the property, air included
	bool IsFlammable(uint32 State);   // FireBlock.canBurn (:267-269)
	void BlockUse(int32 X, int32 Y, int32 Z, uint32 State); // client-side one-shots: LeverBlock.useWithoutItem :65-69, RedStoneOreBlock.useItemOn :56-57 / stepOn :38-44, CampfireBlock douse :187-195
}
