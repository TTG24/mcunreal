// MCMenuShared.h: what the rules of the containers share among themselves (MCMenuRules, MCMenuResults, MCBundles); nobody else needs it.
#pragma once

#include "Gui/MCMenuKinds.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCParts.h"
#include "Gui/MCScreen.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

namespace MCRules
{
using FStack = FMCHudState::FSlot;
inline bool Full(const FStack* S) { return S && S->Count > 0 && S->ItemId >= 0; } inline bool Full(int32 Slot) { return Full(MCScreen_GetSlot(Slot)); }
inline const FStack& In(int32 Slot) { static const FStack None; const FStack* S = MCScreen_GetSlot(Slot); return S ? *S : None; }                    // never null
inline bool Is(const FStack& S, const TCHAR* Name) { return S.Count > 0 && MCItemModels::NameOf(S.ItemId) == Name; } inline bool Tagged(const FStack& S, const TCHAR* Tag) { return S.Count > 0 && GMCTags.Has(TEXT("minecraft:item"), FString(TEXT("minecraft:")) + Tag, S.ItemId); }
inline bool Creative() { return GMCScr.Conn && GMCScr.Conn->IsInstabuild(); } inline int16& Data(int32 Id) { return GMCScr.ContainerData.FindOrAdd(GMCScr.ContainerId).FindOrAdd(Id); }
inline void Tidy(FStack& S) { if (S.Count <= 0) S = FStack(); } inline FStack Split(FStack& S, int32 N) { FStack Out = S; Out.Count = FMath::Min(N, S.Count); S.Count -= Out.Count; Tidy(S); Tidy(Out); return Out; }
inline void Less(int32 Slot, int32 N) { if (FStack* S = MCScreen_GetSlot(Slot)) { S->Count -= N; Tidy(*S); } } inline void Clear(int32 Slot) { if (FStack* S = MCScreen_GetSlot(Slot)) *S = FStack(); }
inline bool FitsInside(const FStack& S) { return !MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("shulker_box")); }                                      // boxes go into no box and no bundle
bool WearsOut(const FStack& S); bool Piles(const FStack& S); bool Enchanted(const FStack& S, int32 Part); bool HeldByCurse(const FStack& S);              // Piles: more of the same can lie on it; HeldByCurse: what is worn does not come off
FStack Build(int32 Item, int32 Count, const FMCParts& Parts);

FStack Take(int32 Slot, int32 Amount, int32 AtMost); FStack Insert(int32 Slot, FStack S, int32 Amount); bool BundleClick(int32 Slot, bool bPrimary, const UMCConnection* Conn);

// ---- what comes out ----
struct FAnvil { FStack Out; int32 Cost = 0, Used = 0; bool bOnlyName = false; }; FAnvil Anvil(const FStack& Thing, const FStack& With); FStack Grind(const FStack& A, const FStack& B);
TArray<FString> Patterns(const FStack& Banner, const FStack& Dye, const FStack& Pattern); FStack Weave(const FStack& Banner, const FStack& Dye, const FString& Pattern); int32 Layers(const FStack& Banner); FStack Cut(const FStack& S, int32 Which);
bool Pays(const FMCScrMerchantOffer& O, const FStack& A, const FStack& B); FMCScrMerchantOffer* Offer();                                                   // Offer: the one that the two payments are good for
}
