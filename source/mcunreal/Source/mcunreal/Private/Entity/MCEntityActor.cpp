#include "Entity/MCEntityActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityEyes.h"
#include "Entity/MCEntityFlames.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityMotion.h"
#include "Entity/MCEntityShadow.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCModShapes.h"
#include "Entity/MCRopes.h"
#include "Entity/MCThingVisual.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCHud.h"
#include "Gui/MCProfiler.h"
#include "Net/MCConnection.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Player/MCActions.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCHidden.h"
#include "Render/MCLook.h"
#include "Render/MCOutline.h"
#include "Render/MCSectionGraph.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCEnvironment.h"
#include "World/MCPackItems.h"
#include "World/MCVaultItem.h"
#include "World/MCWorldManager.h"

void MCEntity_UpdateViewScale(); bool MCEntity_ShouldRenderAtSqrDistance(const FMCEntityRecord& R, const FString& ShortType, double DistanceSqr, int32 TickCount); extern const int32 MC_TeamColorRgb[16];
namespace
{
enum { OnFire = 1, Outlined = 64 }; const APlayerController* Player(const AActor& A) { return A.GetWorld() ? A.GetWorld()->GetFirstPlayerController() : nullptr; } FVector Unreal(const FVector& P) { return FVector(P.X, P.Z, P.Y) * 100; } const FMCEntityRecord* RecordOf(int32 Eid) { const UMCConnection* C = MCSound_Connection(); return C ? C->EntityStore.Find(Eid) : nullptr; }
struct FCount { uint64 Frame = 0; int32 Now = 0, Last = 0; void Add(bool b) { if (Frame != GFrameCounter) { Frame = GFrameCounter; Last = Now; Now = 0; } Now += b; } } Shown;
void Show(UPrimitiveComponent* C, bool b) { if (C && C->GetVisibleFlag() != b) C->SetVisibility(b); } void Empty(UProceduralMeshComponent* C) { if (C && C->GetNumSections()) C->ClearAllMeshSections(); }
}
int32 MCEntity_ShownCount() { return GFrameCounter > Shown.Frame + 1 ? 0 : Shown.Frame == GFrameCounter ? Shown.Last : Shown.Now; }

const FMCPhysWorld& MCEntity_World()
{
	static const FMCPhysWorld W = [] { FMCPhysWorld N; N.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C = MCSound_Connection(); return C ? C->GetBlockStateAt(X, Y, Z) : 0; }; N.IsChunkLoaded = [](int32 X, int32 Z) { const UMCConnection* C = MCSound_Connection(); return C && C->Chunks.Contains((int64)X << 32 | (uint32)Z); }; return N; }(); return W;
}
FMCEntityFluid MCEntity_Fluid(const FMCEntityRecord& R) // water and lava around it; a boat that floats keeps the water away from who sits in it
{
	const FVector2f Size = MCEntity_Box(R); const FVector P = R.GetRenderPos(); const float Eye = MCEntity_EyeHeight(R); FMCMotionFluid Water, Lava; FMCEntityFluid F; F.SurfaceY = FMath::FloorToDouble(P.Y); const FMCEntityRecord* Boat = R.Vehicle ? RecordOf(R.Vehicle) : nullptr; if (Boat && !Boat->TypeName.EndsWith(TEXT("boat")) && !Boat->TypeName.EndsWith(TEXT("raft"))) Boat = nullptr;
	if (Boat && !MCEntity_Fluid(*Boat).bUnderWater) { const double Rim = Boat->GetRenderPos().Y + MCEntity_Box(*Boat).Y; const FVector Half(Size.X / 2, 0, Size.X / 2); FBox3d B = FBox3d(P - Half, P + Half + FVector(0, Size.Y, 0)).ExpandBy(-0.001); if (Rim >= B.Max.Y) return F; B.Min.Y = FMath::Max(B.Min.Y, Rim); MCBody::Soak(MCEntity_World(), B, P, P.Y + Eye, false, Water, Lava); }
	else MCMotion_UpdateFluids(MCEntity_World(), P, Size.X, Size.Y, Water, Lava, Eye); if (Water.bPresent) F.SurfaceY = Water.SurfaceY; F.bInWater = Water.bPresent; F.bInLava = Lava.bPresent; F.bUnderWater = Water.bEyesInside; F.WaterHeight = Water.Height; return F;
}

