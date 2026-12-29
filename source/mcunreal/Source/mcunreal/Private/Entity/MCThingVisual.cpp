#include "Entity/MCThingVisual.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityShadow.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCRopes.h"
#include "World/MCVaultItem.h"

TSharedPtr<FMCThingVisual> FMCThingVisual::Create(const FString& Full)
{
	TSharedPtr<FMCThingVisual> V = MakeShared<FMCThingVisual>(); FString& T = V->Type; T = Full.Replace(TEXT("minecraft:"), TEXT("")); auto Try = [&T](auto& Slot) { using X = typename TRemoveReference<decltype(*Slot)>::Type; if (!X::Handles(T)) return false; Slot = MakeUnique<X>(); return true; };
	V->bFishing = T == TEXT("fishing_bobber"); V->bOminous = T == TEXT("ominous_item_spawner"); if (!V->bFishing && !V->bOminous && !Try(V->Display) && !Try(V->Vehicle) && !Try(V->Object) && !Try(V->Hanging) && !Try(V->Cushion)) return nullptr;
	V->EyeHeight = V->Hanging ? 0 : T == TEXT("falling_block") ? 0.98f : MCEntity_TypeEyeHeight(T); V->ShadowRadius = MCEntityShadow_Radius(T, false, 1); return V;
}

void FMCThingVisual::Tick(const FMCEntityRecord& R, const FMCPhysWorld& World)
{
	auto Turn = [this](FMCSlide& S, float To) { S.To(To); if (!Age) S.Was = To; S.Was += 360 * FMath::FloorToFloat((S.Now - S.Was + 180) / 360); }; PosO = Pos; Pos = R.GetRenderPos(); if (!Age) PosO = Pos; Turn(Yaw, R.GetRenderYaw()); Turn(Pitch, R.GetRenderPitch()); ++Age; // turns go the short way round
	if (Vehicle) Vehicle->Tick(R, &World); if (Display) Display->Tick(R); if (Object) { for (const uint8 E : R.Events) Object->Event(E); Object->Tick(R); }
}

void FMCThingVisual::Emit(const FMCVisualCtx& C, FMCItemMeshes& Out)
{
	if (Vehicle) Vehicle->Emit(C, Out); else if (Display) Display->Emit(C, Out); else if (Object) Object->Emit(C, Out); else if (Hanging) Hanging->Emit(C, Out); else if (Cushion) Cushion->Emit(C, Out); else if (bOminous) MCOminousSpawner_Emit(C, Out); else if (bFishing) MCRope_Fishing(C, C.Partial, Out);
}

bool FMCThingVisual::Replay(const FMCVisualCtx& C, uint32 Look, const FVector& At)
{
	if (!Hanging) return false; uint32 K = C.R->MetaSerial; for (const uint32 H : { GetTypeHash(C.At), GetTypeHash(C.Light), Look }) K = HashCombineFast(K, H); const double Now = FPlatformTime::Seconds(); bool bGood = K == KeptKey; if (bGood) for (const FString& G : Glints) bGood &= MCItemModels::AskGlint(G); // asks for all of them, so that they go on shining
	if (bGood && Now < KeptUntil && MCGpuModels::Play(Kept, At)) return true; KeptKey = K; KeptUntil = Now + 0.45 + (C.R->Eid & 15) * 0.01; return false; // not all of a wall in one frame
}
void FMCThingVisual::Keep(const FMCVisualCtx& C, const FMCItemMeshes& M, bool bBurns)
{
	if (!Hanging) return; static const TSet<int32> Turning = { MCItemModels::IdOf(TEXT("clock")), MCItemModels::IdOf(TEXT("compass")), MCItemModels::IdOf(TEXT("recovery_compass")) }; const FMCMetaValue* I = C.R->Metadata.Find(MCKey::ItemFrame::DATA_ITEM); bool bStill = !bBurns && !(I && I->ItemCount > 0 && Turning.Contains(I->ItemId)); Glints.Reset(); FBox B(ForceInit);
	for (const auto& Part : M) { const FString& Name = Part.Key; if (Name.StartsWith(TEXT("glint/"))) { bStill &= MCItemModels::AskGlint(Name); Glints.Add(Name); } else bStill &= !Name.EndsWith(TEXT("|g")); for (const FVector& P : Part.Value.P) B += P; }
	bBox = B.IsValid != 0; BoxOf = C.R->MetaSerial; auto Blocks = [&C](const FVector& V) { return C.At + FVector(V.X, V.Z, V.Y) / 100; }; BoxLo = Blocks(B.Min); BoxHi = Blocks(B.Max); MCGpuModels::Keep(&Kept); Kept.bGood = bStill;
}
