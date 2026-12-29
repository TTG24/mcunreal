#include "Player/MCCameraFx.h"

FMCSpinWarp GMCSpinWarp;

namespace
{
constexpr float Near = 0.05f; // where the picture stands before the eye, in blocks
constexpr float Falls = 20;   // ticks in which whoever dies falls over
FVector2D HalfPicture(float FovDeg, float Aspect) { const double H = FMath::Tan(FMath::DegreesToRadians(FovDeg) / 2) * Near; return FVector2D(H * Aspect, H); }
float Mixed(float Share, float Full) { return FMath::Lerp(1.0f, Full, Share); } // Share: how much of an effect the player wants
}

FMatrix MCSpinWarpFromPose(const FMCPose& P) // looks along +z where the pose looks along -z; Unreal writes rows where the pose has columns
{
	FMatrix M = FMatrix::Identity; for (int32 R = 0; R < 3; ++R) for (int32 C = 0; C < 3; ++C) M.M[R][C] = P.M[C][R] * ((R == 2) != (C == 2) ? -1 : 1); return M;
}
void MCEnsureSpinExtension() { static const TSharedRef<FMCSpinSceneExtension, ESPMode::ThreadSafe> Ext = FSceneViewExtensions::NewExtension<FMCSpinSceneExtension>(); }

void FMCCameraFx::Tick(const FMCCameraInput& In)
{
	auto Ease = [](float& Now, float& Was, float To, float Share) { Was = Now; Now += (To - Now) * Share; }; if (In.bHasEntity) Ease(EyeHeightSm, EyeHeightOld, In.EntityEyeHeight, 0.5f); Ease(FovModifier, OldFovModifier, In.TargetFovModifier, 0.5f); FovModifier = FMath::Clamp(FovModifier, 0.1f, 1.5f);
	Ease(XBob, XBobO, In.XRot, 0.5f); Ease(YBob, YBobO, In.YRot, 0.5f); Ease(Bob, BobO, In.TBob, 0.4f); Ease(CamBob, CamBobO, In.CamTBob, 0.4f); Ease(WalkDist, WalkDistO, In.WalkDist, 1); Ease(CamWalkDist, CamWalkDistO, In.CamWalkDist, 1);
}
void FMCCameraFx::CamViewBob(float T, float& OutRight, float& OutUp, float& OutRoll, float& OutPitch) const { const float D = -UE_PI * (CamWalkDist + (CamWalkDist - CamWalkDistO) * T), B = FMath::Lerp(CamBobO, CamBob, T); OutRight = FMath::Sin(D) * B / 2; OutUp = -FMath::Abs(FMath::Cos(D) * B); OutRoll = 3 * FMath::Sin(D) * B; OutPitch = 5 * FMath::Abs(FMath::Cos(D - 0.2f) * B); }
void FMCCameraFx::TickSpinning(float Portal, float Nausea) { const float Sum = Portal + Nausea; SpinningSpeed = Sum > 0 ? (20 * Portal + 7 * Nausea) / Sum : 0; SpinningTime += SpinningSpeed; }

