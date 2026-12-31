#include "Gui/MCCreativeStacks.h"
#include "Algo/Find.h"
#include "Gui/MCTooltip.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCStacks.h"
#include "Net/MCMods.h"
#include "World/MCBlockRegistry.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCCreativeScreen.h"
#include "Gui/MCItemTooltip.h"
#include "Gui/MCScreen.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

namespace
{
using FSlot = FMCHudState::FSlot; struct FRow { const TCHAR* Tab; const TCHAR* Item; }; // Item: "name" or "name|component=value"
#define MC_TAB(Name, Title, Icon, Row, Column, Type, Right, Back) TEXT(Name),
#define MC_ENTRY(Tab, Item)
const TCHAR* const TabNames[] = {
#include "Generated/MCCreativeTabs.generated.inl"
};
#undef MC_TAB
#undef MC_ENTRY
#define MC_TAB(Name, Title, Icon, Row, Column, Type, Right, Back)
#define MC_ENTRY(Tab, Item) { TEXT(Tab), TEXT(Item) },
const FRow Rows[] = {
#include "Generated/MCCreativeTabs.generated.inl"
};
#undef MC_TAB
#undef MC_ENTRY

// Numbers for the names of things. What the server tells is not there before it is joined.
int32 Listed(const TCHAR* Names, const FString& Name) { TArray<FString> All; FString(Names).ParseIntoArray(All, TEXT(" ")); return FMath::Max(0, All.IndexOfByKey(Name)); }
int32 Potion(const FString& N) { return Listed(TEXT("water mundane thick awkward night_vision long_night_vision invisibility long_invisibility leaping long_leaping strong_leaping fire_resistance long_fire_resistance swiftness long_swiftness strong_swiftness slowness long_slowness strong_slowness turtle_master long_turtle_master strong_turtle_master water_breathing long_water_breathing healing strong_healing harming strong_harming poison long_poison strong_poison regeneration long_regeneration strong_regeneration strength long_strength strong_strength weakness long_weakness luck slow_falling long_slow_falling wind_charged weaving oozing infested freezing long_freezing"), *N); }
int32 Effect(const FString& N) { return Listed(TEXT("speed slowness haste mining_fatigue strength instant_health instant_damage jump_boost nausea regeneration resistance fire_resistance water_breathing invisibility blindness night_vision hunger weakness poison wither health_boost absorption saturation glowing levitation luck unluck slow_falling conduit_power dolphins_grace bad_omen hero_of_the_village darkness trial_omen raid_omen wind_charged weaving oozing infested breath_of_the_nautilus freezing"), *N); }
int32 Dye(const FString& N) { return Listed(TEXT("white orange magenta light_blue yellow lime pink gray light_gray cyan purple blue brown green red black"), *N); }
int32 Told(const TCHAR* Registry, const FString& Name, bool& bWait) { for (int32 I = 0; I < 4096; ++I) { FString N = MCEntity_RegistryName(Registry, I); if (N.IsEmpty()) break; N.RemoveFromStart(TEXT("minecraft:")); if (N == Name) return I; } bWait = true; return 0; }

using FPut = void (*)(FMCWriter& W, const FString& Name, const FString& More, bool& bWait);
struct FPart { const TCHAR* Name; const TCHAR* Sent; bool bMany; TCHAR Split; FPut Put; }; // bMany: a list with commas between; Split: what parts a name from its number
const FPart Parts[] = {
	{ TEXT("stored_enchantments"), nullptr, true, '@', [](FMCWriter& W, const FString& N, const FString& More, bool& bWait) { W.WriteVarInt(Told(TEXT("minecraft:enchantment"), N, bWait)); W.WriteVarInt(More.IsEmpty() ? 1 : FCString::Atoi(*More)); } },
	{ TEXT("potion_contents"), nullptr, false, 0, [](FMCWriter& W, const FString& N, const FString&, bool&) { W.WriteBool(true); W.WriteVarInt(Potion(N)); W.WriteBool(false); W.WriteVarInt(0); W.WriteBool(false); } },
	{ TEXT("suspicious_stew_effects"), nullptr, true, '@', [](FMCWriter& W, const FString& N, const FString& More, bool&) { W.WriteVarInt(Effect(N)); W.WriteVarInt(FCString::Atoi(*More)); } },
	{ TEXT("instrument"), nullptr, false, 0, [](FMCWriter& W, const FString& N, const FString&, bool& bWait) { W.WriteVarInt(1 + Told(TEXT("minecraft:instrument"), N, bWait)); } },
	{ TEXT("ominous_bottle_amplifier"), nullptr, false, 0, [](FMCWriter& W, const FString& N, const FString&, bool&) { W.WriteVarInt(FCString::Atoi(*N)); } },
	{ TEXT("fireworks"), nullptr, false, 0, [](FMCWriter& W, const FString& N, const FString&, bool&) { W.WriteVarInt(FCString::Atoi(*N)); W.WriteVarInt(0); } },
	{ TEXT("banner_patterns"), nullptr, true, ':', [](FMCWriter& W, const FString& N, const FString& More, bool& bWait) { W.WriteVarInt(1 + Told(TEXT("minecraft:banner_pattern"), N, bWait)); W.WriteVarInt(Dye(More)); } },
	{ TEXT("block_state"), nullptr, true, ':', [](FMCWriter& W, const FString& N, const FString& More, bool&) { W.WriteUtf(N); W.WriteUtf(More); } },
	{ TEXT("painting_variant"), TEXT("painting/variant"), false, 0, [](FMCWriter& W, const FString& N, const FString&, bool& bWait) { W.WriteVarInt(1 + Told(TEXT("minecraft:painting_variant"), N, bWait)); } } };

FSlot Make(const FString& Row, bool& bWait)
{
	FString Item = Row, Rest, Name, Value; FSlot S; S.Count = 1; if (Row.Split(TEXT("|"), &Item, &Rest) && !Rest.Split(TEXT("="), &Name, &Value)) Name = Rest; S.ItemId = MCItemModels::IdOf(Item); if (Name.IsEmpty()) return S;
	const FPart* P = Algo::FindByPredicate(Parts, [&Name](const FPart& O) { return Name == O.Name; }); if (!P) return S; const FTCHARToUTF8 Sent(P->Sent ? P->Sent : P->Name); int32 Type = -1; for (int32 I = 0; I < (int32)MCItemIcons::GCompTypeCount && Type < 0; ++I) if (!FCStringAnsi::Strcmp(MCItemIcons::GCompTypes[I].Name, Sent.Get())) Type = I; if (Type < 0) return S;
	FMCWriter W; W.WriteVarInt(1); W.WriteVarInt(0); W.WriteVarInt(Type); TArray<FString> All{ Value }; if (P->bMany) { Value.ParseIntoArray(All, TEXT(",")); W.WriteVarInt(All.Num()); } for (const FString& V : All) { FString N = V, More; if (int32 At; P->Split && V.FindChar(P->Split, At)) { N = V.Left(At); More = V.Mid(At + 1); } P->Put(W, N, More, bWait); } S.Ext.Patch = MoveTemp(W.Data);
	S.Ext.bFoil = Name == TEXT("stored_enchantments"); if (Name == TEXT("potion_contents")) { S.Ext.bHasPotion = true; S.Ext.PotionId = Potion(Value); S.Ext.PotionColor = MCPotion_Color(S.Ext.PotionId); } return S;
}
const FString& Words(int32 Item) // all that its tooltip says, small
{
	static TMap<int32, FString> Known; if (const FString* W = Known.Find(Item)) return *W; FSlot S; S.ItemId = Item; S.Count = 1; FString All; for (const FMCRichText& T : MCItemTooltip_Lines(S, false, true)) if (const FString W = MCTextString(T).TrimStartAndEnd().ToLower(); W.Len()) All += W + TEXT("\n"); return Known.Add(Item, All);
}
struct FWanted // "namespace:path", each of them only a part
{
	FString Space, Path; bool bBoth; explicit FWanted(const FString& T) { bBoth = T.Split(TEXT(":"), &Space, &Path); if (bBoth) { Space.TrimStartAndEndInline(); Path.TrimStartAndEndInline(); } else Path = T; } bool Fits(const FString& Key) const { FString S = TEXT("minecraft"), P = Key; Key.Split(TEXT(":"), &S, &P); return P.Contains(Path) && (!bBoth || S.Contains(Space)); }
};
}

