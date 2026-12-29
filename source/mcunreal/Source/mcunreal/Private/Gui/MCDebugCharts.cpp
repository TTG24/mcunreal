#include "Gui/MCDebugCharts.h"
#include "Gui/MCProfiler.h"
#include "Net/MCServerPacks.h" // GMCServerPacks.ServerKey: the own world is 127.0.0.1:25600
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCChat.h" // GMCF3Open = debugEntries.isOverlayVisible (MCChat.h:60)
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h" // Q380: GMC264TickRateManager — TpsDebugChart msptSupplier (TickRateManager.java:17, :24-26)
#include "Player/MCOptions.h" // GMCOptions.Get(TEXT("maxFps")) = options.framerateLimit (MCOptions.cpp:92-94, default 120)
#include "Player/MCUnrealPlayerController.h"

bool GMCChartProfilerOn = false, GMCChartFpsOn = false, GMCChartNetworkOn = false; // DebugScreenOverlay render flags, start false
FMCChartStorage GMCChartFrameTime(1); // DebugScreenOverlay.java:61
FMCChartStorage GMCChartTickTime(4); // :62
FMCChartStorage GMCChartPing(1); // :63
FMCChartStorage GMCChartBandwidth(1); // :64

namespace
{
	int32 MCDChart_Round(double V) { return (int32)FMath::FloorToFloat((float)V + 0.5F); } // Java Math.round(double) = floor(x + 0.5), then the (int) cast of the charts

	int32 MCDChart_LerpInt(float Alpha, int32 P0, int32 P1) // Mth.lerpInt (Mth.java:531-533): p0 + Mth.floor(alpha * (p1 - p0))
	{
		return P0 + FMath::FloorToInt32(Alpha * (float)(P1 - P0));
	}

	int32 MCDChart_SrgbLerp(float Alpha, int32 P0, int32 P1) // ARGB.srgbLerp (ARGB.java:251-257): per-channel Mth.lerpInt on alpha/red/green/blue (>>> 24, >> 16 & 0xFF, >> 8 & 0xFF, & 0xFF per :54-68), packed by ARGB.color (:70-72)
	{
		const int32 A = MCDChart_LerpInt(Alpha, P0 >> 24 & 0xFF, P1 >> 24 & 0xFF);
		const int32 R = MCDChart_LerpInt(Alpha, P0 >> 16 & 0xFF, P1 >> 16 & 0xFF);
		const int32 G = MCDChart_LerpInt(Alpha, P0 >> 8 & 0xFF, P1 >> 8 & 0xFF);
		const int32 B = MCDChart_LerpInt(Alpha, P0 & 0xFF, P1 & 0xFF);
		return (A & 0xFF) << 24 | (R & 0xFF) << 16 | (G & 0xFF) << 8 | (B & 0xFF);
	}

	int32 MCDChart_ColorBetween(double Sample, double Min, int32 MinColor, double Mid, int32 MidColor, double Max, int32 MaxColor) // AbstractDebugChart.getSampleColor (:94-99)
	{
		Sample = FMath::Clamp(Sample, Min, Max); // Math.clamp (:95)
		return Sample < Mid // :96-98
			? MCDChart_SrgbLerp((float)((Sample - Min) / (Mid - Min)), MinColor, MidColor)
			: MCDChart_SrgbLerp((float)((Sample - Mid) / (Max - Mid)), MidColor, MaxColor);
	}

	void MCDChart_StringWithShade(FMCGuiList& L, const FString& Str, int32 X, int32 Y) // extractStringWithShade (AbstractDebugChart.java:83-86)
	{
		L.Fill(X, Y, X + L.WidthOf(MCPlainText(Str)) + 1, Y + 9, -1873784752); // :84 backdrop 0x90505050, font.width(str) + 1 wide
		L.String(MCPlainText(Str), X + 1, Y + 1, -2039584, false); // :85 text at +1,+1 in 0xFFE0E0E0, shadow false
	}

