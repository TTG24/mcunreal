#include "Player/MCEntityPlace.h"
#include "Entity/MCBabyDims.h"   // MCEntity_WorldBox, MCEntity_Box
#include "Entity/MCFlatEntities.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCBlockRules.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "Player/MCBlockInteractor.h"
#include "World/MCBlockRegistry.h"

extern bool GMCMinecartImprovements; // Entity/MCEntityStore.cpp

namespace
{
	const FIntVector GEntPlaceStep[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	bool EntPlaceMeets(const FBox3d& A, const FBox3d& B) { return A.Min.X < B.Max.X && A.Max.X > B.Min.X && A.Min.Y < B.Max.Y && A.Max.Y > B.Min.Y && A.Min.Z < B.Max.Z && A.Max.Z > B.Min.Z; } // AABB.intersects
	FBox3d EntPlaceBoxOf(const FMCEntityRecord& E)
	{
		FVector Lo, Hi; if (MCEntity_WorldBox(E, Lo, Hi)) return FBox3d(Lo, Hi); const FVector2f S = MCEntity_Box(E); const FVector P = E.GetRenderPos(); return FBox3d(FVector(P.X - S.X * 0.5, P.Y, P.Z - S.X * 0.5), FVector(P.X + S.X * 0.5, P.Y + S.Y, P.Z + S.X * 0.5));
	}
	bool EntPlaceAnyEntity(const UMCConnection& C, const FBox3d& Box, TFunctionRef<bool(const FMCEntityRecord&, const FString&)> Counts) // Level.getEntities in a box, without the own player
	{
		const FVector Mid = Box.GetCenter();
		for (const TPair<int32, FMCEntityRecord>& KV : C.EntityStore.Entities)
		{
			if (FVector::DistSquared(KV.Value.GetRenderPos(), Mid) > 4096.0) continue; const FString T = KV.Value.TypeName.Replace(TEXT("minecraft:"), TEXT("")); if (Counts(KV.Value, T) && EntPlaceMeets(EntPlaceBoxOf(KV.Value), Box)) return true;
		}
		return false;
	}
	bool EntPlaceBlocks(const UMCConnection& C, const FBox3d& Box) // !Level.noBlockCollision
	{
		const FBox3d In(Box.Min + 1.0e-7, Box.Max - 1.0e-7); // a face that only touches is no collision (BlockCollisions with Shapes.joinIsNotEmpty)
		for (int32 y = FMath::FloorToInt32(In.Min.Y) - 1; y <= FMath::FloorToInt32(In.Max.Y); ++y) for (int32 z = FMath::FloorToInt32(In.Min.Z); z <= FMath::FloorToInt32(In.Max.Z); ++z) for (int32 x = FMath::FloorToInt32(In.Min.X); x <= FMath::FloorToInt32(In.Max.X); ++x)
			if (const uint32 S = C.GetBlockStateAt(x, y, z); S && MCAct_CollidesWithState(S, FIntVector(x, y, z), In)) return true;
		return false;
	}
	bool EntPlaceInBorder(const FBox3d& B) { return MCAct_WithinBorder(FMath::FloorToInt32(B.Min.X), 0, FMath::FloorToInt32(B.Min.Z)) && MCAct_WithinBorder(FMath::FloorToInt32(B.Max.X), 0, FMath::FloorToInt32(B.Max.Z)); }

	bool EntPlaceHangs(const UMCConnection& C, const FString& Type, const FIntVector& Pos, int32 Dir, int32 Variant) // HangingEntity.canBePlaced (:100-131), ItemFrame.survives (:117-128)
	{
		FMCEntityRecord R; R.TypeName = Type; R.Pos = FVector(Pos.X, Pos.Y, Pos.Z); R.ObjectData = Dir; if (Variant >= 0) { FMCMetaValue V; V.IntVal = Variant; R.Metadata.Add(MCKey::Painting::DATA_PAINTING_VARIANT_ID, V); }
		FVector Lo, Hi; if (!MCEntity_WorldBox(R, Lo, Hi)) return false; const FBox3d Box(Lo, Hi); if (!EntPlaceInBorder(Box) || EntPlaceBlocks(C, Box)) return false;
		const auto Diode = [](uint32 S) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B && (B->Name == TEXT("repeater") || B->Name == TEXT("comparator")); }; const FIntVector D = GEntPlaceStep[Dir];
		if (Type != TEXT("painting"))
		{
			const uint32 S = C.GetBlockStateAt(Pos.X - D.X, Pos.Y - D.Y, Pos.Z - D.Z); if (!MCBlockRules::Solid(S) && !(Dir >= 2 && Diode(S))) return false;
		}
		else // every block behind it (calculateSupportBox: half a block back)
		{
			const FVector Back = FVector(D.X, D.Y, D.Z) * -0.5, A = Lo + Back + 1.0e-7, B = Hi + Back - 1.0e-7;
			for (int32 y = FMath::FloorToInt32(A.Y); y <= FMath::FloorToInt32(B.Y); ++y) for (int32 z = FMath::FloorToInt32(A.Z); z <= FMath::FloorToInt32(B.Z); ++z) for (int32 x = FMath::FloorToInt32(A.X); x <= FMath::FloorToInt32(B.X); ++x)
				if (const uint32 S = C.GetBlockStateAt(x, y, z); !MCBlockRules::Solid(S) && !Diode(S)) return false;
		}
		return !EntPlaceAnyEntity(C, Box, [&](const FMCEntityRecord& E, const FString& T) // canCoexist: frames may cross frames, a painting no painting, nothing what hangs the same way
		{
			if (T != TEXT("painting") && T != TEXT("item_frame") && T != TEXT("glow_item_frame")) return false; const FMCMetaValue* F = E.Metadata.Find(MCKey::HangingEntity::DATA_DIRECTION); return (Type == TEXT("painting") && T == Type) || (F ? F->IntVal : E.ObjectData) == Dir;
		});
	}
}

