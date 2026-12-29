// Q66: own body in third person. One FMCLivingVisual for the whole game, ticked from Conn.Self (synched data,
// equipment, swings) overridden by the authoritative GMCPlayer state, drawn into a bare AActor/UProceduralMeshComponent
// spawned on the first shown frame (McDrawHand pattern, MCActions.cpp:368-370). Render handles materials itself.
#include "Player/MCOwnBody.h"
#include "Entity/MCGpuModels.h"
#include "Render/MCLook.h"
#include "MCUltra.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Gui/MCHudState.h"
#include "Gui/MCDeathScreen.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityKeys.generated.h"
#include "World/MCWorldManager.h"
#include "World/MCItemModels.h"
#include "Player/MCHand.h"
#include "World/MCEnvironment.h"

static TUniquePtr<FMCLivingVisual> GOwnBodyVisual; // one visual for the own body, created lazily
static uint32 GOwnBodyTicks = 0; static int32 GOwnBodyPose = 0; static bool GOwnBodyBurning = false;
static TWeakObjectPtr<AActor> GOwnBodyActor;       // lazy: never created before first shown (card)

static FMCLivingVisual* MCOwnBody_Visual()
{
	if (!GOwnBodyVisual) GOwnBodyVisual = FMCLivingVisual::Create(TEXT("minecraft:player")); // MCEntityRender.h:22: null when no exported model
	return GOwnBodyVisual.Get();
}

