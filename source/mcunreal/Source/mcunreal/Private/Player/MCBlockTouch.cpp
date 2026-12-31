#include "Player/MCBlockTouch.h"
#include "Gui/MCMenuRules.h"
#include "Net/MCConnection.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCHand.h"
#include "Player/MCPlaceState.h"
#include "World/MCBlock.h"
#include "World/MCItemModels.h"

using namespace MCBlk;
using ER = EMCBlockTouch;
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCPlayPlayer.cpp

namespace
{
struct FTouch
{
	const UMCConnection& C; const FB B; const FMCHudState::FSlot& S; const FMCBlockHit& H; const bool bMain, bMayBuild, bPlaces; FString With; // With: the item, or nothing

	bool Group(const TCHAR* Tag) const { return !With.IsEmpty() && GMCTags.Has(TEXT("minecraft:item"), FString(TEXT("minecraft:")) + Tag, S.ItemId); } FB Next(int32 D) const { const FIntVector P = FIntVector(H.PosX, H.PosY, H.PosZ) + Step[D]; return { C.GetBlockStateAt(P.X, P.Y, P.Z) }; }
	ER Hand(ER R) const { return bMain ? R : ER::Pass; } ER Hand(bool bDoes) const { return Hand(bDoes ? ER::Success : ER::Pass); } // what a bare hand does as well: only the main one is asked
	int32 Field(int32 Rows, int32 Columns) const // which part of its front was clicked, from the left, the top row first; -1: another side
	{
		const int32 D = B.Way(); if (D < North || H.Face != D) return -1; const float X = Line(D) == 1 ? H.CursorX : H.CursorZ, Across = D == South || D == West ? X : 1 - X; return FMath::Clamp((int32)(Across * Columns), 0, Columns - 1) + Columns * FMath::Clamp((int32)((1 - H.CursorY) * Rows), 0, Rows - 1);
	}
};
ER Does(bool b) { return b ? ER::Success : ER::Pass; }

ER Cauldron(const FTouch& T)
{
	const FString& I = T.With; const bool bWater = T.B.Is(TEXT("water_cauldron")), bEmpty = T.B.Is(TEXT("cauldron")), bLava = T.B.Is(TEXT("lava_cauldron")), bFull = T.B.Num(TEXT("level")) == 3; if (I == TEXT("bucket")) return Does(bLava || bFull);
	if (I.EndsWith(TEXT("_bucket"))) return I == TEXT("water_bucket") ? ER::Success : I != TEXT("lava_bucket") && I != TEXT("powder_snow_bucket") ? ER::Pass : T.Next(Up).Water() ? ER::Consume : ER::Success; // under water nothing else gets in
	if (I == TEXT("potion")) { const int32 Id = T.S.Ext.PotionId; const FString Kind = MCEntity_RegistryName(TEXT("minecraft:potion"), Id); return Does((bEmpty || (bWater && !bFull)) && (Kind.IsEmpty() ? Id == 0 : Kind == TEXT("minecraft:water"))); }
	return Does(bWater && (I == TEXT("glass_bottle") || (T.Group(TEXT("cauldron_can_remove_dye")) ? T.S.Ext.Dye >= 0 : I.EndsWith(TEXT("_banner")) ? T.S.Ext.BannerPatterns.Num() > 0 : I.EndsWith(TEXT("_shulker_box"))))); // washes the colour off
}
ER Anchor(const FTouch& T)
{
	const int32 Charge = T.B.Num(TEXT("charges")); const bool bMore = Charge < 4; const TCHAR* const Fuel = TEXT("glowstone"); if (bMore && T.With == Fuel) return ER::Success; const auto& Other = MCHandItem(1); if (bMore && T.bMain && Other.ItemId > 0 && Other.Count > 0 && MCItemModels::NameOf(Other.ItemId) == Fuel) return ER::Pass; return T.Hand(Charge ? ER::Consume : ER::Pass); // the other hand has the fuel
}
ER Bell(const FTouch& T) // it has to be hit from a side that it can swing to
{
	if (T.H.Face < North || T.H.CursorY > 0.8124f) return ER::Pass; const FString& Hangs = T.B.Get(TEXT("attachment")); const bool bAlong = Line(T.B.Way()) == Line(T.H.Face); return T.Hand(Hangs == TEXT("ceiling") || bAlong == (Hangs == TEXT("floor")));
}

using FDoes = ER (*)(const FTouch&); const struct FRule { const TCHAR* Names; FDoes Does; } Rules[] = // a later row wins; what is in none of them has a menu, turns or opens, and does so with a hand
{
	{ TEXT("cauldron *_cauldron"), Cauldron }, { TEXT("respawn_anchor"), Anchor }, { TEXT("bell"), Bell }, { TEXT("*_fence"), [](const FTouch&) { return ER::Pass; } }, { TEXT("decorated_pot"), [](const FTouch&) { return ER::Success; } }, { TEXT("light"), [](const FTouch& T) { return T.Hand(ER::Consume); } },
	{ TEXT("bee_nest beehive"), [](const FTouch& T) { return Does(T.With == TEXT("glass_bottle") && T.B.Num(TEXT("honey_level")) >= 5); } }, { TEXT("campfire soul_campfire"), [](const FTouch& T) { return !T.With.IsEmpty() && MCMenu_PropertySet(TEXT("campfire_input"), T.S.ItemId) ? ER::Consume : ER::Pass; } },
	{ TEXT("chiseled_bookshelf"), [](const FTouch& T) { const int32 I = T.Field(2, 3); if (I < 0) return ER::Pass; const bool bBook = T.B.On(*FString::Printf(TEXT("slot_%d_occupied"), I)); return !bBook && T.Group(TEXT("bookshelf_books")) ? ER::Success : T.Hand(bBook ? ER::Success : ER::Consume); } },
	{ TEXT("*_shelf"), [](const FTouch& T) { return T.bMain && !T.With.IsEmpty() && T.Field(1, 3) >= 0 ? ER::Consume : ER::Pass; } }, { TEXT("vault"), [](const FTouch& T) { return !T.With.IsEmpty() && T.B.Says(TEXT("vault_state"), TEXT("active")) ? ER::Server : ER::Pass; } },
	{ TEXT("*copper_golem_statue"), [](const FTouch& T) { const bool bWaxed = T.B.Name().StartsWith(TEXT("waxed_")); return Does(T.Group(TEXT("axes")) ? T.B.Is(TEXT("copper_golem_statue")) : bWaxed || T.With != TEXT("honeycomb")); } },
	{ TEXT("lectern"), [](const FTouch& T) { if (T.B.On(TEXT("has_book"))) return T.Hand(ER::Success); return T.Group(TEXT("lectern_books")) ? ER::Success : T.Hand(T.With.IsEmpty() ? ER::Pass : ER::Consume); } }, { TEXT("note_block"), [](const FTouch& T) { return T.H.Face == Up && T.Group(TEXT("noteblock_top_instruments")) ? ER::Pass : T.Hand(true); } },
	{ TEXT("pumpkin"), [](const FTouch& T) { return Does(T.With == TEXT("shears")); } }, { TEXT("tnt"), [](const FTouch& T) { return Does(T.With == TEXT("flint_and_steel") || T.With == TEXT("fire_charge")); } }, { TEXT("cave_vines cave_vines_plant"), [](const FTouch& T) { return T.Hand(T.B.On(TEXT("berries"))); } },
	{ TEXT("sweet_berry_bush"), [](const FTouch& T) { const int32 Age = T.B.Num(TEXT("age")); return T.Hand(Age == 3 || (Age == 2 && T.With != TEXT("bone_meal"))); } }, { TEXT("*redstone_ore"), [](const FTouch& T) { return Does(!T.bPlaces || !MCPlace_Replaces(T.Next(T.H.Face).Id)); } }, // glows, unless a block goes on it
	{ TEXT("daylight_detector"), [](const FTouch& T) { return T.Hand(T.bMayBuild); } }, { TEXT("redstone_wire"), [](const FTouch& T) { int32 To = 0; for (const int32 D : Round) To += !T.B.Says(Named[D], TEXT("none")); return T.Hand(T.bMayBuild && To % 4 == 0); } }, // a cross becomes a dot and back; a line stays
	{ TEXT("*command_block jigsaw structure_block test_block test_instance_block"), [](const FTouch& T) { return T.Hand(T.C.IsGameMaster()); } },
};
}

EMCBlockTouch MCBlockTouch(const UMCConnection& C, uint32 State, const FMCHudState::FSlot& S, int32 Hand, const FMCBlockHit& H, bool bMayBuild, bool bItemPlaces)
{
	static TArray<FDoes> By; if (!By.Num()) { By.SetNumZeroed(FKinds::Get().All.Num()); for (const FRule& R : Rules) FKinds::Get().Find(R.Names, [&R](int32 Nr) { By[Nr] = R.Does; }); }
	FMCBlockHit Hit = H; Hit.Face = FMath::Clamp((int32)H.Face, 0, 5); const FTouch T{ C, { State }, S, Hit, Hand == 0, bMayBuild, bItemPlaces, S.ItemId > 0 && S.Count > 0 ? MCItemModels::NameOf(S.ItemId) : FString() }; const FDoes Does = By.IsValidIndex(T.B.Nr()) ? By[T.B.Nr()] : nullptr; return Does ? Does(T) : T.Hand(true);
}
