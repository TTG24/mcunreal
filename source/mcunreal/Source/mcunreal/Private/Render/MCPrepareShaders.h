// MCPrepareShaders.h: draws everything the game can draw once behind the title and loading screens, for every preset, so that its shaders are compiled and the graphics driver has its pipelines before they are needed (option
// "Precompile Shaders").
#pragma once
#include "CoreMinimal.h"

void MCPrepareShaders_Tick(class APlayerController* PC, bool bInPlay); // once a frame, also on the title screen
FString MCPrepareShaders_Text(); // what the title and loading screens say; empty when nothing is left to do
