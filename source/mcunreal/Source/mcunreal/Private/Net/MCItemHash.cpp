#include "Net/MCItemHash.h"
#include "Net/MCMods.h"
#include "Net/MCStacks.h"
#include "MCUnreal.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "HAL/IConsoleManager.h"
#include "World/MCBlockFx.h"
#include "World/MCItemModels.h"
#include <nmmintrin.h>
using namespace MCItemIcons;

int32 MCEntity_RegistryNum(const TCHAR* Registry);              // how many entries the server sent, 0 = none
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

uint32 MCItemHash_Crc32c(const uint8* D, int32 Num) // the processor has this checksum built in
{
	uint64 C = 0xFFFFFFFF; for (; Num >= 8; Num -= 8, D += 8) { uint64 V; FMemory::Memcpy(&V, D, 8); C = _mm_crc32_u64(C, V); }
	uint32 S = (uint32)C; for (; Num > 0; --Num) S = _mm_crc32_u8(S, *D++); return ~S;
}

namespace
{
// ---- the fingerprint of a value ----
// One byte for the kind, then the value, the lowest byte first; lists and maps hold the fingerprints of what is in them and end with a byte of their own.

struct FPrint
{
	enum : uint8 { Nothing = 1, MapOpen, MapEnd, ListOpen, ListEnd, Byte, Short, Int, Long, Float, Double, Text, Bool, Bytes, BytesEnd, Ints, IntsEnd, Longs, LongsEnd };
	TArray<uint8, TInlineAllocator<128>> D; explicit FPrint(uint8 Kind) { D.Add(Kind); }
	template<typename T> FPrint& operator<<(T V) { FMemory::Memcpy(&D[D.AddUninitialized(sizeof(T))], &V, sizeof(T)); return *this; }
	operator uint32() const { return MCItemHash_Crc32c(D.GetData(), D.Num()); }
};
template<typename T> uint32 One(uint8 Kind, T V) { return FPrint(Kind) << V; }
uint32 Whole(int32 V) { return One(FPrint::Int, V); }
uint32 Real(float V) { return One(FPrint::Float, V); }
uint32 Tiny(int8 V) { return One(FPrint::Byte, V); }
uint32 Truth(bool V) { return One(FPrint::Bool, (uint8)V); }
uint32 Said(const FString& S) { FPrint P(FPrint::Text); P << (int32)S.Len(); P.D.Append((const uint8*)*S, S.Len() * sizeof(TCHAR)); return P; }
template<typename A> uint32 Row(uint8 Open, const A& All) { FPrint P(Open); P.D.Append((const uint8*)All.GetData(), All.Num() * sizeof(All[0])); P.D.Add(Open + 1); return P; }

using FList = TArray<uint32, TInlineAllocator<16>>;
uint32 Print(const FList& L) { return Row(FPrint::ListOpen, L); }
struct FMap // ordered by fingerprint, because both sides may hold it in another order
{
	TArray<uint64, TInlineAllocator<16>> E; void Add(uint32 Key, uint32 Value) { E.Add((uint64)Key << 32 | Value); } void Add(const FString& Key, uint32 Value) { Add(Said(Key), Value); }
	operator uint32() { E.Sort(); FPrint P(FPrint::MapOpen); for (const uint64 V : E) P << (uint32)(V >> 32) << (uint32)V; P.D.Add(FPrint::MapEnd); return P; }
};

// ---- trees of data ----
// In a tree a yes or no is a byte, in a fingerprint it is not. Which bytes are meant that way shows only in their names.

enum class EAs : uint8 { Plain, Truth, Truths, Words, WordList, Hover, Click, Parts, Any };

EAs Within(EAs Of, const FString& Key)
{
	static const auto Set = [](const TCHAR* Names) { TArray<FString> A; FString(Names).ParseIntoArrayWS(A); return TSet<FString>(A); };
	if (Of == EAs::Words)
	{
		static const TSet<FString> Yes = Set(TEXT("bold italic underlined strikethrough obfuscated interpret plain hat")); if (Yes.Contains(Key)) return EAs::Truth;
		if (Key == TEXT("extra") || Key == TEXT("with")) return EAs::WordList; if (Key == TEXT("separator") || Key == TEXT("fallback")) return EAs::Words; return Key == TEXT("click_event") ? EAs::Click : Key == TEXT("hover_event") ? EAs::Hover : EAs::Plain;
	}
	if (Of == EAs::Hover) return Key == TEXT("components") ? EAs::Parts : Key == TEXT("value") || Key == TEXT("name") ? EAs::Words : EAs::Plain;
	if (Of != EAs::Any) return EAs::Plain;
	static const TSet<FString> Yes = Set(TEXT("can_sprint interact_vibrations can_always_eat has_consume_particles directional_particles correct_for_drops can_destroy_blocks_in_creative dispensable swappable damage_on_hurt equip_on_interact can_be_sheared deals_knockback dismounts split_lines hide_tooltip ambient show_particles show_icon resolved tracked has_trail has_twinkle has_glowing_text decal"));
	static const TSet<FString> Texts = Set(TEXT("raw filtered description value")), Lists = Set(TEXT("messages filtered_messages"));
	return Yes.Contains(Key) ? EAs::Truth : Texts.Contains(Key) ? EAs::Words : Lists.Contains(Key) ? EAs::WordList : Key == TEXT("flags") ? EAs::Truths : Key == TEXT("components") ? EAs::Parts : Key == TEXT("entity_data") ? EAs::Plain : EAs::Any;
}
EAs OfPart(const FString& Name) // a component written as a tree
{
	static const TMap<FString, EAs> Known = { { TEXT("custom_name"), EAs::Words }, { TEXT("item_name"), EAs::Words }, { TEXT("lore"), EAs::WordList }, { TEXT("enchantment_glint_override"), EAs::Truth }, { TEXT("custom_data"), EAs::Plain }, { TEXT("bucket_entity_data"), EAs::Plain }, { TEXT("entity_data"), EAs::Plain }, { TEXT("block_entity_data"), EAs::Plain } };
	const EAs* As = Known.Find(Name); return As ? *As : EAs::Any;
}

uint32 Tree(const FNbtTag& T, EAs As, bool& bExact)
{
	switch (T.Type)
	{
	case ENbtType::Byte: return As == EAs::Truth ? Truth(T.B != 0) : Tiny(T.B);
	case ENbtType::Short: return One(FPrint::Short, T.S);
	case ENbtType::Int: return Whole(T.I);
	case ENbtType::Long: return One(FPrint::Long, T.L);
	case ENbtType::Float: return Real(T.F);
	case ENbtType::Double: return One(FPrint::Double, T.D);
	case ENbtType::String: return Said(T.Str);
	case ENbtType::ByteArray: return Row(FPrint::Bytes, T.ByteArray);
	case ENbtType::IntArray: return Row(FPrint::Ints, T.IntArray);
	case ENbtType::LongArray: return Row(FPrint::Longs, T.LongArray);
	case ENbtType::List:
	{
		if (As == EAs::Words) { bExact = false; As = EAs::Plain; } // a text as a list of its pieces: the game never writes it so
		const EAs Each = As == EAs::WordList ? EAs::Words : As == EAs::Truths ? EAs::Truth : As; FList L; for (const auto& E : T.List) if (E) L.Add(Tree(*E, Each, bExact)); return Print(L);
	}
	case ENbtType::Compound:
	{
		if (As == EAs::Click) if (const FNbtTag* D = T.Find(TEXT("dialog")); D && D->Type != ENbtType::String) bExact = false; // a page written in place
		FMap M;
		for (const auto& E : T.Compound)
		{
			if (!E.Value) continue; EAs In = Within(As, E.Key);
			if (As == EAs::Parts) { FString Name = E.Key; if (Name.StartsWith(TEXT("!"))) In = EAs::Plain; else { Name.RemoveFromStart(TEXT("minecraft:")); In = OfPart(Name); if (Name == TEXT("lock") && E.Value->Find(TEXT("predicates"))) bExact = false; } }
			M.Add(E.Key, Tree(*E.Value, In, bExact));
		}
		return M;
	}
	default: return FPrint(FPrint::Nothing);
	}
}

// ---- how the parts of a stack are written ----
// i: a VarInt; y: a VarInt that counts as a byte; I, f, d, b: a whole number, a point number, a long one, yes or no; u: a name; t: a text; n: a tree; s: a sound; P: a place; U: a player's number; @: nothing; T: a stack; p: a part's name; Q: parts; S: slots, some empty;
// D<x>: a kind of the registry x and a tree. <x>: an entry of a registry, <x|v>: or a value in place. {x}: a set of entries. [a b]: one of these words by its number. *v: a list; ov: the same, one alone stands for itself; 4v: four; %kv: a map. +v|w+: a yes or no says which. $x: described below.
// /a b(..)/: a kind and what belongs to it. !v: the server has no fingerprint for it. (name:v name?v name=x:v): a record; ?: may be missing, =x: is left out when it is x ('..': as bytes). In a record +..|..+ chooses between fields.
const TCHAR* const Written[][2] =
{
	{ TEXT("damage max_damage max_stack_size repair_cost map_id ominous_bottle_amplifier"), TEXT("i") }, { TEXT("enchantments stored_enchantments"), TEXT("%<enchantment>i") }, { TEXT("block_state"), TEXT("%uu") },
	{ TEXT("custom_name item_name"), TEXT("t") }, { TEXT("lore"), TEXT("*t") }, { TEXT("unbreakable glider waxed"), TEXT("@") }, { TEXT("creative_slot_lock"), TEXT("!@") }, { TEXT("additional_trade_cost map_post_processing"), TEXT("!i") },
	{ TEXT("custom_data bucket_entity_data intangible_projectile dispense_behavior map_decorations debug_stick_state recipes lock container_loot"), TEXT("n") }, { TEXT("item_model tooltip_style note_block_sound"), TEXT("u") },
	{ TEXT("enchantment_glint_override"), TEXT("b") }, { TEXT("minimum_attack_charge potion_duration_scale"), TEXT("f") }, { TEXT("dyed_color"), TEXT("I") }, { TEXT("rarity"), TEXT("[common uncommon rare epic]") }, { TEXT("break_sound"), TEXT("s") },
	{ TEXT("use_effects"), TEXT("(can_sprint=0:b interact_vibrations=1:b speed_multiplier=0.2:f)") }, { TEXT("can_place_on can_break"), TEXT("o$block") }, { TEXT("$block"), TEXT("(blocks?{block} state?%u+u|(min?u max?u)+ nbt?!n components=:Q ~)") },
	{ TEXT("attribute_modifiers"), TEXT("*(type:<attribute> id:u amount:d operation:[add_value add_multiplied_base add_multiplied_total] slot=any:[any mainhand offhand hand feet legs chest head armor body saddle] display='00':/default hidden override(value:t)/)") },
	{ TEXT("custom_model_data"), TEXT("(floats=:*f flags=:*b strings=:*u colors=:*I)") }, { TEXT("tooltip_display"), TEXT("(split_lines=1:b hide_tooltip=0:b hidden_components=:*p)") }, { TEXT("food"), TEXT("(nutrition:i saturation:f can_always_eat=0:b)") },
	{ TEXT("consumable"), TEXT("(consume_seconds=1.6:f animation=eat:[none eat drink block bow trident crossbow spyglass toot_horn brush bundle spear] sound?s has_consume_particles=1:b on_consume_effects=:*$eaten)") },
	{ TEXT("$eaten"), TEXT("/minecraft:apply_effects(effects:*$effect probability=1:f) minecraft:remove_effects(effects:{mob_effect}) minecraft:clear_all_effects minecraft:teleport_randomly(diameter=16:f directional_particles=1:b) minecraft:play_sound(sound:s)/") },
	{ TEXT("$effect"), TEXT("(id:<mob_effect> amplifier=0:y duration=0:i ambient=0:b show_particles=1:b show_icon:b hidden_effect?$weaker)") }, { TEXT("$weaker"), TEXT("(amplifier=0:y duration=0:i ambient=0:b show_particles=1:b show_icon:b hidden_effect?$weaker)") },
	{ TEXT("use_remainder sulfur_cube_content"), TEXT("T") }, { TEXT("use_cooldown"), TEXT("(seconds:f cooldown_group?u)") }, { TEXT("damage_resistant"), TEXT("(types:{damage_type})") },
	{ TEXT("tool"), TEXT("(rules:*(blocks:{block} speed?f correct_for_drops?b) default_mining_speed=1:f damage_per_block=1:i can_destroy_blocks_in_creative=1:b)") }, { TEXT("weapon"), TEXT("(item_damage_per_attack=1:i disable_blocking_for_seconds=0:f)") },
	{ TEXT("attack_range"), TEXT("(min_reach=0:f max_reach=3:f min_creative_reach=0:f max_creative_reach=5:f hitbox_margin=0.3:f mob_factor=1:f)") }, { TEXT("enchantable"), TEXT("(value:i)") }, { TEXT("villager_food"), TEXT("(nutrition:i)") },
	{ TEXT("equippable"), TEXT("(slot:[mainhand feet legs chest head offhand body saddle] equip_sound?s asset_id?u camera_overlay?u allowed_entities?{entity_type} dispensable=1:b swappable=1:b damage_on_hurt=1:b equip_on_interact=0:b can_be_sheared=0:b shearing_sound?s)") },
	{ TEXT("repairable"), TEXT("(items:{item})") }, { TEXT("death_protection"), TEXT("(death_effects=:*$eaten)") },
	{ TEXT("blocks_attacks"), TEXT("(block_delay_seconds=0:f disable_cooldown_scale=1:f damage_reductions='0142b4000000000000003f800000':*(horizontal_blocking_angle=90:f type?{damage_type} base:f factor:f) item_damage='3f800000000000003f800000':(threshold:f base:f factor:f) bypassed_by?{damage_type} block_sound?s disabled_sound?s)") },
	{ TEXT("piercing_weapon"), TEXT("(deals_knockback=1:b dismounts=0:b sound?s hit_sound?s)") }, { TEXT("$when"), TEXT("(max_duration_ticks:i min_speed=0:f min_relative_speed=0:f)") },
	{ TEXT("kinetic_weapon"), TEXT("(contact_cooldown_ticks=10:i delay_ticks=0:i dismount_conditions?$when knockback_conditions?$when damage_conditions?$when forward_movement=0:f damage_multiplier=1:f sound?s hit_sound?s)") },
	{ TEXT("attack_animation interact_animation"), TEXT("(type=whack:[none whack stab] duration=6:i)") }, { TEXT("charged_projectiles bundle_contents"), TEXT("*T") }, { TEXT("potion_contents"), TEXT("(potion?<potion> custom_color?I custom_effects=:*$effect custom_name?u)") },
	{ TEXT("suspicious_stew_effects"), TEXT("*(id:<mob_effect> duration=160:i)") }, { TEXT("writable_book_content"), TEXT("(pages=:*(raw:u filtered?u))") }, { TEXT("written_book_content"), TEXT("(title:(raw:u filtered?u) author:u generation=0:i pages=:*(raw:t filtered?t) resolved=0:b)") },
	{ TEXT("provides_trim_material"), TEXT("<trim_material|(palette_id:u description:t)>") }, { TEXT("trim"), TEXT("(material:$provides_trim_material pattern:<trim_pattern|(asset_id:u description:t decal:b)>)") }, { TEXT("entity_data"), TEXT("D<entity_type>") }, { TEXT("block_entity_data"), TEXT("D<block_entity_type>") },
	{ TEXT("instrument"), TEXT("<instrument|(sound_event:s use_duration:f range:f durability_damage=0:i description:t)>") }, { TEXT("jukebox_playable"), TEXT("<jukebox_song|!(a:s b:t c:f d:i)>") }, { TEXT("painting/variant"), TEXT("<painting_variant|!(a:i b:i c:u d?n e?n)>") },
	{ TEXT("provides_banner_patterns"), TEXT("{banner_pattern}") }, { TEXT("provides_pottery_pattern"), TEXT("<decorated_pot_pattern>") }, { TEXT("lodestone_tracker"), TEXT("(target?(dimension:u pos:P) tracked=1:b)") },
	{ TEXT("firework_explosion"), TEXT("(shape:[small_ball large_ball star creeper burst] colors=:*I fade_colors=:*I has_trail=0:b has_twinkle=0:b)") }, { TEXT("fireworks"), TEXT("(flight_duration=0:y explosions=:*$firework_explosion)") },
	{ TEXT("profile"), TEXT("(+id:U name:u|name?u id?U+ properties=:*(name:u value:u signature?u) texture?u cape?u elytra?u model?[wide slim])") }, { TEXT("banner_patterns"), TEXT("*(pattern:<banner_pattern|(asset_id:u translation_key:u)> color:$dye)") }, { TEXT("pot_decorations"), TEXT("(back?T left?T right?T front?T)") },
	{ TEXT("container"), TEXT("S") }, { TEXT("bees"), TEXT("*(entity_data:D<entity_type> ticks_in_hive:i min_ticks_in_hive:i)") }, { TEXT("compostable"), TEXT("(layers:+I|u+)") }, { TEXT("cooking_fuel"), TEXT("(burn_time:+I|u+ speed_multiplier:+f|u+)") }, { TEXT("brewing_fuel"), TEXT("(uses:+I|u+ speed_multiplier:+f|u+)") },
	{ TEXT("mob_visibility"), TEXT("(targeting_entity_types:{entity_type} visibility:f)") }, { TEXT("sign_text_front sign_text_back"), TEXT("(messages:4t filtered_messages?4t color:$dye has_glowing_text:b)") },
	{ TEXT("dye base_color sheep/color shulker/color cat/collar wolf/collar tropical_fish/base_color tropical_fish/pattern_color"), TEXT("[white orange magenta light_blue yellow lime pink gray light_gray cyan purple blue brown green red black]") },
	{ TEXT("damage_type"), TEXT("<damage_type>") }, { TEXT("block_transformer"), TEXT("<block_transformer>") }, { TEXT("villager/variant"), TEXT("<villager_type>") }, { TEXT("fox/variant"), TEXT("[red snow]") }, { TEXT("salmon/size"), TEXT("[small medium large]") }, { TEXT("parrot/variant"), TEXT("[red_blue blue green yellow_blue gray]") },
	{ TEXT("mooshroom/variant"), TEXT("[red brown]") }, { TEXT("horse/variant"), TEXT("[white creamy chestnut brown black gray dark_brown]") }, { TEXT("llama/variant"), TEXT("[creamy white brown gray]") }, { TEXT("axolotl/variant"), TEXT("[lucy wild gold cyan blue]") },
	{ TEXT("rabbit/variant"), TEXT("[brown white black white_splotched gold salt|99 evil]") }, { TEXT("tropical_fish/pattern"), TEXT("[kob|256 sunstreak|512 snooper|768 dasher|1024 brinely|1280 spotty|1 flopper|257 stripey|513 glitter|769 blockfish|1025 betty|1281 clayfish]") },
};

const TCHAR* WrittenAs(const FString& Name)
{
	static const TMap<FString, const TCHAR*> All = [] { TMap<FString, const TCHAR*> M; for (const auto& W : Written) { TArray<FString> Names; FString(W[0]).ParseIntoArrayWS(Names); for (const FString& N : Names) M.Add(N, W[1]); } return M; }();
	if (const TCHAR* const* W = All.Find(Name)) return *W;
	// The kinds of an animal are a registry that is called like the part, and so are its colours.
	static TMap<FString, FString> Made; if (const FString* W = Made.Find(Name)) return **W;
	if (Name.EndsWith(TEXT("/collar")) || Name.EndsWith(TEXT("/color"))) return *All.Find(TEXT("dye")); if (!Name.EndsWith(TEXT("variant"))) return nullptr;
	return *Made.Add(Name, TEXT("<") + Name.Replace(TEXT("/"), TEXT("_")) + TEXT(">"));
}

bool OnlyHere(const FString& Name) { return Name == TEXT("creative_slot_lock") || Name == TEXT("map_post_processing") || Name == TEXT("additional_trade_cost"); } // never saved, so it does not count

struct FTaker // reads values off the wire and takes their fingerprints
{
	FMCReader& R; bool bOk = true, bExact = true, bKnown = true; int32 Deep = 0; FString Part; const FMCModPart* Mod = nullptr; // Mod: a value of a mod, whose fingerprint only the mod knows; bKnown false: a number that its registry does not have
	explicit FTaker(FMCReader& In) : R(In) {}

