// Looking closer with a key (C), the wheel goes nearer and farther. Not in Java: made for those who see badly. Settings: Accessibility (zoomToggle, zoomLevel, zoomRemember, zoomSmooth).
#pragma once

#include "CoreMinimal.h"

void MCZoom_Frame(bool bKey, bool bMayStart, bool bMayStay, float Seconds); // once a frame. bMayStart: the key counts for the world now; bMayStay: a zoom that was switched on stays (also behind a page)
float MCZoom_Now();                          // how many times larger all is right now, 1: not at all
bool MCZoom_Wheel(double Up);                // true: the wheel was for the zoom
