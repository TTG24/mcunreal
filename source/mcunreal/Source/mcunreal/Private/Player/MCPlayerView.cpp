// Where the camera is in every frame, which way it looks and how wide: out of the eyes of the player or of another creature, from behind, from bed, with sway, blows, fog and nausea.
#include "Player/MCUnrealPlayerController.h"
#include "Player/MCZoom.h"
#include "Camera/PlayerCameraManager.h"
#include "Entity/MCBodyPose.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCMobMemory.h"
#include "GameFramework/PlayerInput.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCOwnBody.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCEnter.h"
#include "Sound/MCSoundManager.h"

extern int32 GMCCameraFog; extern float GMCRideYawLag;
namespace
{
TAutoConsoleVariable<FString> LookVar(TEXT("mc.look"), TEXT(""), TEXT("For tests: looks there once, \"yaw pitch\" in degrees.")); enum { FromEyes, FromBehind, FromFront };
FMCFogProbe WhatIsIn(const UMCConnection& C, const FVector& At)
{
	const int32 X = FMath::FloorToInt32(At.X), Y = FMath::FloorToInt32(At.Y), Z = FMath::FloorToInt32(At.Z); const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState &S = D.State(C.GetBlockStateAt(X, Y, Z)), &Up = D.State(C.GetBlockStateAt(X, Y + 1, Z)); FMCFogProbe P; P.Fluid = S.Fluid; P.bPowderSnow = S.Special == MCSP_POWDER_SNOW;
	P.Height = Up.Fluid == S.Fluid || (S.Amount == 8 && !S.Falling && Up.Sturdy(0)) ? 1 : S.Amount / 9.0f; return P;
}
float Reach(const FMCEntityRecord& E) { constexpr int32 CameraDistance = 11; return E.IsLiving() ? E.Scale() * (float)E.AttrOr(CameraDistance, 4) : 4; } // how far behind a creature the camera stands
}

void AMCUnrealPlayerController::McMouseLook()
{
	if (const FString Look = LookVar.GetValueOnGameThread(); !Look.IsEmpty()) { TArray<FString> A; Look.ParseIntoArrayWS(A); if (A.Num() > 1) { McYaw = FCString::Atof(*A[0]); McPitch = FMath::Clamp(FCString::Atof(*A[1]), -90.0f, 90.0f); } LookVar->Set(TEXT(""), ECVF_SetByConsole); return; } if (IsLookInputIgnored() || !PlayerInput) return;
	const double Slow = FMath::Cube(GMCOptions.Get(TEXT("mouseSensitivity")) * 0.6 + 0.2), Usual = Slow * 8, Speed = McCameraType == FromEyes && bMcScoping && !bMcSmoothCamera ? Slow : Usual; FVector2D Move = FVector2D(PlayerInput->GetRawKeyValue(EKeys::MouseX), PlayerInput->GetRawKeyValue(EKeys::MouseY)) * Speed / MCZoom_Now(); // looking closer the hand is as steady as before
	if (bMcSmoothCamera) { const double Time = GetWorld()->GetDeltaSeconds() * Usual; Move = FVector2D(McGlideX.Step(Move.X, Time), McGlideY.Step(Move.Y, Time)); } else McGlideX = McGlideY = FMCGlide(); if (GMCOptions.Get(TEXT("invertXMouse")) != 0) Move.X = -Move.X; if (GMCOptions.Get(TEXT("invertYMouse")) != 0) Move.Y = -Move.Y;
	constexpr double Turn = 0.15; McYaw += (float)(Move.X * Turn); McPitch = FMath::Clamp(McPitch - (float)(Move.Y * Turn), -90.0f, 90.0f);
}

