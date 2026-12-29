#include "Gui/MCStackFacts.h"
#include "Entity/MCSkins.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCRichText.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCItemHash.h"
#include "Net/MCRegistryData.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
using FFacts = FMCStackFacts;

// ---- what kinds of items have by themselves
struct FKind { TSet<int32> Parts; FString Song, Horn; };
const FKind& KindOf(const FString& Item)
{
	static const TMap<FString, FKind> All = []
	{
		TMap<FString, FKind> M; TArray<FString> Rows; FFileHelper::LoadFileToStringArray(Rows, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcitemdefaults.txt")));
		for (const FString& Row : Rows) { TArray<FString> Cell, Ids; if (Row.ParseIntoArray(Cell, TEXT("\t"), false) < 4) continue; FKind& K = M.Add(Cell[0]); Cell[1].ParseIntoArray(Ids, TEXT(",")); for (const FString& Id : Ids) K.Parts.Add(FCString::Atoi(*Id)); K.Song = Cell[2]; K.Horn = Cell[3]; }
		return M;
	}();
	static const FKind Nothing; FString Bare = Item.ToLower(); Bare.RemoveFromStart(TEXT("minecraft:")); const FKind* K = All.Find(Bare); return K ? *K : Nothing;
}
bool OneOf(const TCHAR* List, const FString& Word) { return FString::Printf(TEXT(" %s "), List).Contains(TEXT(" ") + Word + TEXT(" "), ESearchCase::CaseSensitive); }

enum { Armour = 1, Tough = 2, Hit = 3, Pace = 5, Steady = 20 }; // attributes by number
constexpr const TCHAR* Stuffs[] = { TEXT("wooden"), TEXT("stone"), TEXT("copper"), TEXT("iron"), TEXT("golden"), TEXT("diamond"), TEXT("netherite") };
struct FTool { const TCHAR* Kind; float Hit[7], Pace[7]; }; // for each of the stuffs
const FTool Tools[] = {
	{ TEXT("sword"), { 3, 4, 4, 5, 3, 6, 7 }, { -2.4f, -2.4f, -2.4f, -2.4f, -2.4f, -2.4f, -2.4f } }, { TEXT("shovel"), { 1.5f, 2.5f, 2.5f, 3.5f, 1.5f, 4.5f, 5.5f }, { -3, -3, -3, -3, -3, -3, -3 } },
	{ TEXT("pickaxe"), { 1, 2, 2, 3, 1, 4, 5 }, { -2.8f, -2.8f, -2.8f, -2.8f, -2.8f, -2.8f, -2.8f } }, { TEXT("axe"), { 6, 8, 8, 8, 6, 8, 9 }, { -3.2f, -3.2f, -3.2f, -3.1f, -3, -3, -3 } }, { TEXT("hoe"), {}, { -3, -2, -2, -1, -3, 0, 0 } },
	{ TEXT("spear"), { 0, 1, 1, 2, 0, 3, 4 }, { 1 / 0.65f - 4, 1 / 0.75f - 4, 1 / 0.85f - 4, 1 / 0.95f - 4, 1 / 0.95f - 4, 1 / 1.05f - 4, 1 / 1.15f - 4 } } };
struct FPlate { const TCHAR* Stuff; int32 Guard[5]; float Tough, Steady; }; // feet, legs, chest, head, an animal
const FPlate Plates[] = { { TEXT("leather"), { 1, 2, 3, 1, 3 } }, { TEXT("copper"), { 1, 3, 4, 2, 4 } }, { TEXT("chainmail"), { 1, 4, 5, 2 } }, { TEXT("iron"), { 2, 5, 6, 2, 5 } }, { TEXT("golden"), { 1, 3, 5, 2, 7 } }, { TEXT("diamond"), { 3, 6, 8, 3, 11 }, 2 }, { TEXT("turtle"), { 2, 5, 6, 2 } }, { TEXT("netherite"), { 3, 6, 8, 3, 19 }, 3, 0.1f }, { TEXT("wolf"), { 0, 0, 0, 0, 11 } } };

void OwnBoosts(const FString& Item, TArray<FFacts::FBoost>& Out)
{
	auto Add = [&Out](int32 What, double Amount, int32 Worn, const FString& Id) { if (!Amount && What != Hit && What != Pace) return; FFacts::FBoost& B = Out.AddDefaulted_GetRef(); B.What = What; B.Amount = Amount; B.Worn = Worn; B.Id = Id; };
	auto Weapon = [&](float Damage, float Speed) { Add(Hit, Damage, 1, TEXT("minecraft:base_attack_damage")); Add(Pace, Speed, 1, TEXT("minecraft:base_attack_speed")); };
	if (Item == TEXT("mace")) return Weapon(5, -3.4f); if (Item == TEXT("trident")) return Weapon(8, -2.9f); FString Stuff, Kind; if (!Item.Split(TEXT("_"), &Stuff, &Kind)) return;
	for (const FTool& T : Tools) if (Kind == T.Kind) for (int32 I = 0; I < 7; ++I) if (Stuff == Stuffs[I]) return Weapon(T.Hit[I], T.Pace[I]);
	static const TCHAR* const Wear[] = { TEXT("boots"), TEXT("leggings"), TEXT("chestplate"), TEXT("helmet"), TEXT("body") }; int32 Place = 0; if (OneOf(TEXT("horse_armor nautilus_armor armor"), Kind)) Place = 4; else while (Place < 4 && Kind != Wear[Place]) ++Place; if (Place == 4 && !Kind.EndsWith(TEXT("armor"))) return;
	for (const FPlate& P : Plates) if (Stuff == P.Stuff && P.Guard[Place]) { const int32 Worn = Place == 4 ? 9 : 4 + Place; const FString Id = FString(TEXT("minecraft:armor.")) + Wear[Place]; Add(Armour, P.Guard[Place], Worn, Id); Add(Tough, P.Tough, Worn, Id); Add(Steady, P.Steady, Worn, Id); }
}

// ---- what the server put on the stack
FNbtTag Tag(FMCReader& R) { FNbtTag T; FMCNbt_ReadTag(R, T, true); return T; }
FMCRichText Text(FMCReader& R) { return MCText_Read(Tag(R)); }
template<typename F> void Each(FMCReader& R, F Do) { for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) Do(); }
FFacts::FPiece Piece(FMCReader& R)
{
	FFacts::FPiece P; P.Item = R.ReadVarInt(); P.Count = R.ReadVarInt(); const int32 Parts = R.ReadVarInt(), Gone = R.ReadVarInt();
	for (int32 I = 0; I < Parts && !R.Eof(); ++I) { const int32 Id = R.ReadVarInt(); if (Id == MCPart::Name) { P.Name = Text(R); continue; } int32 Hash; bool bExact; if (Id < 0 || Id >= (int32)MCItemIcons::GCompTypeCount || !MCItemHash_Component(R, UTF8_TO_TCHAR(MCItemIcons::GCompTypes[Id].Name), Hash, bExact)) return P; }
	for (int32 I = 0; I < Gone && !R.Eof(); ++I) R.ReadVarInt(); return P;
}
FMCFireworkExplosion Burst(FMCReader& R) { FMCFireworkExplosion E; E.Shape = R.ReadVarInt(); Each(R, [&] { E.Colors.Add(R.ReadInt()); }); Each(R, [&] { E.FadeColors.Add(R.ReadInt()); }); E.bTrail = R.ReadBool(); E.bTwinkle = R.ReadBool(); return E; }
FFacts::FSign Sign(FMCReader& R)
{
	FFacts::FSign S; auto Blank = [&S](const FMCRichText& T) { S.bBlank &= MCTextString(T).IsEmpty(); }; for (FMCRichText& Line : S.Line) { Line = Text(R); Blank(Line); } if (R.ReadBool()) for (int32 I = 0; I < 4; ++I) Blank(Text(R)); const int32 Ink = R.ReadVarInt(); S.bBlank &= !R.ReadBool() && Ink == 15; return S;
}
FString EntryName(const TCHAR* Registry, int32 Id) { FString N = MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Registry), Id); N.RemoveFromStart(TEXT("minecraft:")); return N; }
FString Entry(const TCHAR* Registry, FMCReader& R) { return EntryName(Registry, MCReg_ReadHolder(Registry, R)); }

