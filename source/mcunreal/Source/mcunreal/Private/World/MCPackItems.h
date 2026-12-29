// MCPackItems.h: which model a stack shows (assets/<ns>/items/*.json: ItemModelResolver, RangeSelectItemModel, SelectItemModel,
// ConditionalItemModel, CompositeModel), for resource packs and the item_model component. Without either nothing here runs.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"
#include "Gui/MCHudState.h"

struct FMCPackModel;

struct FMCPackComps // the components of a stack that only item definitions read; kept when one of them is on the stack
{
	FString Model;                                                       // ITEM_MODEL, empty = the item's own
	TArray<float> Floats; TArray<bool> Flags; TArray<FString> Strings; TArray<int32> Colors; // CUSTOM_MODEL_DATA
	TMap<FString, FString> BlockState;                                   // BLOCK_STATE
	FString TooltipStyle;                                                // TOOLTIP_STYLE
	bool bEquip = false; int32 EquipSlot = 0; FString EquipAsset, Overlay; // EQUIPPABLE: EquipmentSlot id, asset_id, camera_overlay
	bool bConsume = false; float ConsumeSeconds = 1.6f; int32 ConsumeAnim = 1; // CONSUMABLE: ItemUseAnimation id
	int32 AttackType = -1, AttackTicks = 6, InteractType = -1, InteractTicks = 6; bool bBlocks = false; // ATTACK_ANIMATION, INTERACT_ANIMATION, BLOCKS_ATTACKS
	TMap<FString, int32> Enchants, Stored; TMap<FString, FString> Values; // enchantment -> level; the simple components as text, for "component" cases
	struct FToolRule { FString Tag; TArray<int32> Blocks; float Speed = -1.0f; int32 Correct = -1; }; TArray<FToolRule> ToolRules; float ToolSpeed = 1.0f; bool bToolCreative = true; // TOOL (Tool.java:17), when "tool" is in Has; -1: the rule says nothing about it
	TArray<FString> Has, Gone;                                           // component names added / removed by the patch
};

struct FMCPackItemState // everything a property asks about the stack and its owner
{
	int32 ItemId = -1, Count = 1, Damage = 0, MaxDamage = 0, Charged = 0; // Charged: 1 arrow, 2 rocket
	int32 UseTicks = -1, UseLeft = 0;                                    // -1 = not being used
	bool bOwn = false, bSelected = false, bCarried = false, bRodCast = false, bBundlePick = false; float Cooldown = 0, BundleFull = 0, ChargeTicks = 25;
	FString Trim; TSharedPtr<FMCPackComps> Comps;
};

struct FMCPackItemLayer
{
	const FMCPackModel* Model = nullptr; int32 VanillaId = -1;           // one of the two
	FMatrix44d Local = FMatrix44d::Identity;                             // column vectors, M[row][column]
	TArray<uint32> Tints;
};

// True when a pack brings models or the stack names another one.
bool MCPackItem_Active(const TSharedPtr<FMCPackComps>& Comps);
// False = the item looks as in the plain game. Hash = the chosen models and tints, for picture caches.
bool MCPackItem_Resolve(const FMCPackItemState& S, const FMCItemTints* Tint, EMCItemContext Ctx, TArray<FMCPackItemLayer>& Out, uint32* Hash = nullptr);
// The state of an item without its stack (view ids "bow@2" give their item).
FMCPackItemState MCPackItem_Default(int32 ViewId);
bool MCPackItem_Oversized(int32 ViewId, const FMCItemTints* Tint); // ClientItem.Properties.oversizedInGui of the definition the stack uses
bool MCPackItem_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // "item/apple" or "ns:item/apple": the pack's picture, else the game's; unknown = the missing checker
void MCPackItems_Clear();
FString MCPackItem_EquipAsset(const struct FMCEquipItem& It); // the equipment asset of the stack: its own component, else the item's ("" = none)
FString MCPackItem_EquipSlot(const struct FMCEquipItem& It, const FString& ItemSlot); // the slot of the component, else ItemSlot

// The tints with the stack's state added; unchanged in the plain game. UseTicks -1 = not in use.
FMCItemTints MCPackItem_With(FMCItemTints T, const struct FMCEquipItem& It, int32 UseTicks = -1);
FMCItemTints MCPackItem_With(FMCItemTints T, const struct FMCMetaValue& It);
FMCItemTints MCPackItem_With(FMCItemTints T, const FMCHudState::FSlot& It, bool bUse, bool bCarried = false); // a stack of the own player
FMCItemTints MCPackItem_Tints(const struct FMCEquipItem& It); // everything of the stack that its picture depends on
FMCItemTints MCPackItem_Tints(const struct FMCMetaValue& It);
TSharedPtr<FMCPackItemState> MCPackItem_Make(int32 ItemId, int32 Count, int32 Damage, int32 MaxDamage, int32 Charged, const FString& Trim, const TSharedPtr<FMCPackComps>& Comps);
