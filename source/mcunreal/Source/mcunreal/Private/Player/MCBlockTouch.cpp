#include "Player/MCBlockTouch.h"
#include "Gui/MCMenuRules.h" // MCMenu_PropertySet
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Player/MCPlaceState.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCConnection.cpp

static int32 MCBlockT_Slot(const FMCBlockHit& H, const FString& Facing, int32 Rows, int32 Columns) // SelectableSlotContainer.getHitSlot; -1: not its front
{
	static const TCHAR* const D[6] = { TEXT("down"), TEXT("up"), TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }; const int32 F = FMath::Clamp((int32)H.Face, 0, 5); if (F < 2 || Facing != D[F]) return -1;
	const float X = F == 2 ? 1.0f - H.CursorX : F == 3 ? H.CursorX : F == 4 ? H.CursorZ : 1.0f - H.CursorZ; const auto Part = [](float V, int32 N) { return FMath::Clamp(FMath::FloorToInt32(V * 16.0f / (16.0f / N)), 0, N - 1); };
	return Part(X, Columns) + Part(1.0f - H.CursorY, Rows) * Columns;
}

EMCBlockTouch MCBlockTouch(const UMCConnection& C, const FString& B, const TMap<FString, FString>& P, const FMCHudState::FSlot& S, int32 Hand, const FMCBlockHit& H, bool bMayBuild, bool bItemPlaces)
{
	using E = EMCBlockTouch; const bool bEmpty = S.ItemId <= 0 || S.Count <= 0, bMain = Hand == 0; const FString N = bEmpty ? FString() : MCItemModels::NameOf(S.ItemId);
	const auto Is = [&](const TCHAR* Tag) { return !bEmpty && GMCTags.Has(TEXT("minecraft:item"), FString(TEXT("minecraft:")) + Tag, S.ItemId); }; const auto Num = [&P](const TCHAR* K) { return FCString::Atoi(*P.FindRef(K)); }; const auto On = [&P](const TCHAR* K) { return P.FindRef(K) == TEXT("true"); };
	const auto Bare = [bMain](E R) { return bMain ? R : E::Pass; }; // useWithoutItem: only asked for the main hand

	if (B == TEXT("cauldron") || B.EndsWith(TEXT("_cauldron"))) // CauldronInteractions.java
	{
		const bool bWater = B == TEXT("water_cauldron"), bSnow = B == TEXT("powder_snow_cauldron"), bFull = Num(TEXT("level")) == 3;
		if (N == TEXT("water_bucket")) return E::Success; if (N == TEXT("lava_bucket") || N == TEXT("powder_snow_bucket")) return FMCPhysicsData::Get().State(C.GetBlockStateAt(H.PosX, H.PosY + 1, H.PosZ)).Fluid == 1 ? E::Consume : E::Success; // isUnderWater
		if (N == TEXT("bucket")) return B == TEXT("lava_cauldron") || ((bWater || bSnow) && bFull) ? E::Success : E::Pass;
		if (N == TEXT("potion")) { const FString Kind = MCEntity_RegistryName(TEXT("minecraft:potion"), S.Ext.PotionId); return (B == TEXT("cauldron") || (bWater && !bFull)) && S.Ext.PotionId >= 0 && (Kind.IsEmpty() ? S.Ext.PotionId == 0 : Kind == TEXT("minecraft:water")) ? E::Success : E::Pass; }
		if (!bWater) return E::Pass; if (N == TEXT("glass_bottle")) return E::Success; if (Is(TEXT("cauldron_can_remove_dye"))) return S.Ext.Dye >= 0 ? E::Success : E::Pass;
		if (N.EndsWith(TEXT("_banner"))) return S.Ext.BannerPatterns.Num() ? E::Success : E::Pass; return N.EndsWith(TEXT("_shulker_box")) ? E::Success : E::Pass;
	}
	if (B == TEXT("bee_nest") || B == TEXT("beehive")) return Num(TEXT("honey_level")) >= 5 && N == TEXT("glass_bottle") ? E::Success : E::Pass; // the shears work on the server only
	if (B == TEXT("campfire") || B == TEXT("soul_campfire")) return !bEmpty && MCMenu_PropertySet(TEXT("campfire_input"), S.ItemId) ? E::Consume : E::Pass; // a shovel that puts it out: MCToolUse_On
	if (B == TEXT("chiseled_bookshelf"))
	{
		const int32 Slot = MCBlockT_Slot(H, P.FindRef(TEXT("facing")), 2, 3); if (Slot < 0) return E::Pass; const bool bBook = On(*FString::Printf(TEXT("slot_%d_occupied"), Slot)); if (Is(TEXT("bookshelf_books")) && !bBook) return E::Success; return Bare(bBook ? E::Success : E::Consume);
	}
	if (B.EndsWith(TEXT("copper_golem_statue"))) { const bool bWaxed = B.StartsWith(TEXT("waxed_")); if (Is(TEXT("axes"))) return !bWaxed && B == TEXT("copper_golem_statue") ? E::Success : E::Pass; return !bWaxed && N == TEXT("honeycomb") ? E::Pass : E::Success; }
	if (B == TEXT("decorated_pot")) return E::Success;
	if (B == TEXT("lectern")) { if (On(TEXT("has_book"))) return Bare(E::Success); if (Is(TEXT("lectern_books"))) return E::Success; return bEmpty && bMain ? E::Pass : Bare(E::Consume); }
	if (B == TEXT("note_block")) return Is(TEXT("noteblock_top_instruments")) && H.Face == 1 ? E::Pass : Bare(E::Success);
	if (B == TEXT("pumpkin")) return N == TEXT("shears") ? E::Success : E::Pass;
	if (B.EndsWith(TEXT("redstone_ore"))) // a block that has room beside it is placed, everything else only makes the ore glow
	{
		static const FIntVector Step[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; const FIntVector D = Step[FMath::Clamp((int32)H.Face, 0, 5)]; return bItemPlaces && MCPlace_Replaces(C.GetBlockStateAt(H.PosX + D.X, H.PosY + D.Y, H.PosZ + D.Z)) ? E::Pass : E::Success;
	}
	if (B == TEXT("respawn_anchor"))
	{
		const int32 Charge = Num(TEXT("charges")); if (N == TEXT("glowstone") && Charge < 4) return E::Success; const FMCHudState::FSlot& Off = MCHandItem(1); if (bMain && Charge < 4 && Off.ItemId > 0 && Off.Count > 0 && MCItemModels::NameOf(Off.ItemId) == TEXT("glowstone")) return E::Pass; return Bare(Charge ? E::Consume : E::Pass);
	}
	if (B.EndsWith(TEXT("_shelf"))) return !bMain || bEmpty || MCBlockT_Slot(H, P.FindRef(TEXT("facing")), 1, 3) < 0 ? E::Pass : E::Consume;
	if (B == TEXT("sweet_berry_bush")) { const int32 Age = Num(TEXT("age")); return (Age != 3 && N == TEXT("bone_meal")) || Age <= 1 ? E::Pass : Bare(E::Success); }
	if (B == TEXT("tnt")) return N == TEXT("flint_and_steel") || N == TEXT("fire_charge") ? E::Success : E::Pass;
	if (B == TEXT("vault")) return !bEmpty && P.FindRef(TEXT("vault_state")) == TEXT("active") ? E::Server : E::Pass;
	if (B == TEXT("bell")) // BellBlock.isProperHit
	{
		if (H.Face < 2 || H.CursorY > 0.8124f) return E::Pass; const FString F = P.FindRef(TEXT("facing")), A = P.FindRef(TEXT("attachment")); const bool bSame = (F == TEXT("north") || F == TEXT("south")) == (H.Face == 2 || H.Face == 3); return Bare(A == TEXT("ceiling") || (A == TEXT("floor") ? bSame : !bSame) ? E::Success : E::Pass);
	}
	if (B.StartsWith(TEXT("cave_vines"))) return On(TEXT("berries")) ? Bare(E::Success) : E::Pass;
	if (B == TEXT("daylight_detector")) return bMayBuild ? Bare(E::Success) : E::Pass;
	if (B.EndsWith(TEXT("_fence"))) return E::Pass; // the leads in the hand are the server's
	if (B == TEXT("light")) return Bare(E::Consume);
	if (B == TEXT("redstone_wire")) // a cross becomes a dot and the other way round; a line stays
	{
		int32 Sides = 0; for (const TCHAR* K : { TEXT("north"), TEXT("south"), TEXT("west"), TEXT("east") }) Sides += P.FindRef(K) != TEXT("none"); return bMayBuild && (Sides == 0 || Sides == 4) ? Bare(E::Success) : E::Pass;
	}
	if (B.EndsWith(TEXT("command_block")) || B == TEXT("jigsaw") || B == TEXT("structure_block") || B == TEXT("test_block") || B == TEXT("test_instance_block")) return C.IsGameMaster() ? Bare(E::Success) : E::Pass;
	return Bare(E::Success); // everything with a menu, levers, dragon eggs
}
