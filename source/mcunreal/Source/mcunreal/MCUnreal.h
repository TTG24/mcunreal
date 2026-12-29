// What every file of the game may use: the log, the version, the title of the window.
#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogMCUnreal, Log, All);
DECLARE_LOG_CATEGORY_EXTERN(LogMCNoise, Log, All); // a line for every packet, chunk and mesh: tests read them, play.bat turns them off