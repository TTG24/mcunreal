// The arrival in a world, see MCEnter.h. The picture itself is MCEnter() in MCLens.ush, which gets FMCUltraFx::Enter.
#include "Render/MCEnter.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCGameScreens.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Render/MCLook.h"
#include "World/MCEnvironment.h"

#include "World/MCWorldManager.h"

#include "Gui/MCHud.h"

#include "MCUltra.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"

namespace
{
	enum EPhase : uint8 { Off, Loading, Arriving, Leaving, Gone }; double GoneAt = -10.0;
	struct FEnter { EPhase Phase = Off; int32 Kind = 0; bool bShort = false, bFall = false, bHurry = false, bWait = false; float Waited = 0.0f; float T = 0.0f, Len = 4.0f, High = 0.0f, Clock = 0.0f, Rate = 1.0f, Back = 1.0f, Since = 0.0f, Pace = 1.0f, Day = -1.0f, Dusk = 0.0f, Turn = UE_HALF_PI, /* how the way lies round the line of sight: as it lay while loading */ Alone = 0.0f; FVector Rel = FVector::ZeroVector; } E; // Kind: 0 the world, 1 into the Nether, 2 into the End, 3 back from the Nether, 4 back from the End
	bool OnWay() { return E.Phase == Arriving || E.Phase == Leaving; }
	bool Wanted() { static const bool bNever = FParse::Param(FCommandLine::Get(), TEXT("mcnoenter")); if (bNever) return false; /* tests that act at once */ const FMCOption* O = GMCOptions.Find(TEXT("ultraEnter")); return MCUltra_On() && MCLook_On() && (!O || O->Value > 0.0); }
	float S() { return FMath::Clamp(E.T / E.Len, 0.0f, 1.0f); }
	float Down() { const float X = S(); return 1.0f - X * X * X * (X * (6.0f * X - 15.0f) + 10.0f); } // 1 high up .. 0 there, slow at both ends
}

static TAutoConsoleVariable<float> CVarAt(TEXT("mc.enter.at"), -1.0f, TEXT("for pictures: holds the arrival at this part of its way, 0..1; under 0: off"));
static TAutoConsoleVariable<int32> CVarKind(TEXT("mc.enter.kind"), 0, TEXT("for pictures, with mc.enter.at: 0 world, 1 Nether, 2 End, 3 back from the Nether, 4 back from the End"));

static float Packed(bool bAbove); static void Hour(float Dt);

void MCEnter_Loading(int32 Reason, bool bDied, const FString& From, const FString& To)
{
	if (!Wanted()) { E = FEnter(); return; } const bool bN = To.Contains(TEXT("the_nether")), bE = To.Contains(TEXT("the_end")); const float Was = E.Clock; E = FEnter(); E.Clock = Was;
	E.Phase = Loading; E.bShort = bDied; E.Kind = bN ? 1 : bE ? 2 : From.Contains(TEXT("the_nether")) && !bDied ? 3 : From.Contains(TEXT("the_end")) && !bDied ? 4 : 0;
}

static int32 Above(const UMCConnection& C, const FVector& Feet, double EyeY)
{
	// from above only where hardly anything is above: through a roof or a tree yes, through a hill no
	int32 Over = 0; const int32 X = FMath::FloorToInt32(Feet.X), Z = FMath::FloorToInt32(Feet.Z); for (int32 Y = FMath::FloorToInt32(EyeY) + 1; Y < 320; ++Y) Over += C.GetBlockStateAt(X, Y, Z) != 0;
	E.bFall = E.Kind != 1 && E.Kind != 3 && !E.bShort && Over <= 8; E.High = !E.bFall ? 0.0f : E.Kind == 2 ? 70.0f : (float)FMath::Max(110.0, 225.0 - EyeY); // Java's clouds are at 192
	return Over;
}

