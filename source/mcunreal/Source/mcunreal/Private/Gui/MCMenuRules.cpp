#include "Gui/MCMenuRules.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCMenuShared.h"
#include "Gui/MCStackFacts.h"
#include "Net/MCConnection.h"
#include "Net/MCItemHash.h"
#include "Net/MCRecipeSync.h"

using namespace MCRules;

// ---- stacks ----

void MCMenu_EachPart(const TArray<uint8>& Patch, TFunctionRef<void(int32 Comp, FMCReader& Value)> Do, TArray<int32>* Gone) { const FMCParts P(Patch); if (!Patch.Num() || !P.bOk) return; for (const FMCParts::FPart& Part : P.All) { FMCReader R = Part.Reader(); Do(Part.Id, R); } if (Gone) { Gone->Reset(); Gone->Append(P.Lost); } }
int32 MCMenu_CompId(const TCHAR* Name) { for (int32 I = 0; I < (int32)MCItemIcons::GCompTypeCount; ++I) if (FCString::Stricmp(UTF8_TO_TCHAR(MCItemIcons::GCompTypes[I].Name), Name) == 0) return I; return -1; }
bool MCMenu_PatchValue(const TArray<uint8>& Patch, int32 Comp, TArray<uint8>& Out, bool& bGone) { const FMCParts P(Patch); bGone = false; if (!P.bOk) return false; if (P.Lost.Contains(Comp)) return bGone = true; const FMCParts::FPart* V = P.Find(Comp); if (V) Out = TArray<uint8>(V->Bytes); return V != nullptr; }
bool MCMenu_Has(const FStack& S, int32 Comp)
{
	if (!Full(&S)) return false; if (S.Ext.Patch.Num()) if (const FMCParts P(S); P.bOk) { if (P.Find(Comp)) return true; if (P.Lost.Contains(Comp)) return false; } return MCStackFacts_Kind(MCItemModels::NameOf(S.ItemId)).Contains(Comp);
}
int32 MCMenu_MaxStack(const FStack& S) { if (S.Ext.Patch.Num()) if (const FMCParts P(S); P.bOk) { if (const FMCParts::FPart* V = P.Said(MCC_MAX_STACK_SIZE)) return V->Reader().ReadVarInt(); if (P.Lost.Contains(MCC_MAX_STACK_SIZE)) return 1; } return MCItem_MaxStack(S.ItemId); }
bool MCMenu_SameItem(const FStack& A, const FStack& B) // the parts may come in another order
{
	if (A.Count <= 0 || B.Count <= 0 || A.ItemId != B.ItemId || A.Ext.Patch.Num() != B.Ext.Patch.Num()) return false; if (A.Ext.Patch == B.Ext.Patch) return true;
	FMCHashedPatch P, Q; if (!MCItemHash_Patch(A.Ext.Patch, P) || !MCItemHash_Patch(B.Ext.Patch, Q) || !P.bExact || !Q.bExact) return false; P.Added.Sort(); Q.Added.Sort(); P.Removed.Sort(); Q.Removed.Sort(); return P.Added == Q.Added && P.Removed == Q.Removed;
}
bool MCMenu_Matches(const FStack& A, const FStack& B) { return (A.Count <= 0 && B.Count <= 0) || (A.Count == B.Count && MCMenu_SameItem(A, B)); }

namespace MCRules
{
bool WearsOut(const FStack& S) { return MCMenu_Has(S, MCC_MAX_DAMAGE) && MCMenu_Has(S, MCC_DAMAGE) && !MCMenu_Has(S, MCC_UNBREAKABLE); }
bool Piles(const FStack& S) { return MCMenu_MaxStack(S) > 1 && !(S.Damage > 0 && WearsOut(S)); }
}

bool MCMenu_CostTest(const FStack& Cost, const FStack& S) // a price may name parts that the payment must have
{
	if (S.Count <= 0 || S.ItemId != Cost.ItemId) return false; if (!Cost.Ext.Patch.Num() || Cost.Ext.Patch == S.Ext.Patch) return true; const FMCParts Want(Cost), Have(S); if (!Want.bOk || !Have.bOk) return false;
	for (const FMCParts::FPart& W : Want.All)
	{
		const FMCParts::FPart* H = Have.Find(W.Id); if (!H) { if (W.Bytes.Num() == 1 && !W.Bytes[0] && MCMenu_Has(S, W.Id)) continue; return false; } if (H->Bytes.Num() == W.Bytes.Num() && !FMemory::Memcmp(H->Bytes.GetData(), W.Bytes.GetData(), W.Bytes.Num())) continue; if (!H->Bytes.Num() || !W.Bytes.Num()) return false; // what its kind has by itself is known here only when it is nothing
		const FString Name = UTF8_TO_TCHAR(MCItemIcons::GCompTypes[W.Id].Name); int32 Hw = 0, Hh = 0; bool bW = true, bH = true; FMCReader Rw = W.Reader(), Rh = H->Reader(); if (!MCItemHash_Component(Rw, Name, Hw, bW) || !MCItemHash_Component(Rh, Name, Hh, bH) || !bW || !bH || Hw != Hh) return false;
	}
	return true;
}