	uint32 Bad() { bOk = false; return 0; }
	int32 Count() { const int32 N = R.ReadVarInt(); if (N >= 0 && N <= R.Remaining()) return N; bOk = false; return 0; }
	uint32 Tag(EAs As) { FNbtTag T; return R.Eof() || !FMCNbt_ReadTag(R, T) ? Bad() : Tree(T, As, bExact); }

	FString Named(const FString& Registry, int32 Id)
	{
		static const TMap<FString, TArrayView<const char* const>> Own = { { TEXT("entity_type"), MakeArrayView(MCEntityTypes::GEntityTypeIds) }, { TEXT("block"), MakeArrayView(MCMenuRulesGen::GBlocks) }, { TEXT("mob_effect"), MakeArrayView(MCMenuRulesGen::GMobEffects) }, { TEXT("potion"), MakeArrayView(MCMenuRulesGen::GPotions) },
			{ TEXT("attribute"), MakeArrayView(MCMenuRulesGen::GAttributes) }, { TEXT("block_entity_type"), MakeArrayView(MCMenuRulesGen::GBlockEntityTypes) }, { TEXT("villager_type"), MakeArrayView(MCMenuRulesGen::GVillagerTypes) } }; // these never come from the server
		const FString Full = TEXT("minecraft:") + Registry; FString S; const auto* List = Own.Find(Registry); const bool bItem = Registry == TEXT("item");
		if (bItem) S = MCItemModels::NameOf(Id); else if (Registry == TEXT("sound_event")) S = MCBlockFx::SoundName(Id); else if (List) { if (List->IsValidIndex(Id)) S = (*List)[Id]; } else S = MCEntity_RegistryName(*Full, Id);
		if (S.IsEmpty()) { bExact = false; if (Id < 0 || bItem || MCEntity_RegistryNum(*Full) > 0) bKnown = false; return S; } // a registry that the server has never sent says nothing about the number
		return S.Contains(TEXT(":")) ? S : TEXT("minecraft:") + S;
	}
	FString PartName(int32 Id) { if (Id >= 0 && Id < (int32)GCompTypeCount) return FString(GCompTypes[Id].Name); if (const FMCModPart* M = MCMods_Parts(TEXT("part")).Find(Id)) { Mod = M; return M->Name; } bOk = false; return FString(); }

