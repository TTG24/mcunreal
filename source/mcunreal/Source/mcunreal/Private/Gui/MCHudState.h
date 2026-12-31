// What the player has and how they are, as the server said it last: hearts, hunger, experience, and all that they carry.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCHudState
{
	float Health = 20, Saturation = 5, XpProgress = 0; int32 Food = 20, XpLevel = 0, SelectedSlot = 0; bool bHealthEverArrived = false, bSlotEverArrived = false, bInventoryEverArrived = false; // EverArrived: the server has said it, before that nothing is shown
	int32 TickCount = 0, LastHealth = 0, DisplayHealth = 0; double LastHealthTimeMs = 0; int64 HealthBlinkTime = 0; bool bEyeInWater = false; // the hearts: what they were a moment ago, and until when they blink

	struct FMCBundleSlotEntry { int32 ItemId = -1, Count = 0; bool bBees = false; TArray<FMCBundleSlotEntry> Nested; bool operator==(const FMCBundleSlotEntry& O) const { return ItemId == O.ItemId && Count == O.Count && bBees == O.bBees && Nested == O.Nested; } }; // in a bundle; Bees: a hive with bees fills it alone
	struct FItemExtra // what makes a stack another one than usual
	{
		TArray<uint8> Patch; TSharedPtr<struct FMCPackComps> Pack; int32 Dye = -1, PotionId = -1, PotionColor = -1, BaseColor = -1, MapId = -1, Instrument = -1, BundleSelected = -1; uint8 Charged = 0; bool bFoil = false, bHasPotion = false, bLodestone = false, bLodestoneTarget = false; float CrossbowTime = 1.25f; // Patch: as the server sent it; Pack: what the models of packs ask for; Charged: 1 with an arrow, 2 with a rocket
		FString TrimMaterial, TrimPattern, LodestoneDim, BookTitle, BookAuthor; FIntVector Lodestone = FIntVector::ZeroValue; TArray<int32> FireworkExplosion; TArray<TPair<FString, int32>> BannerPatterns; TArray<FMCRichText> Pages; TArray<FMCBundleSlotEntry> BundleItems;
		bool operator==(const FItemExtra& O) const { return Charged == O.Charged && MapId == O.MapId && bLodestone == O.bLodestone && Lodestone == O.Lodestone && BookTitle == O.BookTitle && BookAuthor == O.BookAuthor && Patch == O.Patch && BundleItems == O.BundleItems && Pages.Num() == O.Pages.Num() && [&] { for (int32 i = 0; i < Pages.Num(); ++i) if (MCTextString(Pages[i]) != MCTextString(O.Pages[i])) return false; return true; }(); }
	};
	struct FSlot { int32 Count = 0, ItemId = -1, Damage = 0, MaxDamage = 0; FString CustomName; FItemExtra Ext; }; FSlot Inventory[46], CarriedItem; // Carried: at the mouse
};
extern FMCHudState GMCHudState; void MCHudResetState(); void MCHudTick20Hz(bool bJustHurt); bool MCHudIsBlinking();