	struct FMCChartFns // the abstract methods of AbstractDebugChart each chart supplies
	{
		TFunction<int64(const FMCChartStorage&, int32)> Agg;     // getValueForAggregation (:76-78)
		TFunction<int32(double)> Height;                          // getSampleHeight (:90)
		TFunction<int32(int64)> Color;                            // getSampleColor (:92)
		TFunction<FString(double)> Display;                       // toDisplayString (:88)
		TFunction<void(FMCGuiList&, int32, int32, int32)> Bars;   // extractAdditionalSampleBars (:73-74)
		TFunction<void(FMCGuiList&, int32, int32, int32)> Labels; // extractAdditionalLinesAndLabels (:80-81)
	};

	void MCDChart_Extract(FMCGuiList& L, int32 Left, int32 Width, int32 Bottom, const FMCChartStorage& Storage, const FMCChartFns& Fns) // AbstractDebugChart.extractRenderState (:27-59)
	{
		L.Fill(Left, Bottom - 60, Left + Width, Bottom, -1873784752); // :28 CHART_HEIGHT = 60 (:9), backdrop 0x90505050
		int64 Avg = 0, Min = 2147483647LL, Max = -2147483648LL; // :29-31
		const int32 StartIndex = FMath::Max(0, 240 - (Width - 2)); // :32 capacity (LocalSampleLogger.java:4) - (width - 2)
		const int32 SampleCount = Storage.GetSize() - StartIndex; // :33
		for (int32 I = 0; I < SampleCount; ++I)
		{
			const int32 CurrentX = Left + I + 1; // :36
			const int32 SampleIndex = StartIndex + I; // :37
			const int64 ValueForAggregation = Fns.Agg(Storage, SampleIndex); // :38
			Min = FMath::Min(Min, ValueForAggregation); // :39
			Max = FMath::Max(Max, ValueForAggregation); // :40
			Avg += ValueForAggregation; // :41
			const int64 Value = Storage.Get(SampleIndex); // extractMainSampleBar (:67)
			const int32 SampleHeight = Fns.Height((double)Value); // :68 getSampleHeight
			L.Fill(CurrentX, Bottom - SampleHeight, CurrentX + 1, Bottom, Fns.Color(Value)); // :69-70 getSampleColor, fill(currentX, bottom - sampleHeight, currentX + 1, bottom, color)
			Fns.Bars(L, Bottom, CurrentX, SampleIndex); // extractSampleBars (:61-64) calls extractAdditionalSampleBars (:63)
		}
		L.Fill(Left, Bottom - 60, Left + Width, Bottom - 59, -1); // :45 horizontalLine(left, left + width - 1, bottom - 60, -1) -> fill(x0, y, x1 + 1, y + 1) (GuiGraphicsExtractor.java:194-202)
		L.Fill(Left, Bottom - 1, Left + Width, Bottom, -1); // :46 horizontalLine(left, left + width - 1, bottom - 1, -1)
		L.Fill(Left, Bottom - 59, Left + 1, Bottom, -1); // :47 verticalLine(left, bottom - 60, bottom, -1) -> fill(x, y0 + 1, x + 1, y1) (GuiGraphicsExtractor.java:204-212)
		L.Fill(Left + Width - 1, Bottom - 59, Left + Width, Bottom, -1); // :48 verticalLine(left + width - 1, bottom - 60, bottom, -1)
		if (SampleCount > 0) // :49
		{
			const FString MinText = Fns.Display((double)Min) + TEXT(" min"); // :50 toDisplayString(min) + " min"; the long widens to the double parameter exactly (|min|, max < 2^53)
			const FString AvgText = Fns.Display((double)Avg / SampleCount) + TEXT(" avg"); // :51 toDisplayString((double)avg / sampleCount) + " avg"
			const FString MaxText = Fns.Display((double)Max) + TEXT(" max"); // :52 toDisplayString(max) + " max"
			L.String(MCPlainText(MinText), Left + 2, Bottom - 69, -2039584); // :53 text(minText, left + 2, bottom - 60 - 9, -2039584)
			L.Centered(MCPlainText(AvgText), Left + Width / 2, Bottom - 69, -2039584); // :54 centeredText(avgText, left + width / 2, bottom - 60 - 9, -2039584)
			L.String(MCPlainText(MaxText), Left + Width - L.WidthOf(MCPlainText(MaxText)) - 2, Bottom - 69, -2039584); // :55 text(maxText, left + width - font.width(maxText) - 2, bottom - 60 - 9, -2039584)
		}
		Fns.Labels(L, Left, Width, Bottom); // :58 extractAdditionalLinesAndLabels
	}