void MCEnter_Arrive(const UMCConnection& C, const FVector& Feet, double EyeY)
{
	if (E.Phase != Loading) return; if (!Wanted()) { E = FEnter(); return; }
	const int32 Over = Above(C, Feet, EyeY);
	E.Len = E.bShort ? 1.6f : E.bFall ? 4.4f : 3.2f; E.T = 0.0f; E.Since = 0.0f; E.Rate = 0.2f; E.bWait = !E.bShort; E.Phase = Arriving; UE_LOG(LogTemp, Log, TEXT("ENTER: kind %d, %s, %.1f s, %d blocks above"), E.Kind, E.bFall ? TEXT("from above") : TEXT("standing"), E.Len, Over);
}

void MCEnter_Tick(float Dt, bool bHurry)
{
	{ static bool bHeld = false; const bool bHold = CVarAt.GetValueOnGameThread() >= 0.0f; if (bHold && (E.Phase == Off || E.Kind != CVarKind.GetValueOnGameThread())) { E = FEnter(); E.Phase = Arriving; E.Kind = CVarKind.GetValueOnGameThread(); E.bFall = E.Kind != 1 && E.Kind != 3; E.High = E.bFall ? E.Kind == 2 ? 70.0f : 150.0f : 0.0f; } if (bHeld && !bHold) E = FEnter(); bHeld = bHold; }
	Dt = FMath::Min(Dt, 0.05f); /* a slow picture while the land comes in does not swallow the way */ FMCUltraFx& F = MCUltra_Fx(); if (E.Phase != Off && !Wanted()) E = FEnter(); E.Pace = FMath::Lerp(E.Pace, E.Phase == Off || E.Phase == Loading ? 1.0f : 1.0f + 1.3f * FMath::Sin(S() * UE_PI), 1.0f - FMath::Exp(-Dt * 4.0f)); E.Clock += Dt * E.Pace; if (E.Phase == Off) { F.Enter[0] = F.Enter[1] = FVector4f(0, 0, 0, 0); return; }
	if (E.Phase == Arriving && CVarAt.GetValueOnGameThread() >= 0.0f) { E.T = FMath::Clamp(CVarAt.GetValueOnGameThread(), 0.001f, 0.999f) * E.Len; E.Rate = 0.0f; E.Back = 0.0f; }
	if (E.Phase == Loading) { E.Alone = GMCGameScreens.Kind == FMCGameScreens::EKind::LevelLoading ? 0.0f : E.Alone + Dt; if (E.Alone > 0.7f) { E = FEnter(); F.Enter[0] = F.Enter[1] = FVector4f(0, 0, 0, 0); return; } } // the screen went another way: never stay in between
	if (E.Phase == Gone) return; // MCEnter_Out moves it
	if (E.Phase == Leaving) { E.bHurry |= bHurry && E.T < E.Len * 0.85f; const float Go = E.bHurry ? 5.0f : E.bFall ? 1.6f : 1.4f; E.Rate = FMath::Lerp(E.Rate, Go, 1.0f - FMath::Exp(-Dt * 4.0f)); E.T = FMath::Max(0.0f, E.T - Dt * E.Rate); }
	if (E.Phase == Arriving && E.bWait) // the fall begins when the land is there: chunks that came in on the way made it stutter

	{

		static double Next = 0.0; static bool bThere = false; const double Now = FPlatformTime::Seconds(); E.Waited += Dt; if (Now >= Next) { Next = Now + 0.2; const UMCConnection* C = GMCGameScreens.Conn; const UWorld* W = C ? C->GetWorld() : nullptr; const UMCWorldManager* M = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; bThere = M && M->LandReady(12) > 0.985f && MCUltra_Stats().Waiting < 60; }

		if ((bThere && E.Waited > 0.8f) || E.Waited > 8.0f || GMCHud.HurtTime > 0 || (bHurry && E.Waited > 0.8f)) { UE_LOG(LogTemp, Log, TEXT("ENTER: land %s after %.1f s"), bThere ? TEXT("there") : TEXT("not all there"), E.Waited); E.bWait = false; bThere = false; E.Rate = 0.1f; }

		else { E.T = 0.0f; E.Since = 0.0f; E.Rate = 0.0f; bHurry = false; }

	}

	if (E.Phase == Arriving && GMCHud.HurtTime > 0) E.bHurry = true;

	if (E.Phase == Arriving && bHurry && E.T > 0.3f) E.bHurry = true; if (E.bHurry) E.Rate = FMath::Lerp(E.Rate, 4.5f, 1.0f - FMath::Exp(-Dt * 5.0f)); if (E.Phase == Arriving && !E.bWait && (E.T += Dt * (E.Rate = E.bHurry ? E.Rate : FMath::Min(1.0f, E.Rate + Dt * 1.1f))) >= E.Len) { E = FEnter(); F.Enter[0] = F.Enter[1] = FVector4f(0, 0, 0, 0); return; }
	Hour(Dt); E.Since += Dt; if (MCUltra_EnterShown() || E.Phase == Arriving) E.Back = FMath::Max(0.0f, E.Back - Dt / 1.6f);
	F.Enter[0] = FVector4f(1.0f + E.Kind, OnWay() ? FMath::Max(S(), 1e-4f) : 0.0f, FMath::Fmod(E.Clock, 1000.0f), Packed(E.bFall || E.Phase == Loading)); F.Enter[1] = FVector4f((float)E.Rel.X, (float)E.Rel.Z, (float)E.Rel.Y, E.Turn);
}