EMCEntityPlace MCEntityPlace_UseOn(const UMCConnection& C, const FString& Item, const FMCBlockHit& H)
{
	using E = EMCEntityPlace; const FIntVector Pos(H.PosX, H.PosY, H.PosZ); const int32 Face = FMath::Clamp((int32)H.Face, 0, 5);
	if (Item == TEXT("debug_stick")) return E::Success;                                          // DebugStickItem.useOn: only the server looks whether it may
	if (Item == TEXT("firework_rocket")) return GMCPlayer.bFallFlying ? E::Pass : E::Success;    // FireworkRocketItem.useOn: the stack shrinks on the server only
	if (Item == TEXT("item_frame") || Item == TEXT("glow_item_frame") || Item == TEXT("painting")) // HangingEntityItem.useOn (:35-77)
	{
		const FIntVector At = Pos + GEntPlaceStep[Face]; if (Item == TEXT("painting") ? Face < 2 : !MCBlockRules::World(C, nullptr).Inside(At.Y)) return E::Stop; // mayPlace; ItemFrameItem: anywhere inside the world, also on floors and ceilings
		if (Item != TEXT("painting")) return EntPlaceHangs(C, Item, At, Face, -1) ? E::SuccessShrink : E::Stop;
		const TArray<int32>* All = GMCTags.Find(TEXT("minecraft:painting_variant"), TEXT("minecraft:placeable")); if (All) for (const int32 V : *All) if (EntPlaceHangs(C, Item, At, Face, V)) return E::SuccessShrink; return E::Stop; // Painting.create: one that fits is enough
	}
	if (Item == TEXT("armor_stand")) // ArmorStandItem.useOn
	{
		if (Face == 0) return E::Stop; const FIntVector At = MCPlace_Replaces(C.GetBlockStateAt(Pos.X, Pos.Y, Pos.Z)) ? Pos : Pos + GEntPlaceStep[Face]; const FBox3d Box(FVector(At.X + 0.25, At.Y, At.Z + 0.25), FVector(At.X + 0.75, At.Y + 1.975, At.Z + 0.75)); // EntityTypes: sized(0.5, 1.975)
		const bool bFree = EntPlaceInBorder(Box) && !EntPlaceBlocks(C, Box) && (GMCPlayer.bSpectator || !EntPlaceMeets(GMCPlayer.Bounds(), Box)) && !EntPlaceAnyEntity(C, Box, [](const FMCEntityRecord&, const FString&) { return true; }); return bFree ? E::SuccessShrink : E::Stop;
	}
	if (Item.EndsWith(TEXT("minecart"))) // MinecartItem.useOn
	{
		const uint32 S = C.GetBlockStateAt(Pos.X, Pos.Y, Pos.Z); const FMCBlockState* B = GMCBlockRegistry.GetState(S); if (!B || !MCBlockRules::HasTag(S, TEXT("rails"))) return E::Stop;
		if (GMCMinecartImprovements)
		{
			const FString* Shape = B->Props.Find(TEXT("shape")); const double Y = Pos.Y + 0.0625 + (Shape && Shape->StartsWith(TEXT("ascending")) ? 0.5 : 0.0); const FBox3d Box(FVector(Pos.X + 0.01, Y, Pos.Z + 0.01), FVector(Pos.X + 0.99, Y + 0.7, Pos.Z + 0.99)); // sized(0.98, 0.7)
			if (EntPlaceAnyEntity(C, Box, [](const FMCEntityRecord&, const FString& T) { return T.EndsWith(TEXT("minecart")); })) return E::Stop;
		}
		return E::SuccessShrink;
	}
	return E::Pass;
}
