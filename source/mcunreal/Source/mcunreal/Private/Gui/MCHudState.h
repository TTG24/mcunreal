// MCHudState.h: what the player has and how they are: slots, health, hunger, experience, as the server said it last.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h" // FMCRichText / MCPlainText (book pages)

struct FMCHudState
{
	// --- Parsed from packets ---
	float Health = 20.0f;        // 0x6B float health (0..20; >20 would be absorption — 26.4 wire has none)
	int32 Food = 20;             // 0x6B varint food (0..20)
	float Saturation = 5.0f;     // 0x6B float saturation
	float XpProgress = 0.0f;     // 0x6A float progress (0..1)
	int32 XpLevel = 0;           // 0x6A varint level
	int32 XpTotal = 0;           // 0x6A varint total
	int32 SelectedSlot = 0;      // 0x6C varint slot (0..8)
	bool bHealthEverArrived = false; // hide hearts until the first 0x6B (vanilla shows 10 empty containers)
	bool bFoodEverArrived = false;
	bool bXpEverArrived = false;
	bool bSlotEverArrived = false;

	int32 TickCount = 0;
	int32 LastHealth = 0;
	int32 DisplayHealth = 0;
	double LastHealthTimeMs = 0.0;
	int64 HealthBlinkTime = 0;

	// --- Armor (0x69): non-empty FEET/LEGS/CHEST/HEAD slot count for the player's eid ---
	int32 ArmorPieces = 0;

	struct FMCBundleSlotEntry
	{
		int32 ItemId = -1;
		int32 Count = 0;
		bool bBees = false;
		TArray<FMCBundleSlotEntry> Nested;
		bool operator==(const FMCBundleSlotEntry& O) const { return ItemId == O.ItemId && Count == O.Count && bBees == O.bBees && Nested == O.Nested; }
	};
	struct FItemExtra // item components that change how a stack looks or acts
	{
		uint8 Charged = 0;            // charged_projectiles: 0 none, 1 arrow, 2 firework
		bool bLodestone = false, bLodestoneTarget = false; FString LodestoneDim; FIntVector Lodestone = FIntVector::ZeroValue;
		int32 MapId = -1;
		int32 Dye = -1; bool bFoil = false; // dyed_color and the glint, for the own body in third person
		FString TrimMaterial, TrimPattern; // TRIM holders: trim_material / trim_pattern registry names without "minecraft:" (MC_COMP_TRIM, MCConnection.cpp), for the own body armour trims
		bool bHasPotion = false; int32 PotionId = -1, PotionColor = -1;
		TArray<int32> FireworkExplosion;
		TArray<TPair<FString, int32>> BannerPatterns; int32 BaseColor = -1;
		TArray<FMCRichText> Pages; FString BookTitle, BookAuthor;
		TArray<uint8> Patch;
		TSharedPtr<struct FMCPackComps> Pack; // item_model, custom_model_data, ... for item definitions (World/MCPackItems.h)
		TArray<FMCBundleSlotEntry> BundleItems;
		int32 BundleSelected = -1;
		int32 Instrument = -1;
		float CrossbowTime = 1.25f;
		bool operator==(const FItemExtra& O) const { return Charged == O.Charged && MapId == O.MapId && bLodestone == O.bLodestone && Lodestone == O.Lodestone && BookTitle == O.BookTitle && BookAuthor == O.BookAuthor && Patch == O.Patch && BundleItems == O.BundleItems && Pages.Num() == O.Pages.Num() && [&] { for (int32 i = 0; i < Pages.Num(); ++i) if (MCTextString(Pages[i]) != MCTextString(O.Pages[i])) return false; return true; }(); }
	};
	struct FSlot
	{
		int32 Count = 0;
		int32 ItemId = -1;    // wire item id (Generated/MCItemIcons.generated.h GItemNames index); -1 = empty
		int32 Damage = 0;     // "minecraft:damage" component (wire id 3, VARINT)
		int32 MaxDamage = 0;  // "minecraft:max_damage" component (wire id 2, VARINT)
		FString CustomName;
		FItemExtra Ext;
	};
	FSlot Inventory[46];
	FSlot CarriedItem;                    // 0x13 trailing OPTIONAL carried item (cursor)
	int32 ContainerStateId = -1;          // 0x13/0x15 stateId VarInt (diagnostic only; slots applied unconditionally)
	bool bInventoryEverArrived = false;   // first 0x13 gates hotbar icon drawing (vanilla always has 46 slots)

	// --- Air (client-computed; 26.4 play CBs carry no air-sync packet for the local player) ---
	int32 AirTicks = 300;        // Player air supply, decays 1/tick with eye in water, refills otherwise
	int32 MaxAirTicks = 300;
	bool bEyeInWater = false;    // block at eye position is water (drives bursting sprite + empty delay)
};

extern FMCHudState GMCHudState;

// Reset to join-time defaults (called when the connection joins/rejoins).
void MCHudResetState();

void MCHudTick20Hz(bool bDamageCooldown);

bool MCHudIsBlinking();