AMCEntityActor::AMCEntityActor() { PrimaryActorTick.bCanEverTick = false; MeshComp = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("EntityMesh")); MeshComp->TranslucencySortPriority = -3; MeshComp->SetCastShadow(false); RootComponent = MeshComp; }
UProceduralMeshComponent* AMCEntityActor::MakePart(int32 Order) { UProceduralMeshComponent* C = NewObject<UProceduralMeshComponent>(this); C->TranslucencySortPriority = Order; C->SetupAttachment(MeshComp); C->SetCastShadow(false); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->RegisterComponent(); return C; }
void AMCEntityActor::InitEntity(int32 Id, const FString& Name) { Eid = Id; ShortType = Name; ShortType.RemoveFromStart(TEXT("minecraft:")); Visual = FMCLivingVisual::Create(Name); if (!Visual) Thing = FMCThingVisual::Create(Name); }
void AMCEntityActor::TickVisual(const FMCEntityRecord& R) { if (Visual) Visual->Tick(R); else if (Thing) Thing->Tick(R, MCEntity_World()); }
void AMCEntityActor::MoveItem(const FVector& At) { if (HasVisual()) return; SetActorLocation(Unreal(At)); if (ItemId > 0) { ItemPosO = bItemPlaced ? ItemPos : At; ItemPos = At; bItemPlaced = true; } }
FVector AMCEntityActor::Place(const FMCEntityRecord& R, float Pt) const { return Visual ? Visual->Place(Pt) : Thing && Thing->Age ? Thing->Place(Pt) : bItemPlaced ? FMath::Lerp(ItemPosO, ItemPos, (double)Pt) : R.GetRenderPos(); }

// ---- is it worth to draw it?
bool AMCEntityActor::Shows(const FMCEntityRecord& R, float Pt) const
{
	const UMCConnection* C = MCSound_Connection(); const FVector P = R.GetRenderPos(); const FMCCullFrustum& Cull = MCView_CullFrustum(Player(*this)); static uint64 Frame = MAX_uint64; if (Frame != GFrameCounter) { Frame = GFrameCounter; MCEntity_UpdateViewScale(); } FVector From; const bool bAway = Visual && Visual->ShulkerRenderPosition(From);
	if (!C->EntityStore.PlayerRideChain.Contains(Eid) && !(MCEntity_ShouldRenderAtSqrDistance(R, ShortType, FVector::DistSquared(Cull.Eye, P), Thing ? Thing->Age : 0) && MCEyes::InView(R, ShortType, Place(R, Pt), Pt, Cull, bAway ? &From : nullptr, Thing && Thing->Display))) return false;
	const FMCEnvironment& Env = FMCEnvironment::Get(); const UMCWorldManager* M = GetWorld()->GetSubsystem<UMCWorldManager>(); const int32 Y = FMath::FloorToInt32(P.Y) - Env.MinY(); if (M && Y >= 0 && Y < Env.Height() && M->ChunkVisibility(UMCWorldManager::ChunkKey(FMath::FloorToInt32(P.X) >> 4, FMath::FloorToInt32(P.Z) >> 4)) < 0.3f) return false; // its chunk is still fading in
	constexpr int32 Asleep = 2; return Eid == 0 || GMCameraType != 0 || GMCPlayer.CameraEntityId != Eid || MCMob_Int(R, MCKey::Entity::DATA_POSE) == Asleep; // one does not see the creature out of which one looks
}
bool AMCEntityActor::Covered(const FMCEntityRecord& R, float Pt) const // only for those that show nothing beside their box and nothing through walls
{
	if (GMCHud.TargetEid == Eid || MeshComp->bRenderCustomDepth || R.LeashHolder || R.Passengers.Num() || MCMob_Int(R, MCKey::Entity::DATA_SHARED_FLAGS_ID) & (OnFire | Outlined)) return false; if (Thing && Thing->Hanging) return Thing->bBox && Thing->BoxOf == R.MetaSerial && MCHidden::Is((uint64)(uint32)Eid, Thing->BoxLo, Thing->BoxHi);
	static const TSet<FString> Never = { TEXT("player"), TEXT("mannequin"), TEXT("ender_dragon"), TEXT("lightning_bolt"), TEXT("fishing_bobber"), TEXT("end_crystal"), TEXT("guardian"), TEXT("elder_guardian"), TEXT("evoker_fangs"), TEXT("wither"), TEXT("warden"), TEXT("shulker"), TEXT("giant"), TEXT("ominous_item_spawner"), TEXT("block_display"), TEXT("item_display"), TEXT("text_display") };
	if (Never.Contains(ShortType) || MCMob_Int(R, MCKey::Entity::DATA_CUSTOM_NAME_VISIBLE)) return false; for (const FMCEquipItem& E : R.Equip) if (!E.IsEmpty() && E.Pack) return false; const FMCMetaValue* I = ShortType == TEXT("item") ? R.Metadata.Find(MCKey::ItemEntity::DATA_ITEM) : nullptr; if (I && I->Item && I->Item->Pack) return false; // the models of packs may be of any size
	FVector Lo, Hi; MCEyes::Box(R, ShortType, Place(R, Pt), Lo, Hi); const FVector More(Visual ? 0.5 : 0.15); return !Lo.ContainsNaN() && !Hi.ContainsNaN() && MCHidden::Is((uint64)(uint32)Eid, Lo - More, Hi + More);
}
void AMCEntityActor::SetShown(bool b) { for (UProceduralMeshComponent* C : { MeshComp.Get(), FlameComp.Get(), MaskComp.Get(), MoreComp.Get() }) Show(C, b); if (!b) { Empty(TagComp); Empty(LeashComp); } }