// ---- which items a slot takes, as the server says ----
static TMap<FString, TSet<int32>> Groups;
void MCMenu_ReadPropertySets(FMCReader R) { Groups.Reset(); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { FString Name = R.ReadUtf(); Name.RemoveFromStart(TEXT("minecraft:")); TSet<int32>& Ids = Groups.Add(Name); for (int32 K = R.ReadVarInt(); K > 0 && !R.Eof(); --K) Ids.Add(R.ReadVarInt()); } }
bool MCMenu_PropertySet(const TCHAR* Name, int32 ItemId) { const TSet<int32>* Ids = Groups.Find(Name); return Ids && Ids->Contains(ItemId); }

namespace
{
FStack Before[3]; // what lay in the first slots when the result was last worked out, or when the click began
enum EWear : int32 { Nowhere = -1, Feet = 1, Head = 4, OtherHand = 5, Body = 6, Saddle = 7 };

bool Oven() { return GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_BLAST_FURNACE || GMCScr.Kind == MC_SCR_SMOKER; }
bool ArmorSlot(int32 Slot) { return GMCScr.Kind == MC_SCR_INVENTORY && Slot >= 5 && Slot <= 8; } bool MountSlot(int32 Slot) { return GMCScr.Kind == MC_SCR_MOUNT && Slot >= 0 && Slot <= 1; }
int32 OutSlot() // where the result lies
{
	static const TMap<uint8, int32> At = { { MC_SCR_INVENTORY, 0 }, { MC_SCR_CRAFTING, 0 }, { MC_SCR_STONECUTTER, 1 }, { MC_SCR_FURNACE, 2 }, { MC_SCR_BLAST_FURNACE, 2 }, { MC_SCR_SMOKER, 2 }, { MC_SCR_MERCHANT, 2 }, { MC_SCR_GRINDSTONE, 2 }, { MC_SCR_ANVIL, 2 }, { MC_SCR_CARTOGRAPHY, 2 }, { MC_SCR_SMITHING, 3 }, { MC_SCR_LOOM, 3 }, { MC_SCR_CRAFTER, 45 } }; const int32* I = At.Find(GMCScr.Kind); return I ? *I : -1;
}
FString TypeOf(const FMCEntityRecord* E) { if (!E) return TEXT("player"); FString T = E->TypeName; T.RemoveFromStart(TEXT("minecraft:")); return T; }

EWear WornAt(const FStack& S, const FMCEntityRecord* Who, bool& bMay) // where it is worn, and whether Who may; null: the player
{
	bMay = true; if (!MCMenu_Has(S, MCC_EQUIPPABLE)) return Nowhere; static const int32 Player = [] { for (int32 I = 0; I < 1024; ++I) if (const char* N = MCEntityTypes::ResolveEntityTypeName(I)) { FString T(N); T.RemoveFromStart(TEXT("minecraft:")); if (T == TEXT("player")) return I; } return -1; }(); const int32 Type = Who ? Who->TypeNetId : Player; const TCHAR* const Kinds = TEXT("minecraft:entity_type");
	const FMCParts P(S); if (const FMCParts::FPart* V = P.bOk ? P.Said(MCC_EQUIPPABLE) : nullptr)
	{
		FMCReader R = V->Reader(); const EWear At = (EWear)R.ReadVarInt(); if (R.ReadBool() && !R.ReadVarInt()) { R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); } for (int32 I = 0; I < 2; ++I) if (R.ReadBool()) R.ReadUtf(); if (!R.ReadBool()) return At; // its sound, its looks, then for whom
		const int32 N = R.ReadVarInt(); if (!N) bMay = GMCTags.Has(Kinds, R.ReadUtf(), Type); else { bMay = false; for (int32 I = 1; I < N; ++I) bMay |= R.ReadVarInt() == Type; } return At;
	}
	const FString& Name = MCItemModels::NameOf(S.ItemId); for (const auto& E : MCMenuRulesGen::GEquip) if (Name == UTF8_TO_TCHAR(E.Item)) { FString For = UTF8_TO_TCHAR(E.Allowed); if (For.RemoveFromStart(TEXT("#"))) bMay = GMCTags.Has(Kinds, TEXT("minecraft:") + For, Type); else if (!For.IsEmpty()) { TArray<FString> All; For.ParseIntoArray(All, TEXT(",")); bMay = All.Contains(TypeOf(Who)); } return (EWear)E.Slot; } return Nowhere;
}
bool MountTakes(const FStack& S, EWear At) // some animals must be grown up
{
	const FMCEntityRecord* E = GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(GMCScr.MountEntityId) : nullptr; bool bMay = false; if (!E || WornAt(S, E, bMay) != At || !bMay) return false; const FString T = TypeOf(E); static const TSet<FString> Pack = { TEXT("donkey"), TEXT("mule"), TEXT("camel"), TEXT("camel_husk") }; return !(T.EndsWith(TEXT("nautilus")) || (At == Saddle && Pack.Contains(T))) || (E->Health() > 0 && !MCEntity_IsBaby(*E, T));
}
}

