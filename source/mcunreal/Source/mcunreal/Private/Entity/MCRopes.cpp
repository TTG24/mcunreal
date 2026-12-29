#include "Entity/MCRopes.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEyeHeight.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

extern int32 GMCameraType; // 0: seen through the player's own eyes

namespace
{
FString Short(const FString& Name) { FString S = Name; S.RemoveFromStart(TEXT("minecraft:")); return S; }
int32 Int(const FMCEntityRecord& R, int32 Key, int32 Otherwise = 0) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : Otherwise; }
bool IsBoat(const FString& T) { return T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")); }
FVector Turned(const FVector& V, double Yaw, double Pitch = 0) // from a body's own directions (left, up, ahead) to the world's; degrees
{
	const double Y = FMath::DegreesToRadians(Yaw), X = FMath::DegreesToRadians(Pitch), Up = V.Y * FMath::Cos(X) - V.Z * FMath::Sin(X), Ahead = V.Z * FMath::Cos(X) + V.Y * FMath::Sin(X); return FVector(V.X * FMath::Cos(Y) - Ahead * FMath::Sin(Y), Up, Ahead * FMath::Cos(Y) + V.X * FMath::Sin(Y));
}
struct FBody { const FMCEntityRecord& R; FString Type; FVector At; float Yaw; bool bMe; FVector2f Size; float Eye; bool bFire; }; // one end of a rope
FBody BodyOf(const FMCEntityRecord& R, const FVector& At, float Yaw, bool bMe) { return { R, Short(R.TypeName), At, Yaw, bMe, bMe ? FVector2f(0.6f, GMCPlayer.Height()) : MCEntity_Box(R), bMe ? GMCPlayer.EyeHeight() : MCEntity_EyeHeight(R), (Int(R, MCKey::Entity::DATA_SHARED_FLAGS_ID) & 1) != 0 }; }

// ---- where a lead is fastened ----
struct FCorners { double Shift = 0, Long = 0.5, Wide = 0.5, High = 0.5; }; // four ropes to the corners, as shares of its width and height
const FCorners* CornersOf(const FString& T)
{
	static const FCorners Horse{ 0.04, 0.52, 0.23, 0.87 }, Donkey{ 0.04, 0.41, 0.18, 0.73 }, Camel{ 0.02, 0.48, 0.25, 0.82 }, Sniffer{ -0.01, 0.63, 0.38, 1.15 }, Boat{ 0, 0.64, 0.382, 0.88 }; if (IsBoat(T)) return &Boat;
	static const TMap<FString, const FCorners*> All = { { TEXT("horse"), &Horse }, { TEXT("skeleton_horse"), &Horse }, { TEXT("zombie_horse"), &Donkey }, { TEXT("donkey"), &Donkey }, { TEXT("mule"), &Donkey }, { TEXT("camel"), &Camel }, { TEXT("camel_husk"), &Camel }, { TEXT("sniffer"), &Sniffer } }; return All.FindRef(T);
}
FVector Corner(const FCorners& C, const FBody& B, int32 I) { return B.At + Turned(FVector((I < 2 ? -C.Wide : C.Wide) * B.Size.X, C.High * B.Size.Y, ((I == 0 || I == 3 ? C.Long : -C.Long) + C.Shift) * B.Size.X), B.Yaw); }
FVector Neck(const FBody& B)
{
	struct FNeck { float Eye, Ahead; }; static const TMap<FString, FNeck> All = { { TEXT("allay"), { 0.6f, 0.1f } }, { TEXT("bee"), { 0.5f, 0.2f } }, { TEXT("llama"), { 0.75f, 0.5f } }, { TEXT("trader_llama"), { 0.75f, 0.5f } }, { TEXT("ocelot"), { 0.5f, 0.4f } }, { TEXT("parrot"), { 0.5f, 0.4f } }, { TEXT("fox"), { 0.55f, 0.4f } }, { TEXT("copper_golem"), { 0.75f, 0 } }, { TEXT("snow_golem"), { 0.75f, 0.4f } },
		{ TEXT("iron_golem"), { 0.875f, 0.4f } }, { TEXT("pig"), { 0.6f, 0.4f } }, { TEXT("rabbit"), { 0.6f, 0.4f } }, { TEXT("wolf"), { 0.6f, 0.4f } }, { TEXT("strider"), { 0.6f, 0.4f } } };
	const float W = B.Size.X, H = B.Size.Y; FVector V(0, B.Eye, 0.4 * W); if (const FNeck* N = All.Find(B.Type)) V = FVector(0, N->Eye * B.Eye, N->Ahead * W); else if (B.Type == TEXT("sulfur_cube")) V = FVector(0, H / 2, 0); else if (B.Type == TEXT("happy_ghast")) V = FVector::ZeroVector; else if (IsBoat(B.Type)) V = FVector(0, 0.88 * H, 0.64 * W);
	else if (B.Type.StartsWith(TEXT("camel"))) { const bool bBaby = MCEntity_IsBaby(B.R, B.Type), bSits = [&] { const FMCMetaValue* L = B.R.Metadata.Find(MCKey::Camel::LAST_POSE_CHANGE_TICK); return L && L->LongVal < 0; }(); const float K = bBaby ? 0.6f : 1; V = FVector(0, H - (bBaby ? 0.09375 : 0.375) - (bSits ? 0 : 0.2 * K), 0.56 * W); } return B.At + Turned(V, B.Yaw);
}
FVector Grip(const FBody& B) // where a holder has it
{
	if (B.bMe) // the hand moves with what the player does
	{
		const double Side = Int(B.R, MCKey::Avatar::DATA_PLAYER_MAIN_HAND, 1) == 1 ? -1 : 1, Pitch = GMCPlayer.XRot; if (GMCameraType == 0) return B.At + FVector(0, B.Eye, 0) + Turned(FVector(0.39 * Side, -0.6, 0.3), B.Yaw, Pitch); const FVector Hand(0.22 * Side, 0, 0);
		if (GMCPlayer.bFallFlying || (Int(B.R, MCKey::LivingEntity::DATA_LIVING_ENTITY_FLAGS) & 4)) { const FVector Look = Turned(FVector(0, 0, 1), B.Yaw), V = GMCPlayer.Delta; const double Roll = V.X * V.X + V.Z * V.Z > 0 && FMath::Abs(Pitch) < 90 ? FMath::Atan2(V.X * Look.Z - V.Z * Look.X, V.X * Look.X + V.Z * Look.Z) : 0; return B.At + Turned(FVector(Hand.X * FMath::Cos(Roll) + 0.11 * FMath::Sin(Roll), Hand.X * FMath::Sin(Roll) - 0.11 * FMath::Cos(Roll), 0.85), B.Yaw, Pitch); } // leans into the curve
		if (GMCPlayer.Pose == EMCPose::Swimming || GMCPlayer.Pose == EMCPose::FallFlying) return B.At + Turned(Hand + FVector(0, 0.2, -0.15), B.Yaw, Pitch); return B.At + Turned(Hand + FVector(0, B.Size.Y - 1, GMCPlayer.bCrouching ? -0.2 : 0.07), B.Yaw);
	}
	if (B.Type == TEXT("leash_knot")) return B.At + FVector(0, 0.2, 0); if (B.Type == TEXT("villager") || B.Type == TEXT("wandering_trader")) return B.At + Turned(FVector(0, B.Size.Y - 1, 0.2), B.Yaw); if (B.Type == TEXT("player") || B.Type == TEXT("mannequin")) return B.At + Turned(FVector(-0.22, B.Size.Y - 1, 0.07), B.Yaw); return B.At + FVector(0, 0.7 * B.Eye, 0);
}

FVector2D LightAt(const UMCWorldManager* WM, const FBody& B)
{
	const FIntVector P(FMath::FloorToInt32(B.At.X), FMath::FloorToInt32(B.At.Y + B.Eye), FMath::FloorToInt32(B.At.Z)); return WM ? FVector2D(B.bFire ? 15 : WM->GetBlockLight(P.X, P.Y, P.Z), FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(P.X, P.Y, P.Z) : 0) * 16 : FVector2D(0, 240);
}
void Ribbon(FMCModelMesh& M, const FVector& From, const FVector& To, bool bSags, const FVector2D& LightA, const FVector2D& LightB) // two flat bands crossed along the rope, in light and dark rings
{
	constexpr int32 Rings = 24; constexpr double Thick = 0.05; const FVector Way = To - From, Side = FVector(Way.Z, 0, Way.X).GetSafeNormal() * FVector(1, 0, -1) * (Thick / 2);
	for (int32 Band = 0; Band < 2; ++Band) for (int32 I = 0; I <= Rings; ++I)
	{
		const double T = (double)I / Rings, Y = !bSags ? Way.Y * T : Way.Y > 0 ? Way.Y * T * T : Way.Y * (1 - (1 - T) * (1 - T)); const FVector Mid = From + FVector(Way.X * T, Y, Way.Z * T); const float Dark = (I & 1) == Band ? 0.7f : 1; const FColor C((uint8)(127.5f * Dark), (uint8)(102 * Dark), (uint8)(76.5f * Dark)); const FVector2D L = FMath::Lerp(LightA, LightB, T);
		const int32 B = M.P.Num(); for (int32 K = 0; K < 2; ++K) { const FVector V = Mid + (K ? Side : -Side) + FVector(0, K == Band ? Thick : 0, 0); M.P.Add(FVector(V.X, V.Z, V.Y) * 100); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D::ZeroVector); M.C.Add(C); M.L.Add(L); } if (I < Rings) M.T.Append({ B, B + 1, B + 2, B + 1, B + 3, B + 2 });
	}
}

