// MCUpscale.cpp: see MCUpscale.h. The plugin (Plugins/XeSS, Intel, signed by them) is spoken to through its console variables only: without the plugin the game builds and runs all the same and TSR does the work.
// Frame generation puts its own swap chain in the place of Unreal's when the window is made, even while it is switched off. So its module is always loaded with the window
// (MCTerrainGpu.cpp FrameGeneration), and switching it on and off works at once.
#include "Render/MCUpscale.h"
#include "MCUnreal.h"
#include "HAL/IConsoleManager.h"
#include "MCUltra.h"
#include "Player/MCOptions.h"
#include "RHI.h"
#include "Render/MCLook.h"
#include "UObject/Class.h"
#include "UObject/UObjectGlobals.h"

static IConsoleVariable* Var(const TCHAR* Name) { return IConsoleManager::Get().FindConsoleVariable(Name); }
static int32 Int(const TCHAR* Name) { const IConsoleVariable* V = Var(Name); return V ? V->GetInt() : 0; }
static void Put(const TCHAR* Name, int32 To) { if (IConsoleVariable* V = Var(Name)) if (V->GetInt() != To) V->Set(To, ECVF_SetByCode); }

// The plugins of NVIDIA (Plugins/NVIDIA) are asked by the names of their functions: without them the game builds and runs all the same
static bool Ask(const TCHAR* Class, const TCHAR* Name, int32 Mode = -1)
{
	UClass* C = FindObject<UClass>(nullptr, Class); UFunction* F = C ? C->FindFunctionByName(Name) : nullptr; if (!F) return false; uint8 Room[16] = {}; if (Mode >= 0) Room[0] = (uint8)Mode; if (F->ParmsSize > 16) return false; C->GetDefaultObject()->ProcessEvent(F, Room); return Room[Mode >= 0 ? 1 : 0] != 0;
}
bool MCUpscale_HasDLSS() { static int32 Known = -1; if (Known < 0 && GIsRunning) Known = GRHIVendorId == 0x10DE && Ask(TEXT("/Script/DLSSBlueprint.DLSSLibrary"), TEXT("IsDLSSSupported")) ? 1 : 0; return Known > 0; }
bool MCUpscale_HasRebuild() { return MCUpscale_HasDLSS(); } // every RTX card that does the one does the other. IsDLSSRRSupported says no here: it only looks whether Unreal's own ray tracing is on, and the rays of ULTRA are ours
static int32 DlssFrames() // how many made-up pictures the card can put between two real ones
{
	static int32 Known = -1; if (Known >= 0 || !GIsRunning) return FMath::Max(0, Known); Known = 0; const TCHAR* C = TEXT("/Script/StreamlineDLSSGBlueprint.StreamlineLibraryDLSSG"); if (GRHIVendorId != 0x10DE || !Ask(C, TEXT("IsDLSSGSupported"))) return 0;
	const int32 Modes[] = { 17, 23, 31, 37, 41 }; for (int32 i = 0; i < 5 && Ask(C, TEXT("IsDLSSGModeSupported"), Modes[i]); ++i) Known = i + 1; return Known; // EStreamlineDLSSGMode On2X..On6X
}
bool MCUpscale_HasXeSS() { return Int(TEXT("r.XeSS.Supported")) != 0; }
static int32 CardFrames() { if (const int32 N = DlssFrames()) return N; return !Var(TEXT("r.XeFG.Supported")) ? 0 : GRHIVendorId == 0x8086 ? 3 : 1; } // XeSS makes up to three pictures on Intel's own cards, one on all others; to be known before its module is loaded
static int32 FramesMost() { if (const int32 N = DlssFrames()) return N; return Int(TEXT("r.XeFG.Supported")) ? FMath::Max(1, Int(TEXT("r.XeFG.MaxInterpolatedFramesSupported"))) : 0; }