void Take(int32 Part, FMCReader& R, FFacts& F)
{
	F.Has.Add(Part); switch (Part)
	{
	case MCPart::MaxDamage: F.MaxDamage = R.ReadVarInt(); break; case MCPart::Damage: F.Damage = R.ReadVarInt(); break; case MCPart::Rarity: F.Rarity = R.ReadVarInt(); break; case MCPart::Map: F.Map = R.ReadVarInt(); break; case MCPart::Omen: F.Omen = R.ReadVarInt(); break;
	case MCPart::Name: F.Name = Text(R); break; case MCPart::KindName: F.KindName = Text(R); break; case MCPart::Lore: F.Lore.Reset(); Each(R, [&] { F.Lore.Add(Text(R)); }); break;
	case MCPart::Tip: R.ReadBool(); F.bNoTip = R.ReadBool(); Each(R, [&] { F.Hidden.Add(R.ReadVarInt()); }); break;
	case MCPart::Enchants: case MCPart::Stored: Each(R, [&] { const int32 Which = R.ReadVarInt(); (Part == MCPart::Stored ? F.Stored : F.Enchants).Emplace(Which, R.ReadVarInt()); }); break;
	case MCPart::Breaks: MCItemHash_PredicateNbt(R, F.Breaks); break; case MCPart::PlaceOn: MCItemHash_PredicateNbt(R, F.PlaceOn); break;
	case MCPart::Boosts: F.Boosts.Reset(); Each(R, [&] { FFacts::FBoost& B = F.Boosts.AddDefaulted_GetRef(); B.What = R.ReadVarInt(); B.Id = R.ReadUtf(); B.Amount = R.ReadDouble(); B.How = R.ReadVarInt(); B.Worn = R.ReadVarInt(); B.Show = R.ReadVarInt(); if (B.Show == 2) B.Instead = Text(R); }); break;
	case MCPart::Dyed: F.Dye = R.ReadInt() & 0xFFFFFF; break; case MCPart::PotionTime: F.PotionTime = R.ReadFloat(); break;
	case MCPart::Potion:
		if (R.ReadBool()) F.Potion = R.ReadVarInt(); if (R.ReadBool()) R.ReadInt(); // its colour is of no interest here
		Each(R, [&] { FFacts::FEffect& E = F.Effects.AddDefaulted_GetRef(); E.Id = R.ReadVarInt(); bool bFirst = true; do { const int32 Level = R.ReadVarInt(), Ticks = R.ReadVarInt(); if (bFirst) { E.Level = Level; E.Ticks = Ticks; bFirst = false; } R.ReadBool(); R.ReadBool(); R.ReadBool(); } while (R.ReadBool() && !R.Eof()); });
		if (R.ReadBool()) F.PotionName = R.ReadUtf(); break;
	case MCPart::Stew: Each(R, [&] { FFacts::FEffect& E = F.Effects.AddDefaulted_GetRef(); E.Id = R.ReadVarInt(); E.Ticks = R.ReadVarInt(); }); break;
	case MCPart::Loaded: Each(R, [&] { F.Loaded.Add(Piece(R)); }); break; case MCPart::Inside: Each(R, [&] { if (R.ReadBool()) F.Inside.Add(Piece(R)); }); break; case MCPart::Pot: for (int32 I = 0; I < 4; ++I) F.Pot.Add(R.ReadBool() ? Piece(R) : FFacts::FPiece()); break; case MCPart::Cube: F.Cube = Piece(R); break;
	case MCPart::Book: F.Title = R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); F.Author = R.ReadUtf(); F.Copy = R.ReadVarInt(); break;
	case MCPart::Trim: F.TrimMetal = MCReg_ReadHolder(TEXT("trim_material"), R); F.TrimShape = MCReg_ReadHolder(TEXT("trim_pattern"), R); break;
	case MCPart::Horn: F.Horn = Entry(TEXT("instrument"), R); break; case MCPart::Song: F.Song = Entry(TEXT("jukebox_song"), R); break; case MCPart::Painting: F.Painting = MCReg_ReadHolder(TEXT("painting_variant"), R); break;
	case MCPart::Creature: F.Creature = R.ReadVarInt(); break;
	case MCPart::BlockData: { R.ReadVarInt(); const FNbtTag T = Tag(R); F.Spawns = MCReg_Str(&T, TEXT("SpawnData.entity.id")); break; }
	case MCPart::Star: F.Star = Burst(R); break; case MCPart::Rocket: F.Flight = R.ReadVarInt(); F.Rocket.Reset(); Each(R, [&] { F.Rocket.Add(Burst(R)); }); break;
	case MCPart::Profile: { FMCProfile P; P.Read(R); F.Owner = P.Name; F.bOwnerSought = P.Dynamic(); break; }
	case MCPart::Banner: Each(R, [&] { const int32 Pattern = MCReg_ReadHolder(TEXT("banner_pattern"), R); F.Banner.Emplace(Pattern, R.ReadVarInt()); }); break;
	case MCPart::BlockState: Each(R, [&] { const FString Key = R.ReadUtf(), Value = R.ReadUtf(); if (Key == TEXT("honey_level")) F.Honey = Value; }); break; case MCPart::Bees: F.Bees = R.ReadVarInt(); break;
	case MCPart::FishPattern: case MCPart::FishBody: case MCPart::FishInk: F.Fish[Part - MCPart::FishPattern] = R.ReadVarInt(); break;
	case MCPart::SignFront: case MCPart::SignBack: F.Sign[Part - MCPart::SignFront] = Sign(R); break;
	default: break;
	}
}