// ---- fishing ----
struct FAngler // the body of whoever fishes follows the head and the way it walks; seen from outside the rod hangs on it
{
	float Body = 0, BodyWas = 0, Swing = 0, SwingWas = 0; int32 Left = 0, Long = 6, Seen = 0; int64 Now = -1; FVector At = FVector::ZeroVector, AtWas = FVector::ZeroVector;
	void Follow(const FMCEntityRecord& R)
	{
		const int64 Time = FMCEnvironment::Get().GetGameTime(); if (Now < 0) { Now = Time - 1; Body = BodyWas = R.GetRenderYaw(); At = AtWas = R.GetRenderPos(); Seen = R.SwingSerial; } if (Time - Now > 20 || Time < Now) Now = Time - 1;
		for (; Now < Time; ++Now)
		{
			AtWas = At; At = R.GetRenderPos(); BodyWas = Body; SwingWas = Swing; if (R.SwingSerial != Seen) { Seen = R.SwingSerial; if (Left <= Long / 2) { Long = FMath::Max(1, R.SwingTicks); Left = Long + 1; } } if (Left > 0) --Left; Swing = Left > 0 ? 1 - (float)Left / Long : 0;
			const FVector Step = At - AtWas; const float Head = R.GetRenderYaw(); float To = Body; if (Step.X * Step.X + Step.Z * Step.Z > 0.0025) { To = (float)FMath::RadiansToDegrees(FMath::Atan2(Step.Z, Step.X)) - 90; if (FMath::Abs(FMath::FindDeltaAngleDegrees(Head, To)) > 95) To += 180; } if (Swing > 0) To = Head;
			Body += 0.3f * FMath::FindDeltaAngleDegrees(Body, To); const float Off = FMath::FindDeltaAngleDegrees(Body, Head); Body += Off - FMath::Clamp(Off, -50.0f, 50.0f);
		}
	}
};
FVector RodTip(const FMCEntityRecord& Who, bool bMe, const APlayerCameraManager& Cam, float Partial)
{
	static TMap<int32, FAngler> All; FAngler& A = All.FindOrAdd(bMe ? -1 : Who.Eid); A.Follow(Who); const bool bRod = !Who.Equip[0].IsEmpty() && MCItemModels::NameOf(Who.Equip[0].ItemId) == TEXT("fishing_rod"), bRight = (Int(Who, MCKey::Avatar::DATA_PLAYER_MAIN_HAND, 1) == 1) == bRod; const double Side = bRight ? 1 : -1;
	const float Moved = FMath::Fmod(A.Swing - A.SwingWas + 1, 1.0f), Swing = FMath::Sin(FMath::Sqrt(FMath::Clamp(A.SwingWas + Moved * Partial, 0.0f, 1.0f)) * UE_PI);
	if (bMe && GMCameraType == 0)
	{
		auto Own = [](const FVector& V) { return FVector(V.X, V.Z, V.Y); }; const FRotator Rot = Cam.GetCameraRotation(); const double Fov = GMCOptions.Get(TEXT("fov")) * 40 + 70, High = FMath::Tan(FMath::DegreesToRadians(Fov / 2)); int32 W = 16, H = 9; if (Cam.PCOwner) Cam.PCOwner->GetViewportSize(W, H);
		const FVector Way = (Own(Rot.Vector()) - Own(Rot.RotateVector(FVector::UpVector)) * (0.1 * High) + Own(Rot.RotateVector(FVector::RightVector)) * (0.525 * Side * High * W / FMath::Max(H, 1))) * (48 / Fov); return Own(Cam.GetCameraLocation() / 100) + Turned(Turned(Way, FMath::RadiansToDegrees(-0.5 * Swing)), 0, FMath::RadiansToDegrees(0.7 * Swing)); // a point on the picture itself, where the rod ends
	}
	const float Size = Who.Scale(); return FMath::Lerp(A.AtWas, A.At, (double)Partial) + FVector(0, MCEntity_EyeHeight(Who) - 0.45 * Size - (Int(Who, MCKey::Entity::DATA_POSE) == 5 ? 0.1875 : 0), 0) + Turned(FVector(-0.35 * Side, 0, 0.8) * Size, FMath::Lerp(A.BodyWas, A.Body, Partial));
}
}