bool MCMenu_MayPlace(int32 Slot, const FStack& S)
{
	if (Slot == OutSlot()) return false; const auto Group = [&S](const TCHAR* Name) { return MCMenu_PropertySet(Name, S.ItemId); }; const auto Has = [&S](int32 Part) { return MCMenu_Has(S, Part); };
	switch (GMCScr.Kind)
	{
	case MC_SCR_INVENTORY: { bool bMay; return !ArmorSlot(Slot) || (WornAt(S, nullptr, bMay) == 9 - Slot && bMay); } case MC_SCR_MOUNT: return !MountSlot(Slot) || MountTakes(S, Slot ? Body : Saddle);
	case MC_SCR_FURNACE: case MC_SCR_BLAST_FURNACE: case MC_SCR_SMOKER: return Slot != 1 || Has(MCC_COOKING_FUEL) || Is(S, TEXT("bucket"));
	case MC_SCR_BREWING: return Slot < 3 ? Group(TEXT("brewing_input")) || Tagged(S, TEXT("brewing_potion_inputs")) : Slot == 3 ? Group(TEXT("brewing_reagent")) : Slot > 4 || Has(MCC_BREWING_FUEL);
	case MC_SCR_SHULKER: return Slot > 26 || FitsInside(S); case MC_SCR_CRAFTER: return Slot > 8 || Data(Slot) != 1; case MC_SCR_ENCHANT: return Slot != 1 || Is(S, TEXT("lapis_lazuli")); case MC_SCR_BEACON: return Slot != 0 || Tagged(S, TEXT("beacon_payment_items"));
	case MC_SCR_GRINDSTONE: return Slot > 1 || WearsOut(S) || Enchanted(S, MCC_ENCHANTMENTS) || Enchanted(S, MCC_STORED_ENCHANTMENTS); case MC_SCR_SMITHING: { static const TCHAR* const Parts[] = { TEXT("smithing_template"), TEXT("smithing_base"), TEXT("smithing_addition") }; return Slot < 0 || Slot > 2 || Group(Parts[Slot]); }
	case MC_SCR_LOOM: return Slot == 0 ? MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("_banner")) : Slot == 1 ? Tagged(S, TEXT("loom_dyes")) && Has(MCC_DYE) : Slot != 2 || (Tagged(S, TEXT("loom_patterns")) && Has(MCC_PROVIDES_BANNER_PATTERNS));
	case MC_SCR_CARTOGRAPHY: return Slot == 0 ? Has(MCC_MAP_ID) : Slot != 1 || Is(S, TEXT("paper")) || Is(S, TEXT("map")) || Is(S, TEXT("glass_pane")); default: return true;
	}
}
bool MCMenu_MayPickup(int32 Slot)
{
	const FStack* S = MCScreen_GetSlot(Slot); if (!S) return false; if (ArmorSlot(Slot) || MountSlot(Slot)) return Creative() || !HeldByCurse(*S); if (Slot != OutSlot()) return true;
	switch (GMCScr.Kind) { case MC_SCR_ANVIL: { const int32 Cost = Data(0); return Cost > 0 && (Creative() || GMCHudState.XpLevel >= Cost); } case MC_SCR_CRAFTER: return false; case MC_SCR_MERCHANT: return Offer() != nullptr; default: return true; }
}
int32 MCMenu_SlotMax(int32 Slot, const FStack& S)
{
	const uint8 K = GMCScr.Kind; return ArmorSlot(Slot) || MountSlot(Slot) || (K == MC_SCR_BREWING && Slot < 3) || (Slot == 0 && (K == MC_SCR_ENCHANT || K == MC_SCR_BEACON)) || (Slot == 1 && Oven() && Is(S, TEXT("bucket"))) ? 1 : FMath::Min(MCMenu_MaxStack(S), 99);
}
bool MCMenu_CanTakeForPickAll(int32 Slot) { static const TSet<uint8> NotResult = { MC_SCR_INVENTORY, MC_SCR_CRAFTING, MC_SCR_SMITHING, MC_SCR_CARTOGRAPHY, MC_SCR_STONECUTTER }; return GMCScr.Kind != MC_SCR_MERCHANT && !(NotResult.Contains(GMCScr.Kind) && Slot == OutSlot()); }