// ---- every frame
void AMCEntityActor::DrawFrame(float Pt)
{
	const FMCEntityRecord* R = RecordOf(Eid); const APlayerController* P = Player(*this); if (R && P && P->PlayerCameraManager) { bool bShow; { FMCZone Z(TEXT("shows")); bShow = Shows(*R, Pt); Shown.Add(bShow); bShow = bShow && !Covered(*R, Pt); } { FMCZone Z(TEXT("setshown")); SetShown(bShow); } if (!bShow) return; } if (R) { FMCZone Z(TEXT("outline")); DrawOutline(*R); }
	if (R && MCModShapes::Whole(Eid)) return DrawModShape(*R, Pt); if (MCModShapes::More(Eid) || MoreSections) { FMCItemMeshes M; MCModShapes::Emit(Eid, false, M); if (!MoreComp) MoreComp = MakePart(); const FVector Here = Unreal(R ? Place(*R, Pt) : LastDrawn); MoreSections = MCItemModels::Upload(MoreComp, M, MoreSections, 0, MCGpuModels::On() && !MeshComp->bRenderCustomDepth ? &Here : nullptr); }
	if (Thing) { FMCZone Z(TEXT("things")); if (R) DrawThing(*R, Pt); return; } if (!Visual) { if (ItemId > 0 && bItemPlaced) DrawItem(R, Pt); return; }
	FMCItemMeshes Flames; FVector2D Lit; { FMCZone Z(TEXT("light")); Lit = MCEyes::LightAt(GetWorld(), LastDrawn); } LastDrawn = Visual->Render(MeshComp, Pt, Lit, &Flames); { FMCZone Z(TEXT("place")); SetActorLocation(Unreal(LastDrawn)); } { FMCZone Z(TEXT("flames")); DrawFlames(Flames); } if (R) { FMCZone Z(TEXT("tag")); DrawNameTag(*R, LastDrawn, R->GetRenderYaw()); DrawLeash(*R, LastDrawn, R->GetRenderYaw(), Pt); }
}