FString MCUpscale_FrameNote()
{
	const FString What = TEXT("Extra pictures between the real ones. Smoother, but the mouse does not react faster.");
	if (DlssFrames()) return What + TEXT(" Made by NVIDIA DLSS."); if (!Var(TEXT("r.XeFG.Supported"))) return TEXT("Not available here.");
	return FMath::Min(FramesMost(), CardFrames()) ? What : FString(TEXT("Your graphics card cannot do this."));
}

static int32 GMade = 0; // pictures made up for each real one now
int32 MCUpscale_FrameFactor() { return 1 + GMade; } // for the limit: both count the made-up pictures too. (That NVIDIA's did not was wrong: with 6X and a limit 22 real pictures were left, and everything looked bent)
int32 MCUpscale_FitTo(int32 Limit) // a limit in real pictures a second: no more made-up ones between them than the screen can show, else it drops some and the motion is uneven
{
	if (!DlssFrames()) return MCUpscale_FrameFactor(); const int32 Want = MCLook_On() ? FMath::Min((int32)GMCOptions.Get(TEXT("frameGeneration")), FramesMost()) : 0; static double Next = 0.0; static int32 Hz = 0; if (const double Now = FPlatformTime::Seconds(); Now > Next) { Next = Now + 5.0; Hz = FPlatformMisc::GetMaxRefreshRate(); }
	const int32 Fit = Want <= 0 ? 0 : Limit <= 0 || Hz < 30 ? Want : FMath::Clamp(Hz / Limit - 1, 1, Want); if (Fit > 0 && Fit != GMade) { Put(TEXT("r.Streamline.DLSSG.FramesToGenerate"), Fit); GMade = Fit; UE_LOG(LogMCUnreal, Log, TEXT("FRAMES: %dX of %dX, the screen shows %d a second and the limit is %d real ones"), Fit + 1, Want + 1, Hz, Limit); } return 1 + GMade;
}
int32 MCUpscale_Shown(float& PerSecond) // how many pictures NVIDIA's frame generation has really put on the screen for the last real one; 0 = it does not run
{
	PerSecond = 0.0f; if (!GMade || !DlssFrames()) return 0; UClass* C = FindObject<UClass>(nullptr, TEXT("/Script/StreamlineDLSSGBlueprint.StreamlineLibraryDLSSG")); UFunction* F = C ? C->FindFunctionByName(TEXT("GetDLSSGFrameTiming")) : nullptr; if (!F) return 0; struct { float Rate = 0; int32 Shown = 0; } R; C->GetDefaultObject()->ProcessEvent(F, &R); PerSecond = R.Rate; return R.Shown;
}
FString MCUpscale_FrameLabel(double V)
{
	return V < 0.5 ? FString(TEXT("OFF")) : FString::Printf(TEXT("%dX"), (int32)V + 1);
}