bool MCMenu_MoveItemStackTo(FStack& S, int32 From, int32 To, bool bBack) // first onto what is like it, then into the first free slot
{
	const int32 Was = S.Count; const auto Each = [&](auto Do) { for (int32 K = From; K < To && S.Count > 0; ++K) if (const int32 I = bBack ? From + To - 1 - K : K; FStack* T = MCScreen_GetSlot(I)) if (Do(I, *T)) return; };
	if (Piles(S)) Each([&S](int32 I, FStack& T) { if (Full(&T) && MCMenu_SameItem(S, T)) if (const int32 N = FMath::Min(S.Count, MCMenu_SlotMax(I, T) - T.Count); N > 0) { T.Count += N; S.Count -= N; } return false; });
	Each([&S](int32 I, FStack& T) { if (T.Count > 0 || !MCMenu_MayPlace(I, S)) return false; const int32 N = FMath::Min(S.Count, MCMenu_SlotMax(I, S)); T = S; T.Count = N; S.Count -= N; return true; }); return S.Count != Was;
}

// ---- results ----

static void ShowAnvil() { const FAnvil A = Anvil(In(0), In(1)); if (FStack* Out = MCScreen_GetSlot(2)) *Out = A.Out; Data(0) = (int16)FMath::Min(A.Cost, (int32)MAX_int16); }
void MCMenu_AnvilNamed() { if (GMCScr.Kind == MC_SCR_ANVIL) ShowAnvil(); }
void MCMenu_ButtonResult()
{
	FStack* Out = MCScreen_GetSlot(OutSlot()); if (!Out) return; if (GMCScr.Kind == MC_SCR_STONECUTTER) *Out = Cut(In(0), Data(0)); else if (GMCScr.Kind == MC_SCR_LOOM) if (const TArray<FString> All = Patterns(In(0), In(1), In(2)); All.IsValidIndex(Data(0))) *Out = Weave(In(0), In(1), All[Data(0)]);
}
void MCMenu_SlotsChanged()
{
	const int32 At = OutSlot(); FStack* Out = MCScreen_GetSlot(At); if (!Out) return; bool bNew = false; for (int32 I = 0; I < FMath::Min(At, 3); ++I) bNew |= !MCMenu_Matches(In(I), Before[I]); const bool bTwo = In(0).Count > 0 && In(1).Count > 0;
	switch (GMCScr.Kind)
	{
	case MC_SCR_ANVIL: if (bNew) ShowAnvil(); break; case MC_SCR_GRINDSTONE: if (bNew) *Out = Grind(In(0), In(1)); break; case MC_SCR_SMITHING: if (bNew) *Out = FStack(); break; case MC_SCR_CARTOGRAPHY: if (!bTwo) *Out = FStack(); break; // these two only the server knows
	case MC_SCR_STONECUTTER: if (In(0).ItemId != Before[0].ItemId) { Data(0) = -1; *Out = FStack(); Before[0] = In(0); } else if (Out->Count <= 0 && In(0).Count > 0) if (const auto* All = GMCScr.ContainerData.Find(GMCScr.ContainerId); All && All->Contains(0)) *Out = Cut(In(0), Data(0)); break; // one was taken, the next one is there
	case MC_SCR_LOOM: if (!bNew) break; if (!bTwo) { *Out = FStack(); Data(0) = -1; } else { const TArray<FString> Was = Patterns(Before[0], Before[1], Before[2]), Now = Patterns(In(0), In(1), In(2)); int16& Which = Data(0); Which = (int16)(Now.Num() == 1 ? 0 : Was.IsValidIndex(Which) ? Now.IndexOfByKey(Was[Which]) : -1); if (Layers(In(0)) >= 6) Which = -1; *Out = Which >= 0 ? Weave(In(0), In(1), Now[Which]) : FStack(); } break; // the chosen pattern stays chosen
	case MC_SCR_MERCHANT: if (GMCScr.MerchantOffers.Num()) { const FMCScrMerchantOffer* O = Offer(); *Out = O && !O->bOutOfStock ? O->Result : FStack(); } break; default: break;
	}
	if (bNew) for (int32 I = 0; I < 3; ++I) Before[I] = In(I);
}