	uint32 Parts(int32 Has, int32 Lost)
	{
		FMap M; for (int32 I = 0; I < Has && bOk; ++I) { const FString Name = PartName(R.ReadVarInt()); const bool bWas = bExact; const uint32 H = Component(Name); if (OnlyHere(Name)) bExact = bWas; else M.Add(TEXT("minecraft:") + Name, H); }
		for (int32 I = 0; I < Lost && bOk; ++I) if (const FString Name = PartName(R.ReadVarInt()); !OnlyHere(Name)) M.Add(TEXT("!minecraft:") + Name, FMap()); return M;
	}
	uint32 Stack()
	{
		FMap M; M.Add(TEXT("id"), Said(Named(TEXT("item"), R.ReadVarInt()))); if (const int32 N = R.ReadVarInt(); N != 1) M.Add(TEXT("count"), Whole(N));
		const int32 Has = R.ReadVarInt(), Lost = R.ReadVarInt(); if (Has < 0 || Lost < 0 || Has + Lost > R.Remaining() + 1) return Bad(); const uint32 H = Parts(Has, Lost); if (Has || Lost) M.Add(TEXT("components"), H); return M;
	}
	uint32 Component(const FString& Name)
	{
		if (Mod) { bExact = false; const FMCModPart* M = Mod; Mod = nullptr; return M->Name == Name && MCStack_SkipShape(R, M->Shape) ? 0 : Bad(); } if (!bOk || Deep > 40) return Bad(); const TCHAR* F = WrittenAs(Name); if (!F) return Bad(); const TGuardValue<int32> Down(Deep, Deep + 1); const TGuardValue<FString> As(Part, Name); return Value(F);
	}

