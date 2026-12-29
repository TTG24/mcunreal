#include "Gui/MCDebugCharts.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCChat.h"
#include "Gui/MCProfiler.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Player/MCUnrealPlayerController.h"

bool GMCChartProfilerOn = false, GMCChartFpsOn = false, GMCChartNetworkOn = false;
FMCChartStorage GMCChartFrameTime(1), GMCChartTickTime(4), GMCChartPing(1), GMCChartBandwidth(1);

namespace
{
constexpr int32 High = 60, Back = 0x90505050, Words = 0xFFE0E0E0, White = -1, Green = 0xFF00FF00, Yellow = 0xFFFFFF00, Red = 0xFFFF0000, Cyan = 0xFF00FFFF; constexpr double Ms = 1e6;
struct FStop { double At; int32 Ink; }; struct FMark { double At; FString Text; int32 Ink; bool bLine; };
struct FPlan // how one chart looks
{
	const FMCChartStorage& Of; TFunction<double(double)> Height; FStop Stops[3]; TFunction<FString(double)> Say; TArray<FMark> Marks; TArray<int32> Parts; // Height: in points for a value; Parts: colours of the parts that stack up inside a bar
};
int32 Round(double V) { return FMath::FloorToInt32(V + 0.5); }
int32 InkAt(const FStop (&S)[3], double V) { V = FMath::Clamp(V, S[0].At, S[2].At); const int32 I = V >= S[1].At; const double A = (V - S[I].At) / (S[I + 1].At - S[I].At); uint32 C = 0; for (int32 B = 0; B < 32; B += 8) { const int32 X = S[I].Ink >> B & 255, Y = S[I + 1].Ink >> B & 255; C |= (uint32)(X + FMath::FloorToInt32((Y - X) * A)) << B; } return (int32)C; }
void Draw(FMCGuiList& L, const FPlan& P, int32 X, int32 W, int32 Bottom)
{
	const int32 Top = Bottom - High; L.Fill(X, Top, X + W, Bottom, Back); const int32 Fits = W - 2, From = FMath::Max(0, FMCChartStorage::Most - Fits), N = P.Of.GetSize() - From; double Low = MAX_dbl, Peak = -MAX_dbl, Sum = 0; for (int32 I = 0; I < N; ++I)
	{
		const int64 V = P.Of.Get(From + I); const double Busy = P.Parts.Num() ? V - P.Of.Get(From + I, 3) : V; Low = FMath::Min(Low, Busy); Peak = FMath::Max(Peak, Busy); Sum += Busy; const int32 Bx = X + 1 + I; L.Fill(Bx, Bottom - Round(P.Height(V)), Bx + 1, Bottom, InkAt(P.Stops, V));
		double Rest = Busy; int32 Y = Bottom; for (int32 K = 0; K < P.Parts.Num(); ++K) { const double Part = K + 1 < P.Parts.Num() ? (double)P.Of.Get(From + I, K + 1) : Rest; Rest -= Part; const int32 H = Round(P.Height(Part)); L.Fill(Bx, Y - H, Bx + 1, Y, P.Parts[K]); Y -= H; } // the last part is what is left
	}
	L.Fill(X, Top, X + W, Top + 1, White); L.Fill(X, Bottom - 1, X + W, Bottom, White); L.Fill(X, Top + 1, X + 1, Bottom, White); L.Fill(X + W - 1, Top + 1, X + W, Bottom, White);
	if (N > 0) { const int32 Y = Top - 9; const FMCRichText Most = MCPlainText(P.Say(Peak) + TEXT(" max")); L.String(MCPlainText(P.Say(Low) + TEXT(" min")), X + 2, Y, Words); L.Centered(MCPlainText(P.Say(Sum / N) + TEXT(" avg")), X + W / 2, Y, Words); L.String(Most, X + W - L.WidthOf(Most) - 2, Y, Words); }
	for (const FMark& M : P.Marks) { const int32 Y = Bottom - Round(P.Height(M.At)); if (M.bLine) L.Fill(X, Y - M.Text.IsEmpty(), X + W, Y + (M.Text.IsEmpty() ? 0 : 1), M.Ink); if (M.Text.Len()) { const FMCRichText T = MCPlainText(M.Text); L.Fill(X + 1, Y + 1, X + 2 + L.WidthOf(T), Y + 10, Back); L.String(T, X + 2, Y + 2, Words, false); } }
}
FString InMs(double Ns) { return FString::Printf(TEXT("%d ms"), Round(Ns / Ms)); }
FString PerSecond(double Bytes) { return Bytes >= 1 << 20 ? FString::Printf(TEXT("%.1f MiB/s"), Bytes / (1 << 20)) : Bytes >= 1024 ? FString::Printf(TEXT("%.1f KiB/s"), Bytes / 1024) : FString::Printf(TEXT("%lld B/s"), (int64)Bytes); }

void Frames(FMCGuiList& L, int32 X, int32 W, int32 Y) { FPlan P{ GMCChartFrameTime, [](double Ns) { return Ns / Ms * High * 30 / 1000; }, { { 0, Green }, { 28 * Ms, Yellow }, { 56 * Ms, Red } }, InMs }; P.Marks = { { 1e9 / 30, TEXT("30 fps"), White, false }, { 1e9 / 60, TEXT("60 fps"), White, true } }; if (const double Limit = GMCOptions.Get(TEXT("maxFps")); Limit > 0 && Limit <= 250) P.Marks.Add({ 1e9 / Limit, FString(), Cyan, true }); Draw(L, P, X, W, Y); }
void Ticks(FMCGuiList& L, int32 X, int32 W, int32 Y) { const double Tick = 1e9 / GMC264TickRateManager.TickRate; FPlan P{ GMCChartTickTime, [Tick](double Ns) { return Ns / Tick * High; }, { { Tick, Green }, { Tick * 1.125, Yellow }, { Tick * 1.25, Red } }, InMs }; P.Marks = { { Tick, FString::Printf(TEXT("%.1f tps"), 1e9 / Tick), White, false } }; P.Parts = { (int32)0xFF991111, (int32)0xFFBA995F, (int32)0xFF5F0E8C }; Draw(L, P, X, W, Y); }
void Pings(FMCGuiList& L, int32 X, int32 W, int32 Y) { FPlan P{ GMCChartPing, [](double V) { return V * High / 500; }, { { 0, Green }, { 250, Yellow }, { 500, Red } }, [](double V) { return FString::Printf(TEXT("%d ms"), Round(V)); } }; P.Marks = { { 500, TEXT("500 ms"), White, false } }; Draw(L, P, X, W, Y); }
void Traffic(FMCGuiList& L, int32 X, int32 W, int32 Y) // on a scale that grows ever slower, up to a mebibyte
{
	constexpr double Second = 20; FPlan P{ GMCChartBandwidth, [](double V) { return FMath::Loge(V * Second + 1) * High / FMath::Loge(1048576.0); }, { { 0, Cyan }, { 8192 / Second, (int32)0xFFA0A0FF }, { 10485760 / Second, Red } }, [](double V) { return PerSecond(V * Second); } }; for (const int32 B : { 64, 1024, 16384, 1048576 }) P.Marks.Add({ B / Second, PerSecond(B), White, B < 1048576 }); Draw(L, P, X, W, Y);
}

UMCConnection* Server() { UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const AMCUnrealPlayerController* C = W ? Cast<AMCUnrealPlayerController>(GEngine->GetFirstLocalPlayerController(W)) : nullptr; return C ? C->Connection : nullptr; }
void Watch() // samples come from the moment that a chart was first asked for
{
	static bool bOn = false; if (bOn) return; bOn = true; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float Took)
	{
		const int64 Ns = (int64)(Took * 1e9); GMCChartFrameTime.LogSample(&Ns); static double Next = 0, Had = -1; const double Now = FPlatformTime::Seconds() * 1000; if (!MCDChart_ShowNetwork() || Now < Next) return true; Next = Now + 50; UMCConnection* C = Server(); if (!C) return true; if (C->IsConnected()) C->SendPingRequest((int64)Now); const double Ping = C->PingRttMs; if (Ping >= 0 && Ping != Had) { const int64 V = (int64)Ping; GMCChartPing.LogSample(&V); } Had = Ping; return true;
	}));
}
void Toggle(bool& bThis, bool* bOther = nullptr) { bThis = !GMCF3Open || !bThis; if (bThis) { GMCF3Open = true; if (bOther) *bOther = false; } Watch(); }
}

void MCDChart_ToggleNetwork() { Toggle(GMCChartNetworkOn, &GMCChartFpsOn); }
void MCDChart_ToggleFps() { Toggle(GMCChartFpsOn, &GMCChartNetworkOn); }
void MCDChart_ToggleProfiler() { Toggle(GMCChartProfilerOn); }
bool MCDChart_ShowFps() { return GMCF3Open && GMCChartFpsOn; }
bool MCDChart_ShowNetwork() { return GMCF3Open && GMCChartNetworkOn; }
void MCDChart_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH)
{
	const int32 W = FMath::Min(FMCChartStorage::Most + 2, GuiW / 2); if (GMCF3Open && GMCChartProfilerOn) MCProfiler_Draw(L, GuiW, GuiH); if (MCDChart_ShowFps()) { Frames(L, 0, W, GuiH); if (GMCChartTickTime.GetSize()) Ticks(L, GuiW - W, W, GuiH); }
	if (MCDChart_ShowNetwork() && Server()) { if (GMCServerPacks.ServerKey != MCOwnWorldKey()) Traffic(L, 0, W, GuiH); Pings(L, GuiW - W, W, GuiH); }
}
