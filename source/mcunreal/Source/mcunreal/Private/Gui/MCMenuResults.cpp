// MCMenuResults.cpp: what anvil, grindstone, loom, stonecutter and traders give for what lies in them. The client works it out as well, so that it is there at once.
#include "Generated/MCItemIcons.generated.h"
#include "Net/MCMods.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCItemProps.h"
#include "Gui/MCMenuShared.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTooltip.h"
#include "Net/MCRecipeSync.h"
#include "Net/MCStacks.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // Net/MCPlayPlayer.cpp

namespace MCRules
{
FStack Build(int32 Item, int32 Count, const FMCParts& Parts) { FStack S; return MCConnection_StackFromPatch(GMCScr.Conn, Item, Count, Parts.Write(), S) ? S : FStack(); }
static const TArray<TPair<FString, FNbtTag>>* Registry(const TCHAR* Name) { const auto* All = GMCScr.Conn ? GMCScr.Conn->EntityStore.Registries : nullptr; return All ? All->Find(Name) : nullptr; }

// ---- groups: "#a group", one name, or several ----
static bool Named(FString Entry, const TCHAR* Of, int32 Id, const FString& Name) { const bool bGroup = Entry.RemoveFromStart(TEXT("#")); if (Entry.IsEmpty()) return false; if (!Entry.Contains(TEXT(":"))) Entry = TEXT("minecraft:") + Entry; return bGroup ? GMCTags.Has(Of, Entry, Id) : Entry == Name; }
static bool Named(const FNbtTag* T, const TCHAR* Of, int32 Id, const FString& Name) { return T && (T->Type == ENbtType::String ? Named(T->Str, Of, Id, Name) : T->List.ContainsByPredicate([&](const TUniquePtr<FNbtTag>& E) { return E && E->Type == ENbtType::String && Named(E->Str, Of, Id, Name); })); }
static FString NameOf(const FStack& S) { return TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId); }

// ---- enchantments ----
struct FEnchant // as the server describes it, or as the game has it
{
	int32 Id; FString Name; const FNbtTag* Sent = nullptr; const MCMenuRulesGen::FEnchant* Own = nullptr;
	explicit FEnchant(int32 InId) : Id(InId), Name(MCEntity_RegistryName(TEXT("minecraft:enchantment"), InId))
	{
		if (!Name.Contains(TEXT(":"))) Name = TEXT("minecraft:") + Name; if (const auto* All = Registry(TEXT("minecraft:enchantment")); All && All->IsValidIndex(Id) && (*All)[Id].Value.Type == ENbtType::Compound) { Sent = &(*All)[Id].Value; return; } for (const auto& G : MCMenuRulesGen::GEnchants) if (Name.Mid(10) == UTF8_TO_TCHAR(G.Name)) Own = &G;
	}
	int32 Number(const TCHAR* K, int32 Else) const { const FNbtTag* T = Sent->Find(K); return !T ? Else : T->Type == ENbtType::Int ? T->I : T->Type == ENbtType::Byte ? T->B : T->Type == ENbtType::Short ? T->S : Else; }
	int32 Highest() const { return Sent ? Number(TEXT("max_level"), 1) : Own ? Own->MaxLevel : 255; } int32 Fee() const { return Sent ? Number(TEXT("anvil_cost"), 0) : Own ? Own->AnvilCost : 0; }
	bool Fits(const FStack& S) const { const TCHAR* const Of = TEXT("minecraft:item"); return Sent ? Named(Sent->Find(TEXT("supported_items")), Of, S.ItemId, NameOf(S)) : Own && Named(FString(UTF8_TO_TCHAR(Own->Supported)), Of, S.ItemId, NameOf(S)); }
	bool Bars(const FEnchant& O) const { const TCHAR* const Of = TEXT("minecraft:enchantment"); return Sent ? Named(Sent->Find(TEXT("exclusive_set")), Of, O.Id, O.Name) : Own && Named(FString(UTF8_TO_TCHAR(Own->Exclusive)), Of, O.Id, O.Name); }
	bool Clings() const { const FNbtTag* Does = Sent ? Sent->Find(TEXT("effects")) : nullptr; return Sent ? Does && Does->Find(TEXT("minecraft:prevent_armor_change")) : Own && Own->bPreventArmorChange; } // its curse keeps worn things on
};
static bool Curse(int32 Id) { return GMCTags.Has(TEXT("minecraft:enchantment"), TEXT("minecraft:curse"), Id); }

