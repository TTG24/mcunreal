#include "Net/MCPlay.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCScreen.h"
#include "MCUnreal.h"
#include "Net/MCStacks.h"

using C = UMCConnection;
using R = FMCReader;
using FStack = FMCHudState::FSlot;

namespace
{
constexpr int32 OwnSlots = 46; // of the player's own page, menu 0: result, crafting, armour, bag, hotbar, other hand

bool IsOpen(int32 Menu) { return GMCScr.Kind != MC_SCR_CLOSED && GMCScr.ContainerId == Menu; }

// Where a slot of the open menu is kept: its own ones on the page, behind them the bag and the hotbar of the player.
FStack* Shown(int32 Slot)
{
	int32 Own = GMCScr.ChestSlots.Num();
	if (GMCScr.Kind == MC_SCR_CRAFTER) { if (Slot == 45) return Own > 9 ? &GMCScr.ChestSlots[9] : nullptr; Own = 9; } // the crafter has its result behind the player's slots
	if (Slot < Own) return GMCScr.ChestSlots.IsValidIndex(Slot) ? &GMCScr.ChestSlots[Slot] : nullptr;
	const int32 Behind = Slot - Own, At = 9 + Behind; return Behind < 36 ? &GMCHudState.Inventory[At] : nullptr;
}

void Heard(int32 Menu, int32 State) // clicks name the state they were made on
{
	GMCScr.ContainersStateId.Add(Menu, State); if (IsOpen(Menu)) GMCScr.StateId = GMCScr.LastEchoedStateId = State;
}
}

static void All(C& Conn, R& In) // the menu, its state, every slot, what the mouse holds
{
	const int32 Menu = In.ReadVarInt(), State = In.ReadVarInt(), Count = In.ReadCount(); TArray<FStack> Slots; Slots.SetNum(Count); int32 Full = 0;
	for (FStack& S : Slots) { if (!MCStack_Read(In, &Conn.Registries, S)) return; Full += S.Count > 0; } FStack Held; if (!MCStack_Read(In, &Conn.Registries, Held)) return;
	Heard(Menu, State); UE_LOG(LogMCUnreal, Log, TEXT("INV SET_CONTENT container=%d state=%d slots=%d nonEmpty=%d"), Menu, State, Count, Full);
	if (Menu == 0) { for (int32 I = 0; I < FMath::Min(Count, OwnSlots); ++I) GMCHudState.Inventory[I] = MoveTemp(Slots[I]); GMCHudState.CarriedItem = Held; GMCHudState.bInventoryEverArrived = true; if (IsOpen(0)) GMCScr.Carried = MoveTemp(Held); return; }
	if (IsOpen(Menu)) MCScreen_FitUnknown(Count); if (IsOpen(Menu)) { for (int32 I = 0; I < Count; ++I) if (FStack* S = Shown(I)) *S = Slots[I]; GMCScr.Carried = MoveTemp(Held); }
	GMCScr.Containers.Add(Menu, MoveTemp(Slots)); // it may arrive before the page opens
}

static void One(C& Conn, R& In)
{
	const int32 Menu = In.ReadVarInt(), State = In.ReadVarInt(), Slot = In.ReadShort(); FStack S; if (!MCStack_Read(In, &Conn.Registries, S)) return; Heard(Menu, State); if (Slot < 0) return;
	UE_LOG(LogMCUnreal, Log, TEXT("INV SET_SLOT container=%d state=%d slot=%d id=%d count=%d"), Menu, State, Slot, S.ItemId, S.Count);
	if (Menu == 0) { if (Slot < OwnSlots) { GMCHud.SetSlot(Slot, GMCHudState.Inventory[Slot].Count, S.Count); GMCHudState.Inventory[Slot] = MoveTemp(S); } return; }
	if (IsOpen(Menu) && GMCScr.Kind != MC_SCR_INVENTORY) if (FStack* To = Shown(Slot)) *To = S;
	TArray<FStack>& Kept = GMCScr.Containers.FindOrAdd(Menu); if (Slot >= Kept.Num()) Kept.SetNum(Slot + 1); Kept[Slot] = MoveTemp(S);
}

