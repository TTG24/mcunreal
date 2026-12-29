#include "Entity/MCEntityEyes.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCMobMemory.h"
#include "GameFramework/PlayerController.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCPhysics.h"
#include "Render/MCSectionGraph.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"

namespace
{
const FString Short(const FString& T) { return T.StartsWith(TEXT("minecraft:")) ? T.Mid(10) : T; } FVector Cell(const FVector& P) { return FVector(FMath::FloorToDouble(P.X), FMath::FloorToDouble(P.Y), FMath::FloorToDouble(P.Z)); }
struct FOther { const FMCEntityRecord* R = nullptr; bool bMe = false; explicit operator bool() const { return R || bMe; } }; // another one, or the player
FOther Find(int32 Eid) { const UMCConnection* C = MCSound_Connection(); FOther O; if (!C || !Eid) return O; O.bMe = Eid == C->JoinGamePlayerId; if (!O.bMe) O.R = C->EntityStore.Find(Eid); return O; }
}

bool MCEyes::See(const UWorld* World, FMCVisualCtx& C, float* Yaw)
{
	const APlayerController* P = World ? World->GetFirstPlayerController() : nullptr; if (!P || !P->PlayerCameraManager) return false; const FVector At = P->PlayerCameraManager->GetCameraLocation() / 100; const FRotator Turn = P->PlayerCameraManager->GetCameraRotation(); C.CameraPos = FVector(At.X, At.Z, At.Y); if (Yaw) *Yaw = (float)Turn.Yaw - 90;
	C.Camera = FQuat(FVector(0, 1, 0), FMath::DegreesToRadians(270 - Turn.Yaw)) * FQuat(FVector(1, 0, 0), FMath::DegreesToRadians(Turn.Pitch)); return true;
}
FVector2D MCEyes::LightAt(const UWorld* World, const FVector& P)
{
	const UMCWorldManager* M = World ? World->GetSubsystem<UMCWorldManager>() : nullptr; if (!M) return FVector2D(0, 240); const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y + 1), Z = FMath::FloorToInt32(P.Z); return FVector2D(M->GetBlockLight(X, Y, Z), FMCEnvironment::Get().HasSkyLight() ? M->GetSkyLight(X, Y, Z) : 0) * 16;
}

void MCEyes::Box(const FMCEntityRecord& R, const FString& T, const FVector& At, FVector& Lo, FVector& Hi)
{
	auto Num = [&R](int32 Key) { const FMCMetaValue* V = R.Metadata.Find(Key); return V && V->Floats.Num() ? V->Floats[0] : 0.0f; }; const bool bDisplay = T.EndsWith(TEXT("_display")), bShulker = T == TEXT("shulker"), bWall = T == TEXT("painting") || T.EndsWith(TEXT("item_frame"));
	if ((bShulker || bWall) && MCEntity_WorldBox(R, Lo, Hi)) { const FVector Off = At - R.GetRenderPos(); Lo += Off; Hi += Off; if (bWall) return; } else { const FVector2f Size = bDisplay ? FVector2f(Num(MCKey::Display::DATA_WIDTH_ID), Num(MCKey::Display::DATA_HEIGHT_ID)) : MCEntity_Box(R, T); const FVector Half(Size.X / 2, 0, Size.X / 2); Lo = At - Half; Hi = At + Half + FVector(0, Size.Y, 0); if (bDisplay) return; }
	if (T.EndsWith(TEXT("minecart"))) // the block in it can stand out above or below
	{
		if (T == TEXT("minecart") && !MCMob_Int(R, MCKey::AbstractMinecart::DATA_ID_CUSTOM_DISPLAY_BLOCK)) return; const float Off = MCMob_Int(R, MCKey::AbstractMinecart::DATA_ID_DISPLAY_OFFSET, T == TEXT("chest_minecart") ? 8 : T == TEXT("hopper_minecart") ? 1 : 6) * 0.75f / 16; (Off < 0 ? Lo : Hi).Y += Off; return;
	}
	static const TMap<FString, FVector> More = { { TEXT("illusioner"), FVector(3, 0, 3) }, { TEXT("sniffer"), FVector(0.6) }, { TEXT("trident"), FVector(1.5) } }; FVector Out = More.FindRef(T); static const int32 DragonHead = MCItemModels::IdOf(TEXT("dragon_head")); if (!R.Equip[5].IsEmpty() && R.Equip[5].ItemId == DragonHead) Out += FVector(0.5); Lo -= Out; Hi += Out; if (T == TEXT("happy_ghast")) Lo.Y -= (Hi.Y - Lo.Y) / 2; // arms and ropes hang below
}

bool MCEyes::InView(const FMCEntityRecord& R, const FString& T, const FVector& At, float Pt, const FMCCullFrustum& Cull, const FVector* From, bool bFlat)
{
	auto Sees = [&Cull](const FVector& A, const FVector& B) { return Cull.IsVisible(FVector::Min(A, B), FVector::Max(A, B)); }; if (T == TEXT("fishing_bobber")) { const FOther O = Find(R.ObjectData); return O.bMe || (O.R && O.R->TypeName.EndsWith(TEXT("player"))); } // the line needs someone who holds it
	if (T == TEXT("ender_dragon") || T == TEXT("lightning_bolt") || (T == TEXT("end_crystal") && MCMob_Int(R, MCKey::EndCrystal::DATA_BEAM_TARGET))) return true; FVector Lo, Hi; Box(R, T, At, Lo, Hi); if (bFlat && (Lo.X == Hi.X || Lo.Y == Hi.Y)) return true;
	Lo -= FVector(0.5); Hi += FVector(0.5); if (Lo.ContainsNaN() || Hi.ContainsNaN()) { Lo = R.GetRenderPos() - FVector(2); Hi = R.GetRenderPos() + FVector(2); } if (Cull.IsVisible(Lo, Hi)) return true;
	if (const FOther H = Find(R.LeashHolder)) // the rope may be in view, or who holds it
	{
		FVector A, B; if (H.bMe) { const FBox3d Me = GMCPlayer.Bounds().ShiftBy(FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Pt) - GMCPlayer.Pos); A = Me.Min; B = Me.Max; } else Box(*H.R, Short(H.R->TypeName), H.R->GetRenderPos(), A, B); if (Cull.IsVisible(A, B) || Cull.IsVisible(FVector::Min(Lo, A), FVector::Max(Hi, B))) return true;
	}
	if (T.EndsWith(TEXT("guardian"))) { const FOther Prey = Find(MCMob_Int(R, MCKey::Guardian::DATA_ID_ATTACK_TARGET)); return Prey && Sees(R.GetRenderPos() + FVector(0, MCEntity_EyeHeight(R), 0), Prey.bMe ? GMCPlayer.Pos + FVector(0, GMCPlayer.Height() / 2, 0) : Prey.R->GetRenderPos() + FVector(0, MCEntity_Box(*Prey.R).Y / 2, 0)); } // its beam
	if (!From) return false; const FVector2f Size = FMCGameplayData::Get().EntitySize(T); const FVector Half = FVector(Size.X, Size.Y, Size.X) / 2, A = *From + FVector(0, Half.Y, 0), B = Cell(R.GetRenderPos()) + FVector(0.5, Half.Y, 0.5); return Cull.IsVisible(FVector::Min(A, B) - Half, FVector::Max(A, B) + Half);
}
