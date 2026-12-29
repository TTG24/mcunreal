// MCProfiler.cpp, see MCProfiler.h.
#include "Gui/MCProfiler.h"
#include "Gui/MCGuiDraw.h"
#include "HAL/PlatformTime.h"
#include "RenderCore.h" // GGameThreadTime and the other clocks
#include "RHI.h"

namespace
{
	constexpr TCHAR Sep = 0x1E;
	struct FEntry { FString Path; double Time = 0; };
	TArray<FEntry> GRun, GShown; bool GOn = false; int32 GAt = -1; double GStart = 0; FString GPath = TEXT("root");
	struct FPieField { FString Name; double Pct = 0, Global = 0; int32 Color() const { int32 H = 0; for (const TCHAR C : Name) H = (int32)((uint32)H * 31u + (uint32)(uint16)C); return (H & 11184810) + -12303292; } }; // String.hashCode

	int32 IndexOf(const FString& P) { for (int32 i = 0; i < GRun.Num(); ++i) if (GRun[i].Path == P) return i; FEntry E; E.Path = P; return GRun.Add(E); }
	double TimeOf(const FString& P) { for (const FEntry& E : GShown) if (E.Path == P) return E.Time; return 0; }
	TArray<FPieField> Times(const FString& Path) // getTimes
	{
		double Global = TimeOf(TEXT("root")), Total = 0; const double Self = TimeOf(Path); const FString Pre = Path + Sep; TArray<FPieField> R;
		const auto Direct = [&](const FString& K) { return K.Len() > Pre.Len() && K.StartsWith(Pre, ESearchCase::CaseSensitive) && K.Find(FString::Chr(Sep), ESearchCase::CaseSensitive, ESearchDir::FromStart, Pre.Len()) < 0; };
		for (const FEntry& E : GShown) if (Direct(E.Path)) Total += E.Time; const double Old = Total; Total = FMath::Max3(Total, Self, 1e-9); Global = FMath::Max(Global, Total);
		for (const FEntry& E : GShown) if (Direct(E.Path)) R.Add({ E.Path.Mid(Pre.Len()), E.Time * 100.0 / Total, E.Time * 100.0 / Global });
		if (Total > Old) R.Add({ TEXT("unspecified"), (Total - Old) * 100.0 / Total, (Total - Old) * 100.0 / Global });
		R.Sort([](const FPieField& A, const FPieField& B) { return A.Pct != B.Pct ? A.Pct > B.Pct : A.Name.Compare(B.Name, ESearchCase::CaseSensitive) > 0; }); R.Insert({ Path, 100.0, Total * 100.0 / Global }, 0); return R;
	}
	FString Pct(double V) { return FString::Printf(TEXT("%.2f%%"), V); } // "##0.00"
}

FMCZone::FMCZone(const TCHAR* Name) { if (!GOn) return; Prev = GAt; const FString P = (GAt >= 0 ? GRun[GAt].Path : FString(TEXT("root"))) + Sep + Name; GAt = IndexOf(P); T0 = FPlatformTime::Seconds(); }
FMCZone::~FMCZone() { if (T0 <= 0) return; if (GRun.IsValidIndex(GAt)) GRun[GAt].Time += FPlatformTime::Seconds() - T0; GAt = Prev; }

// mc.test.zones FRAMES: the zones of so many pictures, their mean in microseconds, in the log
static int32 GTestFrames = 0, GTestAll = 0; static TMap<FString, double> GTestSum;
static FAutoConsoleCommand GTestZones(TEXT("mc.test.zones"), TEXT("time of the parts of a picture on the game thread"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A) { GTestFrames = GTestAll = A.Num() ? FMath::Max(1, FCString::Atoi(*A[0])) : 120; GTestSum.Reset(); }));