	// ---- by the description ----

	static FString Until(const TCHAR*& F, const TCHAR* Ends) { const TCHAR* From = F; while (*F && !FCString::Strchr(Ends, *F)) ++F; return FString::ConstructFromPtrSize(From, (int32)(F - From)); }
	static void Over(const TCHAR*& F, TCHAR End) // behind the next End that is not inside of something
	{
		for (int32 In = 0; *F; ++F) { if (!In && *F == End) { ++F; return; } if (FCString::Strchr(TEXT("([{<"), *F)) ++In; else if (FCString::Strchr(TEXT(")]}>"), *F)) --In; }
	}
	static void Pass(const TCHAR*& F) // over one value
	{
		while (*F && FCString::Strchr(TEXT("*o4!D"), *F)) ++F; const TCHAR C = *F++;
		if (C == '%') { Pass(F); Pass(F); } else if (C == '(') Over(F, ')'); else if (C == '[') Over(F, ']'); else if (C == '{') Over(F, '}'); else if (C == '<') Over(F, '>'); else if (C == '+') Over(F, '+'); else if (C == '/') Over(F, '/'); else if (C == '$') while (FChar::IsAlpha(*F) || *F == '_') ++F;
	}
	uint32 Many(const TCHAR*& F, int32 N, bool bAlone)
	{
		FList L; const TCHAR* const From = F; Pass(F); for (int32 I = 0; I < N && bOk; ++I) { const TCHAR* G = From; L.Add(Value(G)); } return bAlone && L.Num() == 1 ? L[0] : Print(L);
	}
	uint32 Default(const FString& What, const TCHAR* F) // the fingerprint of the value that is left out
	{
		if (What.StartsWith(TEXT("'"))) { TArray<uint8> B; B.SetNumUninitialized((What.Len() - 2) / 2); HexToBytes(What.Mid(1, What.Len() - 2), B.GetData()); FMCReader In(B); FTaker T(In); return T.Value(F); }
		switch (*F) { case '*': return Print(FList()); case 'Q': return FMap(); case 'f': return Real(FCString::Atof(*What)); case 'b': return Truth(What == TEXT("1")); case 'y': return Tiny((int8)FCString::Atoi(*What)); case '[': return Said(What); default: return Whole(FCString::Atoi(*What)); }
	}
	void Fields(const TCHAR*& F, FMap& M, TCHAR End)
	{
		while (*F && *F != End && bOk)
		{
			if (*F == ' ') { ++F; continue; }
			if (*F == '~') { ++F; if (const int32 N = Count()) { bExact = false; for (int32 I = 0; I < N && bOk; ++I) { R.ReadVarInt(); Tag(EAs::Plain); } } continue; } // conditions about parts
			if (*F == '+') { ++F; if (R.ReadBool()) { Fields(F, M, '|'); Over(F, '+'); } else { Over(F, '|'); Fields(F, M, '+'); if (*F) ++F; } continue; }
			const FString Name = Until(F, TEXT(":?=")); const TCHAR How = *F++; FString Usual; if (How == '=') { Usual = Until(F, TEXT(":")); ++F; }
			if (How == '?' && !R.ReadBool()) { Pass(F); continue; } const TCHAR* const At = F; const uint32 H = Value(F); if (How != '=' || H != Default(Usual, At)) M.Add(Name, H);
		}
	}
	uint32 Value(const TCHAR*& F)
	{
		if (!bOk) { Pass(F); return 0; }
		switch (*F++)
		{
		case 'i': return Whole(R.ReadVarInt()); case 'y': return Tiny((int8)R.ReadVarInt()); case 'I': return Whole(R.ReadInt()); case 'f': return Real(R.ReadFloat()); case 'd': return One(FPrint::Double, R.ReadDouble()); case 'b': return Truth(R.ReadBool()); case 'u': return Said(R.ReadUtf());
		case '@': return FMap(); case 't': return Tag(EAs::Words); case 'n': return Tag(OfPart(Part)); case 'T': return Stack(); case 'p': return Said(TEXT("minecraft:") + PartName(R.ReadVarInt())); case 'Q': return Parts(Count(), 0); case '!': bExact = false; return Value(F);
		case 'P': { const FIntVector At = R.ReadBlock(); return Row(FPrint::Ints, TArray<int32>{ At.X, At.Y, At.Z }); }
		case 'U': { TArray<int32> A; for (int32 I = 0; I < 4; ++I) A.Add(R.ReadInt()); return Row(FPrint::Ints, A); }
		case 's': { const int32 Id = R.ReadVarInt(); if (Id) return Said(Named(TEXT("sound_event"), Id - 1)); const TCHAR* G = TEXT("(sound_id:u range?f)"); return Value(G); }
		case 'S': { FList L; const int32 N = Count(); for (int32 I = 0; I < N && bOk; ++I) if (R.ReadBool()) { FMap M; M.Add(TEXT("slot"), Whole(I)); M.Add(TEXT("item"), Stack()); L.Add(M); } return Print(L); }
		case 'D': { ++F; const FString Kind = Named(Until(F, TEXT(">")), R.ReadVarInt()); ++F; FNbtTag T; if (R.Eof() || !FMCNbt_ReadTag(R, T)) return Bad(); T.Compound.Remove(TEXT("id")); FMap M; for (const auto& E : T.Compound) if (E.Value) M.Add(E.Key, Tree(*E.Value, EAs::Plain, bExact)); M.Add(TEXT("id"), Said(Kind)); return M; }
		case '*': return Many(F, Count(), false); case 'o': return Many(F, Count(), true); case '4': return Many(F, 4, false);
		case '%': { const int32 N = Count(); FMap M; const TCHAR* const From = F; Pass(F); Pass(F); for (int32 I = 0; I < N && bOk; ++I) { const TCHAR* G = From; const uint32 Key = Value(G); M.Add(Key, Value(G)); } return M; }
		case '(': { FMap M; Fields(F, M, ')'); if (*F) ++F; return M; }
		case '+': { uint32 H; if (R.ReadBool()) { H = Value(F); Over(F, '+'); } else { Over(F, '|'); H = Value(F); ++F; } return H; }
		case '$': { const TCHAR* const From = F - 1; while (FChar::IsAlpha(*F) || *F == '_') ++F; const FString Name = FString::ConstructFromPtrSize(From, (int32)(F - From)); const TCHAR* G = WrittenAs(Name); if (!G) G = WrittenAs(Name.Mid(1)); if (!G || Deep > 40) return Bad(); const TGuardValue<int32> Down(Deep, Deep + 1); return Value(G); }
		case '<': // an entry, or 0 and the value itself
		{
			const FString Registry = Until(F, TEXT("|>")); int32 Id = R.ReadVarInt(); const bool bInPlace = *F == '|'; if (bInPlace) { ++F; if (Id-- == 0) { const uint32 H = Value(F); ++F; return H; } Pass(F); } ++F; return Said(Named(Registry, Id));
		}
		case '{': // 0: a tag by its name, else one more than there are
		{
			const FString Registry = Until(F, TEXT("}")); ++F; const int32 N = R.ReadVarInt() - 1; if (N < 0) return Said(TEXT("#") + R.ReadUtf()); if (N > R.Remaining()) return Bad(); FList L; for (int32 I = 0; I < N; ++I) L.Add(Said(Named(Registry, R.ReadVarInt()))); return N == 1 ? L[0] : Print(L);
		}
		case '[': // counted from 0, or from the number behind a |; a number that is not there means the first
		{
			const int32 Want = R.ReadVarInt(); FString First, Hit; for (int32 At = 0; *F && *F != ']'; ++At) { if (*F == '|') { ++F; At = FCString::Atoi(*Until(F, TEXT(" "))); } if (*F == ' ') ++F; const FString Word = Until(F, TEXT(" |]")); if (First.IsEmpty()) First = Word; if (At == Want) Hit = Word; if (*F == ' ') ++F; } ++F; return Said(Hit.IsEmpty() ? First : Hit);
		}
		case '/':
		{
			const int32 Want = R.ReadVarInt(); if (Want < 0) return Bad(); FMap M; bool bHit = false;
			for (int32 At = 0; *F && *F != '/'; ++At) { while (*F == ' ') ++F; const FString Word = Until(F, TEXT(" (/")); if (At == Want) { bHit = true; M.Add(TEXT("type"), Said(Word)); } if (*F == '(') { ++F; if (At == Want) { Fields(F, M, ')'); ++F; } else Over(F, ')'); } }
			++F; return bHit ? (uint32)M : Bad();
		}
		}
		return Bad();
	}
	uint32 Value(const TCHAR* const& F) { const TCHAR* G = F; return Value(G); }
};
}