// ---- potions: the effect, how long it lasts in a plain, a long and a strong one, and its level in a plain and a strong one
struct FBrew { const TCHAR* Name; int32 Effect, Ticks[3], Level[2]; };
const FBrew Brews[] = {
	{ TEXT("night_vision"), 15, { 3600, 9600 } }, { TEXT("invisibility"), 13, { 3600, 9600 } }, { TEXT("leaping"), 7, { 3600, 9600, 1800 }, { 0, 1 } }, { TEXT("fire_resistance"), 11, { 3600, 9600 } }, { TEXT("swiftness"), 0, { 3600, 9600, 1800 }, { 0, 1 } }, { TEXT("slowness"), 1, { 1800, 4800, 400 }, { 0, 3 } },
	{ TEXT("turtle_master"), 1, { 400, 800, 400 }, { 3, 5 } }, { TEXT("turtle_master"), 10, { 400, 800, 400 }, { 2, 3 } }, { TEXT("water_breathing"), 12, { 3600, 9600 } }, { TEXT("healing"), 5, { 1, 1, 1 }, { 0, 1 } }, { TEXT("harming"), 6, { 1, 1, 1 }, { 0, 1 } }, { TEXT("poison"), 18, { 900, 1800, 432 }, { 0, 1 } },
	{ TEXT("regeneration"), 9, { 900, 1800, 450 }, { 0, 1 } }, { TEXT("strength"), 4, { 3600, 9600, 1800 }, { 0, 1 } }, { TEXT("weakness"), 17, { 1800, 4800 } }, { TEXT("luck"), 25, { 6000 } }, { TEXT("slow_falling"), 27, { 1800, 4800 } }, { TEXT("wind_charged"), 35, { 3600 } }, { TEXT("weaving"), 36, { 3600 } }, { TEXT("oozing"), 37, { 3600 } },
	{ TEXT("infested"), 38, { 3600 } }, { TEXT("freezing"), 40, { 900, 1800 } } };
}

