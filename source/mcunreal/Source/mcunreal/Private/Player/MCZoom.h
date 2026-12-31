// Looking closer while a key is held (C), the wheel goes nearer and farther. Not in Java: made for those who see badly.
#pragma once

#include "CoreMinimal.h"

void MCZoom_Hold(bool bHeld, float Seconds); // once a frame
float MCZoom_Now();                          // how many times larger all is right now, 1: not at all
bool MCZoom_Wheel(double Up);                // true: the wheel was for the zoom
