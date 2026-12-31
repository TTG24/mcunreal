// MCBundles.cpp: what clicks do with a bundle. What is in it lies in one of its parts; it is full when the shares of all stacks in it make one.
#include "Gui/MCItemDecor.h"
#include "Gui/MCMenuShared.h"
#include "Net/MCConnection.h"
#include "Net/MCStacks.h"
#include "Sound/MCSoundManager.h"

namespace MCRules
{
struct FBundle
{
	TArray<FStack> Items; int32 Chosen = -1; const UMCConnection* Conn; explicit FBundle(const UMCConnection* C) : Conn(C) {}

	static void Weigh(const FStack& S, int32 Count, int64& Num, int64& Of) { FMCHudState::FMCBundleSlotEntry E; E.ItemId = S.ItemId; E.Count = Count; E.Nested = S.Ext.BundleItems; const FMCParts P(S); const FMCParts::FPart* Bees = P.Said(MCC_BEES); E.bBees = Bees && Bees->Bytes[0]; MCItemBundleEntryWeight(E, Num, Of); }
	bool Open(const FStack& S)
	{
		Items.Reset(); Chosen = -1; if (S.Count <= 0 || !MCScr_IsBundleItem(S.ItemId) || !MCMenu_Has(S, MCC_BUNDLE_CONTENTS)) return false; const FMCParts P(S); Chosen = S.Ext.BundleSelected; if (!P.bOk) return false; const FMCParts::FPart* All = P.Said(MCC_BUNDLE_CONTENTS); if (!All) return true; FMCReader R = All->Reader();
		for (int32 N = R.ReadVarInt(); N > 0; --N) { const int32 Item = R.ReadVarInt(), Count = R.ReadVarInt(); const uint8* const From = R.Here(); FMCParts Sub; if (!Sub.Read(R) || !MCConnection_StackFromPatch(Conn, Item, Count, Sub.Empty() ? TArray<uint8>() : TArray<uint8>(From, (int32)(R.Here() - From)), Items.AddDefaulted_GetRef())) return false; } return true;
	}
	void Close(FStack& S) const
	{
		FMCParts P(S); P.Usual(MCC_BUNDLE_CONTENTS); if (Items.Num()) { FMCWriter W; W.WriteVarInt(Items.Num()); for (const FStack& I : Items) { W.WriteVarInt(I.ItemId); W.WriteVarInt(I.Count); if (I.Ext.Patch.Num()) W.Data.Append(I.Ext.Patch); else { W.WriteVarInt(0); W.WriteVarInt(0); } } P.Put(MCC_BUNDLE_CONTENTS, MoveTemp(W.Data)); }
		FStack New; if (MCConnection_StackFromPatch(Conn, S.ItemId, S.Count, P.Write(), New)) { New.Ext.BundleSelected = Chosen; S = New; }
	}
	int32 Room(const FStack& S) const { int64 Full = 0, Of = 1, Num = 0, Den = 1; for (const FStack& I : Items) Weigh(I, I.Count, Full, Of); Weigh(S, 1, Num, Den); return Num > 0 ? (int32)FMath::Clamp<int64>((Of - Full) * Den / (Of * Num), 0, MAX_int32) : 0; } // how many of it still go in
	bool Put(FStack& S)
	{
		const int32 N = S.Count > 0 && FitsInside(S) ? FMath::Min(S.Count, Room(S)) : 0; if (!N) return false; FStack New = Split(S, N); const int32 Same = Piles(New) ? Items.IndexOfByPredicate([&New](const FStack& I) { return MCMenu_SameItem(I, New); }) : INDEX_NONE; if (Same >= 0) { New.Count += Items[Same].Count; Items.RemoveAt(Same); } Items.Insert(New, 0); return true; // what came last lies on top
	}
	FStack Get() { const int32 At = Items.IsValidIndex(Chosen) ? Chosen : 0; const FStack Out = Items[At]; Items.RemoveAt(At); Chosen = -1; return Out; }
};
static void Heard(bool bWent) { MCSoundManager::PlayPlayer(bWent ? TEXT("item.bundle.insert") : TEXT("item.bundle.insert_fail"), bWent ? 0.8f : 1, bWent ? 0.8f + FMath::FRand() * 0.4f : 1); } static void HeardOut() { MCSoundManager::PlayPlayer(TEXT("item.bundle.remove_one"), 0.8f, 0.8f + FMath::FRand() * 0.4f); }

bool BundleClick(int32 Slot, bool bPrimary, const UMCConnection* Conn) // the main button puts in, the other one takes out; the bundle may be in the hand or in the slot
{
	FStack &Hand = GMCScr.Carried, &There = *MCScreen_GetSlot(Slot); FBundle B(Conn);
	if (bPrimary == (There.Count > 0) && B.Open(Hand))
	{
		if (bPrimary) { FStack Got; if (FitsInside(There)) Got = Take(Slot, There.Count, B.Room(There)); Heard(B.Put(Got)); } else if (B.Items.Num()) { FStack Rest = B.Get(); Rest = Insert(Slot, Rest, Rest.Count); if (Rest.Count > 0) B.Put(Rest); else HeardOut(); } B.Close(Hand); return true;
	}
	if (There.Count <= 0 || !MCScr_IsBundleItem(There.ItemId)) return false; if (bPrimary != (Hand.Count > 0) || !B.Open(There)) { There.Ext.BundleSelected = -1; return false; }
	const bool bMay = MCMenu_MayPickup(Slot) && MCMenu_MayPlace(Slot, There); if (bPrimary) Heard(bMay && B.Put(Hand)); else if (bMay && B.Items.Num()) { HeardOut(); Hand = B.Get(); } B.Close(There); return true;
}
}
