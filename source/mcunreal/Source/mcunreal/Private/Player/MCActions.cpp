#include "Player/MCActions.h"
#include "Algo/AnyOf.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "GameFramework/Actor.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHud.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Player/MCDoer.h"
#include "Player/MCHand.h"
#include "Player/MCOptions.h"
#include "Player/MCOwnRide.h"
#include "Player/MCPhysics.h"
#include "Player/MCStackParts.h"
#include "Player/MCUnrealPlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"

// ---- keys that stay down until the next press ----
bool GMCTgAttackDown = false, GMCTgAttackReleasedByScreen = false, GMCTgUseDown = false, GMCTgUseReleasedByScreen = false; extern bool GMCTgSneakDown, GMCTgSneakReleasedByScreen, GMCTgSprintDown, GMCTgSprintReleasedByScreen;
struct FSticky { const TCHAR* Option; bool &bDown, &bLetGo; }; // LetGo: a page took it away, it comes back with the game
static const FSticky Sticky[] = { { TEXT("toggleAttack"), GMCTgAttackDown, GMCTgAttackReleasedByScreen }, { TEXT("toggleUse"), GMCTgUseDown, GMCTgUseReleasedByScreen }, { TEXT("toggleCrouch"), GMCTgSneakDown, GMCTgSneakReleasedByScreen }, { TEXT("toggleSprint"), GMCTgSprintDown, GMCTgSprintReleasedByScreen } };
static bool Sticks(const FSticky& S) { return GMCOptions.Get(S.Option) != 0; }
void MCMCReleaseAllToggleKeys() { for (const FSticky& S : Sticky) { if (S.bDown && Sticks(S)) S.bLetGo = true; S.bDown = false; } }
void MCMCResetToggleKeys() { for (const FSticky& S : Sticky) S.bDown = false; }
static bool Pressed(const FSticky& S, bool bRaw, bool& bWas) { if (!Sticks(S)) { bWas = bRaw; return bRaw; } if (bRaw && !bWas) S.bDown = !S.bDown; bWas = bRaw; return S.bDown; }

void MCPickBlockOrEntity(AMCUnrealPlayerController* Player)
{
	UMCConnection* C = Player ? Player->Connection : nullptr; if (!C || !C->IsInPlay()) return; const FMCAim A = FMCDoer(*Player).Aim(); if (A.Eid < 0 && !A.Block.bHit) return; FMCWriter W; const FIntVector B = A.Cell(); if (A.Eid >= 0) W.WriteVarInt(A.Eid); else W.WriteLong((int64)(B.X & 0x3FFFFFF) << 38 | (int64)(B.Z & 0x3FFFFFF) << 12 | (B.Y & 0xFFF));
	W.WriteByte(Player->IsInputKeyDown(EKeys::LeftControl) || Player->IsInputKeyDown(EKeys::RightControl) ? 1 : 0); C->SendPlayPacket(A.Eid >= 0 ? MC264::PLAY_SB_PICK_ITEM_FROM_ENTITY : MC264::PLAY_SB_PICK_ITEM_FROM_BLOCK, W.Data); // with Ctrl also what it holds
}
void MCAct_StopDigging(AMCUnrealPlayerController& Player) { if (Player.Connection) FMCDoer(Player).StopDigging(); }

static void ShowCracks(const AMCUnrealPlayerController& Player)
{
	static TWeakObjectPtr<AMCChunkActor> Last; const FMCActionState& A = Player.Act; UMCWorldManager* W = Player.GetWorld() ? Player.GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr; AMCChunkActor* On = W && A.bDestroying && A.Progress > 0 ? W->NeedChunkActor(UMCWorldManager::ChunkKey(A.X >> 4, A.Z >> 4)) : nullptr;
	if (Last.IsValid() && Last.Get() != On) Last->SetDestroyOverlay(false, 0, 0, 0, -1); Last = On; if (On) On->SetDestroyOverlay(true, A.X, A.Y, A.Z, FMath::Min(9, (int32)(A.Progress * 10)));
}

