// MCStackFacts.h: what a stack of items is and brings: what the server put on it, on top of what every stack of its kind has.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"
#include "World/Motes/MCFireworkExplosion.h"

namespace MCPart // the numbers of the parts on the wire
{
	enum EId : int32
	{
		MaxDamage = 2, Damage = 3, Unbreakable = 4, Name = 6, KindName = 9, Lore = 11, Rarity = 12, Enchants = 13, PlaceOn = 14, Breaks = 15, Boosts = 16, Tip = 18, Intangible = 22, Stored = 46, Dyed = 48, Map = 49, Loaded = 52, Potion = 54, PotionTime = 55, Stew = 56, Book = 58, Trim = 59,
		Creature = 61, BlockData = 63, Horn = 64, Omen = 66, Song = 67, Star = 71, Rocket = 72, Profile = 73, Banner = 75, Pot = 77, Inside = 78, BlockState = 79, Bees = 80, Cube = 81, Loot = 83, FishPattern = 96, FishBody = 97, FishInk = 98, Painting = 110, SignFront = 119, SignBack = 120
	};
}
struct FMCStackFacts
{
	struct FBoost { int32 What = 0, How = 0, Worn = 0, Show = 0; double Amount = 0; FString Id; FMCRichText Instead; }; // an attribute; How: adds, adds a share, multiplies; Show: 1 not at all, 2 other words
	struct FEffect { int32 Id = 0, Level = 0, Ticks = 0; };
	struct FPiece { int32 Item = -1, Count = 0; FMCRichText Name; };                                                    // a stack inside this one
	struct FSign { FMCRichText Line[4]; bool bBlank = true; };

	TSet<int32> Has, Hidden; bool bNoTip = false;
	FMCRichText Name, KindName; TArray<FMCRichText> Lore; int32 Rarity = 0, Damage = 0, MaxDamage = 0, Dye = 0, Map = 0, Omen = 0, Flight = 1, Creature = -1, Bees = 0, Copy = 0;
	TArray<FIntPoint> Enchants, Stored; TArray<FBoost> Boosts; TArray<FEffect> Effects; int32 Potion = -1; FString PotionName; float PotionTime = 1; // Enchants: which, level
	int32 TrimMetal = 0, TrimShape = 0, Fish[3] = {}, Painting = -1; TArray<TPair<int32, int32>> Banner; FString Song, Horn, Title, Author, Owner, Honey, Spawns; bool bOwnerSought = false; // Fish: pattern, body, its colour
	TArray<FMCFireworkExplosion> Rocket; FMCFireworkExplosion Star; TArray<FPiece> Loaded, Inside, Pot; FPiece Cube; FSign Sign[2]; FNbtTag Breaks, PlaceOn;
};
FMCStackFacts MCStackFacts_Of(const FMCHudState::FSlot& S);
const TSet<int32>& MCStackFacts_Kind(const FString& Item);                  // the parts that every stack of an item has
int32 MCStackFacts_Rarity(const FString& Item);                             // 0 common to 3 epic
void MCPotion_Effects(int32 Potion, TArray<FMCStackFacts::FEffect>& Out);    // what a kind of potion does by itself