void AMCEntityActor::DrawModShape(const FMCEntityRecord& R, float Pt) // a mod draws it by itself: only fire, shadow, name and leash are ours
{
	if (!bModShape) { bModShape = true; Empty(MeshComp); ItemSections = 0; } FMCVisualCtx X; float Yaw = 0; X.R = &R; X.Type = ShortType; X.At = LastDrawn = Place(R, Pt); X.Age = R.Anim.AgeTicks + Pt; const FVector Here = Unreal(X.At); SetActorLocation(Here); FMCItemMeshes M, Flames; const float Wide = MCModShapes::Emit(Eid, true, M);
	if (MCFlame_Display(X) && MCEyes::See(GetWorld(), X, &Yaw)) { const FVector2f Box = MCEntity_Box(R); MCFlame_Emit(X, Box.X, Box.Y, Yaw, Flames); } Shadow(X.At, Wide, 1, M); ItemSections = MCItemModels::Upload(MeshComp, M, ItemSections, 0, MCGpuModels::On() && !MeshComp->bRenderCustomDepth ? &Here : nullptr); DrawFlames(Flames); DrawNameTag(R, X.At, R.GetRenderYaw()); DrawLeash(R, X.At, R.GetRenderYaw(), Pt);
}
void AMCEntityActor::DrawThing(const FMCEntityRecord& R, float Pt)
{
	FMCThingVisual& T = *Thing; FMCVisualCtx X; float Yaw = 0; X.R = &R; X.Type = T.Type; if (!T.Age || !MCEyes::See(GetWorld(), X, &Yaw)) return; X.At = T.Hanging ? T.Hanging->Position(R) : T.Place(Pt); X.YRot = T.Yaw.At(Pt); X.XRot = T.Pitch.At(Pt); X.Age = T.Age + Pt; X.Partial = Pt; X.World = &MCEntity_World();
	if (FMCEntityStep Cart; T.Vehicle && MCSound_Connection()->EntityStore.CartAt(R, Pt, Cart)) { X.At = Cart.Pos; X.YRot = Cart.Yaw; X.XRot = Cart.Pitch; } const FVector Here = Unreal(X.At); SetActorLocation(Here); X.Light = MCEyes::LightAt(GetWorld(), X.At + FVector(0, T.EyeHeight - 1, 0)); if (MCFlame_IsBurning(X)) X.Light.X = 240;
	const bool bGpu = MCGpuModels::On() && !MeshComp->bRenderCustomDepth; const uint32 Look = HashCombineFast((uint32)MCLook_Version() * 8 + (MCGpuModels::On() ? 4 : 0) + (MeshComp->bRenderCustomDepth ? 2 : 0) + (MeshComp->GetVisibleFlag() ? 1 : 0), (uint32)MCPacks_Version()); if (T.Replay(X, Look, Here)) { FMCZone Z(TEXT("nameTag")); return DrawNameTag(R, X.At, X.YRot); }
	FMCItemMeshes M, Flames; { FMCZone Z(TEXT("build")); T.Emit(X, M); Shadow(X.At, T.ShadowRadius, T.Type == TEXT("experience_orb") ? 0.75f : 1, M); if (MCFlame_Display(X)) { const FVector2f Box = MCEntity_Box(R); MCFlame_Emit(X, Box.X, Box.Y, Yaw, Flames); } T.Keep(X, M, Flames.Num() > 0); }
	FMCZone Z(TEXT("upload")); T.Sections = MCItemModels::Upload(MeshComp, M, T.Sections, 0, bGpu ? &Here : nullptr); MCGpuModels::Keep(nullptr); DrawFlames(Flames);
	if (T.Vehicle && T.Vehicle->WaterPatch) // seen only by the water, which leaves this place out
	{
		if (!MaskComp) { MaskComp = MakePart(); MaskComp->bRenderInMainPass = MaskComp->bRenderInDepthPass = false; MaskComp->SetRenderCustomDepth(true); MaskComp->SetCustomDepthStencilValue(1); MaskComp->MarkRenderStateDirty(); }
		FMCModelMesh K; T.Vehicle->EmitWaterMask(X, K); if (!K.P.Num()) Empty(MaskComp); else { MaskComp->CreateMeshSection(0, K.P, K.T, K.N, K.UV, K.C, TArray<FProcMeshTangent>(), false); MaskComp->SetMaterial(0, MCWorldTextureMaterial(TEXT("mob/") + T.Vehicle->Texture, false)); }
	}
	DrawNameTag(R, X.At, X.YRot); DrawLeash(R, X.At, X.YRot, Pt);
}

