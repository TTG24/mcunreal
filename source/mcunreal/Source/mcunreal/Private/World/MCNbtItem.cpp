#include "World/MCNbtItem.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Gui/MCItemTooltip.h"
#include "Net/MCBuffer.h"
#include "Net/MCRegistryData.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
using FTag = FNbtTag; const TCHAR* const Dyes = TEXT("white orange magenta light_blue yellow lime pink gray light_gray cyan purple blue brown green red black"); // lists of names in the order of the game's numbers
const TCHAR* const Potions = TEXT("water mundane thick awkward night_vision long_night_vision invisibility long_invisibility leaping long_leaping strong_leaping fire_resistance long_fire_resistance swiftness long_swiftness strong_swiftness slowness long_slowness strong_slowness turtle_master long_turtle_master strong_turtle_master water_breathing long_water_breathing healing strong_healing harming strong_harming poison long_poison strong_poison regeneration long_regeneration strong_regeneration strength long_strength strong_strength weakness long_weakness luck slow_falling long_slow_falling wind_charged weaving oozing infested freezing long_freezing");
const TCHAR* const Effects = TEXT("speed slowness haste mining_fatigue strength instant_health instant_damage jump_boost nausea regeneration resistance fire_resistance water_breathing invisibility blindness night_vision hunger weakness poison wither health_boost absorption saturation glowing levitation luck unluck slow_falling conduit_power dolphins_grace bad_omen hero_of_the_village darkness trial_omen raid_omen wind_charged weaving oozing infested breath_of_the_nautilus freezing");
int32 PlaceIn(const TCHAR* List, const FString& Word) { static TMap<const void*, TMap<FString, int32>> All; TMap<FString, int32>& L = All.FindOrAdd(List); if (!L.Num()) { TArray<FString> W; FString(List).ParseIntoArray(W, TEXT(" ")); for (int32 I = 0; I < W.Num(); ++I) L.Add(W[I], I); } const int32* At = L.Find(Word); return At ? *At : -1; }
FString Bare(const FTag* T) { FString S = T && T->Type == ENbtType::String ? T->Str : FString(); S.RemoveFromStart(TEXT("minecraft:")); return S; } double Num(const FTag* T, double Else = 0) { return MCReg_Num(T, TEXT(""), Else); }
template<typename F> void EachNumber(const FTag* T, F Do) { if (!T) return; for (const auto V : T->ByteArray) Do((double)(int8)V); for (const auto V : T->IntArray) Do((double)V); for (const auto& E : T->List) if (E) Do(Num(E.Get())); } // short ones may lie there in one piece
FString Named(const TCHAR* Registry, const FTag* T) { return T && T->Type == ENbtType::Compound ? MCReg_DirectName(Registry, MCReg_Direct(Registry, FTag(*T))) : Bare(T); } // by its name, or described on the spot