// ---- taking and laying down ----
namespace
{
bool IntoBag(FStack S) // as if picked up; false: there is no room
{
	const auto Bag = [](int32 I) -> FStack& { return GMCHudState.Inventory[I == 40 ? 45 : I < 9 ? 36 + I : I]; }; const auto FirstFree = [&Bag] { for (int32 I = 0; I < 36; ++I) if (Bag(I).Count <= 0) return I; return -1; }; if (S.Damage > 0 && WearsOut(S)) { const int32 I = FirstFree(); if (I >= 0) Bag(I) = S; return I >= 0 || Creative(); }
	const int32 Was = S.Count, Most = MCMenu_MaxStack(S); const bool bPiles = Piles(S); const auto Fits = [&](int32 I) { return bPiles && Bag(I).Count < Most && MCMenu_SameItem(Bag(I), S); }; // the slot in the hand, the other hand, then in order
	while (S.Count > 0) { int32 To = -1; for (int32 K = -2; K < 36 && To < 0; ++K) if (const int32 I = K == -2 ? GMCHudState.SelectedSlot : K == -1 ? 40 : K; Fits(I)) To = I; if (To < 0) To = FirstFree(); if (To < 0) break; const int32 Has = FMath::Max(Bag(To).Count, 0), N = FMath::Min(S.Count, Most - Has); Bag(To) = S; Bag(To).Count = Has + N; S.Count -= N; } return S.Count < Was || Creative();
}
void Taken(int32 Slot) // a result was taken: what it was made of is used up
{
	if (Slot != OutSlot()) return; const auto OneEach = [](int32 From, int32 To) { for (int32 I = From; I <= To; ++I) Less(I, 1); };
	switch (GMCScr.Kind)
	{
	case MC_SCR_INVENTORY: case MC_SCR_CRAFTING: for (int32 I = 1, Last = GMCScr.Kind == MC_SCR_CRAFTING ? 9 : 4; I <= Last; ++I) if (Full(I)) { FStack& S = *MCScreen_GetSlot(I); FStack Rest; Rest.ItemId = MCItem_Remainder(S.ItemId); Less(I, 1); if (Rest.ItemId < 0) continue; Rest.Count = 1; if (S.Count <= 0) S = Rest; else if (MCMenu_SameItem(S, Rest)) ++S.Count; else IntoBag(Rest); } break; // buckets come back empty
	case MC_SCR_SMITHING: OneEach(0, 2); break; case MC_SCR_CARTOGRAPHY: case MC_SCR_LOOM: OneEach(0, 1); break; case MC_SCR_STONECUTTER: OneEach(0, 0); break; case MC_SCR_GRINDSTONE: Clear(0); Clear(1); break;
	case MC_SCR_ANVIL: { if (!Creative()) GMCHudState.XpLevel = FMath::Max(GMCHudState.XpLevel - Data(0), 0); const FAnvil A = Anvil(In(0), In(1)); if (A.Used && In(1).Count > A.Used) Less(1, A.Used); else if (A.Used || !A.bOnlyName) Clear(1); Data(0) = 0; Clear(0); break; }
	case MC_SCR_MERCHANT: if (FMCScrMerchantOffer* O = Offer()) { const int32 First = Pays(*O, In(0), In(1)) ? 0 : Pays(*O, In(1), In(0)) ? 1 : -1; if (First >= 0) { Less(First, MCMenu_Price(*O)); if (O->bHasCostB) Less(1 - First, O->CostB.Count); O->bOutOfStock = ++O->Uses >= O->MaxUses; } GMCScr.MerchantVillagerXp += O->Xp; } break; default: break;
	}
	MCMenu_SlotsChanged();
}
bool Lift(int32 Slot, int32 Amount, int32 AtMost, FStack& Got) { FStack* S = MCScreen_GetSlot(Slot); if (!Full(S) || !MCMenu_MayPickup(Slot) || (AtMost < S->Count && !MCMenu_MayPlace(Slot, *S))) return false; Got = Split(*S, FMath::Max(FMath::Min(Amount, AtMost), 0)); return Got.Count > 0; } // a result comes whole or not at all
}
namespace MCRules
{
FStack Take(int32 Slot, int32 Amount, int32 AtMost) { FStack Got; if (!Lift(Slot, Amount, AtMost, Got)) return FStack(); Taken(Slot); return Got; }
FStack Insert(int32 Slot, FStack S, int32 Amount) // gives back what does not fit
{
	FStack* To = MCScreen_GetSlot(Slot); if (S.Count <= 0 || !To || !MCMenu_MayPlace(Slot, S)) return S; const int32 Has = FMath::Max(To->Count, 0), N = FMath::Min(FMath::Min(Amount, S.Count), MCMenu_SlotMax(Slot, S) - Has); if (N <= 0) return S; if (!Has) *To = Split(S, N); else if (MCMenu_SameItem(*To, S)) { To->Count += N; S.Count -= N; Tidy(S); } return S;
}
}