// ---- hitting ----
static bool Hit(FMCDoer& D) // true: what was there is gone, nothing goes on
{
	const FMCHudState::FSlot& Weapon = MCHandItem(0); const FMCItemUse U = FMCItemUse::OfSlot(Weapon); if (U.MinCharge > 0 && GMCHand.AttackTicker * U.AttackSpeed / 20 < U.MinCharge) return false; auto Swing = [&U] { GMCHand.Swing(0, U.AttackSwing, U.AttackTicks); };
	if (U.Flags & FMCItemUse::Piercing) { D.Tell(7); GMCHand.AttackTicker = 0; Swing(); if (const FString& Sound = MCStackParts_Of(Weapon.Ext.Patch).PierceSound; !Sound.IsEmpty()) MCSoundManager::PlayPlayer(Sound); return true; }
	const FMCAim A = D.Aim(); bool bGone = false;
	if (A.Eid >= 0) { if (MCStack_Reaches(Weapon, FVector::Dist(D.Eye, A.Point), D.C.JoinGameGameType == MC264::GT_CREATIVE)) { D.C.SendAttack(A.Eid); GMCHand.AttackTicker = 0; if (D.bFree) D.Act.DestroyDelay = 5; UE_LOG(LogMCUnreal, Verbose, TEXT("ATTACK eid=%d type=%s"), A.Eid, *A.Type); } }
	else if (A.Block.bHit) { D.Strike(A.Block); bGone = !D.At(A.Cell()); } else { if (!D.bFree) D.Act.MissTime = 10; GMCHand.ResetAttackStrength(); } Swing(); D.C.SendPunch(); return bGone;
}
static void Launch(AMCUnrealPlayerController& P) // a trident let go in water or rain takes the player with it
{
	const FMCHudState::FSlot& S = MCHandItem(GMCHand.UseHand); constexpr int32 Longest = 72000; if (FMCItemUse::Of(GMCHand.UseItemId).Use != FMCItemUse::Trident || Longest - GMCHand.UseRemaining < 10 || !MCAct_Soaked() || GMCPlayer.bPassenger || MCAct_NearlyBroken(S)) return; const float Strength = MCAct_SpinStrength(S); if (Strength <= 0) return;
	const UMCConnection* C = P.Connection; FMCPhysWorld W; W.GetState = [C](int32 X, int32 Y, int32 Z) { return C->GetBlockStateAt(X, Y, Z); }; W.IsChunkLoaded = [C](int32 X, int32 Z) { return C->Chunks.Contains((int64)X << 32 | (uint32)Z); }; const FVector Way = MCAim_Way(GMCPlayer.YRot, GMCPlayer.XRot) * Strength;
	GMCPlayer.RiptideLaunch((float)Way.X, (float)Way.Y, (float)Way.Z, W); P.McX = GMCPlayer.Pos.X; P.McY = GMCPlayer.Pos.Y; P.McZ = GMCPlayer.Pos.Z; GMCHand.bAutoSpin = true;
}
static void LetGo(FMCDoer& D) // of an item in use
{
	D.Tell(6); if (MCHandItem(GMCHand.UseHand).ItemId == GMCHand.UseItemId) { if (FMCItemUse::Of(GMCHand.UseItemId).Use == FMCItemUse::Spyglass) MCSoundManager::PlayPlayer(TEXT("item.spyglass.stop_using")); Launch(D.Player); } GMCHand.StopUse();
}
static void Watch(FMCDoer& D, int32 Hits, int32 Uses) // a spectator only tells the server where they click
{
	if (Uses) D.Act.RightClickDelay = 4; if (GMCOwnRideHud.bHandsBusy) return; const FMCAim A = D.Aim(); const FIntVector B = A.Cell(); if (D.Act.MissTime <= 0) for (; Hits > 0; --Hits) { FMCWriter W; W.WriteBool(A.Eid >= 0); if (A.Eid >= 0) W.WriteVarInt(A.Eid); D.C.SendPlayPacket(0x3F, W.Data); }
	const FVector On = A.Point - A.Feet; const bool bIn = A.Eid >= 0 ? MCAct_WithinBorder(FMath::FloorToInt32(A.Feet.X), 0, FMath::FloorToInt32(A.Feet.Z)) : A.Block.bHit && MCAct_WithinBorder(B.X, B.Y, B.Z);
	if (bIn) for (; Uses > 0; --Uses) for (uint8 Hand = 0; Hand < 2; ++Hand) if (A.Eid >= 0) D.C.SendInteract(A.Eid, Hand, On.X, On.Y, On.Z, GMCPlayer.bCrouching); else D.C.SendUseItemsOn(B.X, B.Y, B.Z, (int8)A.Block.Face, Hand, A.Block.CursorX, A.Block.CursorY, A.Block.CursorZ, A.Block.bInside, false, D.C.BeginPredictedAction());
}