void MCProfiler_Frame(bool bOn)
{
	// Every ten seconds the parts of 20 pictures go into the log of whoever plays: what costs time on a server cannot be rebuilt here (2026-12-28). "root" is the whole picture.
	static double NextLook = 0; if (GTestFrames == 0 && FPlatformTime::Seconds() > NextLook) { NextLook = FPlatformTime::Seconds() + 10.0; GTestFrames = GTestAll = 20; GTestSum.Reset(); }
	if (GTestFrames > 0)
	{
		bOn = true; if (GOn && GStart > 0) { for (const FEntry& E : GRun) GTestSum.FindOrAdd(E.Path) += E.Time; GTestSum.FindOrAdd(TEXT("root")) += FPlatformTime::Seconds() - GStart; }
		if (--GTestFrames == 0) { GTestSum.KeySort([](const FString& A, const FString& B) { return A < B; }); FString Out; for (const auto& P : GTestSum) if (P.Value * 1e6 / GTestAll >= 2.0) Out += FString::Printf(TEXT(" %s=%.0f"), *P.Key.Replace(*FString::Chr(Sep), TEXT("/")).Replace(TEXT("root/"), TEXT("")), P.Value * 1e6 / GTestAll); UE_LOG(LogTemp, Display, TEXT("ZONES:%s"), *Out); const auto Ms = [](uint32 C) { return FPlatformTime::ToMilliseconds(C); }; UE_LOG(LogTemp, Display, TEXT("CLOCKS: game %.1f waits %.1f, render %.1f waits %.1f, rhi %.1f, shown %.1f, card %.1f ms"), Ms(GGameThreadTime), Ms(GGameThreadWaitTime), Ms(GRenderThreadTime), Ms(GRenderThreadWaitTime), Ms(GRHIThreadTime), Ms(GSwapBufferTime), Ms(RHIGetGPUFrameCycles())); }
	}
	const double Now = FPlatformTime::Seconds(); if (GOn && GStart > 0) { GRun[IndexOf(TEXT("root"))].Time = Now - GStart; GShown = MoveTemp(GRun); }
	GRun.Reset(); GAt = -1; GOn = bOn; GStart = bOn ? Now : 0; if (!bOn) GShown.Reset(); else IndexOf(TEXT("root"));
}

void MCProfiler_Key(int32 Digit)
{
	if (!GShown.Num()) return; TArray<FPieField> F = Times(GPath); F.RemoveAt(0); int32 At = INDEX_NONE;
	if (Digit == 0) { if (GPath.FindLastChar(Sep, At)) GPath.LeftInline(At); return; }
	if (F.IsValidIndex(Digit - 1) && F[Digit - 1].Name != TEXT("unspecified")) GPath += FString::Chr(Sep) + F[Digit - 1].Name;
}

