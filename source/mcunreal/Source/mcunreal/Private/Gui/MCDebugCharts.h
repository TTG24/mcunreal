// The charts of F3 + 1, 2 and 3: pictures, ticks, network and where the time goes.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCChartStorage // the last 240 samples; each can have several parts
{
	static constexpr int32 Most = 240; explicit FMCChartStorage(int32 InParts) : Parts(InParts) { Values.SetNumZeroed(Most * Parts); }
	void LogSample(const int64* From) { FMemory::Memcpy(&Values[Next * Parts], From, Parts * sizeof(int64)); Next = (Next + 1) % Most; Count = FMath::Min(Count + 1, Most); } int64 Get(int32 I, int32 Part = 0) const { return Values[(Next - Count + I + Most) % Most * Parts + Part]; } int32 GetSize() const { return Count; } // Get(0): the oldest one
private:
	int32 Parts, Next = 0, Count = 0; TArray<int64> Values;
};
extern bool GMCChartProfilerOn, GMCChartFpsOn, GMCChartNetworkOn;
extern FMCChartStorage GMCChartFrameTime, GMCChartTickTime, GMCChartPing, GMCChartBandwidth; // nanoseconds, nanoseconds (all, the tick, tasks, waiting), milliseconds, bytes in a tick
void MCDChart_ToggleProfiler(); void MCDChart_ToggleFps(); void MCDChart_ToggleNetwork(); bool MCDChart_ShowFps(); bool MCDChart_ShowNetwork(); void MCDChart_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH);