const TSet<int32>& MCStackFacts_Kind(const FString& Item) { return KindOf(Item).Parts; }
int32 MCStackFacts_Rarity(const FString& Item)
{
	if (OneOf(TEXT("heavy_core dragon_egg dragon_head command_block repeating_command_block chain_command_block command_block_minecart barrier light structure_void structure_block jigsaw test_block test_instance_block elytra knowledge_book debug_stick mace silence_armor_trim_smithing_template"), Item)) return 3;
	if (OneOf(TEXT("beacon enchanted_golden_apple enchanted_book wither_skeleton_skull nether_star trident music_disc_creator music_disc_lava_chicken music_disc_otherside music_disc_pigstep skull_banner_pattern mojang_banner_pattern flow_banner_pattern guster_banner_pattern ward_armor_trim_smithing_template eye_armor_trim_smithing_template vex_armor_trim_smithing_template spire_armor_trim_smithing_template"), Item)) return 2;
	for (const TCHAR* End : { TEXT("_pottery_sherd"), TEXT("_smithing_template") }) if (Item.EndsWith(End)) return 1; for (const TCHAR* Start : { TEXT("music_disc_"), TEXT("chainmail_") }) if (Item.StartsWith(Start)) return 1;
	return OneOf(TEXT("sniffer_egg conduit recovery_compass experience_bottle skeleton_skull player_head zombie_head creeper_head piglin_head totem_of_undying disc_fragment_5 nautilus_shell heart_of_the_sea dragon_breath creeper_banner_pattern piglin_banner_pattern goat_horn echo_shard ominous_bottle"), Item);
}
void MCPotion_Effects(int32 Potion, TArray<FMCStackFacts::FEffect>& Out)
{
	if (Potion < 0 || Potion >= (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GPotions)) return; FString Name = UTF8_TO_TCHAR(MCMenuRulesGen::GPotions[Potion]); const int32 Sort = Name.RemoveFromStart(TEXT("long_")) ? 1 : Name.RemoveFromStart(TEXT("strong_")) ? 2 : 0;
	for (const FBrew& B : Brews) if (Name == B.Name) { FMCStackFacts::FEffect& E = Out.AddDefaulted_GetRef(); E.Id = B.Effect; E.Ticks = B.Ticks[Sort]; E.Level = B.Level[Sort == 2]; }
}
FMCStackFacts MCStackFacts_Of(const FMCHudState::FSlot& S)
{
	const FString& Item = MCItemModels::NameOf(S.ItemId); const FKind& Kind = KindOf(Item); FFacts F; F.Has = Kind.Parts; F.Song = Kind.Song; F.Horn = Kind.Horn; F.Rarity = MCStackFacts_Rarity(Item); F.MaxDamage = S.MaxDamage; F.Damage = S.Damage; OwnBoosts(Item, F.Boosts);
	TArray<int32> Gone; MCMenu_EachPart(S.Ext.Patch, [&F](int32 Part, FMCReader& R) { Take(Part, R, F); }, &Gone); for (const int32 Part : Gone) F.Has.Remove(Part); if (!F.Has.Contains(MCPart::Boosts)) F.Boosts.Reset(); if (Gone.Contains(MCPart::Rarity)) F.Rarity = 0; return F;
}