void MCOwnBody_Tick(UMCConnection& Conn)
{
	FMCLivingVisual* V = MCOwnBody_Visual(); if (!V) return;
	Conn.Self.Pos = GMCPlayer.Pos; Conn.Self.Yaw = Conn.Self.HeadYaw = GMCPlayer.YRot; Conn.Self.Pitch = GMCPlayer.XRot; // the fishing line and others read the own record like any entity
	if (GMCHudState.bInventoryEverArrived) for (int32 h = 0; h < 2; ++h) { const auto& It = GMCHudState.Inventory[h ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; Conn.Self.Equip[h].ItemId = It.Count > 0 ? It.ItemId : -1; Conn.Self.Equip[h].Count = It.Count; }
	FMCEntityRecord R = Conn.Self; // own player's synched data, equipment and swings (MCConnection.h:198)
	R.TypeName = TEXT("minecraft:player");
	R.Uuid = Conn.GetProfileId(); // MCConnection.h:61
	R.Pos = GMCPlayer.Pos; R.Delta = GMCPlayer.Delta; // GMCPlayer is authoritative for the own position (MCPhysics.h:102+)
	R.Yaw = R.HeadYaw = GMCPlayer.YRot; R.Pitch = GMCPlayer.XRot; R.bOnGround = GMCPlayer.bOnGround; // MCPhysics.h:108-110
	// Player.getDesiredPose (Player.java:371-383) as updatePlayerPose (:355-369) chooses it: sleeping, else swimming, else fall flying,
	// else spin attack (isAutoSpinAttack), else crouching (shift down, not flying), else standing. Pose.java ordinals: STANDING 0, FALL_FLYING 1, SLEEPING 2, SWIMMING 3, SPIN_ATTACK 4, CROUCHING 5.
	const bool bSpin = GMCHand.bAutoSpin; // isAutoSpinAttack: synced flag bit 4 (MCConnection.cpp:4080), local prediction (MCActions.cpp:1535)
	const int32 Pose = GMCPlayer.bSleeping ? 2 : GMCPlayer.bSwimming ? 3 : GMCPlayer.bFallFlying ? 1 : bSpin ? 4 : GMCPlayer.Pose == EMCPose::Swimming ? 3 : GMCPlayer.bCrouching ? 5 : 0; // Swimming also when nothing else fits below a low ceiling
	FMCMetaValue& PV = R.Metadata.FindOrAdd(MCKey::Entity::DATA_POSE); PV.SerializerId = 20; PV.IntVal = Pose; // POSE is the 21st registered serializer (EntityDataSerializers.java:184, order per MCEntityStore.h:25); the renderer reads IntVal (MCEntityRender.cpp:146, :168)
	if (GMCHudState.bInventoryEverArrived) // the first 0x13 fills the 46 slots (MCHudState.h:49-52, :72); until then Self.Equip from SET_EQUIPMENT stands
	{
		const int32 Hot = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); // hotbar slots 0..8 (MCHudState.h:33)
		// Inventory slot -> Equip ordinal: hotbar 36+i -> 0 main hand, 45 -> 1 off hand, 5..8 HEAD/CHEST/LEGS/FEET -> 5..2 (MCHudState.h:50-52, MCEntityStore.h:87)
		const FMCHudState::FSlot* Src[6] = { &GMCHudState.Inventory[36 + Hot], &GMCHudState.Inventory[45], &GMCHudState.Inventory[8], &GMCHudState.Inventory[7], &GMCHudState.Inventory[6], &GMCHudState.Inventory[5] };
		for (int32 I = 0; I < 6; ++I) { FMCEquipItem It; if (Src[I]->ItemId > 0 && Src[I]->Count > 0) { It.ItemId = Src[I]->ItemId; It.Count = Src[I]->Count; It.Dye = Src[I]->Ext.Dye; It.BannerPatterns = Src[I]->Ext.BannerPatterns; It.BaseColor = Src[I]->Ext.BaseColor; It.bFoil = Src[I]->Ext.bFoil || MCItemModels::HasFoil(It.ItemId); It.TrimMaterial = Src[I]->Ext.TrimMaterial; It.TrimPattern = Src[I]->Ext.TrimPattern; It.Pack = Src[I]->Ext.Pack; It.Damage = Src[I]->Damage; It.CustomName = Src[I]->CustomName; It.Charged = Src[I]->Ext.Charged; It.bHasPotion = Src[I]->Ext.bHasPotion; It.PotionColor = Src[I]->Ext.PotionColor; It.FireworkExplosion = Src[I]->Ext.FireworkExplosion; It.MapId = Src[I]->Ext.MapId; } R.Equip[I] = It; } // whichever is filled: the inventory wins, Self.Equip is the fallback already copied in R
	}
	R.SwingSerial = GMCHand.SwingSerial; R.SwingHand = GMCHand.SwingHandLast; R.SwingType = GMCHand.LastSwingType(); R.SwingTicks = GMCHand.LastSwingTicks(); // the server never sends the own swing back
	if (const FMCMetaValue* SF = Conn.Self.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID)) GOwnBodyBurning = (SF->IntVal & 1) != 0; // Entity.isOnFire client side = shared flag 0 (Entity.java:2752-2755, MCFlame_IsBurning MCEntityFlames.cpp:10); a player is never fire immune
	V->Tick(R); ++GOwnBodyTicks; GOwnBodyPose = Pose;
}

uint32 MCOwnBody_TickCount() { return GOwnBodyTicks; }
int32 MCOwnBody_Pose() { return GOwnBodyPose; }
bool MCOwnBody_Portrait(const FMCPose& Outer, const float Rot[3], FMCItemMeshes& Out)
{
	return GOwnBodyTicks && GOwnBodyVisual && GOwnBodyVisual->EmitTo(Outer, 1.0f, FVector2D(240, 240), Out, Rot); // createRenderState(entity, 1.0F) (EntityPortraitWidget.java:95)
}