void MCProfiler_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) // extractRenderState, bottom offset 10
{
	if (!GShown.Num()) return; TArray<FPieField> List = Times(GPath); const FPieField Node = List[0]; List.RemoveAt(0);
	const int32 CX = GuiW - 140, Left = CX - 130, Right = CX + 130, Bottom = GuiH - 10 - 5, TextY = Bottom - List.Num() * 9, CY = TextY - 62 - 5; const auto W = [&L](const FString& S) { return L.WidthOf(MCPlainText(S)); };
	const FString Glob = Pct(Node.Global); const int32 GW = W(Glob), Zero = W(TEXT("[0] ")), TopW = Right - GW - 5 - Left - Zero; FString Name = Node.Name.Replace(TEXT("\x1e"), TEXT(".")); TArray<FString> Parts, Lines; Name.ParseIntoArray(Parts, TEXT("."), false); FString Cur; // splitNodeName
	for (int32 i = 0; i < Parts.Num();) { const FString P = (i ? TEXT(".") : TEXT("")) + Parts[i]; if (W(Cur + P) > (Lines.Num() ? TopW - 10 : TopW)) { if (Cur.IsEmpty()) { Lines.Add(P); ++i; } else { Lines.Add(Cur); Cur.Empty(); } } else { Cur += P; ++i; } }
	if (!Cur.IsEmpty()) Lines.Add(Cur); if (!Lines.Num()) Lines.Add(FString());
	const int32 Top = CY - 62 - (Lines.Num() - 1) * 9; L.Fill(Left - 5, Top - 5, Right + 5, Bottom + 5, -1873784752);
	// The pie, row by row in screen pixels: an ellipse 105 x 52.5 with a rim 10 high below it. A slice starts at the bottom and goes round to the right (sin, cos).
	const double Px = 1.0 / FMath::Max(1, MCGui_ScaleNow()); TArray<double> End; double Sum = 0; for (const FPieField& F : List) End.Add(Sum += F.Pct);
	const auto SliceAt = [&](double X, double Y) { double A = FMath::Atan2(X / 105.0, Y / 52.5) / (2.0 * UE_DOUBLE_PI) * 100.0; if (A < 0) A += 100.0; for (int32 i = 0; i < End.Num(); ++i) if (A <= End[i]) return i; return End.Num() - 1; };
	const auto Shade = [](int32 C) { const auto M = [](int32 V) { return V * 128 / 255; }; return (int32)(0xFF000000u | (uint32)M(C >> 16 & 255) << 16 | (uint32)M(C >> 8 & 255) << 8 | (uint32)M(C & 255)); };
	if (End.Num()) for (double Y = -52.5; Y < 62.5; Y += Px)
	{
		const double Mid = Y + Px * 0.5; const auto Run = [&](double X0, double X1, bool bRim) // spans of one colour
		{
			int32 Last = -1; double From = X0; for (double X = X0; X < X1; X += Px)
			{
				const double MX = X + Px * 0.5; const int32 S = bRim ? SliceAt(MX, 52.5 * FMath::Sqrt(FMath::Max(0.0, 1.0 - FMath::Square(MX / 105.0)))) : SliceAt(MX, Mid); if (S == Last) continue;
				if (Last >= 0) { const int32 C = List[Last].Color() | (int32)0xFF000000; L.Fill(CX + From, CY + Y, CX + X, CY + Y + Px, bRim ? Shade(C) : C); } Last = S; From = X;
			}
			if (Last >= 0) { const int32 C = List[Last].Color() | (int32)0xFF000000; L.Fill(CX + From, CY + Y, CX + X1, CY + Y + Px, bRim ? Shade(C) : C); }
		};
		const auto Half = [&](double V) { const double Q = 1.0 - FMath::Square(V / 52.5); return Q > 0 ? 105.0 * FMath::Sqrt(Q) : 0.0; }; const double In = Half(Mid); if (In > 0) Run(-In, In, false);
		if (Mid > 0) { const double Out = Mid <= 10.0 ? 105.0 : Half(Mid - 10.0); if (Out > In) { Run(-Out, -In, true); Run(In, Out, true); } }
	}
	const FString Dem = Node.Name.Replace(TEXT("\x1e"), TEXT(".")); L.String(MCPlainText((Dem != TEXT("unspecified") && Dem != TEXT("root") ? TEXT("[0] ") : TEXT("")) + Lines[0]), Left, Top, -1);
	for (int32 i = 1; i < Lines.Num(); ++i) L.String(MCPlainText(Lines[i]), Left + 10 + Zero, Top + i * 9, -1); L.String(MCPlainText(Glob), Right - GW, Top, -1);
	for (int32 i = 0; i < List.Num(); ++i)
	{
		const FPieField& F = List[i]; const int32 Y = TextY + i * 9, C = F.Color(); L.String(MCPlainText((F.Name == TEXT("unspecified") ? FString(TEXT("[?] ")) : FString::Printf(TEXT("[%d] "), i + 1)) + F.Name), Left, Y, C);
		const FString A = Pct(F.Pct), B = Pct(F.Global); L.String(MCPlainText(A), Right - 50 - W(A), Y, C); L.String(MCPlainText(B), Right - W(B), Y, C);
	}
}