struct FInto { FMCEquipItem& Item; FMCPackComps& Own; bool bEnchanted = false; TOptional<bool> Shines; }; using FTake = void (*)(FInto& To, const FTag& V);
void Enchantments(TMap<FString, int32>& To, const FTag& V) { for (const auto& E : V.Compound) if (E.Value) To.Add(E.Key, (int32)Num(E.Value.Get())); }
void Color(FInto& To, const FTag& V) { TArray<double> Parts; EachNumber(&V, [&](double N) { Parts.Add(N); }); int32 C = Parts.Num() < 3 ? (int32)Num(&V) : 0; for (int32 I = 0; I < 3 && Parts.Num() >= 3; ++I) C = C << 8 | FMath::Clamp(FMath::FloorToInt32(Parts[I] * 255), 0, 255); To.Item.Dye = C & 0xFFFFFF; } // one number, or three parts of one
void Patterns(FInto& To, const FTag& V) { for (const auto& L : V.List) if (const FString Name = L ? Named(TEXT("banner_pattern"), L->Find(TEXT("pattern"))) : FString(); !Name.IsEmpty()) To.Item.BannerPatterns.Add({ Name, FMath::Max(0, PlaceIn(Dyes, Bare(L->Find(TEXT("color"))))) }); }
void Pot(FInto& To, const FTag& V) { for (const TCHAR* Side : { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") }) if (const FTag* S = V.Find(Side)) if (const FString Name = Bare(S->Type == ENbtType::Compound ? S->Find(TEXT("id")) : S); !Name.IsEmpty()) To.Item.BannerPatterns.Add({ FString::Printf(TEXT("pot/%s/%s"), Side, *Name), 0 }); } // MCSpecialBlocks.cpp reads it like that
void Model(FInto& To, const FTag& V)
{
	EachNumber(V.Find(TEXT("floats")), [&](double N) { To.Own.Floats.Add((float)N); }); EachNumber(V.Find(TEXT("flags")), [&](double N) { To.Own.Flags.Add(N != 0); }); EachNumber(V.Find(TEXT("colors")), [&](double N) { To.Own.Colors.Add((int32)N); }); if (const FTag* S = V.Find(TEXT("strings"))) for (const auto& E : S->List) if (E) To.Own.Strings.Add(E->Str);
}
void Potion(FInto& To, const FTag& V)
{
	TArray<FIntPoint> More; if (const FTag* L = V.Find(TEXT("custom_effects"))) for (const auto& E : L->List) if (E) More.Add(FIntPoint(PlaceIn(Effects, Bare(E->Find(TEXT("id")))), (int32)MCReg_Num(E.Get(), TEXT("amplifier"), 0))); const FTag* Own = V.Find(TEXT("custom_color")); To.Item.bHasPotion = true; To.Item.PotionColor = Own ? (int32)Num(Own) & 0xFFFFFF : MCPotion_Color(PlaceIn(Potions, Bare(V.Type == ENbtType::String ? &V : V.Find(TEXT("potion")))), More);
}
const TMap<FString, FTake>& Takers()
{
	static const TMap<FString, FTake> All = {
		{ TEXT("damage"), [](FInto& To, const FTag& V) { To.Item.Damage = (int32)Num(&V); } }, { TEXT("dyed_color"), Color }, { TEXT("base_color"), [](FInto& To, const FTag& V) { To.Item.BaseColor = PlaceIn(Dyes, V.Str); } }, { TEXT("item_model"), [](FInto& To, const FTag& V) { To.Own.Model = V.Str; } },
		{ TEXT("enchantment_glint_override"), [](FInto& To, const FTag& V) { To.Shines = Num(&V) != 0; } }, { TEXT("enchantments"), [](FInto& To, const FTag& V) { Enchantments(To.Own.Enchants, V); To.bEnchanted = V.Compound.Num() > 0; } }, { TEXT("stored_enchantments"), [](FInto& To, const FTag& V) { Enchantments(To.Own.Stored, V); } },
		{ TEXT("trim"), [](FInto& To, const FTag& V) { To.Item.TrimMaterial = Named(TEXT("trim_material"), V.Find(TEXT("material"))); To.Item.TrimPattern = Named(TEXT("trim_pattern"), V.Find(TEXT("pattern"))); } }, { TEXT("banner_patterns"), Patterns }, { TEXT("pot_decorations"), Pot }, { TEXT("custom_model_data"), Model }, { TEXT("potion_contents"), Potion },
		{ TEXT("profile"), [](FInto& To, const FTag& V) { if (FMCProfile P; P.Read(V)) To.Item.BannerPatterns.Add({ MCSkin_Head(P), 0 }); } }, { TEXT("block_state"), [](FInto& To, const FTag& V) { for (const auto& E : V.Compound) if (E.Value) To.Own.BlockState.Add(E.Key, E.Value->Str); } },
		{ TEXT("charged_projectiles"), [](FInto& To, const FTag& V) { for (const auto& E : V.List) if (E) To.Item.Charged = FMath::Max<uint8>(To.Item.Charged, Bare(E->Find(TEXT("id"))) == TEXT("firework_rocket") ? 2 : 1); } }, { TEXT("firework_explosion"), [](FInto& To, const FTag& V) { EachNumber(V.Find(TEXT("colors")), [&](double N) { To.Item.FireworkExplosion.Add((int32)N); }); } } }; return All;
}
}

bool MCNbtItem_Read(const FNbtTag& Stack, FMCEquipItem& Out)
{
	Out = FMCEquipItem(); const FTag* Id = Stack.Find(TEXT("id")); if (!Id || Id->Str.IsEmpty()) return false; Out.ItemId = MCItemModels::IdOf(Id->Str); Out.Count = (int32)Num(Stack.Find(TEXT("count")), 1); if (Out.ItemId < 0 || Out.Count < 1) return false; const FTag* All = Stack.Find(TEXT("components")); if (!All || !All->Compound.Num()) return true;
	const TSharedPtr<FMCPackComps> Own = MakeShared<FMCPackComps>(); Out.Pack = Own; FInto To{ Out, *Own }; for (const auto& E : All->Compound)
	{
		if (!E.Value) continue; const FTag& V = *E.Value; FString Name(E.Key); const bool bLess = Name.RemoveFromStart(TEXT("!")); Name.RemoveFromStart(TEXT("minecraft:")); if (bLess) { Own->Gone.Add(Name); continue; } Own->Has.Add(Name); // "!" takes away what such an item usually has
		if (V.Type == ENbtType::String) Own->Values.Add(Name, V.Str); else if (V.Type == ENbtType::Byte) Own->Values.Add(Name, V.B ? TEXT("true") : TEXT("false")); else if (V.Type == ENbtType::Int) Own->Values.Add(Name, LexToString(V.I)); if (const FTake* Take = Takers().Find(Name)) (*Take)(To, V);
	}
	Out.bFoil = To.Shines.Get(To.bEnchanted); return true;
}