void AMCUnrealPlayerController::TickMcActions()
{
	const bool bPage = IsLookInputIgnored(); if (bPage) Act.MissTime = 10000; else if (Act.MissTime > 0) --Act.MissTime; if (Act.RightClickDelay > 0) --Act.RightClickDelay; static bool bWasHit = false, bWasUse = false;
	const bool bHit = Pressed(Sticky[0], McKeyDown(MCBoundKey(TEXT("key.attack")), TEXT("attack")), bWasHit), bUse = Pressed(Sticky[1], McKeyDown(MCBoundKey(TEXT("key.use")), TEXT("use")), bWasUse); int32 Hits = FMath::Max<int32>(Act.AttackClicks, bHit && !Act.bAttackHeld), Uses = FMath::Max<int32>(Act.UseClicks, bUse && !Act.bUseHeld);
	Act.AttackClicks = Act.UseClicks = 0; Act.bAttackHeld = bHit; Act.bUseHeld = bUse; if (!Connection || !Connection->IsInPlay() || !FMCGameplayData::Get().IsLoaded()) return; FMCDoer D(*this);
	if (const int32 Slot = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8); Slot != Act.CarriedIndex) { Act.CarriedIndex = Slot; Connection->SendSetCarriedItem((int16)Slot); } if (GMCDeathOpen || bPage || GMCPlayer.bSpectator) D.StopDigging(); if (GMCDeathOpen) { ShowCracks(*this); return; } if (GMCPlayer.bSpectator) { if (!bPage) Watch(D, Hits, Uses); ShowCracks(*this); return; }
	const FMCAim Now = D.Aim(); const FMCEntityRecord* Target = Now.Eid >= 0 ? Connection->EntityStore.Find(Now.Eid) : nullptr; GMCHud.TargetEid = Now.Eid; GMCHud.bLivingTarget = Target && Target->Health() > 0; bool bOver = false;
	if (GMCHand.bUsing) { if (!bUse) LetGo(D); } else { if (!GMCOwnRideHud.bHandsBusy) for (; Hits > 0 && Act.MissTime <= 0; --Hits) bOver |= Hit(D); for (; Uses > 0; --Uses) D.Use(); } if (bUse && !Act.RightClickDelay && !GMCHand.bUsing) D.Use();
	if (!bPage)
	{
		if (!bHit) Act.MissTime = 0; const bool bMay = Act.MissTime <= 0 && !GMCHand.bUsing && !(FMCItemUse::Of(MCHandItem(0).ItemId).Flags & FMCItemUse::Piercing); const FMCAim A = bMay && bHit && !bOver ? D.Aim() : FMCAim();
		if (A.Eid < 0 && A.Block.bHit) { if (D.Dig(A.Block)) { MCParticles::HitBlock(A.Cell(), A.Block.Face, D.At(A.Cell())); const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(0)); GMCHand.Swing(0, U.AttackSwing, U.AttackTicks); Connection->SendPunch(); } } else if (bMay) D.StopDigging();
	}
	ShowCracks(*this);
}