struct FLevels // which enchantments, how strong
{
	TArray<TPair<int32, int32>> All; static int32 PartOf(const FStack& S) { return Is(S, TEXT("enchanted_book")) ? MCC_STORED_ENCHANTMENTS : MCC_ENCHANTMENTS; }
	FLevels(const FStack& S, int32 Part) { if (S.Count <= 0) return; const FMCParts P(S); if (const FMCParts::FPart* V = P.bOk ? P.Said(Part) : nullptr) { FMCReader R = V->Reader(); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { const int32 Id = R.ReadVarInt(), Level = R.ReadVarInt(); All.Emplace(Id, Level); } } } explicit FLevels(const FStack& S) : FLevels(S, PartOf(S)) {}
	int32 Of(int32 Id) const { const auto* E = All.FindByPredicate([Id](const auto& X) { return X.Key == Id; }); return E ? E->Value : 0; } void Set(int32 Id, int32 Level) { Level = FMath::Min(Level, 255); if (auto* E = All.FindByPredicate([Id](const auto& X) { return X.Key == Id; })) E->Value = Level; else All.Emplace(Id, Level); }
	void Into(FMCParts& P, int32 Part) const { if (!All.Num()) { P.Usual(Part); return; } FMCWriter W; W.WriteVarInt(All.Num()); for (const auto& E : All) { W.WriteVarInt(E.Key); W.WriteVarInt(E.Value); } P.Put(Part, MoveTemp(W.Data)); }
};
bool Enchanted(const FStack& S, int32 Part) { return S.Ext.Patch.Num() && FLevels(S, Part).All.Num(); }
bool HeldByCurse(const FStack& S) { if (S.Ext.Patch.Num()) for (const auto& E : FLevels(S, MCC_ENCHANTMENTS).All) if (FEnchant(E.Key).Clings()) return true; return false; }

// ---- wear ----
struct FWear { int32 Usual, Most, Lost; bool bWears; explicit FWear(const FStack& S) { const FMCParts P(S); Usual = MCItem_Wear(S.ItemId); Most = S.Count > 0 && P.bOk ? P.Number(MCC_MAX_DAMAGE, Usual) : Usual; Lost = FMath::Clamp(S.Count > 0 && P.bOk ? P.Number(MCC_DAMAGE, 0) : 0, 0, Most); bWears = WearsOut(S); } int32 Left() const { return Most - Lost; } };
static int32 WorkedOn(const FStack& S) { const FMCParts P(S); return S.Count > 0 && P.bOk ? P.Number(MCC_REPAIR_COST, 0) : 0; } static int32 Dearer(int32 Cost) { return (int32)FMath::Min<int64>(Cost * 2ll + 1, MAX_int32); } // every time a thing is worked on the next time costs more

static bool Mends(const FStack& S, const FStack& With)
{
	if (!MCMenu_Has(S, MCC_REPAIRABLE)) return false; const TCHAR* const Of = TEXT("minecraft:item"); const FMCParts P(S);
	if (const FMCParts::FPart* V = P.bOk ? P.Said(MCC_REPAIRABLE) : nullptr) { FMCReader R = V->Reader(); const int32 N = R.ReadVarInt(); if (!N) return GMCTags.Has(Of, R.ReadUtf(), With.ItemId); for (int32 I = 1; I < N; ++I) if (R.ReadVarInt() == With.ItemId) return true; return false; } // 0: a group, else one more than how many
	const FString& Name = MCItemModels::NameOf(S.ItemId); for (const auto& G : MCMenuRulesGen::GRepair) if (Name == UTF8_TO_TCHAR(G.Item)) return Named(FString(UTF8_TO_TCHAR(G.By)), Of, With.ItemId, NameOf(With)); return false;
}

// ---- the anvil ----
static TArray<uint8> Written(const FString& Text) // as a tree of data that is one text; signs from 16 bits on are written in two halves
{
	TArray<uint8> B = { 8, 0, 0 }; for (const TCHAR Ch : Text) { const uint32 C = (uint16)Ch; if (C && C < 0x80) B.Add((uint8)C); else { if (C < 0x800) B.Add((uint8)(0xC0 | C >> 6)); else { B.Add((uint8)(0xE0 | C >> 12)); B.Add((uint8)(0x80 | (C >> 6 & 63))); } B.Add((uint8)(0x80 | (C & 63))); } } const int32 N = B.Num() - 3; B[1] = (uint8)(N >> 8); B[2] = (uint8)N; return B;
}
static FString Called(const FStack& S) { return !S.CustomName.IsEmpty() ? MCTextString(MCRichText_FromLegacy(S.CustomName, FMCTextRun())) : S.Ext.BookTitle.IsEmpty() ? MCLang_ItemName(S.ItemId) : S.Ext.BookTitle; }

