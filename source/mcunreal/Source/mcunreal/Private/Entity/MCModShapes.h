// MCModShapes.h: creatures and blocks that a mod draws by its own code. The hidden game (Net/MCShadow.h, Tools/shadow/Shapes.java) sends their finished faces and the pictures they wear; here they are kept and put into the world.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"

namespace MCModShapes
{
	void Hear(uint8 What, const TArray<uint8>& Word);                   // V: a shape, v: it is gone, X: a picture, p: all particles of mods
	void Forget(bool bPictures = false);                                // another world; bPictures: another hidden game, which counts its pictures anew
	bool Whole(int32 Eid), More(int32 Eid);                             // the creature is drawn by a mod; a mod adds something to it
	float Emit(int32 Eid, bool bWhole, FMCItemMeshes& Out);             // its faces, as they are now between the last two that came, around the place where it stands; back: how wide its shadow is
	void DrawBlocks(UWorld* World);                                     // once a frame, before MCGpuModels::Submit
}