bool MCRope_Leash(const UWorld* World, const FMCEntityRecord& Tied, const FVector& At, float Yaw, float Partial, FMCModelMesh& Out)
{
	const UMCConnection* C = MCSound_Connection(); if (!Tied.LeashHolder || !C) return false; const bool bMe = Tied.LeashHolder == C->JoinGamePlayerId; const FMCEntityRecord* H = bMe ? &C->Self : C->EntityStore.Find(Tied.LeashHolder); if (!H) return false;
	const FBody Pet = BodyOf(Tied, At, Yaw, false), Holder = BodyOf(*H, bMe ? FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial) : H->GetRenderPos(), bMe ? GMCPlayer.YRot : H->GetRenderYaw(), bMe); const UMCWorldManager* WM = World ? World->GetSubsystem<UMCWorldManager>() : nullptr; const FVector2D LightA = LightAt(WM, Pet), LightB = LightAt(WM, Holder);
	static const FCorners Ghast{ 0, 0.5, 0.5, 0 }, Happy{ -0.03125, 0.4375, 0.46875, 0.03125 }; const FCorners *Mine = CornersOf(Pet.Type), *Theirs = Holder.Type == TEXT("ghast") ? &Ghast : Holder.Type == TEXT("happy_ghast") ? &Happy : nullptr;
	if (Mine && Theirs) for (int32 I = 0; I < 4; ++I) Ribbon(Out, Corner(*Mine, Pet, I) - At, Corner(*Theirs, Holder, I) - At, false, LightA, LightB); else Ribbon(Out, Neck(Pet) - At, Grip(Holder) - At, true, LightA, LightB); return true; // ghasts carry it on four tight ropes
}
void MCRope_Fishing(const FMCVisualCtx& B, float Partial, FMCItemMeshes& Out)
{
	FMCPose P; P.Scale(0.5, 0.5, 0.5); P.Turn(B.Camera); const FVector Q[4] = { P.Point(-0.5, -0.5, 0), P.Point(0.5, -0.5, 0), P.Point(0.5, 0.5, 0), P.Point(-0.5, 0.5, 0) }; const FVector2D Uv[4] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } }; MCVis_Quad(Out.FindOrAdd(TEXT("mob/fishing/fishing_hook")), Q, Uv, P.Normal(0, 1, 0), FColor::White, B.Light, true);
	const UMCConnection* C = MCSound_Connection(); const UWorld* W = GWorld.GetReference(); const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!C || !PC || !PC->PlayerCameraManager || !B.R) return; const bool bMe = B.R->ObjectData == C->JoinGamePlayerId; const FMCEntityRecord* Who = bMe ? &C->Self : C->EntityStore.Find(B.R->ObjectData); if (!Who) return;
	const FVector Knot(0, 0.25, 0), Way = RodTip(*Who, bMe, *PC->PlayerCameraManager, Partial) - B.At - Knot; int32 Vw = 1920, Vh = 1080; PC->GetViewportSize(Vw, Vh); const double Half = FMath::Max(2.5, Vw / 1920.0 * 2.5) / FMath::Max(Vw, 1) * FMath::Tan(FMath::DegreesToRadians(PC->PlayerCameraManager->GetFOVAngle() / 2)); // always as thin as a line on the picture
	FMCModelMesh& M = Out.FindOrAdd(TEXT("misc/white")); constexpr int32 Parts = 16; for (int32 I = 0; I <= Parts; ++I)
	{
		const double T = (double)I / Parts; const FVector V = Knot + FVector(Way.X * T, Way.Y * (T * T + T) / 2, Way.Z * T), Along(Way.X, Way.Y * (T + 0.5), Way.Z), Eye = B.CameraPos - B.At - V, Side = FVector::CrossProduct(Along, Eye).GetSafeNormal() * (Half * Eye.Size()); const int32 N = M.P.Num();
		for (const FVector& E : { V - Side, V + Side }) { M.P.Add(FVector(E.X, E.Z, E.Y) * 100); M.N.Add(FVector::UpVector); M.UV.Add(FVector2D::ZeroVector); M.C.Add(FColor(0, 0, 0, 255)); M.L.Add(B.Light); } if (I < Parts) M.T.Append({ N, N + 1, N + 3, N, N + 3, N + 2 });
	}
}
