// MCProfiler.h: the zones of a frame and the pie chart of F3 (ProfilerPieChart, FilledProfileResults, GuiProfilerChartRenderer). Zones are only timed while the chart is on.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCZone { FMCZone(const TCHAR* Name); ~FMCZone(); int32 Prev = -1; double T0 = 0; }; // game thread; Profiler.push / pop
void MCProfiler_Frame(bool bOn);                                       // once a frame: the last frame's zones become the chart
void MCProfiler_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH);
void MCProfiler_Key(int32 Digit);                                      // 0 goes up, 1.. opens an entry