bool MCItemHash_Component(FMCReader& R, const FString& Name, int32& OutHash, bool& bExact) { FTaker T(R); OutHash = (int32)T.Component(Name); bExact = T.bExact; return T.bOk; }

bool MCItemHash_PredicateNbt(FMCReader& R, FNbtTag& Out)
{
	const auto Text = [](const FString& S) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); T->Type = ENbtType::String; T->Str = S; return T; }; const auto New = [](ENbtType Kind) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); T->Type = Kind; return T; };
	Out = FNbtTag(); Out.Type = ENbtType::List; FTaker All(R);
	for (int32 N = All.Count(); N > 0 && All.bOk; --N)
	{
		FMCReader In = R; FTaker Look(In); TUniquePtr<FNbtTag> One = New(ENbtType::Compound); // In reads what is wanted here, R the whole of it
		if (In.ReadBool())
		{
			if (const int32 Blocks = In.ReadVarInt() - 1; Blocks < 0) One->Compound.Add(TEXT("blocks"), Text(TEXT("#") + In.ReadUtf()));
			else { TUniquePtr<FNbtTag> L = New(ENbtType::List); for (int32 I = 0; I < Blocks && !In.Eof(); ++I) L->List.Add(Text(Look.Named(TEXT("block"), In.ReadVarInt()))); One->Compound.Add(TEXT("blocks"), MoveTemp(L)); }
		}
		if (In.ReadBool())
		{
			TUniquePtr<FNbtTag> State = New(ENbtType::Compound);
			for (int32 K = Look.Count(); K > 0; --K)
			{
				const FString Name = In.ReadUtf(); if (In.ReadBool()) { State->Compound.Add(Name, Text(In.ReadUtf())); continue; }
				TUniquePtr<FNbtTag> Range = New(ENbtType::Compound); for (const TCHAR* End : { TEXT("min"), TEXT("max") }) if (In.ReadBool()) Range->Compound.Add(End, Text(In.ReadUtf())); State->Compound.Add(Name, MoveTemp(Range));
			}
			One->Compound.Add(TEXT("state"), MoveTemp(State));
		}
		if (In.ReadBool()) { TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>(); FMCNbt_ReadTag(In, *T); One->Compound.Add(TEXT("nbt"), MoveTemp(T)); }
		const TCHAR* F = WrittenAs(TEXT("$block")); All.Value(F); Out.List.Add(MoveTemp(One));
	}
	return All.bOk;
}

