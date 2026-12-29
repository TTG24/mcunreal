#include "Gui/MCMenuKinds.h"
#include "Gui/MCRecipeBookPanel.h"

static const TArray<FMCMenuKind>& Kinds()
{
	using K = FMCMenuKind; using B = FMCRecipeBookPanel; static const TCHAR* const Potion = TEXT("container/slot/potion");
	auto Oven = [](EMCScrKind Kind, int32 Type, const TCHAR* Picture, int32 Book) { return K{ Kind, Type, Picture, { { 56, 17 }, { 56, 53 }, { 116, 35 } }, K::Middle, 6, 176, 166, 8, 84, 8, Book, 20, 49 }; };
	static const TArray<FMCMenuKind> All = {
		{ MC_SCR_INVENTORY, K::None, TEXT("inventory"), { { 154, 28 }, { 98, 18, 2, 2 }, { 8, 8, 1, 1, TEXT("container/slot/helmet") }, { 8, 26, 1, 1, TEXT("container/slot/chestplate") }, { 8, 44, 1, 1, TEXT("container/slot/leggings") }, { 8, 62, 1, 1, TEXT("container/slot/boots") } },
			97, 6, 176, 166, 8, 84, K::None, B::Crafting, 104, 22, { { 77, 62, 1, 1, TEXT("container/slot/shield") } } },
		{ MC_SCR_CHEST, K::None, TEXT("generic_54"), {} }, // as many rows as the server says
		{ MC_SCR_MOUNT, K::None, TEXT("horse"), { { 8, 18, 1, 1, TEXT("container/slot/saddle") }, { 8, 36, 1, 1, TEXT("container/slot/horse_armor") } } },
		{ MC_SCR_DISPENSER, 6, TEXT("dispenser"), { { 62, 17, 3, 3 } }, K::Middle },
		{ MC_SCR_CRAFTER, 7, TEXT("crafter"), { { 26, 17, 3, 3 } }, K::Middle, 6, 176, 166, 8, 84, 8, K::None, 0, 0, { { 134, 35 } } },
		{ MC_SCR_ANVIL, 9, TEXT("anvil"), { { 27, 47 }, { 76, 47 }, { 134, 47 } }, 60 },
		{ MC_SCR_BEACON, 10, TEXT("beacon"), { { 136, 110 } }, K::None, 6, 230, 219, 36, 137, K::None },
		Oven(MC_SCR_BLAST_FURNACE, 11, TEXT("blast_furnace"), B::BlastFurnace),
		{ MC_SCR_BREWING, 12, TEXT("brewing_stand"), { { 56, 51, 1, 1, Potion }, { 79, 58, 1, 1, Potion }, { 102, 51, 1, 1, Potion }, { 79, 17 }, { 17, 17, 1, 1, TEXT("container/slot/brewing_fuel") } }, K::Middle },
		{ MC_SCR_CRAFTING, 13, TEXT("crafting_table"), { { 124, 35 }, { 30, 17, 3, 3 } }, 29, 6, 176, 166, 8, 84, 8, B::Crafting, 5, 49 },
		{ MC_SCR_ENCHANT, 14, TEXT("enchanting_table"), { { 15, 47 }, { 35, 47, 1, 1, TEXT("container/slot/lapis_lazuli") } } },
		Oven(MC_SCR_FURNACE, 15, TEXT("furnace"), B::Furnace),
		{ MC_SCR_GRINDSTONE, 16, TEXT("grindstone"), { { 49, 19 }, { 49, 40 }, { 129, 34 } } },
		{ MC_SCR_HOPPER, 17, TEXT("hopper"), { { 44, 20, 5, 1 } }, 8, 6, 176, 133, 8, 51 },
		{ MC_SCR_LOOM, 19, TEXT("loom"), { { 13, 26, 1, 1, TEXT("container/slot/banner") }, { 33, 26, 1, 1, TEXT("container/slot/dye") }, { 23, 45, 1, 1, TEXT("container/slot/banner_pattern") }, { 143, 57 } }, 8, 4 },
		{ MC_SCR_MERCHANT, 20, TEXT("villager"), { { 136, 37 }, { 162, 37 }, { 220, 37 } }, K::None, 6, 276, 166, 108, 84, 107 },
		{ MC_SCR_SHULKER, 21, TEXT("shulker_box"), { { 8, 18, 9, 3 } }, 8, 6, 176, 167 },
		{ MC_SCR_SMITHING, 22, TEXT("smithing"), { { 8, 48, 3, 1 }, { 98, 48 } }, 44, 15 },
		Oven(MC_SCR_SMOKER, 23, TEXT("smoker"), B::Smoker),
		{ MC_SCR_CARTOGRAPHY, 24, TEXT("cartography_table"), { { 15, 15 }, { 15, 52 }, { 145, 39 } }, 8, 4 },
		{ MC_SCR_STONECUTTER, 25, TEXT("stonecutter"), { { 20, 33 }, { 143, 33 } }, 8, 5 },
	};
	return All;
}
const FMCMenuKind* MCMenuKind_Of(uint8 Kind) { return Kinds().FindByPredicate([Kind](const FMCMenuKind& K) { return K.Kind == Kind; }); }
const FMCMenuKind* MCMenuKind_OfType(int32 Type) { return Type < 0 ? nullptr : Kinds().FindByPredicate([Type](const FMCMenuKind& K) { return K.Type == Type; }); }
