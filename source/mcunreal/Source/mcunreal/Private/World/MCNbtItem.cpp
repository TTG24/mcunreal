#include "World/MCNbtItem.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Gui/MCItemTooltip.h" // MCPotion_Color
#include "Net/MCBuffer.h"
#include "Net/MCRegistryData.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

namespace
{
	double NbtItemNum(const FNbtTag& T)
	{
		switch (T.Type) { case ENbtType::Byte: return T.B; case ENbtType::Short: return T.S; case ENbtType::Int: return T.I; case ENbtType::Long: return (double)T.L; case ENbtType::Float: return T.F; case ENbtType::Double: return T.D; default: return 0; }
	}
	TArray<double> NbtItemNums(const FNbtTag* T) // NbtOps makes arrays of lists that hold only bytes or ints
	{
		TArray<double> R; if (!T) return R;
		if (T->Type == ENbtType::ByteArray) for (const auto V : T->ByteArray) R.Add((int8)V); else if (T->Type == ENbtType::IntArray) for (const auto V : T->IntArray) R.Add(V);
		else if (T->Type == ENbtType::List) for (const auto& E : T->List) if (E) R.Add(NbtItemNum(*E));
		return R;
	}
	int32 NbtItemColor(const FNbtTag& T) // ExtraCodecs.RGB_COLOR_CODEC: an int, or three floats
	{
		const TArray<double> V = NbtItemNums(&T); const auto C = [&V](int32 I) { return FMath::Clamp(FMath::FloorToInt32(V[I] * 255.0), 0, 255); };
		return V.Num() >= 3 ? C(0) << 16 | C(1) << 8 | C(2) : (int32)NbtItemNum(T) & 0xFFFFFF;
	}
	FString NbtItemBare(const FNbtTag* T) { FString S = T && T->Type == ENbtType::String ? T->Str : FString(); S.RemoveFromStart(TEXT("minecraft:")); return S; }
	FString NbtItemHolder(const TCHAR* Registry, const FNbtTag* T) // RegistryFileCodec: a name, or the thing itself
	{
		if (!T || T->Type != ENbtType::Compound) return NbtItemBare(T); FNbtTag Data(*T); return MCReg_DirectName(Registry, MCReg_Direct(Registry, MoveTemp(Data)));
	}
	int32 NbtItemWord(const TCHAR* Words, const FString& W) { static TMap<UPTRINT, TArray<FString>> Lists; TArray<FString>& L = Lists.FindOrAdd((UPTRINT)Words); if (!L.Num()) FString(Words).ParseIntoArrayWS(L); return L.IndexOfByKey(W); }
	const TCHAR* GNbtItemDyes = TEXT("white orange magenta light_blue yellow lime pink gray light_gray cyan purple blue brown green red black");
	const TCHAR* GNbtItemPotions = TEXT("water mundane thick awkward night_vision long_night_vision invisibility long_invisibility leaping long_leaping strong_leaping fire_resistance long_fire_resistance swiftness long_swiftness ")
		TEXT("strong_swiftness slowness long_slowness strong_slowness turtle_master long_turtle_master strong_turtle_master water_breathing long_water_breathing healing strong_healing harming strong_harming poison long_poison ")
		TEXT("strong_poison regeneration long_regeneration strong_regeneration strength long_strength strong_strength weakness long_weakness luck slow_falling long_slow_falling wind_charged weaving oozing infested freezing long_freezing"); // PotionIds.java:8-55
	const TCHAR* GNbtItemEffects = TEXT("speed slowness haste mining_fatigue strength instant_health instant_damage jump_boost nausea regeneration resistance fire_resistance water_breathing invisibility blindness night_vision hunger ")
		TEXT("weakness poison wither health_boost absorption saturation glowing levitation luck unluck slow_falling conduit_power dolphins_grace bad_omen hero_of_the_village darkness trial_omen raid_omen wind_charged weaving oozing ")
		TEXT("infested breath_of_the_nautilus freezing"); // MobEffectIds.java:8-48
}