void AMCUnrealPlayerController::UpdateMcView()
{
	FMCPlayerPhysics& P = GMCPlayer; APawn* Pawn_ = GetPawn(); McZoomKey(GetWorld()->GetDeltaSeconds()); /* also without a player: a zoom that was switched on must not come along into the next world */ if (!P.bValid) return; McMouseLook(); if (!Pawn_ || !Connection) return; UMCConnection& C = *Connection; const float T = (float)FMath::Clamp(McTickAccum / 0.05, 0.0, 1.0); const bool bFront = McCameraType == FromFront; auto Num = [](const TCHAR* Option) { return (float)GMCOptions.Get(Option); };
	const FMCEntityRecord* Other = P.CameraEntityId && P.CameraEntityId != C.JoinGamePlayerId ? C.EntityStore.Find(P.CameraEntityId) : nullptr; const bool bOwn = !P.CameraEntityId || P.CameraEntityId == C.JoinGamePlayerId; const FMCEntityRecord& Who = Other ? *Other : C.Self; // out of whose eyes

	FVector Eye = P.CameraPos(T); const FVector Feet = FMath::Lerp(P.PrevPos, P.Pos, (double)T); if (C.Self.Vehicle) Eye += C.EntityStore.CartOffset(C.Self.Vehicle, T); MCSoundManager::Frame(Eye, McYaw, McPitch); float Yaw = McYaw - GMCRideYawLag * (1 - T), Pitch = McPitch; if (Other) { Eye = Other->GetRenderPos() + FVector(0, CamFx.EyeHeight(T), 0); Yaw = Other->GetRenderYaw(); Pitch = Other->GetRenderPitch(); } if (bFront) { Yaw += 180; Pitch = -Pitch; }
	if (P.CameraEntityId != McLastCameraEntChecked) { McLastCameraEntChecked = P.CameraEntityId; const FMCEntityRecord* E = !P.CameraEntityId ? nullptr : bOwn ? &C.Self : Other; MCCheckEntityPostEffect(E ? *E->TypeName : nullptr); } MCUpdateSpectatorPostEffect(); // spiders, creepers and endermen see the world their own way

	float Right = 0, Up = 0, Roll = 0, Nod = 0; if (Num(TEXT("bobView")) != 0) { if (bOwn) P.ViewBob(T, Right, Up, Roll, Nod); else if (Other && Other->TypeName.EndsWith(TEXT("player"))) CamFx.CamViewBob(T, Right, Up, Roll, Nod); }
	if (bOwn || Other) { CamFx.bIsLiving = bOwn || Other->IsLiving(); CamFx.bDeadOrDying = bOwn ? P.bDead : Other->IsLiving() && Other->Health() <= 0; CamFx.DeathTime = (float)(bOwn ? GMCHud.DeathTime : Other->DeathTime); } CamFx.OptionsFov = (float)(int32)(Num(TEXT("fov")) * 40 + 70); CamFx.FovEffectScale = Num(TEXT("fovEffectScale"));
	const FMCPose Hurt = CamFx.HurtTilt(T, (float)(bOwn ? GMCHud.HurtTime : Other ? Other->HurtTime : 0), bOwn ? (float)GMCHud.HurtDuration : 10, bOwn ? GMCHud.HurtDir : 0, Num(TEXT("damageTiltStrength")), CamFx.DeathTime); GMCHand.HurtPose = Hurt; auto Angle = [](double A, double B) { return (float)FMath::RadiansToDegrees(FMath::Atan2(-A, B)); };
	const float HurtRoll = Angle(Hurt.M[0][1], Hurt.M[0][0]), HurtPitch = Angle(Hurt.M[1][2], Hurt.M[2][2]), HurtYaw = Angle(Hurt.M[2][0], Hurt.M[0][0]), Fov = CamFx.Fov = (float)FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(CamFx.FovAt(T, CamFx.OptionsFov) / 2)) / MCZoom_Now()));

	if (McCameraType != FromEyes) // behind the player, or behind what carries them when that is larger; nearer when a wall is in the way
	{
		const FMCEntityRecord* Mount = Who.Vehicle ? C.EntityStore.Find(Who.Vehicle) : nullptr; const float Want = FMath::Max(Reach(Who), Mount && Mount->IsLiving() ? Reach(*Mount) : 0); const FVector Back = -MCView_Way(Yaw, Pitch); FMCPhysWorld W; W.GetState = [&C](int32 X, int32 Y, int32 Z) { return C.GetBlockStateAt(X, Y, Z); }; W.IsChunkLoaded = [](int32, int32) { return true; };
		Eye += Back * CamFx.ThirdPersonDistance(Eye, Back, Want, [&W](const FVector& A, const FVector& B) { const FMCOutlineHit H = A.Equals(B, 0) ? FMCOutlineHit() : MCPhys_ClipOutline(W, A, B, 1); return H.bHit ? (float)FVector::Dist(H.Location, A) : MAX_flt; });
	}
	else if (MCMob_Int(Who, MCKey::LivingEntity::SLEEPING_POS_ID)) { static const float Head[] = { 0, 0, 0, -180, -90, 90 }; Yaw = Head[FMath::Clamp((int32)MCBody_BedOrientation(Who), 0, 5)]; Pitch = 0; Eye.Y += 0.15; } // in bed one looks from the pillow to the feet
	static double Was = 0; const double Now = FPlatformTime::Seconds(); MCEnter_Tick((float)(Now - Was), WasInputKeyJustPressed(EKeys::AnyKey)); Was = Now; double Y = Yaw, X = Pitch; MCEnter_Camera(Eye, Y, X, Feet); GMCHudViewY = Yaw = (float)Y; GMCHudViewX = Pitch = (float)X; // the way into another world

	const uint8 Fog = FMCCameraFx::CalculateFogType(Eye, MCView_Way(Yaw, Pitch), MCView_Way(Yaw, Pitch - 90), MCView_Way(Yaw - 90, 0), CamFx.OptionsFov, CamFx.AspectRatio, [&C](const FVector& At) { return WhatIsIn(C, At); }); GMCCameraFog = McCameraType != FromEyes ? (int32)Fog : -1; CamFx.bFogLavaOrWater = Fog == MCFOG_LAVA || Fog == MCFOG_WATER;
	const float Strength = Num(TEXT("screenEffectScale")), Portal = FMath::Lerp(GMCHud.PortalO, GMCHud.Portal, T), Sick = FMath::Lerp(GMCHud.NauseaO, GMCHud.Nausea, T); MCEnsureSpinExtension(); GMCSpinWarp.bActive = FMath::Max(Portal, Sick) * Strength > 0; GMCSpinWarp.Warp = MCSpinWarpFromPose(CamFx.Nausea(Strength, Portal, Sick, CamFx.SpinningAngle(T))); GMCSpinWarp.InvWarp = GMCSpinWarp.Warp.Inverse();

	const float East = FRotator::NormalizeAxis(Yaw + 90); const FRotationMatrix Axes(FRotator(-Pitch, East, 0)); const FVector At = (FVector(Eye.X, Eye.Z, Eye.Y) - Axes.GetScaledAxis(EAxis::Y) * Right - Axes.GetScaledAxis(EAxis::Z) * Up) * 100; const double Ground = Feet.Y * 100; const FRotator Turn(-Pitch - Nod - HurtPitch, East + HurtYaw, Roll + HurtRoll);
	Pawn_->BaseEyeHeight = (float)(At.Z - Ground); Pawn_->SetActorLocation(FVector(At.X, At.Y, Ground), false, nullptr, ETeleportType::TeleportPhysics); Pawn_->SetActorRotation(Turn); SetControlRotation(Turn);
	if (PlayerCameraManager) { constexpr float Wide = 16 / 9.0f; const double Half = FMath::DegreesToRadians(FMath::Min(Fov + MCEnter_Fov(), 130.0f) / 2); PlayerCameraManager->DefaultAspectRatio = Wide; PlayerCameraManager->SetFOV((float)FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(Half) * Wide))); if (McCameraType == FromEyes && !MCEnter_Hides()) McDrawHand(T, At, Turn, Fov); else if (HandMesh) HandMesh->SetVisibility(false); }
	MCGpuModels::Who(1ull << 41); MCOwnBody_Draw(GetWorld(), T, McShowOwnBody() && !MCEnter_Hides() && bOwn); // Who: so that the smoothing knows where the own body was in the last frame
}