// ---- an item that is in use, and the hand on the screen ----
static bool BrushOn(FMCDoer& D) // false: there is nothing to brush any more
{
	FMCHand& H = GMCHand; const FMCAim A = D.Aim(); if (H.UseRemaining < 0 || A.Eid >= 0 || !A.Block.bHit) return false; if ((H.UsedTicks() + 1) % 10 != 5) return true; const FMCClicked B = D.Clicked(A.Cell());
	MCParticles::Brush(FVector(B.At) + FVector(A.Block.CursorX, A.Block.CursorY, A.Block.CursorZ), A.Block.Face, B.State, D.Way, (H.UseHand == 0) == (GMCHud.MainArm != 0)); MCSoundManager::Play(FString(TEXT("item.brush.brushing.")) + (B.Name == TEXT("suspicious_sand") ? TEXT("sand") : B.Name == TEXT("suspicious_gravel") ? TEXT("gravel") : TEXT("generic")), EMCSoundSource::Blocks, B.Middle()); return true;
}
void AMCUnrealPlayerController::McTickUse()
{
	FMCHand& H = GMCHand; const int32 Me = Connection->JoinGamePlayerId; H.bFishing = Algo::AnyOf(Connection->EntityStore.Entities, [Me](const auto& E) { return E.Value.ObjectData == Me && E.Value.TypeName.EndsWith(TEXT("fishing_bobber")); }); if (!H.bUsing) return; if (MCHandItem(H.UseHand).ItemId != H.UseItemId) { H.StopUse(); return; }
	const FMCItemUse U = FMCItemUse::OfSlot(MCHandItem(H.UseHand)); if ((U.Use == FMCItemUse::Eat || U.Use == FMCItemUse::Drink) && H.UsedTicks() > (int32)(U.UseTicks * 0.21875f) && H.UseRemaining % 4 == 0) H.ConsumeSound(); if (U.Use == FMCItemUse::Brush) { FMCDoer D(*this); if (!BrushOn(D)) { H.StopUse(); return; } } --H.UseRemaining;
}
void AMCUnrealPlayerController::McDrawHand(float Partial, const FVector& Cam, const FRotator& Rot, float Fov)
{
	if (!HandMesh)
	{
		AActor* Holder = GetWorld()->SpawnActor<AActor>(); if (!Holder) return; HandMesh = NewObject<UProceduralMeshComponent>(Holder, TEXT("Hand")); Holder->SetRootComponent(HandMesh); HandMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); HandMesh->SetCastShadow(false); HandMesh->SetTranslucentSortPriority(30000); HandMesh->SetBoundsScale(20); HandMesh->RegisterComponent();
	}
	const bool bShown = !GMCPlayer.bSpectator && !GMCPlayer.bSleeping && !GMCHud.bHidden; HandMesh->SetVisibility(bShown); if (!bShown) return; const FMCSkin Skin = MCSkin_OfPlayer(Connection->GetProfileId()); GMCHand.bSlim = Skin.bSlim; GMCHand.Skin = Skin.Body; const bool bInFluid = GMCPlayer.bEyeInWater || GMCPlayer.bEyeInLava;
	const FVector Eyes = GMCPlayer.CameraPos(Partial); const int32 X = FMath::FloorToInt32(Eyes.X), Y = FMath::FloorToInt32(Eyes.Y), Z = FMath::FloorToInt32(Eyes.Z); const UMCWorldManager* W = GetWorld()->GetSubsystem<UMCWorldManager>(); const FVector2D Light(W ? W->GetBlockLight(X, Y, Z) * 16 : 0, W && FMCEnvironment::Get().HasSkyLight() ? W->GetSkyLight(X, Y, Z) * 16 : 0);
	GMCHand.Draw(HandMesh, Partial, McPitch, GMCHudViewY, Cam, Rot, Fov, (float)MCFov_ModifyDeathOrFluid(70, GMCPlayer.bDead, bInFluid, Partial, GMCOptions.Get(TEXT("fovEffectScale"))), Light, GMCOptions.Get(TEXT("bobView")) != 0);
}
static FAutoConsoleCommandWithWorld PickCommand(TEXT("mc.test.pick"), TEXT("Picks what the crosshair is on."), FConsoleCommandWithWorldDelegate::CreateStatic([](UWorld* W) { MCPickBlockOrEntity(W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr); }));