// What mods have put into the tabs: "T name title icon things..." is a tab of their own, "A tab place:thing ..." goes into one of the game's. A thing is written as the server sends it.
struct FOfMods { bool bKnown = false; TArray<FMCModTab> Tabs; TMap<FString, TArray<TPair<int32, FSlot>>> Into; };
static const FOfMods& OfMods()
{
	static FOfMods All; static bool bRead = false; const UMCConnection* C = GMCScr.Conn; if (bRead || !C) return All; bRead = true; const FString File = MCMods().Any() ? MCMods_Table(TEXT("mcmodtabs.txt")) : FString(); TArray<FString> Lines, P; if (!FPaths::FileExists(File) || !FFileHelper::LoadFileToStringArray(Lines, *File)) return All; All.bKnown = true;
	auto Thing = [C](const FString& Text) { FSlot S; TArray<uint8> B; if (!FBase64::Decode(Text, B)) return FSlot(); FMCReader R(B); return MCStack_Read(R, &C->Registries, S) ? S : FSlot(); };
	for (const FString& L : Lines)
	{
		L.ParseIntoArray(P, TEXT("\t"), false); if (P.Num() >= 4 && P[0] == TEXT("T")) { FMCModTab& T = All.Tabs.AddDefaulted_GetRef(); T.Title = P[2].StartsWith(TEXT("k")) ? MCLang(*P[2].Mid(1)) : P[2].Mid(1); T.Icon = Thing(P[3]); for (int32 I = 4; I < P.Num(); ++I) if (FSlot S = Thing(P[I]); S.Count > 0) T.Items.Add(MoveTemp(S)); }
		else if (P.Num() >= 3 && P[0] == TEXT("A")) for (int32 I = 2; I < P.Num(); ++I) { FString At, Text; if (P[I].Split(TEXT(":"), &At, &Text)) if (FSlot S = Thing(Text); S.Count > 0) All.Into.FindOrAdd(P[1]).Emplace(FCString::Atoi(*At), MoveTemp(S)); }
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MODS: %d tabs of their own, things in %d others"), All.Tabs.Num(), All.Into.Num()); return All;
}
const TArray<FMCModTab>& MCCreative_ModTabs() { return OfMods().Tabs; }
const TArray<FSlot>& MCCreative_Items(int32 Tab)
{
	static TArray<FSlot> Built[FMCCreativeScreen::NUM_TABS], None; static bool bDone[FMCCreativeScreen::NUM_TABS]; if (const TArray<FMCModTab>& Mods = MCCreative_ModTabs(); Mods.IsValidIndex(Tab - FMCCreativeScreen::NUM_TABS)) return Mods[Tab - FMCCreativeScreen::NUM_TABS].Items; if (Tab < 0 || Tab >= FMCCreativeScreen::NUM_TABS) return None; TArray<FSlot>& Out = Built[Tab]; if (bDone[Tab]) return Out; bool bWait = false; Out.Reset(); for (const FRow& R : Rows) if (!FCString::Strcmp(R.Tab, TabNames[Tab])) Out.Add(Make(R.Item, bWait));
	if (const FOfMods& M = OfMods(); M.bKnown)
	{
		if (const auto* In = M.Into.Find(TabNames[Tab])) for (const auto& S : *In) Out.Insert(S.Value, FMath::Clamp(S.Key, 0, Out.Num()));
		if (Tab == FMCCreativeScreen::SEARCH) { auto Add = [&Out](const FSlot& S) { if (!Out.ContainsByPredicate([&S](const FSlot& O) { return O.ItemId == S.ItemId && O.Ext.Patch == S.Ext.Patch; })) Out.Add(S); }; for (const auto& In : M.Into) for (const auto& S : In.Value) Add(S.Value); for (const FMCModTab& T : M.Tabs) for (const FSlot& S : T.Items) Add(S); }
	}
	else
	{
		using C = FMCCreativeScreen; if (Tab == C::SEARCH || Tab == C::BUILDING_BLOCKS || Tab == C::INGREDIENTS) for (const auto& I : MCMods_Items()) { const bool bBlock = GMCBlockRegistry.States.ContainsByPredicate([&I](const FMCBlockState& B) { return B.Name == I.Value.Name; }); if (Tab != C::SEARCH && bBlock != (Tab == C::BUILDING_BLOCKS)) continue; FSlot One; One.ItemId = I.Key; One.Count = 1; One.MaxDamage = I.Value.Wear; Out.Add(One); } // what mods have added: their own tabs are known only to a client of Java
	}
	bDone[Tab] = !bWait; return Out;
}
bool MCCreative_Holds(int32 Tab, const FSlot& S) { return MCCreative_Items(Tab).ContainsByPredicate([&S](const FSlot& O) { return O.ItemId == S.ItemId && O.Ext.Patch == S.Ext.Patch; }); }
TArray<FString> MCCreative_VisibleTags(const FString& Text) { TArray<FString> Out; if (!Text.StartsWith(TEXT("#"))) return Out; const FWanted Want(Text.RightChop(1).ToLower()); if (const auto* All = GMCTags.Registries.Find(TEXT("minecraft:item"))) for (const auto& T : *All) if (Want.Fits(T.Key)) Out.Add(T.Key); return Out; }
TArray<FSlot> MCCreative_Search(const FString& Text)
{
	const TArray<FSlot>& All = MCCreative_Items(FMCCreativeScreen::SEARCH); if (Text.IsEmpty()) return All; const FString Low = Text.ToLower(); if (Low.StartsWith(TEXT("#"))) { const TArray<FString> Tags = MCCreative_VisibleTags(Low); return All.FilterByPredicate([&Tags](const FSlot& S) { return Tags.ContainsByPredicate([&S](const FString& T) { return GMCTags.Has(TEXT("minecraft:item"), T, S.ItemId); }); }); }
	const FWanted Want(Low); return All.FilterByPredicate([&](const FSlot& S) { return S.ItemId >= 0 && Words(S.ItemId).Contains(Want.Path) && (!Want.bBoth || Want.Fits(MCItemModels::NameOf(S.ItemId))); });
}
