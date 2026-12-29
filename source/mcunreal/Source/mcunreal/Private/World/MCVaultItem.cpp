// Q93: vault display item + ominous item spawner. See MCVaultItem.h for the source map. Cluster drawing is
// ItemEntityRenderer.submitMultipleFromCount (:66-108), the body renderMultipleFromCount (:110-152) duplicates.
#include "World/MCVaultItem.h"

#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCModelRuntime.h"
#include "Entity/MCVisualCtx.h"
#include "Net/MCBuffer.h"
#include "Render/MCWeather.h"
#include "World/MCItemModels.h"
#include "World/MCNbtItem.h"
#include "World/MCPackItems.h"

namespace
{
	// ItemClusterRenderState.getRenderedAmount (:25-35).
	int32 MCVault_RenderedAmount(int32 StackCount)
	{
		if (StackCount <= 1) return 1;
		if (StackCount <= 16) return 2;
		if (StackCount <= 32) return 3;
		return StackCount <= 48 ? 4 : 5;
	}

	// The cluster loop of ItemEntityRenderer.submitMultipleFromCount (:66-108) / renderMultipleFromCount (:110-152).
	// Pose = the caller's stack after its own transforms; Box = getModelBoundingBox in Minecraft axes; Light per submit.
	void MCVault_Cluster(const FMCPose& Base, int32 ItemId, int32 Amount, int32 Seed, const FBox& Box, const FVector2D& Light, FMCItemMeshes& Out, const FMCItemTints& Tint)
	{
		if (Amount == 0) return; // :75 amount != 0
		FMCWeaRandom R; R.SetSeed(Seed); // :76, RandomSource.java:14-25
		const float Depth = (float)(Box.Max.Z - Box.Min.Z); // :78 (float)modelBoundingBox.getZsize(), maxZ - minZ
		if (Depth > 0.0625F) // :79 FLAT_ITEM_DEPTH_THRESHOLD (:20)
		{
			const FMCPose P = Base;
			MCItemModels::Emit(ItemId, EMCItemContext::Ground, P, Light, Out, FVector::ZeroVector, 255, &Tint); // :80 item.submit, OverlayTexture.NO_OVERLAY
			for (int32 i = 1; i < Amount; ++i) // :82 one jittered copy per remaining count
			{
				FMCPose Q = P; // :83 pushPose
				Q.Translate((R.NextFloat() * 2.0F - 1.0F) * 0.15F, (R.NextFloat() * 2.0F - 1.0F) * 0.15F, (R.NextFloat() * 2.0F - 1.0F) * 0.15F); // :84-87 ITEM_BUNDLE_OFFSET_SCALE 0.15F (:19)
				MCItemModels::Emit(ItemId, EMCItemContext::Ground, Q, Light, Out, FVector::ZeroVector, 255, &Tint); // :88; popPose :89
			}
		}
		else // :91 flat items stack along Z instead
		{
			const float OffsetZ = Depth * 1.5F; // :92
			FMCPose P = Base;
			P.Translate(0.0, 0.0, -(OffsetZ * (Amount - 1) / 2.0F)); // :93 center the stack, float division by 2.0F
			MCItemModels::Emit(ItemId, EMCItemContext::Ground, P, Light, Out, FVector::ZeroVector, 255, &Tint); // :94
			P.Translate(0.0, 0.0, OffsetZ); // :95
			for (int32 i = 1; i < Amount; ++i) // :97
			{
				FMCPose Q = P; // :98 pushPose
				Q.Translate((R.NextFloat() * 2.0F - 1.0F) * 0.15F * 0.5F, (R.NextFloat() * 2.0F - 1.0F) * 0.15F * 0.5F, 0.0); // :99-101 half-scale jitter, x and y only
				MCItemModels::Emit(ItemId, EMCItemContext::Ground, Q, Light, Out, FVector::ZeroVector, 255, &Tint); // :102
				P.Translate(0.0, 0.0, OffsetZ); // :104 after popPose (:103): the outer stack steps up for the next copy
			}
		}
	}
}