void MCEnter_Camera(FVector& Cam, double& Yaw, double& Pitch, const FVector& Feet)
{
	if (E.Phase == Loading) { Pitch = 89.0; if (E.Kind != 1 && E.Kind != 3) Yaw += 80.0; /* as the fall begins */ E.Turn = (float)FMath::DegreesToRadians(FMath::Fmod(Yaw + 90.0, 360.0)); } /* what is there of the world so far lies under the picture; one looks down already */
	else if (OnWay() && E.bFall) { const float D = Down(), Up = 1.0f - FMath::SmoothStep(0.42f, 1.0f, S()); Cam.Y += E.High * D; Pitch = FMath::Lerp(Pitch, 89.0, (double)Up); Yaw += 80.0 * D; }
	E.Rel = Feet - Cam;
}
// The way in and out of the Overworld shows the time of day: bright blue, warm, or dark with stars. Packed with whether one comes from above

static float Packed(bool bAbove) { return (bAbove ? 1.0f : 0.0f) + 2.0f * (FMath::RoundToInt(FMath::Clamp(E.Day, 0.0f, 1.0f) * 15.0f) + 16.0f * FMath::RoundToInt(E.Dusk * 15.0f)); }

static void Hour(float Dt)

{

	const float A = FMath::Frac(FMCEnvironment::Get().Float(TEXT("sun_angle")) / 360.0f + 0.25f), Up = FMath::Sin(A * UE_TWO_PI), D = FMath::SmoothStep(-0.12f, 0.18f, Up), K = 1.0f - FMath::SmoothStep(0.04f, 0.32f, FMath::Abs(Up)), T = E.Day < 0.0f ? 1.0f : 1.0f - FMath::Exp(-Dt * 3.0f); E.Day = FMath::Lerp(E.Day, D, T); E.Dusk = FMath::Lerp(E.Dusk, K, T);

}