static void Trades(C& Conn, R& In)
{
	const int32 Menu = In.ReadVarInt(); TArray<FMCScrMerchantOffer> Offers;
	for (int32 N = In.ReadCount(); N > 0; --N)
	{
		FMCScrMerchantOffer& O = Offers.AddDefaulted_GetRef(); if (!MCStack_ReadPrice(In, &Conn.Registries, O.CostA) || !MCStack_Read(In, &Conn.Registries, O.Result)) return;
		O.bHasCostB = In.ReadBool(); if (O.bHasCostB && !MCStack_ReadPrice(In, &Conn.Registries, O.CostB)) return;
		O.bOutOfStock = In.ReadBool(); for (int32* V : { &O.Uses, &O.MaxUses, &O.Xp, &O.SpecialPriceDiff }) *V = In.ReadInt(); O.PriceMultiplier = In.ReadFloat(); O.Demand = In.ReadInt();
	}
	const int32 Level = In.ReadVarInt(), Xp = In.ReadVarInt(); const bool bShows = In.ReadBool(), bRefills = In.ReadBool(); if (!IsOpen(Menu) || GMCScr.Kind != MC_SCR_MERCHANT) return;
	GMCScr.MerchantOffers = MoveTemp(Offers); GMCScr.MerchantSelected = -1; GMCScr.MerchantVillagerLevel = Level; GMCScr.MerchantVillagerXp = Xp; GMCScr.MerchantShowProgress = bShows; GMCScr.MerchantCanRestock = bRefills;
}

void FMCPlay::Menus(FMCRead* On)
{
	using namespace MCWire;
	On[In::MenuOpen] = [](C&, R& In)
	{
		const int32 Menu = In.ReadVarInt(), Kind = In.ReadVarInt(); FNbtTag Title; FMCNbt_ReadTag(In, Title); MCScreen_OpenMenu(Menu, Kind, MCHud_Text(Title));
		UE_LOG(LogMCUnreal, Log, TEXT("MENU: the server opens container %d of type %d, \"%s\""), Menu, Kind, *MCTextString(GMCScr.Title));
	};
	On[In::MenuMount] = [](C&, R& In) { const int32 Menu = In.ReadVarInt(), Columns = In.ReadVarInt(); MCScreen_OpenMount(Menu, Columns, In.ReadInt()); };
	On[In::MenuClose] = [](C& Conn, R& In) { In.ReadVarInt(); MCScreen_Close(false, &Conn); GMCHud.Book.Drop(); if (GMCHud.Sign.bOpen) GMCHud.Sign.Close(); GMCHud.bAdvOpen = false; GMCGameScreens.Close(); }; // whatever is open
	On[In::MenuAll] = All; On[In::MenuSlot] = One; On[In::Trades] = Trades;
	On[In::MenuValue] = [](C&, R& In) // how far a furnace is, what a beacon does
	{
		const int32 Menu = In.ReadVarInt(); const int16 Which = In.ReadShort(), V = In.ReadShort(); GMCScr.ContainerData.FindOrAdd(Menu).Add(Which, V); if (GMCScr.Kind == MC_SCR_BEACON && IsOpen(Menu)) { if (Which == 1) GMCScr.BeaconPrimary = V; else if (Which == 2) GMCScr.BeaconSecondary = V; }
	};
	On[In::Cursor] = [](C& Conn, R& In)
	{
		FStack S; if (!MCStack_Read(In, &Conn.Registries, S)) return; GMCHudState.CarriedItem = S; if (GMCScr.Kind != MC_SCR_CLOSED && !(GMCScr.Kind == MC_SCR_INVENTORY && GMCScr.bCreative)) GMCScr.Carried = MoveTemp(S); // in creative the client says what the mouse holds
	};
	On[In::OwnSlot] = [](C& Conn, R& In) // counted as the player carries them: hotbar, bag, feet to head, other hand
	{
		const int32 Slot = In.ReadVarInt(); FStack S; if (!MCStack_Read(In, &Conn.Registries, S) || Slot < 0 || Slot > 40) return; GMCHudState.Inventory[Slot < 9 ? Slot + 36 : Slot < 36 ? Slot : Slot < 40 ? 44 - Slot : 45] = MoveTemp(S);
	};
}