void MCUpscale_Options()
{
	if (FMCOption* O = GMCOptions.Find(TEXT("frameGeneration")); O && GRHIVendorId) { O->Max = FMath::Max(1, CardFrames()); O->Value = FMath::Min(O->Value, O->Max); }
	const bool bLook = MCLook_On(), bDLSS = bLook && GMCOptions.Get(TEXT("upscaler")) > 1.5 && MCUpscale_HasDLSS(), bXeSS = bLook && !bDLSS && GMCOptions.Get(TEXT("upscaler")) > 0.5 && GMCOptions.Get(TEXT("upscaler")) < 1.5 && MCUpscale_HasXeSS(), bRebuild = bDLSS && MCUltra_On() && GMCOptions.Get(TEXT("ultraReconstruct")) > 0.0 && MCUpscale_HasRebuild();
	if (FMCOption* O = GMCOptions.Find(TEXT("upscaler")); O && GRHIVendorId && GIsRunning) O->Max = MCUpscale_HasDLSS() ? 2.0 : 1.0; Put(TEXT("r.NGX.DLSSRR.Preset"), 5); /* model E: half the noise of the one it takes by itself (D), measured 2026-12-27 */ Put(TEXT("r.NGX.DLSS.DenoiserMode"), bRebuild ? 1 : 0); Put(TEXT("r.NGX.DLSS.Enable"), bDLSS ? 1 : 0); Put(TEXT("mc.ultra.rebuild"), bRebuild ? 1 : 0); static int32 WasX = -1, WasF = -1; int32 Quality = -1;
	if (bXeSS)
	{
		struct FStep { float Percent; int32 Quality; }; static const FStep Steps[] = { { 100.0f, 6 }, { 76.9f, 5 }, { 66.7f, 4 }, { 58.8f, 3 }, { 50.0f, 2 }, { 43.5f, 1 }, { 33.3f, 0 } }; // r.XeSS.Quality: XeSS 1.3 and later
		const IConsoleVariable* Percent = Var(TEXT("r.ScreenPercentage")); const float Now = Percent ? Percent->GetFloat() : 100.0f; float Best = 1e9f;
		for (const FStep& S : Steps) if (const float D = FMath::Abs(S.Percent - Now); D < Best) { Best = D; Quality = S.Quality; }
		Put(TEXT("r.XeSS.Quality"), Quality);
	}
	Put(TEXT("r.XeSS.Enabled"), bXeSS ? 1 : 0); { static int32 Before = -1; if (IConsoleVariable* J = Var(TEXT("r.TemporalAASamples"))) { if (Before < 0) Before = J->GetInt(); Put(TEXT("r.TemporalAASamples"), bXeSS || bDLSS ? 32 : Before); } } // XeSS showed the 8 places inside a pixel as a loop of 8 pictures along the horizon
	if (bXeSS) if (const IConsoleVariable* O = Var(TEXT("r.XeSS.OptimalScreenPercentage")); O && O->GetFloat() > 1.0f) if (IConsoleVariable* Percent = Var(TEXT("r.ScreenPercentage"))) Percent->Set(O->GetFloat(), ECVF_SetByCode); // XeSS takes only the size that belongs to its step
	const int32 Most = FramesMost(), Want = bLook ? (int32)GMCOptions.Get(TEXT("frameGeneration")) : 0, Frames = FMath::Min(Want, Most);
	if (DlssFrames()) { if (Frames > 0) Put(TEXT("r.Streamline.DLSSG.FramesToGenerate"), Frames); Put(TEXT("r.Streamline.DLSSG.CheckStatusPerFrame"), 0); /* else a window that got too small ends the game */ Put(TEXT("r.Streamline.DLSSG.Enable"), Frames > 0 ? 1 : 0); GMade = FMath::Max(0, Frames); } else
	{ if (Frames > 0) Put(TEXT("r.XeFG.MaxInterpolatedFrames"), Frames); Put(TEXT("r.XeFG.Enabled"), Frames > 0 ? 1 : 0); Put(TEXT("r.XeLL.DisableTickRateHandler"), Frames > 0 ? 0 : 1); /* without made-up pictures the engine waits by itself: XeLL waits by running in circles, a whole core for nothing (2026-12-28) */ GMade = FMath::Max(0, Frames); }
	if (const int32 X = bDLSS ? (bRebuild ? -4 : -3) : bXeSS ? Quality : -2; X != WasX || Frames != WasF)
	{
		WasX = X; WasF = Frames;
		if (bLook) UE_LOG(LogMCUnreal, Log, TEXT("UPSCALER: %s, %.1f%% of the pixels a side; frame generation %d of %d wanted, the card can do %d"), bDLSS ? (bRebuild ? TEXT("DLSS with Ray Reconstruction") : TEXT("DLSS")) : bXeSS ? TEXT("XeSS") : TEXT("TSR"), Var(TEXT("r.ScreenPercentage")) ? Var(TEXT("r.ScreenPercentage"))->GetFloat() : 0.0f, Frames, Want, Most);
	}
}
