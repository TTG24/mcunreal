// MCPlainView.h: Performance Mode, the side of the game: gathers what is in the world and hands it to our own small renderer (MCTerrainGpu/MCPlain.h). Unreal's scene renderer rests meanwhile.
#pragma once
#include "CoreMinimal.h"

bool MCPlain_On();                    // the option is on
void MCPlain_Hook();                  // as early as there is a viewport
void MCPlain_Built(const class UProceduralMeshComponent* C); // this mesh was made anew, and nobody changes it without saying so here: its corners are turned into those of Performance Mode once, not in every picture
void MCPlain_Tick(class UWorld* W);   // once a frame, before the models are handed over (MCGpuModels::Submit)
