// What the game was doing, attached to every crash report (GameData in CrashContext.runtime-xml) and collected by G:/minecraftunreal/crashlog.py.
#pragma once

#include "CoreMinimal.h"

namespace MCCrashNotes
{
	void Start();                                      // module start: build stamp, running marker, ensure logging
	void Set(const TCHAR* Key, const FString& Value);  // "doing", "place", ... shown as MC_<key>
	void Doing(const TCHAR* What);                     // cheap: remembers the last eight steps, for risky work such as uploads, loads and packets
}