void MCItemEntity_Emit(int32 Id, int32 Count, float Age, float Offs, const FVector2D& Light, FMCPose P, FMCItemMeshes& Out, const FMCItemTints* Tint, int32 Damage)
{
	const FBox B = MCItemModels::Bounds(Id, EMCItemContext::Ground); P.Translate(0, FMath::Sin(Age / 10 + Offs) * 0.1 + 0.1625 - B.Min.Y, 0); P.Rot(YP, Age / 20 + Offs); MCItem_Pile(Id, Damage, Count, B, P, Light, Out, Tint);
}
void AMCEntityActor::DrawItem(const FMCEntityRecord* R, float Pt)
{
	FMCVisualCtx X; float Yaw = 0; X.R = R; X.Type = ShortType; X.At = FMath::Lerp(ItemPosO, ItemPos, (double)Pt); X.Age = (R ? R->Anim.AgeTicks : 0) + Pt; X.Light = MCEyes::LightAt(GetWorld(), X.At - FVector(0, 0.8, 0)); const FVector Here = Unreal(X.At); SetActorLocation(Here); FMCItemTints Tint; int32 Damage = 0; FMCItemMeshes M, Flames;
	if (R) { if (const FMCMetaValue* V = R->Metadata.Find(MCKey::ItemEntity::DATA_ITEM)) if (V->Item) { Tint = MCPackItem_Tints(*V->Item); Damage = V->Item->Damage; } if (MCFlame_IsBurning(X)) X.Light.X = 240; if (MCFlame_Display(X) && MCEyes::See(GetWorld(), X, &Yaw)) { const FVector2f Box = MCEntity_Box(*R); MCFlame_Emit(X, Box.X, Box.Y, Yaw, Flames); } }
	MCItemEntity_Emit(ItemId, ItemCount, X.Age, R ? R->Anim.BobOffset : 0, X.Light, FMCPose(), M, R ? &Tint : nullptr, Damage); Shadow(X.At, 0.15f, 0.75f, M); ItemSections = MCItemModels::Upload(MeshComp, M, ItemSections, 0, MCGpuModels::On() && !MeshComp->bRenderCustomDepth ? &Here : nullptr); DrawFlames(Flames); if (R) DrawNameTag(*R, X.At, R->GetRenderYaw());
}

void AMCEntityActor::DrawFlames(const FMCItemMeshes& M)
{
	if (MCGpuModels::On() && !MeshComp->bRenderCustomDepth) // like everything else to the card, but not for the rays: fire casts no shadow. As a mesh of the engine's, made anew in every picture, forty burning zombies took longer than two hundred creatures
	{
		if (FlameComp) Empty(FlameComp); for (const auto& F : M) if (UMaterialInterface* Mat = MCWorldTextureMaterial(F.Key, false)) MCGpuModels::Mesh(F.Value, Mat, GetActorLocation(), 0, false); return;
	}
	if (!FlameComp && M.Num()) FlameComp = MakePart(); if (FlameComp) MCItemModels::Upload(FlameComp, M, 2);
} // a mesh of their own: an outline goes around the creature and not around its fire
void AMCEntityActor::Shadow(const FVector& At, float Radius, float Strength, FMCItemMeshes& Out) const { FMCVisualCtx Eye; if (Radius <= 0 || !MCEyes::See(GetWorld(), Eye)) return; FMCModelMesh M; MCEntityShadow_Draw(GetWorld(), At, Eye.CameraPos, Radius, Strength, M); if (M.P.Num()) Out.Add(TEXT("misc/shadow|a"), MoveTemp(M)); }
void AMCEntityActor::DrawLeash(const FMCEntityRecord& R, const FVector& At, float YRot, float Pt)
{
	FMCModelMesh M; if (!MCRope_Leash(GetWorld(), R, At, YRot, Pt, M)) return Empty(LeashComp); if (!LeashComp) LeashComp = MakePart(); LeashComp->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); LeashComp->SetMaterial(0, MCWorldTextureMaterial(TEXT("misc/white"), false));
}
void AMCEntityActor::DrawOutline(const FMCEntityRecord& R) // in the colour of its team, or its own for displays; whoever watches can press a key to find all players
{
	const APlayerController* P = Player(*this); const bool bPlayer = ShortType == TEXT("player"); const FKey Key = bPlayer && GMCPlayer.bSpectator ? MCBoundKey(TEXT("key.spectatorOutlines")) : EKeys::Invalid; const bool bOn = MCMob_Int(R, MCKey::Entity::DATA_SHARED_FLAGS_ID) & Outlined || (P && Key != EKeys::Invalid && P->IsInputKeyDown(Key)); int32 Color = 0xFFFFFF;
	if (bOn) { const FMCTabList::FEntry* Tab = bPlayer ? GMCHud.Tab.Known(R.Uuid) : nullptr; const FMCPlayerTeam* Team = GMCHud.Score.TeamOf(Tab ? Tab->Name : R.Uuid.ToString(EGuidFormats::DigitsWithHyphensLower)); if (Team && Team->ColorId >= 0 && Team->ColorId < 16) Color = MC_TeamColorRgb[Team->ColorId]; if (const int32 Own = Thing && Thing->Display ? MCMob_Int(R, MCKey::Display::DATA_GLOW_COLOR_OVERRIDE_ID, -1) : -1; Own != -1) Color = Own; }
	MCOutline_Set(MeshComp, bOn, Color);
}