FAnvil Anvil(const FStack& Thing, const FStack& With)
{
	constexpr int32 TooDear = 40; FAnvil A; const int32 Part = FLevels::PartOf(Thing); if (Thing.Count <= 0 || !MCMenu_Has(Thing, Part)) return A; FMCParts P(Thing); if (!P.bOk) return A; const FWear W(Thing); int32 Lost = W.Lost; int64 Work = 0; FLevels Has(Thing); const int32 Before = WorkedOn(Thing), BeforeToo = WorkedOn(With); // Work: levels that this costs, without what was done to them before
	if (With.Count > 0 && W.bWears && Mends(Thing, With)) // each piece of its material makes a quarter good
	{
		while (Lost > 0 && W.Most / 4 > 0 && A.Used < With.Count) { Lost -= FMath::Min(Lost, W.Most / 4); ++A.Used; ++Work; } if (!A.Used) return A;
	}
	else if (With.Count > 0) // a second one of the same, or a book
	{
		const bool bBook = MCMenu_Has(With, MCC_STORED_ENCHANTMENTS); if (!bBook && (Thing.ItemId != With.ItemId || !W.bWears)) return A;
		if (!bBook) { const int32 New = FMath::Max(W.Most - W.Left() - FWear(With).Left() - W.Most * 12 / 100, 0); if (New < Lost) { Lost = New; Work += 2; } } // what is left of both, and a little more
		int32 Went = 0, Not = 0; for (const auto& New : FLevels(With).All)
		{
			const FEnchant E(New.Key); const int32 Now = Has.Of(E.Id); bool bFits = E.Fits(Thing) || Creative() || Is(Thing, TEXT("enchanted_book")); for (const auto& O : Has.All) if (O.Key != E.Id) if (const FEnchant Other(O.Key); E.Bars(Other) || Other.Bars(E)) { bFits = false; ++Work; } if (!bFits) { ++Not; continue; }
			++Went; const int32 Level = FMath::Min(Now == New.Value ? Now + 1 : FMath::Max(Now, New.Value), E.Highest()); Has.Set(E.Id, Level); Work += (int64)(bBook ? FMath::Max(E.Fee() / 2, 1) : E.Fee()) * Level; if (Thing.Count > 1) Work = TooDear; // two of the same level make the next one
		}
		if (Not && !Went) return A;
	}

	const int64 Other = Work; const FString& Name = GMCScr.AnvilRenameText; if (GMCScr.bAnvilNamed && !Name.TrimStartAndEnd().IsEmpty()) { if (!Name.Equals(Called(Thing), ESearchCase::CaseSensitive)) { ++Work; P.Put(MCC_CUSTOM_NAME, Written(Name)); } } else if (MCMenu_Has(Thing, MCC_CUSTOM_NAME)) { ++Work; P.Usual(MCC_CUSTOM_NAME); }
	if (Work <= 0) return A; A.bOnlyName = !Other; A.Cost = (int32)FMath::Min<int64>(Work + Before + BeforeToo, MAX_int32); if (A.bOnlyName) A.Cost = FMath::Min(A.Cost, TooDear - 1); if (A.Cost >= TooDear && !Creative()) return A; // a name alone can always be paid
	const int32 Base = FMath::Max(Before, BeforeToo); if (Lost != W.Lost) P.PutNumber(MCC_DAMAGE, Lost, 0); P.PutNumber(MCC_REPAIR_COST, A.bOnlyName ? Base : Dearer(Base), 0); Has.Into(P, Part); A.Out = Build(Thing.ItemId, Thing.Count, P); return A;
}

// ---- the grindstone: takes all enchantments but curses, and makes one of two ----
FStack Grind(const FStack& A, const FStack& B)
{
	const bool bBoth = A.Count > 0 && B.Count > 0; const FStack& S = A.Count > 0 ? A : B; FMCParts P(S); if (S.Count <= 0 || A.Count > 1 || B.Count > 1 || !P.bOk) return FStack(); int32 Count = 1; FLevels Has(S); const int32 Part = FLevels::PartOf(S); if (!bBoth && !Enchanted(S, MCC_ENCHANTMENTS) && !Enchanted(S, MCC_STORED_ENCHANTMENTS)) return FStack();
	if (bBoth)
	{
		if (A.ItemId != B.ItemId) return FStack(); const FWear Wa(A), Wb(B); const int32 Most = FMath::Max(Wa.Most, Wb.Most); if (Wa.bWears) { P.PutNumber(MCC_MAX_DAMAGE, Most, Wa.Usual); P.PutNumber(MCC_DAMAGE, FMath::Clamp(Most - Wa.Left() - Wb.Left() - Most * 5 / 100, 0, Most), 0); } else if (MCMenu_MaxStack(A) < 2 || !MCMenu_Matches(A, B)) return FStack(); else Count = 2;
		for (const auto& E : FLevels(B).All) if (const int32 Now = Has.Of(E.Key); !Now || !Curse(E.Key)) Has.Set(E.Key, FMath::Max(Now, E.Value));
	}
	Has.All.RemoveAll([](const auto& E) { return !Curse(E.Key); }); if (MCMenu_Has(S, Part)) Has.Into(P, Part); int32 Cost = 0; for (int32 I = 0; I < Has.All.Num(); ++I) Cost = Dearer(Cost); P.PutNumber(MCC_REPAIR_COST, Cost, 0); return Build(Is(S, TEXT("enchanted_book")) && !Has.All.Num() ? MCItemModels::IdOf(TEXT("book")) : S.ItemId, Count, P);
}