bool MCItemHash_Patch(const TArray<uint8>& Patch, FMCHashedPatch& Out)
{
	Out = FMCHashedPatch(); if (!Patch.Num()) return true; FMCReader R(Patch); const int32 Has = R.ReadVarInt(), Lost = R.ReadVarInt(); if (Has < 0 || Lost < 0 || Has + Lost > Patch.Num()) return false;
	for (int32 I = 0; I < Has; ++I)
	{
		FTaker T(R); const int32 Id = R.ReadVarInt(); const FString Name = T.PartName(Id); const uint32 H = T.Component(Name); if (!T.bOk) { UE_LOG(LogMCUnreal, Warning, TEXT("item hash: component %d (%s) could not be read"), Id, *Name); return false; }
		if (T.bExact) Out.Added.Emplace(Id, (int32)H); else Out.bExact = false; // left out: the server sees that it is missing and sends the slot again
	}
	for (int32 I = 0; I < Lost; ++I) Out.Removed.Add(R.ReadVarInt()); return true;
}

void MCItemHash_WriteStack(FMCWriter& W, const FMCHudState::FSlot& S)
{
	const bool bAny = S.Count > 0 && S.ItemId >= 0; W.WriteBool(bAny); if (!bAny) return;
	FMCHashedPatch P; if (!MCItemHash_Patch(S.Ext.Patch, P)) P = FMCHashedPatch(); W.WriteVarInt(S.ItemId); W.WriteVarInt(S.Count);
	W.WriteVarInt(P.Added.Num()); for (const auto& A : P.Added) { W.WriteVarInt(A.Key); W.WriteInt(A.Value); } W.WriteVarInt(P.Removed.Num()); for (const int32 Id : P.Removed) W.WriteVarInt(Id);
}

