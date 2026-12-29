#include "Gui/MCCreativeClicks.h"
#include "Gui/MCItemProps.h"
#include "World/MCItemModels.h"

namespace
{
using FSlot = FMCHudState::FSlot; using FScreen = FMCCreativeScreen; constexpr int32 Head = 5, Feet = 8, Main = 9, Bar = 36, Off = 45, All = 46;
bool Has(const FSlot& S) { return S.ItemId >= 0 && S.Count > 0; } bool Same(const FSlot& A, const FSlot& B) { return A.ItemId == B.ItemId && A.Ext.Patch == B.Ext.Patch; } int32 Most(const FSlot& S) { return MCItem_MaxStack(S.ItemId); } FSlot Of(const FSlot& S, int32 N) { FSlot R = S; R.Count = N; return R; }
int32 WornAt(const FSlot& S) // -1: nowhere
{
	static const TPair<const TCHAR*, int32> Ends[] = { { TEXT("_helmet"), 5 }, { TEXT("_skull"), 5 }, { TEXT("_head"), 5 }, { TEXT("carved_pumpkin"), 5 }, { TEXT("_chestplate"), 6 }, { TEXT("elytra"), 6 }, { TEXT("_leggings"), 7 }, { TEXT("_boots"), 8 }, { TEXT("shield"), Off } }; const FString N = MCItemModels::NameOf(S.ItemId); for (const auto& E : Ends) if (N.EndsWith(E.Key)) return E.Value; return -1;
}
bool May(int32 At, const FSlot& S) { return At > 0 && (At < Head || At > Feet || WornAt(S) == At); }

struct FDesk
{
	const FScreen::FCall& Call; const bool bPicker; TFunctionRef<void(int32, const FSlot&)> Add; TFunctionRef<void(const FSlot&)> Drop; TArray<int32> Changed; FSlot* Bag = &GMCHudState.Inventory[0]; FSlot& Hand = GMCHudState.CarriedItem;
	void Clean(FSlot& S) { if (!Has(S)) { S.ItemId = -1; S.Count = 0; } } void Hold(const FSlot& S) { Hand = S; Clean(Hand); } void Put(int32 At, const FSlot& S) { Bag[At] = S; Clean(Bag[At]); Changed.AddUnique(At); }
	FSlot Take(int32 At, int32 N) { const FSlot S = Bag[At]; N = FMath::Min(N, S.Count); if (!Has(S) || N <= 0) return FSlot(); Put(At, Of(S, S.Count - N)); return Of(S, N); }
	int32 Lay(int32 At, const FSlot& S, int32 N) { const int32 Had = Has(Bag[At]) ? Bag[At].Count : 0; N = FMath::Min3(N, S.Count, MCCreative_Room(At, S) - Had); if (N <= 0) return 0; Put(At, Of(Had ? Bag[At] : S, Had + N)); return N; } // so many went there
	void Pour(FSlot& S, int32 From, int32 To, bool bEmpty) { for (int32 I = From; I < To && Has(S); ++I) if (Has(Bag[I]) != bEmpty && (bEmpty ? May(I, S) : Same(Bag[I], S))) S.Count -= Lay(I, S, S.Count); }
	void Throw(FSlot& From, int32 N) { if (!Has(From)) return; Drop(Of(From, FMath::Min(N, From.Count))); From.Count -= FMath::Min(N, From.Count); Clean(From); }