float MCEnter_Fov() { return OnWay() ? (E.bFall ? 26.0f : 34.0f) * Down() : E.Phase == Loading ? (E.Kind == 1 || E.Kind == 3 ? 34.0f : 26.0f) : 0.0f; }
float MCEnter_Height() { return OnWay() ? E.High * Down() : 0.0f; }
bool MCEnter_Empty() { return E.Phase == Loading || E.Phase == Gone || (OnWay() && S() < (E.bFall ? 0.64f : 0.40f)); }
bool MCEnter_Waits() { return E.Phase == Loading || (E.Phase == Arriving && E.bWait); }
bool MCEnter_Falls() { return (E.Phase == Arriving && !E.bWait) || E.Phase == Leaving; }
bool MCEnter_Locks() { return E.Phase == Loading || E.Phase == Leaving || E.Phase == Arriving; }
float MCEnter_Hud() { return E.Phase == Off ? 1.0f : E.Phase == Arriving ? FMath::SmoothStep(0.84f, 1.0f, S()) : E.Phase == Leaving ? FMath::Clamp(1.0f - E.Since / 0.45f, 0.0f, 1.0f) : 0.0f; }
bool MCEnter_Hides() { return MCEnter_Hud() < 0.5f; }
float MCEnter_Back() { return E.Phase == Loading || E.Phase == Arriving ? FMath::SmoothStep(0.0f, 1.0f, E.Back) : 0.0f; }
float MCEnter_Text() { return E.Phase == Arriving ? FMath::Clamp(1.0f - E.Since / 0.6f, 0.0f, 1.0f) : E.Phase == Loading ? 1.0f : 0.0f; }
float MCEnter_Pause() { return E.Phase == Leaving ? FMath::Clamp(1.0f - E.Since / 0.45f, 0.0f, 1.0f) : 1.0f; }
bool MCEnter_Leaving() { return E.Phase == Leaving; }
bool MCEnter_Leave(const UMCConnection& C, const FString& Dim) // the arrival backwards: one rises while the land comes apart, or the portal's swirl or the stars close round one
{
	if (E.Phase != Off || !Wanted()) return false; const FVector Feet = GMCPlayer.Pos; E = FEnter(); E.Kind = Dim.Contains(TEXT("the_nether")) ? 1 : Dim.Contains(TEXT("the_end")) ? 2 : 0; Above(C, Feet, Feet.Y + 1.62); E.Len = E.bFall ? 4.4f : 3.2f; E.T = E.Len; E.Back = 0.0f; E.Rate = 0.25f; E.Phase = Leaving; return true;
}
bool MCEnter_Left()
{
	if (E.Phase != Leaving || E.T > 0.0f) return false; E.Phase = Gone; GoneAt = FPlatformTime::Seconds(); return true;
}
float MCEnter_Out() // the connection is gone by now and with it MCEnter_Tick: the clock goes on here, so that the way still moves while the leave screen comes over it
{
	if (E.Phase != Gone) return 1.0f; const double Now = FPlatformTime::Seconds(); const float A = (float)(Now - GoneAt) / 1.5f; FMCUltraFx& F = MCUltra_Fx(); static double Was = 0.0; E.Clock += (float)FMath::Clamp(Now - Was, 0.0, 0.05) * E.Pace; Was = Now; E.Pace += (1.0f - E.Pace) * 0.04f;
	if (A >= 1.0f) { const float Clock = E.Clock; E = FEnter(); E.Clock = Clock; F.Enter[0] = F.Enter[1] = FVector4f(0, 0, 0, 0); return 1.0f; } F.Enter[0] = FVector4f(1.0f + E.Kind, 0.0f, FMath::Fmod(E.Clock, 1000.0f), Packed(E.bFall)); /* the way stays where it was: out of the Nether it jumped from before one to under one */ return FMath::SmoothStep(0.0f, 1.0f, A);
}
void MCEnter_Fade(FMCGuiList& L, int32 From, float A)
{
	if (A >= 0.999f) return; A = FMath::Max(A, 0.0f); const auto Thin = [A](int32 C) { const uint32 U = (uint32)C; return (int32)((uint32)FMath::RoundToInt((U >> 24) * A) << 24 | (U & 0xffffffu)); };
	for (int32 i = L.Ops.Num() - 1; i >= From; --i) { FMCGuiOp& O = L.Ops[i]; O.Color = Thin(O.Color); O.Color2 = Thin(O.Color2); if (O.Kind == FMCGuiOp::EKind::Blur) O.U *= A; const bool bNothing = O.Kind == FMCGuiOp::EKind::Blur ? O.U < 0.4 : O.Kind == FMCGuiOp::EKind::Item ? A < 0.5f : O.bGradient ? !((uint32)(O.Color | O.Color2) >> 24) : (uint32)O.Color >> 24 < 4; if (bNothing) L.Ops.RemoveAt(i); }
}