bool MCItemHash_WriteUntrusted(FMCWriter& W, const FMCHudState::FSlot& S, FString& Why)
{
	if (S.Count <= 0 || S.ItemId <= 0) { W.WriteVarInt(0); return true; }
	if (S.Count > 99 || MCItemModels::NameOf(S.ItemId).IsEmpty()) { Why = FString::Printf(TEXT("item %d with count %d"), S.ItemId, S.Count); return false; }
	const TArray<uint8>& Patch = S.Ext.Patch; FMCWriter Out; Out.WriteVarInt(S.Count); Out.WriteVarInt(S.ItemId); TArray<uint8> Longer = Patch; Longer.AddZeroed(64); FMCReader R(Longer); // with zeros behind it, so that a value that wants more than there is runs over the end and is noticed
	const int32 Has = R.ReadVarInt(), Lost = R.ReadVarInt(); if (Has < 0 || Lost < 0 || (int64)Has + Lost > Patch.Num()) { Why = TEXT("the numbers of components"); return false; } Out.WriteVarInt(Has); Out.WriteVarInt(Lost);
	for (int32 I = 0; I < Has; ++I)
	{
		FTaker T(R); const int32 Id = R.ReadVarInt(), From = R.Tell(); const FString Name = T.PartName(Id); T.Component(Name); const int32 Size = R.Tell() - From;
		if (!T.bOk || !T.bKnown || From + Size > Patch.Num()) { Why = FString::Printf(TEXT("component %d %s (%s)"), Id, *Name, !T.bOk ? TEXT("not readable") : !T.bKnown ? TEXT("id outside its registry") : TEXT("longer than the stack")); return false; }
		Out.WriteVarInt(Id); Out.WriteVarInt(Size); Out.WriteBytes(Longer.GetData() + From, Size);
	}
	for (int32 I = 0; I < Lost; ++I) { const int32 Id = R.ReadVarInt(); if (Id < 0 || (Id >= (int32)GCompTypeCount && !MCMods_Parts(TEXT("part")).Contains(Id))) { Why = FString::Printf(TEXT("removed component type %d"), Id); return false; } Out.WriteVarInt(Id); }
	if (Patch.Num() && R.Tell() != Patch.Num()) { Why = FString::Printf(TEXT("components end at %d of %d bytes"), R.Tell(), Patch.Num()); return false; }
	W.WriteBytes(Out.Data); return true;
}