	void Click(int32 At, bool bAll) // with the hand on one place
	{
		const FSlot There = Bag[At]; if (!Has(There)) { if (Has(Hand) && May(At, Hand)) Hold(Of(Hand, Hand.Count - Lay(At, Hand, bAll ? Hand.Count : 1))); return; } if (!Has(Hand)) { Hold(Take(At, bAll ? There.Count : (There.Count + 1) / 2)); return; }
		const bool bSame = Same(There, Hand); if (!May(At, Hand)) { if (bSame) Hold(Of(Hand, Hand.Count + Take(At, Most(Hand) - Hand.Count).Count)); } else if (bSame) Hold(Of(Hand, Hand.Count - Lay(At, Hand, bAll ? Hand.Count : 1))); else if (Hand.Count <= MCCreative_Room(At, Hand)) { Put(At, Hand); Hold(There); }
	}
	void Send(int32 At) // to the other part of the inventory; armour is put on
	{
		FSlot S = Bag[At]; if (!Has(S)) return; const int32 Had = S.Count, Worn = WornAt(S); int32 From = Main, To = Off; if (At >= Main && Worn >= 0 && !Has(Bag[Worn])) { From = Worn; To = Worn + 1; } else if (At >= Bar && At < Off) To = Bar; else if (At >= Main && At < Bar) From = Bar; if (Most(S) > 1) Pour(S, From, To, false); Pour(S, From, To, true); if (S.Count != Had) Put(At, S);
	}
	void Swap(int32 At, int32 With)
	{
		const FSlot There = Bag[At]; FSlot Mine = Bag[With]; if (With == At || (!Has(There) && !Has(Mine))) return; if (!Has(Mine)) { Put(With, There); Put(At, FSlot()); return; } if (!May(At, Mine)) return; const int32 Room = MCCreative_Room(At, Mine); if (Mine.Count <= Room) { Put(With, There); Put(At, Mine); return; }
		Put(At, Of(Mine, Room)); Put(With, Of(Mine, Mine.Count - Room)); FSlot Rest = There; for (const bool bEmpty : { false, true }) { Pour(Rest, Bar, Off, bEmpty); Pour(Rest, Main, Bar, bEmpty); } if (Has(Rest)) Drop(Rest);
	}
	void Gather(bool bBack) // everything of its kind into the hand, first from stacks that are not full
	{
		const int32 From = bPicker ? Bar : Head, To = bPicker ? Off : All; for (const bool bFull : { false, true }) for (int32 I = From; I < To && Hand.Count < Most(Hand); ++I) { const int32 At = bBack ? From + To - 1 - I : I; const FSlot& S = Bag[At]; if (Has(S) && Same(S, Hand) && (bFull || S.Count != Most(S))) Hand.Count += Take(At, Most(Hand) - Hand.Count).Count; }
	}
	void Spread()
	{
		TArray<int32> At; for (const int32 Id : Call.Over) { const int32 I = bPicker ? Id - Main : Id; if (I > 0 && I < All && Has(Hand) && May(I, Hand) && (!Has(Bag[I]) || Same(Bag[I], Hand)) && (Call.Button == 2 || Hand.Count > At.Num())) At.AddUnique(I); }
		if (At.Num() == 1) { if (Call.Button < 2) Click(At[0], !Call.Button); return; } const FSlot From = Hand; int32 Left = From.Count; for (const int32 I : At) { const int32 Had = Has(Bag[I]) ? Bag[I].Count : 0, Now = FMath::Min(Had + MCCreative_Share(Call.Button, From, At.Num()), MCCreative_Room(I, From)); Put(I, Of(From, Now)); Left -= Now - Had; } Hold(Of(From, Left));
	}
	void Pick(const FSlot& S) // from the grid, where nothing runs out
	{
		const bool bLeft = Call.Button == 0, bFull = Call.Input == FScreen::CI_QUICK_MOVE; switch (Call.Input)
		{
		case FScreen::CI_SWAP: if (Has(S)) Put(Call.Button == FScreen::Offhand ? Off : Bar + Call.Button, Of(S, Most(S))); break; case FScreen::CI_CLONE: if (Has(S) && !Has(Hand)) Hold(Of(S, Most(S))); break; case FScreen::CI_THROW: if (Has(S)) Drop(Of(S, bLeft ? 1 : Most(S))); break;
		default: if (Has(S) && !Has(Hand)) Hold(Of(S, bFull ? Most(S) : S.Count)); else if (Has(S) && Same(S, Hand) && bLeft) Hand.Count = bFull ? Most(Hand) : FMath::Max(Hand.Count, FMath::Min(Hand.Count + 1, Most(Hand))); else Hold(Of(Hand, bLeft ? 0 : Hand.Count - 1)); break;
		}
	}
	void Run(const FScreen& S)
	{
		if (Call.Input == FScreen::CI_SPREAD) { Spread(); return; } if (Call.SlotId < 0) { if (Call.bOutside) Throw(Hand, bPicker && Call.Button == 1 ? 1 : Hand.Count); return; } const FScreen::FPlace* P = S.PlaceOf(Call.SlotId); if (!P) return;
		if (P->Kind == FScreen::CK_CREATIVE_SLOT) { const FSlot* On = S.StackAt(*P); Pick(On ? *On : FSlot()); return; } if (P->Kind == FScreen::CK_DESTROY_SLOT) { if (Call.Input == FScreen::CI_QUICK_MOVE) for (int32 I = 0; I < All; ++I) Put(I, FSlot()); else Hold(FSlot()); return; }
		const int32 At = P->Inv; const bool bLeft = Call.Button == 0; switch (Call.Input)
		{
		case FScreen::CI_PICKUP: if (Call.Button < 2) Click(At, bLeft); break; case FScreen::CI_QUICK_MOVE: if (bPicker) Put(At, FSlot()); else Send(At); break; case FScreen::CI_SWAP: Swap(At, Call.Button == FScreen::Offhand ? Off : Bar + Call.Button); break; case FScreen::CI_CLONE: if (Has(Bag[At]) && !Has(Hand)) Hold(Of(Bag[At], Most(Bag[At]))); break;
		case FScreen::CI_THROW: if (Has(Bag[At])) { Throw(Bag[At], bLeft ? 1 : Bag[At].Count); Changed.AddUnique(At); } break; case FScreen::CI_PICKUP_ALL: if (Has(Hand) && !Has(Bag[At])) Gather(!bLeft); break; default: break;
		}
	}
};
}

int32 MCCreative_Room(int32 Inv, const FMCHudState::FSlot& S) { return Inv >= Head && Inv <= Feet ? 1 : FMath::Min(64, Most(S)); }
bool MCCreative_MayLie(int32 Inv, const FMCHudState::FSlot& S) { return May(Inv, S); }
int32 MCCreative_Share(int32 Type, const FMCHudState::FSlot& S, int32 Places) { return Type == 0 ? S.Count / FMath::Max(Places, 1) : Type == 1 ? 1 : Most(S); }
void MCCreative_Run(FMCCreativeScreen& S, TFunctionRef<void(int32 Slot, const FMCHudState::FSlot& Stack)> Add, TFunctionRef<void(const FMCHudState::FSlot& Stack)> Drop) { for (const FMCCreativeScreen::FCall& C : S.Calls) { FDesk D{ C, S.Tab != FMCCreativeScreen::INVENTORY_TAB, Add, Drop }; D.Run(S); for (const int32 I : D.Changed) Add(I, D.Bag[I]); } S.Calls.Reset(); }