	void MCDChart_DrawFps(FMCGuiList& L, int32 Left, int32 Width, int32 Bottom) // FpsDebugChart.java
	{
		FMCChartFns Fns;
		Fns.Agg = [](const FMCChartStorage& S, int32 Idx) { return S.Get(Idx); }; // getValueForAggregation default (AbstractDebugChart.java:76-78)
		Fns.Height = [](double Nanos) { return MCDChart_Round(Nanos / 1000000.0 * 60.0 / 33.333333333333336); }; // getSampleHeight (FpsDebugChart.java:34-36), toMilliseconds = nanos / 1000000.0 (:43-45), CHART_TOP_VALUE (:11)
		Fns.Color = [](int64 Nanos) { return MCDChart_ColorBetween(Nanos / 1000000.0, 0.0, -16711936, 28.0, -256, 56.0, -65536); }; // getSampleColor (:39-41)
		Fns.Display = [](double Nanos) { return FString::Printf(TEXT("%d ms"), MCDChart_Round(Nanos / 1000000.0)); }; // toDisplayString (:29-31) "%d ms" of (int)Math.round(toMilliseconds(nanos))
		Fns.Bars = [](FMCGuiList&, int32, int32, int32) {}; // extractAdditionalSampleBars not overridden, empty (AbstractDebugChart.java:73-74)
		Fns.Labels = [](FMCGuiList& L2, int32 Left2, int32 Width2, int32 Bottom2)
		{
			MCDChart_StringWithShade(L2, TEXT("30 fps"), Left2 + 1, Bottom2 - 59); // extractAdditionalLinesAndLabels (:18-26): "30 fps" at bottom - 60 + 1 (:19)
			MCDChart_StringWithShade(L2, TEXT("60 fps"), Left2 + 1, Bottom2 - 29); // "60 fps" at bottom - 30 + 1 (:20)
			L2.Fill(Left2, Bottom2 - 30, Left2 + Width2, Bottom2 - 29, -1); // :21 horizontalLine(left, left + width - 1, bottom - 30, -1)
			const int32 FramerateLimit = (int32)GMCOptions.Get(TEXT("maxFps")); // options.framerateLimit().get() (:22); MCOptions.cpp:92-94 stores 10..260, 260 = max
			if (FramerateLimit > 0 && FramerateLimit <= 250) // :23
			{
				const int32 LineY = Bottom2 - MCDChart_Round((1000000000.0 / FramerateLimit) / 1000000.0 * 60.0 / 33.333333333333336) - 1; // :24 bottom - getSampleHeight(1.0E9 / framerateLimit) - 1
				L2.Fill(Left2, LineY, Left2 + Width2, LineY + 1, -16711681); // :24 horizontalLine(..., -16711681) red limit line
			}
		};
		MCDChart_Extract(L, Left, Width, Bottom, GMCChartFrameTime, Fns); // the chart reads frameTimeLogger (DebugScreenOverlay.java:61, :276)
	}