void MCVault_Tick(FMCVaultClient& C, const FNbtTag& Data)
{
	(void)Data; // Client.tick (:109-119) reads sharedData only for the particle/sound halves, which live in MCAmbientParticles.cpp:419-434
	C.PreviousSpin = C.CurrentSpin; // VaultClientData.java:19 previousSpin = currentSpin
	C.CurrentSpin = mcm::Mth::wrapDegrees(C.CurrentSpin + 10.0F); // :20 currentSpin + ROTATION_SPEED 10.0F (:6), wrapped
}

void MCVault_Emit(const FMCVaultClient& C, const FNbtTag& Data, float Partial, const FVector2D& Light, FMCItemMeshes& Out)
{
	// VaultSharedData.CODEC (:16-23): shared_data compound with an optional display_item; Client.shouldDisplayActiveEffects
	// (VaultBlockEntity.java:197-199) is hasDisplayItem (:42-44), and VaultRenderer.java:43 also requires a non-empty stack.
	const FNbtTag* Sh = Data.Find(TEXT("shared_data"));
	const FNbtTag* Item = Sh ? Sh->Find(TEXT("display_item")) : nullptr;
	FMCEquipItem Stack; if (!Item || !MCNbtItem_Read(*Item, Stack)) return; // no item, or one without a model: nothing to submit
	const int32 ItemId = Stack.ItemId, Count = Stack.Count, Damage = Stack.Damage; const FMCItemTints Tint = MCPackItem_Tints(Stack);
	// VaultRenderer.java:46-49: count = getRenderedAmount, seed = Item.getId + getDamageValue
	// (ItemClusterRenderState.java:21-23), spin = Mth.rotLerp(partialTicks, previousSpin, currentSpin) (:49).
	const int32 Amount = MCVault_RenderedAmount(Count);
	const int32 Seed = ItemId + Damage;
	// VaultRenderer.java:56-57: translate(0.5, 0.4, 0.5), rotateDegrees(Axis.YP, spin).
	FMCPose P;
	P.Translate(0.5, 0.4, 0.5);
	P.Deg(YP, mcm::Mth::rotLerp(Partial, C.PreviousSpin, C.CurrentSpin));
	MCVault_Cluster(P, ItemId, Amount, Seed, MCItemModels::Bounds(MCItemModels::ViewOf(ItemId, Tint.Trim, Tint.Dye, Tint.Comps), EMCItemContext::Ground), Light, Out, Tint); // :58 renderMultipleFromCount, GROUND context (:45)
}

void MCOminousSpawner_Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	if (!Ctx.R) return;
	// OminousItemSpawner.DATA_ITEM (OminousItemSpawner.java:33, defineId ITEM_STACK, default EMPTY :127); LongVal = getDamageValue (ItemClusterRenderState.java:22).
	const FMCMetaValue* V = Ctx.R->Metadata.Find(MCKey::OminousItemSpawner::DATA_ITEM);
	if (!V || V->ItemId <= 0) return; // submit :38 state.item.isEmpty()
	const FMCItemTints Tint = MCPackItem_Tints(*V); const int32 Amount = MCVault_RenderedAmount(V->ItemCount); // :32 extractItemGroupRenderState -> ItemClusterRenderState.java:17
	// EntityRenderer.java:168 ageInTicks = tickCount + partialTicks = Ctx.Age.
	const float Age = Ctx.Age;
	FMCPose P;
	if (Age <= 50.0F) { const float Scale = FMath::Min(Age, 50.0F) / 50.0F; P.Scale(Scale, Scale, Scale); } // :40-43 TICKS_SCALING 50 (:16), grow-in
	P.Deg(YP, mcm::Mth::wrapDegrees(Age * 40.0F)); // :45-46 currentSpin = wrapDegrees(ageInTicks * 40.0F), ROTATION_SPEED 40.0F (:15), rotateDegrees(Axis.YP, ...)
	// :47 submitMultipleFromCount with lightCoords 15728880 = (15 << 20) | (15 << 4): full bright, i.e. block and sky level 15 x 16.
	MCVault_Cluster(P, V->ItemId, Amount, V->ItemId + (int32)V->LongVal, MCItemModels::Bounds(MCItemModels::ViewOf(V->ItemId, Tint.Trim, Tint.Dye, Tint.Comps), EMCItemContext::Ground), FVector2D(240, 240), Out, Tint);
}