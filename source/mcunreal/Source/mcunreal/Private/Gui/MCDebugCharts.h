// F3 bottom charts: port of CL/gui/components/debugchart (AbstractDebugChart, FpsDebugChart, TpsDebugChart, PingDebugChart,
// BandwidthDebugChart) and of the ring buffer m264/net/minecraft/util/debugchart/LocalSampleLogger.java (SampleStorage.java is its interface).
// BandwidthDebugMonitor (m264/network) lives in UMCConnection: inbound bytes are counted in ProcessInBuf where the frames are read
// (Varint21FrameDecoder.java:56-58) and ticked into GMCChartBandwidth every 50 ms (Connection.java:369-371).
// ProfilerPieChart draws nothing: the project has no Profiler zones, so its results are always null and it returns without drawing (ProfilerPieChart.java).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// LocalSampleLogger (m264/util/debugchart/LocalSampleLogger.java): ring of CAPACITY = 240 samples of `dimensions` longs (:4, :15)
struct FMCChartStorage
{
	int32 Dimensions;
	TArray<int64> Samples; // Java long[240][dimensions] (:15), flattened row-major
	int32 Start = 0, Size = 0; // :6-7
	explicit FMCChartStorage(int32 Dims) : Dimensions(Dims) { Samples.Init(0, 240 * Dims); } // :13-16, Java new long[CAPACITY][dimensions] = 240*Dims zeroed longs
	void LogSample(const int64* Values) // AbstractSampleLogger.logSample stores into `sample` then useSample (LocalSampleLogger.java:19-27)
	{
		const int32 Next = WrapIndex(Start + Size); // :20 nextIndex = wrapIndex(start + size)
		for (int32 I = 0; I < Dimensions; ++I) Samples[Next * Dimensions + I] = Values[I]; // :21 System.arraycopy of the sample
		if (Size < 240) ++Size; // :22-23
		else Start = WrapIndex(Start + 1); // :25 start = wrapIndex(start + 1)
	}
	int64 Get(int32 Index, int32 Dim = 0) const // get(index, dimension) (:45-56); Java throws IndexOutOfBounds, here check()
	{
		check(Index >= 0 && Index < Size);
		check(Dim >= 0 && Dim < Dimensions);
		return Samples[WrapIndex(Start + Index) * Dimensions + Dim]; // :47 samples[wrapIndex(start + index)][dimension]
	}
	int32 GetSize() const { return Size; } // size() (:35-37)
	int32 WrapIndex(int32 Index) const { return Index % 240; } // wrapIndex (:58-60)
};

// DebugScreenOverlay render flags: renderProfilerChart / renderFpsCharts / renderNetworkCharts, all start false
extern bool GMCChartProfilerOn, GMCChartFpsOn, GMCChartNetworkOn;
// Loggers (DebugScreenOverlay.java:61-64): frameTimeLogger = LocalSampleLogger(1), tickTimeLogger = LocalSampleLogger(4),
// pingLogger = LocalSampleLogger(1), bandwidthLogger = LocalSampleLogger(1)
extern FMCChartStorage GMCChartFrameTime;
extern FMCChartStorage GMCChartTickTime; // fed by ClientboundDebugSamplePacket 0x1F (MCConnection.cpp HandlePlayCb -> logRemoteSample, DebugScreenOverlay.java:463-468); the server sends them only after the ClientDebugSubscriber subscription request (SB 0x1D)
extern FMCChartStorage GMCChartPing;
extern FMCChartStorage GMCChartBandwidth; // fed by UMCConnection's BandwidthDebugMonitor replica (BandwidthDebugMonitor.java:18-20), drawn left of the ping chart with F3+3 (DebugScreenOverlay.java:287-289)

void MCDChart_ToggleProfiler(); // toggleProfilerChart (DebugScreenOverlay.java:436-441), key.debug.profilingChart = F3+1 (MCOptions.cpp:319)
void MCDChart_ToggleFps(); // toggleFpsCharts (DebugScreenOverlay.java:419-425), key.debug.fpsCharts = F3+2 (MCOptions.cpp:320)
void MCDChart_ToggleNetwork(); // toggleNetworkCharts (DebugScreenOverlay.java:411-417), key.debug.networkCharts = F3+3 (MCOptions.cpp:321)
bool MCDChart_ShowFps(); // showFpsCharts (DebugScreenOverlay.java:403-405) = isOverlayVisible (GMCF3Open) && renderFpsCharts
bool MCDChart_ShowNetwork(); // showNetworkCharts (DebugScreenOverlay.java:399-401)
void MCDChart_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH); // chart block of DebugScreenOverlay.java:272-294 at the bottom of the F3 screen