	void MCDChart_DrawTps(FMCGuiList& L, int32 Left, int32 Width, int32 Bottom) // TpsDebugChart.java
	{
		// msptSupplier (TpsDebugChart.java:15-20; DebugScreenOverlay.java:79-81): level == null ? 0.0F : level.tickRateManager().millisecondsPerTick().
		// TickRateManager.java:17 nanosecondsPerTick = (long)(1e9 / tickrate), :24-26 millisecondsPerTick = (float)nanos / 1e6f. The client
		// replica GMC264TickRateManager (MCProtocol.h:386-415) carries the tickrate (default 20.0f -> the vanilla 50 ms; fed by TICKING_STATE).
		const double MsPt = (double)((float)((int64)(1000000000.0 / (double)GMC264TickRateManager.TickRate)) / 1000000.0f);
		FMCChartFns Fns;
		Fns.Agg = [](const FMCChartStorage& S, int32 Idx) { return S.Get(Idx) - S.Get(Idx, 3); }; // getValueForAggregation (:42-44): FULL_TICK - IDLE (TpsDebugDimensions.java: FULL_TICK = 0, IDLE = 3)
		Fns.Height = [MsPt](double Nanos) { return MCDChart_Round(Nanos / 1000000.0 * 60.0 / MsPt); }; // getSampleHeight (:52-54)
		Fns.Color = [MsPt](int64 Nanos) { return MCDChart_ColorBetween(Nanos / 1000000.0, MsPt, -16711936, MsPt * 1.125, -256, MsPt * 1.25, -65536); }; // getSampleColor (:57-60)
		Fns.Display = [](double Nanos) { return FString::Printf(TEXT("%d ms"), MCDChart_Round(Nanos / 1000000.0)); }; // toDisplayString (:47-49)
		Fns.Bars = [MsPt](FMCGuiList& L2, int32 Bottom2, int32 CurrentX, int32 SampleIndex)
		{
			// extractAdditionalSampleBars (TpsDebugChart.java:29-39), stacked tick method / tasks / other bars
			const int64 TickMethodTime = GMCChartTickTime.Get(SampleIndex, 1); // :30 get(sampleIndex, TICK_SERVER_METHOD.ordinal() = 1)
			const int32 TickMethodHeight = MCDChart_Round((double)TickMethodTime / 1000000.0 * 60.0 / MsPt); // :31 getSampleHeight
			L2.Fill(CurrentX, Bottom2 - TickMethodHeight, CurrentX + 1, Bottom2, -6745839); // :32 fill, TICK_METHOD_COLOR (:12)
			const int64 TasksTime = GMCChartTickTime.Get(SampleIndex, 2); // :33 get(sampleIndex, SCHEDULED_TASKS.ordinal() = 2)
			const int32 TasksHeight = MCDChart_Round((double)TasksTime / 1000000.0 * 60.0 / MsPt); // :34
			L2.Fill(CurrentX, Bottom2 - TickMethodHeight - TasksHeight, CurrentX + 1, Bottom2 - TickMethodHeight, -4548257); // :35 fill, TASK_COLOR (:13)
			const int64 OtherTime = GMCChartTickTime.Get(SampleIndex) - GMCChartTickTime.Get(SampleIndex, 3) - TickMethodTime - TasksTime; // :36 FULL_TICK - IDLE - tickMethodTime - tasksTime
			const int32 OtherHeight = MCDChart_Round((double)OtherTime / 1000000.0 * 60.0 / MsPt); // :37
			L2.Fill(CurrentX, Bottom2 - OtherHeight - TasksHeight - TickMethodHeight, CurrentX + 1, Bottom2 - TasksHeight - TickMethodHeight, -10547572); // :38 fill, OTHER_COLOR (:14)
		};
		Fns.Labels = [MsPt](FMCGuiList& L2, int32 Left2, int32, int32 Bottom2)
		{
			const float Tps = (float)(1000.0 / MsPt); // :24 TimeUtil.MILLISECONDS_PER_SECOND = 1000 (TimeUtil.java:9) / mspt
			MCDChart_StringWithShade(L2, FString::Printf(TEXT("%.1f tps"), Tps), Left2 + 1, Bottom2 - 59); // :25 extractStringWithShade at bottom - 60 + 1
		};
		MCDChart_Extract(L, Left, Width, Bottom, GMCChartTickTime, Fns); // the chart reads tickTimeLogger (DebugScreenOverlay.java:62, :277-279)
	}