// ---- where a click with shift sends a stack: a table for each kind of container ----
namespace
{
enum class EWhen : uint8 { Always, Takes, Room, Free, Single, Smelts, Burns, Cuts }; // the first of the places takes it; one of them would take it and is empty; one of them is empty; the same for a stack of one; by what the item is good for
struct FRoute { EWhen When; int32 From, To; }; struct FPlan { int32 Own, Last; TArray<FRoute> Routes; }; // Own: how many slots it has before those of the player; Last: the slot that fills the player from the end of the hotbar, -1: all do

FPlan PlanNow()
{
	using E = EWhen; static const FPlan Bakes{ 3, 2, { { E::Smelts, 0, 1 }, { E::Burns, 1, 2 } } }; static const TMap<uint8, FPlan> Known = {
		{ MC_SCR_INVENTORY, { 9, 0, {} } }, { MC_SCR_CRAFTING, { 10, 0, {} } }, { MC_SCR_FURNACE, Bakes }, { MC_SCR_BLAST_FURNACE, Bakes }, { MC_SCR_SMOKER, Bakes }, { MC_SCR_MERCHANT, { 3, 2, {} } }, { MC_SCR_ENCHANT, { 2, -1, {} } }, { MC_SCR_BREWING, { 5, -1, { { E::Takes, 3, 4 }, { E::Takes, 0, 3 } } } },
		{ MC_SCR_ANVIL, { 3, 2, { { E::Always, 0, 2 } } } }, { MC_SCR_SMITHING, { 4, 3, { { E::Room, 0, 3 } } } }, { MC_SCR_GRINDSTONE, { 3, 2, { { E::Free, 0, 2 } } } }, { MC_SCR_STONECUTTER, { 2, 1, { { E::Cuts, 0, 1 } } } }, { MC_SCR_LOOM, { 4, 3, { { E::Takes, 0, 1 }, { E::Takes, 1, 2 }, { E::Takes, 2, 3 } } } },
		{ MC_SCR_CARTOGRAPHY, { 3, 2, { { E::Takes, 0, 1 }, { E::Takes, 1, 2 } } } }, { MC_SCR_BEACON, { 1, -1, { { E::Single, 0, 1 } } } } };
	if (const FPlan* P = Known.Find(GMCScr.Kind)) return *P; const int32 Half = MCScreen_MenuHalfCount(); return GMCScr.Kind == MC_SCR_MOUNT ? FPlan{ Half, -1, { { E::Room, 1, 2 }, { E::Room, 0, 1 } } } : FPlan{ Half, -1, { { E::Always, 0, Half } } };
}
bool Good(const FRoute& R, const FStack& S)
{
	const auto Any = [&R](auto Test) { for (int32 I = R.From; I < R.To; ++I) if (Test(I)) return true; return false; }; const auto Room = [&S](int32 I) { return MCMenu_MayPlace(I, S) && !Full(I); };
	switch (R.When)
	{
	case EWhen::Takes: return MCMenu_MayPlace(R.From, S); case EWhen::Room: return Any(Room); case EWhen::Free: return Any([](int32 I) { return !Full(I); }); case EWhen::Single: return S.Count == 1 && Any(Room); case EWhen::Burns: return MCMenu_Has(S, MCC_COOKING_FUEL); case EWhen::Cuts: return FMCRecipeSync::StonecutterFor(S.ItemId).Num() > 0;
	case EWhen::Smelts: return MCMenu_PropertySet(GMCScr.Kind == MC_SCR_BLAST_FURNACE ? TEXT("blast_furnace_input") : GMCScr.Kind == MC_SCR_SMOKER ? TEXT("smoker_input") : TEXT("furnace_input"), S.ItemId); default: return true;
	}
}
FStack SendOver(int32 I) // gives what the slot held if something moved
{
	if (!Full(I)) return FStack(); FStack& S = *MCScreen_GetSlot(I); const FStack Was = S; const FPlan Plan = PlanNow(); const int32 Own = Plan.Own, Bar = Own + 27; const bool bFuel = GMCScr.Kind == MC_SCR_BREWING && MCMenu_Has(Was, MCC_BREWING_FUEL);
	const auto Into = [&S](int32 From, int32 To, bool bBack = false) { return MCMenu_MoveItemStackTo(S, From, To, bBack); }; const auto Aside = [&] { return I < Bar ? Into(Bar, Bar + 9) : Into(Own, Bar); }; // Aside: between bag and hotbar
	const auto Go = [&]() -> bool
	{
		if (I < Own) return Into(Own, Own + 36, Plan.Last < 0 || I == Plan.Last); if (bFuel) return !Into(4, 5) && (!MCMenu_MayPlace(3, S) || Into(3, 4)); for (const FRoute& R : Plan.Routes) if (Good(R, S)) return Into(R.From, R.To);
		switch (GMCScr.Kind)
		{
		case MC_SCR_INVENTORY: { bool bMay; const EWear At = WornAt(Was, nullptr, bMay); const int32 To = At >= Feet && At <= Head ? 9 - At : At == OtherHand ? 45 : -1; return To >= 0 && !Full(To) ? Into(To, To + 1) : I == 45 ? Into(9, 45) : Aside(); }
		case MC_SCR_CRAFTING: return Into(1, 10) || Aside(); case MC_SCR_ENCHANT: if (MCMenu_MayPlace(1, S)) return Into(1, 2, true); if (Full(0)) return false; *MCScreen_GetSlot(0) = Split(S, 1); return true; // one thing at a time
		case MC_SCR_MOUNT: if (Own > 2 && Into(2, Own)) return true; Aside(); return false; default: return Aside();
		}
	};
	const bool bWent = Go(); Tidy(S); if (!bWent || S.Count == Was.Count) return FStack(); Taken(I); return Was;
}

// ---- a click, by its kind ----
struct FClick { int32 Slot, Button; UMCConnection* Conn; FStack* At; FStack& Hand; bool Two() const { return Button == 0 || Button == 1; } }; // At: null beside the slots
bool Dropped(const FClick& K) { if (K.Slot != -999) return false; if (K.Hand.Count > 0) Split(K.Hand, K.Button ? 1 : K.Hand.Count); return true; } // a click beside the window throws what the hand holds

void ClickPlain(const FClick& K)
{
	if (!K.Two() || Dropped(K) || !K.At || BundleClick(K.Slot, !K.Button, K.Conn)) return; const FStack There = *K.At; FStack& Hand = K.Hand; const int32 Give = K.Button ? 1 : Hand.Count; FStack Got; if (There.Count <= 0) { if (Hand.Count > 0) Hand = Insert(K.Slot, Hand, Give); return; } if (!MCMenu_MayPickup(K.Slot)) return;
	if (Hand.Count <= 0) { if (Lift(K.Slot, K.Button ? (There.Count + 1) / 2 : There.Count, MAX_int32, Got)) { Hand = Got; Taken(K.Slot); } return; } const bool bSame = MCMenu_SameItem(There, Hand);
	if (!MCMenu_MayPlace(K.Slot, Hand)) { if (bSame && Lift(K.Slot, There.Count, MCMenu_MaxStack(Hand) - Hand.Count, Got)) { Hand.Count += Got.Count; Taken(K.Slot); } } // a result: more of it into the hand
	else if (bSame) Hand = Insert(K.Slot, Hand, Give); else if (Hand.Count <= MCMenu_SlotMax(K.Slot, Hand)) { *K.At = Hand; Hand = There; }
}
void ClickShift(const FClick& K) { if (!K.Two() || Dropped(K) || !K.At || !MCMenu_MayPickup(K.Slot)) return; FStack Went; do Went = SendOver(K.Slot); while (Went.Count > 0 && K.At->Count > 0 && K.At->ItemId == Went.ItemId); }
void ClickNumber(const FClick& K) // changes places with a slot of the hotbar or the other hand
{
	if (!K.At || !((K.Button >= 0 && K.Button < 9) || K.Button == 40)) return; FStack& Mine = GMCHudState.Inventory[K.Button == 40 ? 45 : 36 + K.Button]; const FStack Give = Mine, There = *K.At; const bool bTakes = There.Count > 0; if (bTakes && !MCMenu_MayPickup(K.Slot)) return;
	if (Give.Count <= 0) { if (bTakes) { Mine = There; Clear(K.Slot); Taken(K.Slot); } return; } if (!MCMenu_MayPlace(K.Slot, Give)) return;
	const int32 Most = MCMenu_SlotMax(K.Slot, Give); const bool bAll = Give.Count <= Most; if (bAll) { Mine = There; Tidy(Mine); *K.At = Give; } else *K.At = Split(Mine, Most); if (bTakes) { Taken(K.Slot); if (!bAll) IntoBag(There); }
}
void ClickCopy(const FClick& K) { if (K.At && K.At->Count > 0 && K.Hand.Count <= 0 && K.Conn->IsInstabuild()) { K.Hand = *K.At; K.Hand.Count = MCMenu_MaxStack(K.Hand); } }
void ClickThrow(const FClick& K) { if (!K.At || K.Hand.Count > 0) return; const int32 N = K.Button ? K.At->Count : 1; FStack Got; do Got = Take(K.Slot, N, MAX_int32); while (K.Button == 1 && Got.Count > 0 && K.At->Count > 0 && K.At->ItemId == Got.ItemId); }
void ShareOut(const FClick& K) // the hand among the slots it was dragged over
{
	const FStack All = K.Hand; const TArray<int32>& Over = GMCScr.QuickCraftMenuSlots; const int32 How = GMCScr.QuickCraftMenuType, Each = MCScreen_QuickCraftPlaceCount(Over.Num(), How, All); int32 Left = All.Count; if (!Over.Num() || (How != 2 && All.Count < Over.Num())) return;
	for (const int32 I : Over) if (FStack* T = MCScreen_GetSlot(I); T && MCScreen_CanItemQuickReplace(I, All, true) && MCMenu_MayPlace(I, All)) { const int32 Has = FMath::Max(T->Count, 0), Now = FMath::Min(Each + Has, MCMenu_SlotMax(I, All)); Left -= Now - Has; *T = All; T->Count = Now; } K.Hand.Count = Left; Tidy(K.Hand);
}
void ClickDrag(const FClick& K) // 0 begins, 1 adds a slot, 2 ends; anything out of turn stops it
{
	FMCScreenState& S = GMCScr; const int32 Was = S.QuickCraftMenuStatus, Now = K.Button & 3, How = K.Button >> 2 & 3; TArray<int32>& Over = S.QuickCraftMenuSlots; S.QuickCraftMenuStatus = Now; if (K.Hand.Count > 0 && (Now == Was || (Was == 1 && Now == 2)))
	{
		if (Now == 0 && (How < 2 || (How == 2 && K.Conn->IsInstabuild()))) { S.QuickCraftMenuStatus = 1; S.QuickCraftMenuType = How; Over.Reset(); return; }
		if (Now == 1) { if (K.At && MCScreen_CanItemQuickReplace(K.Slot, K.Hand, true) && MCMenu_MayPlace(K.Slot, K.Hand) && (S.QuickCraftMenuType == 2 || K.Hand.Count > Over.Num())) Over.AddUnique(K.Slot); return; }
		if (Now == 2) { if (Over.Num() == 1) { const int32 Only = Over[0], Type = S.QuickCraftMenuType; MCScreen_QuickCraftMenuReset(); return MCMenu_DoClick(Only, Type, 0, K.Conn); } ShareOut(K); }
	}
	MCScreen_QuickCraftMenuReset();
}
void ClickGather(const FClick& K) // a double click: the same item from everywhere, full stacks last
{
	FStack& Hand = K.Hand; if (!K.At || Hand.Count <= 0 || (K.At->Count > 0 && MCMenu_MayPickup(K.Slot))) return; const int32 Most = MCMenu_MaxStack(Hand), N = MCScreen_SlotCount();
	for (int32 At = 0; At < N * 2 && Hand.Count < Most; ++At) { const int32 I = K.Button ? N - 1 - At % N : At % N; if (Full(I) && (At >= N || In(I).Count != Most) && MCScreen_CanItemQuickReplace(I, Hand, true) && MCMenu_MayPickup(I) && MCMenu_CanTakeForPickAll(I)) Hand.Count += Take(I, In(I).Count, Most - Hand.Count).Count; }
}
}

void MCMenu_DoClick(int32 Slot, int32 Button, int32 Input, UMCConnection* Conn)
{
	if (Slot >= MCScreen_SlotCount()) return; for (int32 I = 0; I < 3; ++I) Before[I] = In(I); static void (* const Kinds[])(const FClick&) = { ClickPlain, ClickShift, ClickNumber, ClickCopy, ClickThrow, ClickDrag, ClickGather }; const FClick K{ Slot, Button, Conn, Slot >= 0 ? MCScreen_GetSlot(Slot) : nullptr, GMCScr.Carried };
	if (Input != 5 && GMCScr.QuickCraftMenuStatus) MCScreen_QuickCraftMenuReset(); else if (Input >= 0 && Input < UE_ARRAY_COUNT(Kinds)) Kinds[Input](K); MCMenu_SlotsChanged();
}