static bool GOwnBodyShown = false;
bool MCOwnBody_Shown() { return GOwnBodyShown; }
void MCOwnBody_Draw(UWorld* World, float Partial, bool bShow)
{
	GOwnBodyShown = bShow && !GMCPlayer.bSpectator;
	if (!World) return;
	FMCLivingVisual* V = MCOwnBody_Visual(); if (!V) return;
	if (!bShow && MCUltra_On() && MCLook_On() && !GMCPlayer.bSpectator && MCGpuModels::On()) // ULTRA: one sees one's own shadow, and oneself in water, also without F5. Only the rays get this body
	{
		FMCItemMeshes Out; const FVector At = V->Place(Partial); FMCPose Ps; const UMCWorldManager* Wm = World->GetSubsystem<UMCWorldManager>(); const FVector Ey = GMCPlayer.CameraPos(Partial); const int32 X = FMath::FloorToInt32(Ey.X), Y = FMath::FloorToInt32(Ey.Y), Z = FMath::FloorToInt32(Ey.Z);
		if (V->EmitTo(Ps, Partial, FVector2D(Wm ? Wm->GetBlockLight(X, Y, Z) * 16 : 0, Wm ? Wm->GetSkyLight(X, Y, Z) * 16 : 0), Out)) for (const auto& K : Out) { FString Tex = K.Key; if (Tex.EndsWith(TEXT("|g")) || Tex.EndsWith(TEXT("|s")) || Tex.EndsWith(TEXT("|a")) || Tex.EndsWith(TEXT("|t")) || Tex.StartsWith(TEXT("@")) || Tex.StartsWith(TEXT("glint/")) || Tex.Contains(TEXT("shadow"))) continue; MCGpuModels::Me(K.Value, MCWorldTextureMaterial(Tex, false), FVector(At.X, At.Z, At.Y) * 100.0); }
	}
	// F5 off (McShowOwnBody, MCUnrealPlayerController.h:124), spectator (the hand hides too, MCActions.cpp:376) or the
	// death screen (GMCDeathOpen / GMCPlayer.bDead) say no body: hide the component, never spawn for it.
	const bool bHide = !bShow || GMCPlayer.bSpectator; // a dead body is still drawn: it falls over (LivingEntityRenderer.setupRotations)
	if (bHide)
	{
		if (AActor* HideA = GOwnBodyActor.Get()) if (UProceduralMeshComponent* HideM = HideA->FindComponentByClass<UProceduralMeshComponent>()) HideM->SetVisibility(false);
		return;
	}
	if (GOwnBodyActor.IsValid() && GOwnBodyActor->GetWorld() != World) GOwnBodyActor->Destroy(); // world changed; respawn below
	if (!GOwnBodyActor.IsValid())
	{
		AActor* A = World->SpawnActor<AActor>(); if (!A) return;
		UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A, TEXT("OwnBody")); // McDrawHand pattern (MCActions.cpp:368-370)
		A->SetRootComponent(M); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false);
		M->SetTranslucentSortPriority(30000); M->SetBoundsScale(20.0f); M->RegisterComponent();
		GOwnBodyActor = A;
	}
	UProceduralMeshComponent* M = GOwnBodyActor->FindComponentByClass<UProceduralMeshComponent>(); if (!M) return;
	M->SetVisibility(true);
	const UMCWorldManager* WM = World->GetSubsystem<UMCWorldManager>();
	const FVector Eye = GMCPlayer.CameraPos(Partial); // light at the eye position, same as McDrawHand (MCActions.cpp:377-378)
	const int32 BX = FMath::FloorToInt32(Eye.X), BY = FMath::FloorToInt32(Eye.Y), BZ = FMath::FloorToInt32(Eye.Z);
	const FVector2D Light(GOwnBodyBurning ? 15 * 16 : (WM ? WM->GetBlockLight(BX, BY, BZ) * 16 : 0), WM && FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(BX, BY, BZ) * 16 : 0); // EntityRenderer.java:59 getBlockLightLevel: isOnFire -> 15
	const FVector At = V->Render(M, Partial, Light); // FMCLivingVisual::Render, MCEntityRender.h:25; the mesh is built relative to the returned MC position
	GOwnBodyActor->SetActorLocation(FVector(At.X * 100.0, At.Z * 100.0, At.Y * 100.0)); // MC (X, Y, Z) -> UE, as FMCLivingVisual::Where (MCEntityRender.h:26) and AMCEntityActor::DrawFrame (MCEntityActor.cpp:620)
}