// ---- loom and stonecutter ----
TArray<FString> Patterns(const FStack& Banner, const FStack& Dye, const FStack& Pattern) { const bool bOwn = Pattern.Count > 0; return Banner.Count > 0 && Dye.Count > 0 ? FMCRecipeSync::LoomPatternsFor(bOwn ? Pattern.ItemId : -1, bOwn ? &Pattern.Ext.Patch : nullptr) : TArray<FString>(); }
int32 Layers(const FStack& Banner) { const FMCParts P(Banner); return Banner.Count > 0 && P.bOk ? P.Number(MCC_BANNER_PATTERNS, 0) : 0; } // the list begins with how many there are
FStack Weave(const FStack& Banner, const FStack& Dye, const FString& Pattern) // one more layer on top
{
	static const TCHAR* const Colors[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
	const auto* All = Registry(TEXT("minecraft:banner_pattern")); FMCParts P(Banner); const FMCParts Of(Dye); if (!All || !P.bOk || !MCMenu_Has(Dye, MCC_DYE)) return FStack(); const int32 Id = All->IndexOfByPredicate([&Pattern](const auto& E) { return E.Key == Pattern || E.Key == TEXT("minecraft:") + Pattern; }); if (Id < 0) return FStack();
	FString Name = MCItemModels::NameOf(Dye.ItemId); Name.RemoveFromEnd(TEXT("_dye")); int32 Color = 0; for (int32 I = 0; I < UE_ARRAY_COUNT(Colors); ++I) if (Name == Colors[I]) Color = I; int32 Num = 0; TArray<uint8> Rest; if (const FMCParts::FPart* V = P.Said(MCC_BANNER_PATTERNS)) { FMCReader R = V->Reader(); Num = R.ReadVarInt(); Rest = R.ReadBytes(R.Remaining()); }
	FMCWriter W; W.WriteVarInt(Num + 1); W.Data.Append(Rest); W.WriteVarInt(Id + 1); W.WriteVarInt(Of.bOk ? Of.Number(MCC_DYE, Color) : Color); P.Put(MCC_BANNER_PATTERNS, MoveTemp(W.Data)); return Build(Banner.ItemId, 1, P);
}
FStack Cut(const FStack& S, int32 Which) { FStack Out; if (S.Count <= 0) return Out; const TArray<const FMCStonecutterEntry*> All = FMCRecipeSync::StonecutterFor(S.ItemId); if (All.IsValidIndex(Which)) { Out.ItemId = All[Which]->ResultItemId; Out.Count = All[Which]->ResultCount; } return Out; }

// ---- traders ----
bool Pays(const FMCScrMerchantOffer& O, const FStack& A, const FStack& B) { return MCMenu_CostTest(O.CostA, A) && A.Count >= MCMenu_Price(O) && (O.bHasCostB ? MCMenu_CostTest(O.CostB, B) && B.Count >= O.CostB.Count : B.Count <= 0); }
FMCScrMerchantOffer* Offer() // the chosen one, or the first that fits; the payments may lie the other way round
{
	const FStack &A = In(0), &B = In(1); const auto For = [](const FStack& X, const FStack& Y) -> FMCScrMerchantOffer* { auto& All = GMCScr.MerchantOffers; if (const int32 I = GMCScr.MerchantSelected; I > 0 && I < All.Num()) return Pays(All[I], X, Y) ? &All[I] : nullptr; return All.FindByPredicate([&](const FMCScrMerchantOffer& O) { return Pays(O, X, Y); }); };
	if (!Full(&A) && !Full(&B)) return nullptr; FMCScrMerchantOffer* O = Full(&A) ? For(A, B) : For(B, A); if (!O || O->bOutOfStock) O = Full(&A) ? For(B, A) : For(A, B); return O;
}
}

int32 MCMenu_Price(const FMCScrMerchantOffer& O) { const int32 Base = O.CostA.Count, Wanted = FMath::Max(FMath::FloorToInt32(Base * O.Demand * O.PriceMultiplier), 0); return FMath::Clamp(Base + Wanted + O.SpecialPriceDiff, 1, MCMenu_MaxStack(O.CostA)); }