float FMCCameraFx::FieldOfViewModifier(const FMCCameraInput& In)
{
	if (In.bUsingItem && !In.bBow && In.bFirstPerson && In.bScoping) return 0.1f; float M = In.bFlying ? 1.1f : 1; if (In.WalkingSpeed != 0) M *= (In.MovementSpeed / In.WalkingSpeed + 1) / 2; if (In.bUsingItem && In.bBow) M *= 1 - 0.15f * FMath::Square(FMath::Min(In.TicksUsingItem / 20, 1.0f)); return Mixed(In.FovEffectScale, M); // a bow being drawn looks closer
}
float FMCCameraFx::FovAt(float T, float Asked) const
{
	if (bPanoramic) return 90; float F = FMath::Min(135.0f, Asked * FMath::Lerp(OldFovModifier, FovModifier, T)); if (bDeadOrDying) F /= Mixed(FovEffectScale, 3 - 1000 / (FMath::Min(DeathTime + T, Falls) + 500)); return bFogLavaOrWater ? F * Mixed(FovEffectScale, 6 / 7.0f) : F;
}
FMCPose FMCCameraFx::HurtTilt(float T, float HurtTime, float HurtDuration, float HurtDir, float Strength, float DeathTicks) const // away from the blow
{
	FMCPose P; if (!bIsLiving) return P; if (bDeadOrDying) P.Deg(ZP, 40 - 8000 / (FMath::Min(DeathTicks + T, Falls) + 200)); const float Left = (HurtTime - T) / HurtDuration; if (HurtTime < T) return P; P.Deg(YP, -HurtDir); P.Deg(ZP, -14 * Strength * FMath::Sin(FMath::Pow(Left, 4) * UE_PI)); P.Deg(YP, HurtDir); return P;
}
FMCPose FMCCameraFx::Nausea(float Wanted, float Portal, float Sick, float Angle) const // the picture is squeezed along a turning direction
{
	FMCPose P; const float S = FMath::Max(Portal, Sick) * Wanted * Wanted; if (S <= 0) return P; const FVector Axis(0, 1, 1); const double A = FMath::DegreesToRadians((double)Angle); P.RotAxis(Axis, A); P.Scale(1 / FMath::Square(5 / (S * S + 5) - S * 0.04), 1, 1); P.RotAxis(Axis, -A); return P;
}
FMCPose FMCCameraFx::ScreenEffectPose(float T, float Left, float OffX, float OffY) const // a totem flies up and turns, for two seconds
{
	const float S = (40 - Left + T) / 40, Way = S * (4 + S * (-13.8f + S * (25.5f + S * (-24.95f + S * 10.25f)))) * UE_PI, Sway = FMath::Abs(FMath::Sin(2 * Way)) * 0.3f, Rock = 6 * FMath::Cos(S * 8); FMCPose P; P.Translate(OffX * Sway * AspectRatio, OffY * Sway, 9 * FMath::Sin(Way) - 10); P.Scale(0.8, 0.8, 0.8); P.Deg(YP, 900 * FMath::Abs(FMath::Sin(Way))); P.Deg(XP, Rock); P.Deg(ZP, Rock); return P;
}

uint8 FMCCameraFx::CalculateFogType(const FVector& Eye, const FVector& Ahead, const FVector& Up, const FVector& Left, float FovDeg, float Aspect, TFunctionRef<FMCFogProbe(const FVector&)> Probe)
{
	enum { Water = 1, Lava = 2 }; auto Under = [](const FVector& P, const FMCFogProbe& F) { return FMath::Frac(P.Y) <= F.Height; }; if (const FMCFogProbe F = Probe(Eye); F.Fluid == Water && Under(Eye, F)) return MCFOG_WATER; const FVector2D Half = HalfPicture(FovDeg, Aspect); // lava and snow already when a corner of the picture is in them
	for (int32 I = 0; I < 5; ++I) { const FVector P = Eye + Ahead * Near + (I ? Up * (I < 3 ? Half.Y : -Half.Y) + Left * (I & 1 ? Half.X : -Half.X) : FVector::ZeroVector); const FMCFogProbe F = Probe(P); if (F.Fluid == Lava && Under(P, F)) return MCFOG_LAVA; if (F.Fluid < Lava && F.bPowderSnow) return MCFOG_POWDER_SNOW; } return MCFOG_NONE;
}
float FMCCameraFx::ThirdPersonDistance(const FVector& Eye, const FVector& Back, float Want, TFunctionRef<float(const FVector& From, const FVector& To)> ClipDistance) const // as far back as a small box around the camera fits
{
	const FVector2D Half = HalfPicture(FMath::Max(Fov, OptionsFov), AspectRatio); const double Room = FMath::Max(0.1, FVector(Near, Half.X, Half.Y).Size()); for (int32 I = 0; I < 8; ++I) { const FVector From = Eye + FVector(I & 1 ? Room : -Room, I & 2 ? Room : -Room, I & 4 ? Room : -Room); Want = FMath::Min(Want, ClipDistance(From, From + Back * Want)); } return Want;
}