	void MCDChart_DrawPing(FMCGuiList& L, int32 Left, int32 Width, int32 Bottom) // PingDebugChart.java
	{
		FMCChartFns Fns;
		Fns.Agg = [](const FMCChartStorage& S, int32 Idx) { return S.Get(Idx); }; // getValueForAggregation default (AbstractDebugChart.java:76-78)
		Fns.Height = [](double Millis) { return MCDChart_Round(Millis * 60.0 / 500.0); }; // getSampleHeight (PingDebugChart.java:26-28), CHART_TOP_VALUE = 500 (:9)
		Fns.Color = [](int64 Millis) { return MCDChart_ColorBetween((double)Millis, 0.0, -16711936, 250.0, -256, 500.0, -65536); }; // getSampleColor (:31-33)
		Fns.Display = [](double Millis) { return FString::Printf(TEXT("%d ms"), MCDChart_Round(Millis)); }; // toDisplayString (:21-23) "%d ms" of (int)Math.round(millis)
		Fns.Bars = [](FMCGuiList&, int32, int32, int32) {}; // extractAdditionalSampleBars not overridden, empty (AbstractDebugChart.java:73-74)
		Fns.Labels = [](FMCGuiList& L2, int32 Left2, int32, int32 Bottom2)
		{
			MCDChart_StringWithShade(L2, TEXT("500 ms"), Left2 + 1, Bottom2 - 59); // extractAdditionalLinesAndLabels (:16-18) at bottom - 60 + 1
		};
		MCDChart_Extract(L, Left, Width, Bottom, GMCChartPing, Fns); // the chart reads pingLogger (DebugScreenOverlay.java:63, :291-292)
	}

	FString MCDChart_BwDisplay(double BytesPerSecond) // toDisplayStringInternal (BandwidthDebugChart.java:43-51)
	{
		if (BytesPerSecond >= 1048576.0) return FString::Printf(TEXT("%.1f MiB/s"), BytesPerSecond / 1048576.0); // :44-45, MEGABYTE (:14)
		if (BytesPerSecond >= 1024.0) return FString::Printf(TEXT("%.1f KiB/s"), BytesPerSecond / 1024.0); // :47-48, KILOBYTE (:13)
		return FString::Printf(TEXT("%lld B/s"), (int64)FMath::FloorToDouble(BytesPerSecond)); // :49 "%d" of Mth.floor(bytesPerSecond), Mth.floor(double) returns long
	}

	int32 MCDChart_BwHeight(double BytesPerSecond) // getSampleHeightInternal (BandwidthDebugChart.java:58-60): (int)Math.round(Math.log(bps + 1.0) * 60.0 / Math.log(1048576.0)), Math.log = FMath::Loge
	{
		return MCDChart_Round(FMath::Loge(BytesPerSecond + 1.0) * 60.0 / FMath::Loge(1048576.0));
	}

	void MCDChart_DrawBandwidth(FMCGuiList& L, int32 Left, int32 Width, int32 Bottom) // BandwidthDebugChart.java
	{
		FMCChartFns Fns;
		Fns.Agg = [](const FMCChartStorage& S, int32 Idx) { return S.Get(Idx); }; // getValueForAggregation default (AbstractDebugChart.java:76-78)
		Fns.Height = [](double BytesPerTick) { return MCDChart_BwHeight(BytesPerTick * 20.0); }; // getSampleHeight (:53-56) = internal(toBytesPerSecond(:67-69) bytesPerTick * 20.0)
		Fns.Color = [](int64 BytesPerTick) { return MCDChart_ColorBetween((double)BytesPerTick * 20.0, 0.0, -16711681, 8192.0, -6250241, 1.048576E7, -65536); }; // getSampleColor (:62-65); MIN/MID/MAX_COLOR (:10-12)
		Fns.Display = [](double BytesPerTick) { return MCDChart_BwDisplay(BytesPerTick * 20.0); }; // toDisplayString (:38-41) = internal(toBytesPerSecond(:67-69))
		Fns.Bars = [](FMCGuiList&, int32, int32, int32) {}; // extractAdditionalSampleBars not overridden, empty (AbstractDebugChart.java:73-74)
		Fns.Labels = [](FMCGuiList& L2, int32 Left2, int32 Width2, int32 Bottom2)
		{
			// extractAdditionalLinesAndLabels (:22-27): labeled lines at 64 / 1024 / 16384 B/s, then the shaded 1 MiB/s label (CHART_TOP_VALUE :15)
			const int32 BwLineVals[3] = { 64, 1024, 16384 }; // :23-25 extractLabeledLineAtValue
			for (int32 I = 0; I < 3; ++I)
			{
				const int32 BwLineY = Bottom2 - MCDChart_BwHeight((double)BwLineVals[I]); // extractLabeledLineAtValue (:29-31): bottom - getSampleHeightInternal(bytesPerSecond)
				MCDChart_StringWithShade(L2, MCDChart_BwDisplay((double)BwLineVals[I]), Left2 + 1, BwLineY + 1); // extractLineWithLabel (:33-34) extractStringWithShade(label, x + 1, y + 1)
				L2.Fill(Left2, BwLineY, Left2 + Width2, BwLineY + 1, -1); // :35 horizontalLine(x, x + width - 1, y, -1) -> fill(x, y, x + width, y + 1)
			}
			MCDChart_StringWithShade(L2, MCDChart_BwDisplay(1048576.0), Left2 + 1, Bottom2 - MCDChart_BwHeight(1048576.0) + 1); // :26
		};
		MCDChart_Extract(L, Left, Width, Bottom, GMCChartBandwidth, Fns); // the chart reads bandwidthLogger (DebugScreenOverlay.java:64, :287-289)
	}

