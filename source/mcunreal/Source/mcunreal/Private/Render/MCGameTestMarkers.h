// GameTestBlockHighlightRenderer.java: the green blocks with their relative position that the game test commands (/test pos ...) show for ten seconds.
#pragma once
#include "CoreMinimal.h"

void MCGameTestMarkers_Draw(UWorld* W); // once per frame, from MCBlockFx::Draw; the markers are GMCGameTestHighlights (Net/MCDebugValues.h)
