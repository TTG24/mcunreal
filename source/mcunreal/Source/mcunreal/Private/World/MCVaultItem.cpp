#include "World/MCVaultItem.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCVisualCtx.h"
#include "Net/MCBuffer.h"
#include "World/MCNbtItem.h"
#include "World/MCPackItems.h"

void MCItem_Pile(int32 ItemId, int32 Damage, int32 Count, const FBox& Box, FMCPose P, const FVector2D& Light, FMCItemMeshes& Out, const FMCItemTints* Tint)
{
	const int32 N = Count <= 1 ? 1 : FMath::Min(2 + (Count - 1) / 16, 5); FRandomStream Dice(ItemId * 31 + Damage); auto Off = [&Dice](float Far) { return Dice.FRandRange(-Far, Far); }; const float Deep = (float)(Box.Max.Z - Box.Min.Z), Gap = Deep * 1.5f; const bool bFlat = Deep <= 0.0625f; if (bFlat) P.Translate(0, 0, -Gap * (N - 1) / 2); // thin ones lie one behind the other
	for (int32 I = 0; I < N; ++I) { FMCPose Q = P; if (I) { if (bFlat) Q.Translate(Off(0.075f), Off(0.075f), I * Gap); else Q.Translate(Off(0.15f), Off(0.15f), Off(0.15f)); } MCItemModels::Emit(ItemId, EMCItemContext::Ground, Q, Light, Out, FVector::ZeroVector, 255, Tint); }
}
static FBox LyingBox(int32 ItemId, const FMCItemTints& T) { return MCItemModels::Bounds(MCItemModels::ViewOf(ItemId, T.Trim, T.Dye, T.Comps), EMCItemContext::Ground); }

void MCVault_Tick(FMCVaultClient& C) { C.TurnWas = C.Turn >= 360 ? C.Turn - 360 : C.Turn; C.Turn = C.TurnWas + 10; }
void MCVault_Emit(const FMCVaultClient& C, const FNbtTag& Data, float Partial, const FVector2D& Light, FMCItemMeshes& Out)
{
	const FNbtTag *Shared = Data.Find(TEXT("shared_data")), *Item = Shared ? Shared->Find(TEXT("display_item")) : nullptr; FMCEquipItem Stack; if (!Item || !MCNbtItem_Read(*Item, Stack)) return; const FMCItemTints Tint = MCPackItem_Tints(Stack); FMCPose P; P.Translate(0.5, 0.4, 0.5); P.Deg(YP, FMath::Lerp(C.TurnWas, C.Turn, Partial)); MCItem_Pile(Stack.ItemId, Stack.Damage, Stack.Count, LyingBox(Stack.ItemId, Tint), P, Light, Out, &Tint);
}
void MCOminousSpawner_Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out) // grows and whirls
{
	const FMCMetaValue* Has = Ctx.R ? Ctx.R->Metadata.Find(MCKey::OminousItemSpawner::DATA_ITEM) : nullptr; const FMCEquipItem* V = Has ? Has->Stack() : nullptr; if (!V) return; const FMCItemTints Tint = MCPackItem_Tints(*V); const float S = FMath::Min(Ctx.Age / 50, 1.0f); FMCPose P; P.Scale(S, S, S); P.Deg(YP, FMath::Fmod(Ctx.Age * 40, 360.0f)); MCItem_Pile(V->ItemId, (int32)V->Damage, V->Count, LyingBox(V->ItemId, Tint), P, FVector2D(240, 240), Out, &Tint);
}