	bool GMCChartTickerAdded = false;
	void MCDChart_EnsureTicker() // registered on the first toggle: Java logs frame time every frame (Minecraft.java:1458-1466) and pings only while the network chart shows
	{
		if (GMCChartTickerAdded) return;
		GMCChartTickerAdded = true;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float DeltaTime)
		{
			// Minecraft.java:1458-1466: frameDuration = currentTime - lastNanoTime each frame -> logFrameDuration (DebugScreenOverlay.java:443-445)
			const int64 FrameNs[1] = { (int64)(DeltaTime * 1000000000.0) }; // DeltaTime is the frame's FApp::GetDeltaTime the core ticker is fed; the chart shows ms (:29-31)
			GMCChartFrameTime.LogSample(FrameNs);
			// ClientPacketListener.java:2578-2581 tick(): showNetworkCharts() -> pingDebugMonitor.tick() sends ServerboundPingRequestPacket(Util.getMillis()) every client tick (20 Hz)
			static double NextPingMs = 0.0;
			const double NowMs = FPlatformTime::Seconds() * 1000.0;
			if (MCDChart_ShowNetwork() && NowMs >= NextPingMs)
			{
				NextPingMs = NowMs + 50.0;
				UWorld* GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCCreativeScreen.cpp:982 precedent
				APlayerController* PC = GEngine ? GEngine->GetFirstLocalPlayerController(GameW) : nullptr;
				const AMCUnrealPlayerController* MC = PC ? Cast<AMCUnrealPlayerController>(PC) : nullptr;
				UMCConnection* Conn = MC ? MC->Connection : nullptr;
				if (Conn && Conn->IsConnected()) Conn->SendPingRequest((int64)NowMs); // PingDebugMonitor.java:17-19; the RTT is measured on this clock (MCConnection.cpp:4592)
				// PingDebugMonitor.java:21-23 onPongReceived logs Util.getMillis()
				static double LastPingRtt = -1.0;
				if (Conn)
				{
					const double Rtt = Conn->PingRttMs; // MCConnection.h:271, -1 = no sample yet
					if (Rtt < 0) LastPingRtt = -1.0; // MCConnection.cpp:551 resets PingRttMs on a fresh connection
					else if (Rtt != LastPingRtt) { const int64 PingMs[1] = { (int64)Rtt }; GMCChartPing.LogSample(PingMs); LastPingRtt = Rtt; } // two identical consecutive RTTs log once, MCConnection has no pong counter
				}
			}
			return true;
		}));
	}
}

void MCDChart_ToggleNetwork() // toggleNetworkCharts (DebugScreenOverlay.java:411-417), KeyboardHandler.java:349-351 key.debug.networkCharts
{
	GMCChartNetworkOn = !GMCF3Open || !GMCChartNetworkOn; // :412, isOverlayVisible() is GMCF3Open (MCChat.h:60)
	if (GMCChartNetworkOn) { GMCF3Open = true; GMCChartFpsOn = false; } // :413-416 setOverlayVisible(true), renderFpsCharts = false
	MCDChart_EnsureTicker();
}

