// MCModSounds.h: sounds that mods start in the player's own game. The hidden game (Tools/shadow/Extras.java) is silent and says what it would play.
#pragma once
#include "CoreMinimal.h"

namespace MCModSounds { void Hear(uint8 What, const TArray<uint8>& Word); void StopAll(); } // Z: one begins, y: where it is now, z: it is over