bool MCNbtItem_Read(const FNbtTag& Stack, FMCEquipItem& Out)
{
	Out = FMCEquipItem(); const FNbtTag* Id = Stack.Find(TEXT("id")); if (!Id || Id->Str.IsEmpty()) return false;
	Out.ItemId = MCItemModels::IdOf(Id->Str); if (Out.ItemId < 0) return false;
	const FNbtTag* N = Stack.Find(TEXT("count")); Out.Count = N ? (int32)NbtItemNum(*N) : 1; if (Out.Count < 1) return false;
	const FNbtTag* All = Stack.Find(TEXT("components")); if (!All || !All->Compound.Num()) return true;
	const TSharedPtr<FMCPackComps> C = MakeShared<FMCPackComps>(); Out.Pack = C; int32 Glint = -1; bool bEnchanted = false;
	for (const auto& KV : All->Compound)
	{
		if (!KV.Value) continue; FString K(KV.Key); const bool bGone = K.RemoveFromStart(TEXT("!")); K.RemoveFromStart(TEXT("minecraft:")); const FNbtTag& V = *KV.Value; // DataComponentPatch.CODEC: "!name" takes a component away
		if (bGone) { C->Gone.Add(K); continue; }
		C->Has.Add(K); if (V.Type == ENbtType::String) C->Values.Add(K, V.Str); else if (V.Type == ENbtType::Byte) C->Values.Add(K, V.B ? TEXT("true") : TEXT("false")); else if (V.Type == ENbtType::Int) C->Values.Add(K, FString::FromInt(V.I));
		if (K == TEXT("damage")) Out.Damage = (int32)NbtItemNum(V);
		else if (K == TEXT("dyed_color")) Out.Dye = NbtItemColor(V);
		else if (K == TEXT("enchantment_glint_override")) Glint = NbtItemNum(V) != 0 ? 1 : 0;
		else if (K == TEXT("enchantments") || K == TEXT("stored_enchantments")) { for (const auto& E : V.Compound) if (E.Value) (K[0] == 'e' ? C->Enchants : C->Stored).Add(E.Key, (int32)NbtItemNum(*E.Value)); if (K[0] == 'e') bEnchanted = V.Compound.Num() > 0; }
		else if (K == TEXT("trim")) { Out.TrimMaterial = NbtItemHolder(TEXT("trim_material"), V.Find(TEXT("material"))); Out.TrimPattern = NbtItemHolder(TEXT("trim_pattern"), V.Find(TEXT("pattern"))); }
		else if (K == TEXT("base_color")) Out.BaseColor = NbtItemWord(GNbtItemDyes, V.Str);
		else if (K == TEXT("banner_patterns")) { for (const auto& L : V.List) if (const FString Pat = L ? NbtItemHolder(TEXT("banner_pattern"), L->Find(TEXT("pattern"))) : FString(); !Pat.IsEmpty()) Out.BannerPatterns.Add({ Pat, FMath::Max(0, NbtItemWord(GNbtItemDyes, NbtItemBare(L->Find(TEXT("color"))))) }); }
		else if (K == TEXT("pot_decorations")) { for (const TCHAR* Side : { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") }) if (const FNbtTag* S = V.Find(Side)) if (const FString Item = S->Type == ENbtType::Compound ? NbtItemBare(S->Find(TEXT("id"))) : NbtItemBare(S); !Item.IsEmpty()) Out.BannerPatterns.Add({ FString::Printf(TEXT("pot/%s/%s"), Side, *Item), 0 }); } // read by MCSpecial::EmitItem, as in MCConnection.cpp
		else if (K == TEXT("profile")) { FMCProfile Pr; if (Pr.Read(V)) Out.BannerPatterns.Add({ MCSkin_Head(Pr), 0 }); }
		else if (K == TEXT("block_state")) { for (const auto& E : V.Compound) if (E.Value) C->BlockState.Add(E.Key, E.Value->Str); }
		else if (K == TEXT("item_model")) C->Model = V.Str;
		else if (K == TEXT("custom_model_data"))
		{
			for (const double X : NbtItemNums(V.Find(TEXT("floats")))) C->Floats.Add((float)X); for (const double X : NbtItemNums(V.Find(TEXT("flags")))) C->Flags.Add(X != 0);
			if (const FNbtTag* S = V.Find(TEXT("strings"))) for (const auto& E : S->List) if (E) C->Strings.Add(E->Str);
			for (const double X : NbtItemNums(V.Find(TEXT("colors")))) C->Colors.Add((int32)X);
		}
		else if (K == TEXT("charged_projectiles")) { for (const auto& E : V.List) if (E) Out.Charged = FMath::Max<int32>(Out.Charged, NbtItemBare(E->Find(TEXT("id"))) == TEXT("firework_rocket") ? 2 : 1); }
		else if (K == TEXT("firework_explosion")) { for (const double X : NbtItemNums(V.Find(TEXT("colors")))) Out.FireworkExplosion.Add((int32)X); }
		else if (K == TEXT("potion_contents")) // PotionContents.CODEC: the potion alone, or all fields
		{
			Out.bHasPotion = true; const FNbtTag *Pt = V.Type == ENbtType::String ? &V : V.Find(TEXT("potion")), *Own = V.Find(TEXT("custom_color")), *Eff = V.Find(TEXT("custom_effects")); TArray<FIntPoint> More;
			if (Eff) for (const auto& E : Eff->List) if (E) { const FNbtTag* Amp = E->Find(TEXT("amplifier")); More.Add(FIntPoint(NbtItemWord(GNbtItemEffects, NbtItemBare(E->Find(TEXT("id")))), Amp ? (int32)NbtItemNum(*Amp) : 0)); }
			Out.PotionColor = Own ? (int32)NbtItemNum(*Own) & 0xFFFFFF : MCPotion_Color(Pt ? NbtItemWord(GNbtItemPotions, NbtItemBare(Pt)) : -1, More);
		}
	}
	Out.bFoil = Glint >= 0 ? Glint == 1 : bEnchanted; return true;
}