void MCDChart_ToggleFps() // toggleFpsCharts (DebugScreenOverlay.java:419-425), KeyboardHandler.java:346-348 key.debug.fpsCharts
{
	GMCChartFpsOn = !GMCF3Open || !GMCChartFpsOn; // :420
	if (GMCChartFpsOn) { GMCF3Open = true; GMCChartNetworkOn = false; } // :421-424 setOverlayVisible(true), renderNetworkCharts = false
	MCDChart_EnsureTicker();
}

void MCDChart_ToggleProfiler() // toggleProfilerChart (DebugScreenOverlay.java:436-441), KeyboardHandler.java:343-345 key.debug.profilingChart
{
	GMCChartProfilerOn = !GMCF3Open || !GMCChartProfilerOn; // :437
	if (GMCChartProfilerOn) GMCF3Open = true; // :438-440 setOverlayVisible(true); the pie chart itself has no data (no Profiler zones)
	MCDChart_EnsureTicker();
}

bool MCDChart_ShowFps() { return GMCF3Open && GMCChartFpsOn; } // showFpsCharts (DebugScreenOverlay.java:403-405)
bool MCDChart_ShowNetwork() { return GMCF3Open && GMCChartNetworkOn; } // showNetworkCharts (:399-401)

void MCDChart_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) // DebugScreenOverlay.java:272-294, bottom = scaledScreenHeight
{
	// :273 profilerPieChart.setBottomOffset(10) and :296-299 the pie chart itself: ProfilerPieChart draws only when its
	// results are non-null, and the project has no Profiler zones, so nothing is drawn here
	if (GMCF3Open && GMCChartProfilerOn) MCProfiler_Draw(L, GuiW, GuiH); // :296-299
	if (MCDChart_ShowFps())
	{
		const int32 MaxWidth = GuiW / 2; // :275 scaledScreenWidth / 2
		const int32 FpsWidth = FMath::Min(242, MaxWidth); // :276 getWidth(maxWidth) = min(capacity + 2, maxWidth) (AbstractDebugChart.java:19-21), capacity 240 (LocalSampleLogger.java:4)
		MCDChart_DrawFps(L, 0, FpsWidth, GuiH); // :276 extractRenderState(graphics, 0, width, scaledScreenHeight)
		if (GMCChartTickTime.GetSize() > 0) // :277 tickTimeLogger.size() > 0; fed by the 0x1F debug sample (MCConnection.cpp HandlePlayCb), so the chart draws only once server tick times arrived — as in Java before the subscription answer
		{
			const int32 TpsWidth = FMath::Min(242, MaxWidth); // :278 getWidth(maxWidth)
			MCDChart_DrawTps(L, GuiW - TpsWidth, TpsWidth, GuiH); // :279 extractRenderState(graphics, scaledScreenWidth - width, width, scaledScreenHeight)
		}
	}
	if (MCDChart_ShowNetwork())
	{
		UWorld* GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCCreativeScreen.cpp:982 precedent
		APlayerController* PC = GEngine ? GEngine->GetFirstLocalPlayerController(GameW) : nullptr;
		const AMCUnrealPlayerController* MC = PC ? Cast<AMCUnrealPlayerController>(PC) : nullptr;
		const UMCConnection* Conn = MC ? MC->Connection : nullptr;
		if (Conn) // :285 showNetworkCharts() && minecraft.getConnection() != null
		{
			const int32 MaxWidth = GuiW / 2; // :286
			// :287-288: the bandwidth chart draws left at x = 0 when !isLocalServer(): not in the own world (the bundled server)
			const int32 BandwidthWidth = FMath::Min(242, MaxWidth); // :288 bandwidthChart.getWidth(maxWidth), capacity 240 + 2 (AbstractDebugChart.java:19-21)
			if (GMCServerPacks.ServerKey != MCOwnWorldKey()) MCDChart_DrawBandwidth(L, 0, BandwidthWidth, GuiH); // :287-288 extractRenderState(graphics, 0, width, scaledScreenHeight)
			const int32 PingWidth = FMath::Min(242, MaxWidth); // :291 getWidth(maxWidth)
			MCDChart_DrawPing(L, GuiW - PingWidth, PingWidth, GuiH); // :292 extractRenderState(graphics, scaledScreenWidth - width, width, scaledScreenHeight)
		}
	}
}