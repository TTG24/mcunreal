#include "Player/MCOwnBody.h"
#include "Engine/World.h"
#include "Entity/MCCape.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCGpuModels.h"
#include "GameFramework/Actor.h"
#include "Gui/MCHudState.h"
#include "MCUltra.h"
#include "Net/MCConnection.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCLook.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCWorldManager.h"

namespace
{
enum EPose : int32 { Stands, Glides, Sleeps, Swims, Spins, Crouches }; uint32 Ticks = 0; int32 Pose = Stands; bool bBurns = false, bIsShown = false; TWeakObjectPtr<UProceduralMeshComponent> Skin;
FMCLivingVisual* Body() { static const TUniquePtr<FMCLivingVisual> V = FMCLivingVisual::Create(TEXT("minecraft:player")); return V.Get(); }
FMCEquipItem Worn(const FMCHudState::FSlot& S)
{
	FMCEquipItem I; if (S.ItemId <= 0 || S.Count <= 0) return I; const auto& E = S.Ext; I.ItemId = S.ItemId; I.Count = S.Count; I.Damage = S.Damage; I.CustomName = S.CustomName; I.Dye = E.Dye; I.BaseColor = E.BaseColor; I.BannerPatterns = E.BannerPatterns; I.bFoil = E.bFoil || MCItemModels::HasFoil(S.ItemId); I.TrimMaterial = E.TrimMaterial; I.TrimPattern = E.TrimPattern; I.Pack = E.Pack; I.Charged = E.Charged; I.bHasPotion = E.bHasPotion; I.PotionColor = E.PotionColor; I.FireworkExplosion = E.FireworkExplosion; I.MapId = E.MapId; return I;
}
FVector2D LightAt(const UWorld* World, const FVector& P, bool bSky) { const UMCWorldManager* W = World->GetSubsystem<UMCWorldManager>(); const int32 X = FMath::FloorToInt32(P.X), Y = FMath::FloorToInt32(P.Y), Z = FMath::FloorToInt32(P.Z); return W ? FVector2D(W->GetBlockLight(X, Y, Z), bSky ? W->GetSkyLight(X, Y, Z) : 0) * 16 : FVector2D(0, 0); }
void ForRays(FMCLivingVisual& V, const UWorld* World, float Partial) // ULTRA: one sees one's own shadow, and oneself in water, without F5 too. Only the rays get this body, and only what is solid of it
{
	FMCItemMeshes All; const FVector At = V.Place(Partial); const FMCCapeScope Here(World, At); if (!V.EmitTo(FMCPose(), Partial, LightAt(World, GMCPlayer.CameraPos(Partial), true), All)) return; for (const auto& M : All) { const FString& T = M.Key; const bool bThin = T.Len() > 2 && T[T.Len() - 2] == '|'; if (!bThin && T[0] != '@' && !T.StartsWith(TEXT("glint/")) && !T.Contains(TEXT("shadow"))) MCGpuModels::Me(M.Value, MCWorldTextureMaterial(T, false), FVector(At.X, At.Z, At.Y) * 100); }
}
}

uint32 MCOwnBody_TickCount() { return Ticks; } int32 MCOwnBody_Pose() { return Pose; } bool MCOwnBody_Shown() { return bIsShown; }
void MCOwnBody_Legs(float Partial, float& At, float& Speed, float& Yaw) { if (Ticks && Body()) Body()->Legs(Partial, At, Speed, Yaw); }
bool MCOwnBody_Portrait(const FMCPose& Outer, const float Rot[3], FMCItemMeshes& Out) { return Ticks && Body() && Body()->EmitTo(Outer, 1, FVector2D(240, 240), Out, Rot); }
void MCOwnBody_Tick(UMCConnection& C)
{
	const FMCPlayerPhysics& P = GMCPlayer; FMCEntityRecord& Me = C.Self; if (!Body()) return; Me.Pos = P.Pos; Me.Delta = P.Delta; Me.Yaw = Me.HeadYaw = P.YRot; Me.Pitch = P.XRot; Me.bOnGround = P.bOnGround; // the server does not send these back, and others read this record like that of any player
	const FMCHudState& H = GMCHudState; const int32 Places[] = { 36 + FMath::Clamp(H.SelectedSlot, 0, 8), 45, 8, 7, 6, 5 }; if (H.bInventoryEverArrived) for (int32 I = 0; I < 2; ++I) { const auto& S = H.Inventory[Places[I]]; Me.Equip[I].ItemId = S.Count > 0 ? S.ItemId : -1; Me.Equip[I].Count = S.Count; } // both hands, feet, legs, chest, head
	Pose = P.bSleeping ? Sleeps : P.bSwimming ? Swims : P.bFallFlying ? Glides : GMCHand.bAutoSpin ? Spins : P.Pose == EMCPose::Swimming ? Swims : P.bCrouching ? Crouches : Stands; // under a low ceiling one lies too
	FMCEntityRecord Seen = Me; Seen.TypeName = TEXT("minecraft:player"); Seen.Uuid = C.GetProfileId(); FMCMetaValue& As = Seen.Metadata.FindOrAdd(MCKey::Entity::DATA_POSE); As.SerializerId = 20; As.IntVal = Pose; if (H.bInventoryEverArrived) for (int32 I = 0; I < UE_ARRAY_COUNT(Places); ++I) Seen.Equip[I] = Worn(H.Inventory[Places[I]]);
	Seen.SwingSerial = GMCHand.SwingSerial; Seen.SwingHand = GMCHand.SwingHandLast; Seen.SwingType = GMCHand.LastSwingType(); Seen.SwingTicks = GMCHand.LastSwingTicks(); if (const FMCMetaValue* Flags = Me.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID)) bBurns = Flags->IntVal & 1; Body()->Tick(Seen); ++Ticks;
}
void MCOwnBody_Draw(UWorld* World, float Partial, bool bShow)
{
	FMCLivingVisual* V = Body(); bShow &= !GMCPlayer.bSpectator; bIsShown = bShow; if (!World || !V) return; UProceduralMeshComponent* M = Skin.Get(); if (!bShow) { if (!GMCPlayer.bSpectator && MCUltra_On() && MCLook_On() && MCGpuModels::On()) ForRays(*V, World, Partial); if (M) M->SetVisibility(false); return; }
	if (M && M->GetWorld() != World) { M->GetOwner()->Destroy(); M = nullptr; } if (!M) { AActor* A = World->SpawnActor<AActor>(); if (!A) return; M = NewObject<UProceduralMeshComponent>(A); A->SetRootComponent(M); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->SetTranslucentSortPriority(30000); M->SetBoundsScale(20); M->RegisterComponent(); Skin = M; }
	M->SetVisibility(true); FVector2D Light = LightAt(World, GMCPlayer.CameraPos(Partial), FMCEnvironment::Get().HasSkyLight()); if (bBurns) Light.X = 240; const FVector At = V->Render(M, Partial, Light); M->GetOwner()->SetActorLocation(FVector(At.X, At.Z, At.Y) * 100);
}
