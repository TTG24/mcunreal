#include "Gui/MCItemProps.h"
#include "Generated/MCItemIcons.generated.h"
#include "Net/MCMods.h"

namespace
{
	struct FMCItemProp { const char* Name; uint8 Stack, Rarity; const char* Remainder; };
	const FMCItemProp GMCItemProps[] = {
#define MC_ITEM(Name, Stack, Rarity, Remainder) { Name, Stack, Rarity, Remainder },
#include "Generated/MCItemProps.generated.inl"
#undef MC_ITEM
	};
	const FMCItemProp* Prop(int32 Id) { return Id >= 0 && Id < (int32)UE_ARRAY_COUNT(GMCItemProps) ? &GMCItemProps[Id] : nullptr; }
}

int32 MCItem_MaxStack(int32 ItemId) { const FMCItemProp* P = Prop(ItemId); if (P) return P->Stack; const FMCModItem* M = MCMods_Items().Find(ItemId); return M ? M->Stack : 64; }
int32 MCItem_Rarity(int32 ItemId) { const FMCItemProp* P = Prop(ItemId); if (P) return P->Rarity; const FMCModItem* M = MCMods_Items().Find(ItemId); return M ? M->Rarity : 0; }
int32 MCItem_Remainder(int32 ItemId)
{
	const FMCItemProp* P = Prop(ItemId); if (!P || !P->Remainder[0]) return -1;
	for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(GMCItemProps); ++i) if (!FCStringAnsi::Strcmp(GMCItemProps[i].Name, P->Remainder)) return i;
	return -1;
}