// ---- values whose fingerprints are known ----

bool MCItemHash_SelfTest(FString& OutReport)
{
	static const struct { const TCHAR *Name, *Bytes; uint32 Hash; } Known[] =
	{
		{ TEXT("damage"), TEXT("05"), 0x2672E6EF }, { TEXT("unbreakable"), TEXT(""), 0xC574B4C8 }, { TEXT("custom_name"), TEXT("08000454657374"), 0x56E136B9 }, { TEXT("custom_name"), TEXT("0a08000474657874000141010004626f6c640100"), 0xAD23FD73 },
		{ TEXT("custom_name"), TEXT("0a08000474657874000009000565787472610a000000020800000001610008000474657874000162080005636f6c6f7200037265640000"), 0x4F1EC3CC }, { TEXT("food"), TEXT("043e99999a00"), 0xE046B2D1 }, { TEXT("block_state"), TEXT("02036c6974047472756506666163696e67056e6f727468"), 0x3FB98894 },
		{ TEXT("fireworks"), TEXT("0201010100ff0000000100"), 0xC484FC78 }, { TEXT("lodestone_tracker"), TEXT("01136d696e6563726166743a6f766572776f726c64fffffec00000704000"), 0xC7E8684D }, { TEXT("potion_contents"), TEXT("0001ffffffff010001c8010001010000"), 0xE91F4F16 },
		{ TEXT("container"), TEXT("0300010103000001010101000307"), 0xE2818653 }, { TEXT("damage_resistant"), TEXT("00116d696e6563726166743a69735f66697265"), 0x61FFE01C }, { TEXT("attribute_modifiers"), TEXT("01010b6d696e6563726166743a784004000000000000000800"), 0xD53A65BA },
		{ TEXT("custom_data"), TEXT("0a01000162010400016c00000000000000090b00016900000002000000010000000200"), 0xBBC794A2 }, { TEXT("written_book_content"), TEXT("015400024d650101080001700001"), 0x430DD6F7 },
	};
	bool bAll = MCItemHash_Crc32c((const uint8*)"123456789", 9) == 0xE3069283; OutReport = bAll ? TEXT("crc32c ok") : TEXT("crc32c WRONG");
	for (const auto& K : Known)
	{
		TArray<uint8> B; B.SetNumUninitialized(FCString::Strlen(K.Bytes) / 2); HexToBytes(FString(K.Bytes), B.GetData()); FMCReader R(B); int32 H = 0; bool bExact = true; const bool bOk = MCItemHash_Component(R, K.Name, H, bExact) && bExact && R.Eof() && (uint32)H == K.Hash; bAll &= bOk;
		OutReport += FString::Printf(TEXT("; %s %s"), K.Name, bOk ? TEXT("ok") : *FString::Printf(TEXT("WRONG 0x%08X instead of 0x%08X, read %d of %d"), (uint32)H, K.Hash, R.Tell(), B.Num()));
	}
	for (const auto& W : Written) { TArray<FString> Names; FString(W[0]).ParseIntoArrayWS(Names); const TCHAR* F = W[1]; FTaker::Pass(F); if (*F) { bAll = false; OutReport += FString::Printf(TEXT("; the description of %s ends too early"), *Names[0]); } }
	for (const FCCompType& T : GCompTypes) if (!WrittenAs(FString(T.Name))) { bAll = false; OutReport += FString::Printf(TEXT("; nothing says how %hs is written"), T.Name); }
	return bAll;
}
static FAutoConsoleCommand GMCItemHashTestCmd(TEXT("mc.itemhash.test"), TEXT("Checks the item component hashes of container clicks against known values."), FConsoleCommandDelegate::CreateLambda([] { FString S; const bool b = MCItemHash_SelfTest(S); UE_LOG(LogMCUnreal, Display, TEXT("item hash test %s: %s"), b ? TEXT("PASSED") : TEXT("FAILED"), *S); }));
