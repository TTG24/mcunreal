#include "Gui/MCItemTooltip.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "Entity/MCHangingVisual.h"
#include "Generated/MCMenuRules.generated.h"
#include "Gui/MCEffectIcons.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCStackFacts.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWorldRepair.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCRegistryData.h"
#include "Net/MCTagStore.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCItemModels.h"
#include "World/MCMapStore.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
using FFacts = FMCStackFacts; using FStack = FMCHudState::FSlot;
constexpr int32 Plain = -1, Grey = 0xAAAAAA, Dark = 0x555555, Blue = 0x5555FF, Red = 0xFF5555, Green = 0x00AA00, Purple = 0xAA00AA, Yellow = 0xFFFF55;
constexpr int32 RarityInk[] = { 0xFFFFFF, Yellow, 0x55FFFF, 0xFF55FF };
constexpr const TCHAR* Dyes[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };
constexpr int32 Sparks[] = { 0xF0F0F0, 0xEB8844, 0xC354CD, 0x6689D3, 0xDECF2A, 0x41CD34, 0xD88198, 0x434343, 0xABABAB, 0x287697, 0x7B2FBE, 0x253192, 0x51301A, 0x3B511A, 0xB3312C, 0x1E1B1B }; // the dyes in fireworks

FMCRichText Word(const FString& Key, std::initializer_list<FString> With = {}) { return MCPlainText(MCLang(*Key, With)); }
FMCRichText Tinted(FMCRichText T, int32 Color, bool bSlant = false) { for (FMCTextRun& R : T) { if (Color != Plain && !R.bHasColor) { R.bHasColor = true; R.Color = Color; } R.bItalic |= bSlant; } return T; } // colours of its own stay
FMCRichText Behind(const FMCRichText& T, int32 Color = Plain) { FMCRichText Out = Tinted(MCPlainText(TEXT(" ")), Color); Out.Append(T); return Out; }
FString Bare(FString Id) { Id.RemoveFromStart(TEXT("minecraft:")); return Id; }
FString Dotted(const FString& Id) { return (Id.Contains(TEXT(":")) ? Id : TEXT("minecraft:") + Id).Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT(".")); }
FString EntryName(const TCHAR* Registry, int32 Id) { return Bare(MCEntity_RegistryName(*(FString(TEXT("minecraft:")) + Registry), Id)); }
FMCRichText Described(const TCHAR* Registry, const FString& Name) { const FNbtTag* Data = MCReg_Find(Registry, Name); return Data ? MCReg_Text(Data, TEXT("description")) : Word(FString(Registry) + TEXT(".") + Dotted(Name)); }
FString Dye(int32 I) { return Dyes[I >= 0 && I < 16 ? I : 0]; }
FString Number(double V) { FString S = FString::Printf(TEXT("%.2f"), V); while (S.EndsWith(TEXT("0"))) S.LeftChopInline(1); S.RemoveFromEnd(TEXT(".")); return S == TEXT("-0") ? TEXT("0") : S; }
FString Clock(int32 Ticks, float Scale) { if (Ticks == -1) return MCLang(TEXT("effect.duration.infinite")); const int32 S = FMath::FloorToInt32(FMath::FloorToInt32(Ticks * Scale) / GMC264TickRateManager.TickRate), M = S / 60; return M < 60 ? FString::Printf(TEXT("%02d:%02d"), M, S % 60) : FString::Printf(TEXT("%02d:%02d:%02d"), M / 60, M % 60, S % 60); }

// ---- attributes
constexpr const TCHAR* Places[] = { TEXT("any"), TEXT("mainhand"), TEXT("offhand"), TEXT("hand"), TEXT("feet"), TEXT("legs"), TEXT("chest"), TEXT("head"), TEXT("armor"), TEXT("body"), TEXT("saddle") }; // where something is worn
constexpr int32 HoldsStill = 20;                                                                             // counted in tenths
FString AttributeName(int32 I) { return I >= 0 && I < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GAttributes) ? FString(UTF8_TO_TCHAR(MCMenuRulesGen::GAttributes[I])) : FString(TEXT("unknown")); }
int32 AttributeId(const FString& Name) { for (int32 I = 0; I < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GAttributes); ++I) if (Name == UTF8_TO_TCHAR(MCMenuRulesGen::GAttributes[I])) return I; return -1; }
int32 Judge(const FString& Attribute, bool bMore) // blue is good, red is bad, grey is neither
{
	if (Attribute == TEXT("gravity") || Attribute == TEXT("scale") || Attribute.StartsWith(TEXT("waypoint_"))) return Grey; return bMore != (Attribute == TEXT("burning_time") || Attribute == TEXT("fall_damage_multiplier")) ? Blue : Red;
}
FMCRichText Change(int32 What, int32 How, double Amount, bool bJudge = true) // "+20% Speed"; empty when it changes nothing
{
	if (!Amount) return {}; const FString Name = AttributeName(What); const bool bMore = Amount > 0; const double Shown = FMath::Abs(Amount) * (How ? 100 : What == HoldsStill ? 10 : 1);
	return Tinted(Word(FString::Printf(TEXT("attribute.modifier.%s.%d"), bMore ? TEXT("plus") : TEXT("take"), How), { Number(Shown), MCLang(*(TEXT("attribute.name.") + Name)) }), bJudge ? Judge(Name, bMore) : bMore ? Blue : Red);
}
struct FGift { const TCHAR* Enchantment; int32 Worn; const TCHAR* Attribute; int32 How; float PerLevel; }; // what enchantments of the game itself change; PerLevel 0: worked out below
const FGift Gifts[] = { { TEXT("fire_protection"), 8, TEXT("burning_time"), 1, -0.15f }, { TEXT("blast_protection"), 8, TEXT("explosion_knockback_resistance"), 0, 0.15f }, { TEXT("respiration"), 7, TEXT("oxygen_bonus"), 0, 1 }, { TEXT("aqua_affinity"), 7, TEXT("submerged_mining_speed"), 2, 4 },
	{ TEXT("depth_strider"), 4, TEXT("water_movement_efficiency"), 0, 0.33333334f }, { TEXT("swift_sneak"), 5, TEXT("sneaking_speed"), 0, 0.15f }, { TEXT("sweeping_edge"), 1, TEXT("sweeping_damage_ratio"), 0, 0 }, { TEXT("efficiency"), 1, TEXT("mining_efficiency"), 0, 0 } };

// ---- effects
struct FTouch { int32 Effect, Attribute, How; double Amount; }; // what an effect changes with every level
const FTouch Touches[] = { { 0, 26, 2, 0.2 }, { 1, 26, 2, -0.15 }, { 2, 5, 2, 0.1 }, { 3, 5, 2, -0.1 }, { 4, 3, 0, 3 }, { 7, 29, 0, 1 }, { 13, 38, 2, -1 }, { 17, 3, 0, -4 }, { 20, 23, 0, 4 }, { 21, 22, 0, 4 }, { 25, 21, 0, 1 }, { 26, 21, 0, -1 } };
bool Harms(int32 Effect, const FMCEffectInfo& I) { return !I.bBeneficial && Effect != 23 && Effect != 30 && Effect != 33 && Effect != 34; }
TArray<FMCRichText> EffectLines(const TArray<FFacts::FEffect>& Effects, float Scale)
{
	TArray<FMCRichText> Out, Changes; if (!Effects.Num()) Out.Add(Tinted(Word(TEXT("effect.none")), Grey));
	for (const FFacts::FEffect& E : Effects)
	{
		const FMCEffectInfo* Info = MCEffect_Info(E.Id); if (!Info) continue; FString Name = MCLang(*(FString(TEXT("effect.minecraft.")) + Info->Name));
		if (E.Level > 0) Name = MCLang(TEXT("potion.withAmplifier"), { Name, MCLang(*FString::Printf(TEXT("potion.potency.%d"), E.Level)) }); if (E.Ticks == -1 || E.Ticks > 20) Name = MCLang(TEXT("potion.withDuration"), { Name, Clock(E.Ticks, Scale) });
		Out.Add(Tinted(MCPlainText(Name), Harms(E.Id, *Info) ? Red : Blue)); for (const FTouch& T : Touches) if (T.Effect == E.Id) Changes.Add(Change(T.Attribute, T.How, T.Amount * (E.Level + 1), false));
	}
	if (Changes.Num()) { Out.Add({}); Out.Add(Tinted(Word(TEXT("potion.whenDrank")), Purple)); Out.Append(Changes); } return Out;
}

// ---- fireworks
bool Alike(const FMCFireworkExplosion& A, const FMCFireworkExplosion& B) { return A.Shape == B.Shape && A.bTrail == B.bTrail && A.bTwinkle == B.bTwinkle && A.Colors == B.Colors && A.FadeColors == B.FadeColors; }
const FString StarKey = TEXT("item.minecraft.firework_star.");
FMCRichText ShapeOf(const FMCFireworkExplosion& E) { constexpr const TCHAR* Shapes[] = { TEXT("small_ball"), TEXT("large_ball"), TEXT("star"), TEXT("creeper"), TEXT("burst") }; return Word(StarKey + TEXT("shape.") + Shapes[E.Shape >= 0 && E.Shape < 5 ? E.Shape : 0]); }
TArray<FMCRichText> StarLines(const FMCFireworkExplosion& E)
{
	auto Names = [](const TArray<int32>& Colors) { return FString::JoinBy(Colors, TEXT(", "), [](int32 C) { const int32 I = MakeArrayView(Sparks).Find(C); return MCLang(*(StarKey + (I < 0 ? FString(TEXT("custom_color")) : Dye(I)))); }); }; TArray<FMCRichText> Out;
	if (E.Colors.Num()) Out.Add(MCPlainText(Names(E.Colors))); if (E.FadeColors.Num()) Out.Add(MCPlainText(MCLang(*(StarKey + TEXT("fade_to"))) + TEXT(" ") + Names(E.FadeColors))); if (E.bTrail) Out.Add(Word(StarKey + TEXT("trail"))); if (E.bTwinkle) Out.Add(Word(StarKey + TEXT("flicker"))); for (FMCRichText& T : Out) T = Tinted(T, Grey); return Out;
}

// ---- the rest
constexpr const TCHAR* Swarm[] = { TEXT("kob"), TEXT("sunstreak"), TEXT("snooper"), TEXT("dasher"), TEXT("brinely"), TEXT("spotty"), TEXT("flopper"), TEXT("stripey"), TEXT("glitter"), TEXT("blockfish"), TEXT("betty"), TEXT("clayfish") };
constexpr int32 KnownFish[][3] = { { 7, 1, 7 }, { 6, 7, 7 }, { 6, 7, 11 }, { 11, 0, 7 }, { 1, 11, 7 }, { 0, 1, 0 }, { 5, 6, 3 }, { 9, 10, 4 }, { 11, 0, 14 }, { 5, 0, 4 }, { 8, 0, 7 }, { 11, 0, 1 }, { 3, 9, 6 }, { 4, 5, 3 }, { 10, 14, 0 }, { 2, 7, 14 }, { 9, 14, 0 }, { 6, 0, 4 }, { 0, 14, 0 }, { 1, 7, 0 }, { 3, 9, 4 }, { 6, 4, 4 } }; // pattern, body, pattern colour of the fish that have names
struct FMetal { const TCHAR* Name; int32 Ink; }; const FMetal Metals[] = { { TEXT("quartz"), 0xE3D4C4 }, { TEXT("iron"), 0xECECEC }, { TEXT("netherite"), 0x625859 }, { TEXT("redstone"), 0x971607 }, { TEXT("copper"), 0xB4684D }, { TEXT("gold"), 0xDEB12D }, { TEXT("emerald"), 0x11A036 }, { TEXT("diamond"), 0x6EECD2 }, { TEXT("lapis"), 0x416E97 }, { TEXT("amethyst"), 0x9A5CC6 }, { TEXT("resin"), 0xFC7812 } };
const TCHAR* const Monsters = TEXT(" blaze bogged breeze cave_spider creaking creeper drowned elder_guardian enderman endermite evoker frostbite ghast giant guardian hoglin husk illusioner magma_cube parched phantom piglin_brute pillager ravager silverfish skeleton slime spider stray vex vindicator warden witch wither wither_skeleton zoglin zombie zombie_villager zombified_piglin "); // not in peaceful worlds

struct FTold // the tooltip that grows
{
	const FStack& S; const bool bAdvanced, bCreative, bLoaded; const FFacts F; const FString& Item; TArray<FMCRichText> Lines;
	FTold(const FStack& In, bool bA, bool bC, bool bL) : S(In), bAdvanced(bA), bCreative(bC), bLoaded(bL), F(MCStackFacts_Of(In)), Item(MCItemModels::NameOf(In.ItemId)) {}
	bool Tells(int32 Part) const { return F.Has.Contains(Part) && Allowed(Part); } bool Allowed(int32 Part) const { return !F.bNoTip && !F.Hidden.Contains(Part); } bool Named() const { return F.Has.Contains(MCPart::Name) || !S.CustomName.IsEmpty(); }
	void Put(const FMCRichText& T, int32 Color = Plain, bool bSlant = false) { Lines.Add(Tinted(T, Color, bSlant)); } void Say(const FString& Key, int32 Color = Grey, std::initializer_list<FString> With = {}) { Put(Word(Key, With), Color); } void Gap() { Lines.Add({}); }

	FMCRichText Title() const
	{
		if (F.Has.Contains(MCPart::Name)) return F.Name; if (Named()) return MCPlainText(S.CustomName); if (F.Has.Contains(MCPart::Book) && !F.Title.TrimStartAndEnd().IsEmpty()) return MCPlainText(F.Title);
		if (F.Has.Contains(MCPart::Potion) && (Item.EndsWith(TEXT("potion")) || Item == TEXT("tipped_arrow")))
		{
			FString Sort = F.PotionName; if (Sort.IsEmpty()) { Sort = TEXT("empty"); if (F.Potion >= 0 && F.Potion < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GPotions)) { Sort = UTF8_TO_TCHAR(MCMenuRulesGen::GPotions[F.Potion]); if (!Sort.RemoveFromStart(TEXT("long_"))) Sort.RemoveFromStart(TEXT("strong_")); } } return Word(TEXT("item.minecraft.") + Item + TEXT(".effect.") + Sort);
		}
		if (Item == TEXT("compass") && S.Ext.bLodestone) return Word(TEXT("item.minecraft.lodestone_compass")); if (Item == TEXT("player_head") && !F.Owner.IsEmpty()) return Word(TEXT("block.minecraft.player_head.named"), { F.Owner }); return !S.Ext.Patch.Num() || F.KindName.IsEmpty() ? MCPlainText(MCLang_ItemName(S.ItemId)) : F.KindName;
	}
	int32 Rarity() const { const int32 R = FMath::Clamp(F.Rarity, 0, 3); return !F.Enchants.Num() || R == 3 ? R : R == 2 ? 3 : 2; } // enchanted things are rare at least

	// what some kinds of items say
	void Kind()
	{
		if (Item == TEXT("disc_fragment_5")) Say(TEXT("item.minecraft.disc_fragment_5.desc")); if (Item == TEXT("painting") && Allowed(MCPart::Painting)) Painting();
		if (Item.EndsWith(TEXT("smithing_template"))) { const FString K = TEXT("item.minecraft.smithing_template"), Sort = K + (Item.Contains(TEXT("armor_trim")) ? TEXT(".armor_trim.") : TEXT(".netherite_upgrade.")); Say(K); Gap(); for (const TCHAR* Part : { TEXT("applies_to"), TEXT("ingredients") }) { Say(K + TEXT(".") + Part); Put(Behind(Word(Sort + Part)), Blue); } }
	}
	void Painting()
	{
		if (!F.Has.Contains(MCPart::Painting)) { if (bCreative) Say(TEXT("painting.random")); return; } const FString Full = MCEntity_RegistryName(TEXT("minecraft:painting_variant"), F.Painting), Name = Bare(Full); FIntPoint Size = Name.IsEmpty() ? FIntPoint(0, 0) : MCPainting_Size(Name); if (Size.X <= 0) Size = FIntPoint(1, 1);
		if (const FNbtTag* Data = Name.IsEmpty() ? nullptr : MCReg_Find(TEXT("painting_variant"), Name)) { for (const TCHAR* K : { TEXT("title"), TEXT("author") }) if (MCReg_Get(Data, K)) Put(MCReg_Text(Data, K)); }
		else if (!Name.IsEmpty()) { const FString K = TEXT("painting.") + Dotted(Full); Say(K + TEXT(".title"), Yellow); if (MCLang_Has(*(K + TEXT(".author")))) Say(K + TEXT(".author")); } // five of them have no author
		Say(TEXT("painting.dimensions"), Plain, { FString::FromInt(Size.X), FString::FromInt(Size.Y) });
	}

	// what the parts say
	void Fish()
	{
		for (int32 I = 0; I < (int32)UE_ARRAY_COUNT(KnownFish); ++I) if (!FMemory::Memcmp(KnownFish[I], F.Fish, sizeof F.Fish)) return Put(Word(FString::Printf(TEXT("entity.minecraft.tropical_fish.predefined.%d"), I)), Grey, true);
		Put(Word(FString(TEXT("entity.minecraft.tropical_fish.type.")) + Swarm[F.Fish[0] >= 0 && F.Fish[0] < 12 ? F.Fish[0] : 0]), Grey, true); FString Ink = MCLang(*(TEXT("color.minecraft.") + Dye(F.Fish[1]))); if (F.Fish[1] != F.Fish[2]) Ink += TEXT(", ") + MCLang(*(TEXT("color.minecraft.") + Dye(F.Fish[2]))); Put(MCPlainText(Ink), Grey, true);
	}
	void Horn() { Put(Described(TEXT("instrument"), F.Horn), Grey); } void Song() { Put(Described(TEXT("jukebox_song"), F.Song), Grey); }
	void Map()
	{
		const FMCMap* M = MCMap_Find(F.Map); if (!M) return Say(TEXT("filled_map.unknown")); if (!Named()) Say(TEXT("filled_map.id"), Grey, { FString::FromInt(F.Map) }); if (M->bLocked) Say(TEXT("filled_map.locked"));
		if (bAdvanced) { const int32 Far = FMath::Min<int32>(M->Scale, 4); Say(TEXT("filled_map.scale"), Grey, { FString::FromInt(1 << Far) }); Say(TEXT("filled_map.level"), Grey, { FString::FromInt(Far), TEXT("4") }); }
	}
	void Bees() { Say(TEXT("container.beehive.bees"), Grey, { FString::FromInt(F.Bees), TEXT("3") }); } void Honey() { if (!F.Honey.IsEmpty()) Say(TEXT("container.beehive.honey"), Grey, { F.Honey, TEXT("5") }); }
	void Loot() { Say(TEXT("item.container.loot_table.unknown"), Plain); }
	void Inside()
	{
		constexpr int32 Most = 5; for (int32 I = 0; I < F.Inside.Num() && I < Most; ++I) { const FFacts::FPiece& P = F.Inside[I]; Put(MCRichArgs(TEXT("item.container.item_count"), { MCPlainText(FString::FromInt(P.Count)), NameOf(P) })); } if (F.Inside.Num() > Most) Put(Word(TEXT("item.container.more_items"), { FString::FromInt(F.Inside.Num() - Most) }), Plain, true);
	}
	void Banner() { for (int32 I = 0; I < F.Banner.Num() && I < 6; ++I) Say(MCReg_PatternKey(EntryName(TEXT("banner_pattern"), F.Banner[I].Key)) + TEXT(".") + Dye(F.Banner[I].Value)); }
	void Pot() { if (!F.Pot.ContainsByPredicate([](const FFacts::FPiece& P) { return P.Item >= 0; })) return; Gap(); for (const int32 Side : { 3, 1, 2, 0 }) if (F.Pot.IsValidIndex(Side) && F.Pot[Side].Item >= 0) Put(MCPlainText(MCLang_ItemName(F.Pot[Side].Item)), Grey); }
	void Book() { if (!F.Author.TrimStartAndEnd().IsEmpty()) Say(TEXT("book.byAuthor"), Grey, { F.Author }); Say(FString::Printf(TEXT("book.generation.%d"), F.Copy)); }
	static FMCRichText NameOf(const FFacts::FPiece& P) { return P.Name.Num() ? P.Name : MCPlainText(MCLang_ItemName(P.Item)); }
	template<typename T, typename FSame, typename FDo> static void Heaps(const TArray<T>& All, FSame Same, FDo Do) { for (int32 I = 0, N; I < All.Num(); I += N) { for (N = 1; I + N < All.Num() && Same(All[I], All[I + N]); ) ++N; Do(All[I], N); } } // neighbours that are alike, and how many
	void Loaded()
	{
		Heaps(F.Loaded, [](const FFacts::FPiece& A, const FFacts::FPiece& B) { return A.Item == B.Item && A.Count == B.Count && MCTextString(A.Name) == MCTextString(B.Name); }, [this](const FFacts::FPiece& P, int32 N)
		{
			FMCRichText Name = MCPlainText(TEXT("[")); Name.Append(NameOf(P)); Name.Append(MCPlainText(TEXT("]"))); if (N == 1) Put(MCRichArgs(TEXT("item.minecraft.crossbow.projectile.single"), { Tinted(Name, RarityInk[MCStackFacts_Rarity(MCItemModels::NameOf(P.Item))], P.Name.Num() > 0) })); else Put(MCRichArgs(TEXT("item.minecraft.crossbow.projectile.multiple"), { MCPlainText(FString::FromInt(N)), NameOf(P) }));
			FStack Arrow; Arrow.ItemId = P.Item; Arrow.Count = 1; for (const FMCRichText& T : MCItemTooltip_Lines(Arrow, false, false, true)) Put(Behind(T), Grey);
		});
	}
	void Rocket()
	{
		const FString K = TEXT("item.minecraft.firework_rocket."); if (F.Flight > 0) Say(K + TEXT("flight_duration"), Grey, { FString::FromInt(F.Flight) });
		Heaps(F.Rocket, Alike, [&](const FMCFireworkExplosion& E, int32 N) { const FString Shape = MCTextString(ShapeOf(E)); if (N == 1) Say(K + TEXT("single_star"), Grey, { Shape }); else Say(K + TEXT("multiple_stars"), Grey, { FString::FromInt(N), Shape }); for (const FMCRichText& T : StarLines(E)) Put(Behind(T)); });
	}
	void Star() { Put(ShapeOf(F.Star), Grey); Lines.Append(StarLines(F.Star)); }
	void Potion() { TArray<FFacts::FEffect> All; MCPotion_Effects(F.Potion, All); All.Append(F.Effects); Lines.Append(EffectLines(All, F.Has.Contains(MCPart::PotionTime) ? F.PotionTime : 1)); }
	void Omen() { FFacts::FEffect E; E.Id = 30; E.Level = F.Omen; E.Ticks = 120000; Lines.Append(EffectLines({ E }, 1)); } void Stew() { if (bCreative) Lines.Append(EffectLines(F.Effects, 1)); }
	void Trim()
	{
		const FString Metal = EntryName(TEXT("trim_material"), F.TrimMetal), Shape = EntryName(TEXT("trim_pattern"), F.TrimShape); FMCRichText MetalText = Described(TEXT("trim_material"), Metal); int32 Ink = MetalText.Num() && MetalText[0].bHasColor ? MetalText[0].Color : Plain; if (!MCReg_Find(TEXT("trim_material"), Metal)) for (const FMetal& M : Metals) if (Metal == M.Name) Ink = M.Ink;
		Say(TEXT("item.minecraft.smithing_template.upgrade")); Put(Behind(Described(TEXT("trim_pattern"), Shape)), Ink); Put(Behind(MetalText), Ink);
	}
	void Spells(const TArray<FIntPoint>& All)
	{
		static const TArray<int32> Nothing; const TArray<int32>* Listed = GMCTags.Find(TEXT("minecraft:enchantment"), TEXT("minecraft:tooltip_order")); const TArray<int32>& Order = Listed ? *Listed : Nothing;
		for (const int32 Id : Order) for (const FIntPoint& E : All) if (E.X == Id && E.Y > 0) Lines.Add(MCReg_EnchantName(E.X, E.Y)); for (const FIntPoint& E : All) if (!Order.Contains(E.X)) Lines.Add(MCReg_EnchantName(E.X, E.Y));
	}
	void Stored() { Spells(F.Stored); } void Enchants() { Spells(F.Enchants); }
	void Dyed() { if (bAdvanced) Say(TEXT("item.color"), Grey, { FString::Printf(TEXT("#%06X"), F.Dye) }); else Put(Word(TEXT("item.dyed")), Grey, true); }
	void Profile() { if (F.bOwnerSought) Say(TEXT("component.profile.dynamic")); } void Lore() { for (const FMCRichText& T : F.Lore) Put(T, Purple, true); }
	void Cube() { Put(MCRichArgs(TEXT("entity.minecraft.sulfur_cube.content"), { NameOf(F.Cube) }), Grey, true); }
	void Boosts() // sorted by where the thing has to be worn, those of its enchantments behind its own
	{
		for (int32 Place = 0; Place < (int32)UE_ARRAY_COUNT(Places); ++Place)
		{
			TArray<FMCRichText> Here; bool bAny = false; auto Add = [&](const FMCRichText& T) { bAny = true; if (T.Num()) Here.Add(T); };
			for (const FFacts::FBoost& B : F.Boosts) if (B.Worn == Place && B.Show != 1) { const double Own = B.Id == TEXT("minecraft:base_attack_damage") ? 1 : B.Id == TEXT("minecraft:base_attack_speed") ? 4 : 0; if (B.Show == 2) Add(B.Instead); else if (Own) Add(Tinted(Behind(Word(FString::Printf(TEXT("attribute.modifier.equals.%d"), B.How), { Number((B.Amount + Own) * (B.How ? 100 : 1)), MCLang(*(TEXT("attribute.name.") + AttributeName(B.What))) })), Green)); else Add(Change(B.What, B.How, B.Amount)); } // Own: what a player has without it
			for (const FIntPoint& E : F.Enchants)
			{
				const FString Name = EntryName(TEXT("enchantment"), E.X); const FNbtTag* Data = MCReg_Find(TEXT("enchantment"), Name);
				if (!Data) { for (const FGift& G : Gifts) if (Name == G.Enchantment && G.Worn == Place) Add(Change(AttributeId(G.Attribute), G.How, G.PerLevel ? G.PerLevel * E.Y : Name == TEXT("efficiency") ? E.Y * E.Y + 1.0 : E.Y / (E.Y + 1.0))); continue; }
				const FNbtTag *Worn = Data->Find(TEXT("slots")), *Gives = MCReg_Get(Data, TEXT("effects.minecraft:attributes")); if (!Worn || !Gives || !Worn->List.ContainsByPredicate([&](const TUniquePtr<FNbtTag>& T) { return T && T->Str == Places[Place]; })) continue;
				for (const TUniquePtr<FNbtTag>& G : Gives->List) { const FString How = MCReg_Str(G.Get(), TEXT("operation")); if (const int32 What = AttributeId(Bare(MCReg_Str(G.Get(), TEXT("attribute")))); What >= 0) Add(Change(What, How == TEXT("add_multiplied_base") ? 1 : How == TEXT("add_multiplied_total") ? 2 : 0, MCReg_Level(G->Find(TEXT("amount")), E.Y))); }
			}
			if (bAny) { Gap(); Say(FString(TEXT("item.modifiers.")) + Places[Place]); Lines.Append(Here); }
		}
	}
	void Intangible() { Say(TEXT("item.intangible")); } void Unbreakable() { Say(TEXT("item.unbreakable"), Blue); }
	void Sign(int32 Side) { const FFacts::FSign& T = F.Sign[Side]; if (T.bBlank) return; Say(Side ? TEXT("sign.back_text") : TEXT("sign.front_text")); for (const FMCRichText& Line : T.Line) Put(Behind(Line)); } void Front() { Sign(0); } void Back() { Sign(1); }
	void Creature() { const char* Name = MCEntityTypes::ResolveEntityTypeName(F.Creature); if (Name && GMCGameScreens.WorldDifficulty == 0 && FString(Monsters).Contains(FString::Printf(TEXT(" %s "), UTF8_TO_TCHAR(Name)))) Say(TEXT("item.spawn_egg.peaceful"), Red); }
	void Spawner() { if (!Item.EndsWith(TEXT("spawner")) || !Allowed(MCPart::BlockData)) return; if (!F.Spawns.IsEmpty()) return Say(TEXT("entity.") + Dotted(F.Spawns)); Gap(); Say(TEXT("block.minecraft.spawner.desc1")); Put(Behind(Word(TEXT("block.minecraft.spawner.desc2"))), Blue); }
	void Works(const TCHAR* Head, const FNbtTag& Rules) // the blocks that it may work on in adventure mode
	{
		TArray<FString> Blocks; bool bOdd = false; auto Add = [&Blocks](const FString& Id) { if (!Id.StartsWith(TEXT("#"))) { Blocks.AddUnique(Bare(Id)); return; } if (const TArray<int32>* All = GMCTags.Find(TEXT("minecraft:block"), Id.Mid(1))) for (const int32 B : *All) if (B >= 0 && B < (int32)UE_ARRAY_COUNT(MCMenuRulesGen::GBlocks)) Blocks.AddUnique(UTF8_TO_TCHAR(MCMenuRulesGen::GBlocks[B])); };
		for (const TUniquePtr<FNbtTag>& R : Rules.List) { const FNbtTag* Of = R ? R->Find(TEXT("blocks")) : nullptr; if (!Of) bOdd = true; else if (Of->Type == ENbtType::String) Add(Of->Str); else for (const TUniquePtr<FNbtTag>& One : Of->List) if (One) Add(One->Str); }
		Gap(); Say(Head); if (bOdd) return Say(TEXT("item.canUse.unknown")); for (const FString& B : Blocks) Say(TEXT("block.minecraft.") + B, Dark);
	}
	void Breaks() { Works(TEXT("item.canBreak"), F.Breaks); } void PlaceOn() { Works(TEXT("item.canPlace"), F.PlaceOn); }
	void Advanced()
	{
		if (F.MaxDamage > 0 && F.Damage > 0 && !F.Has.Contains(MCPart::Unbreakable) && Allowed(MCPart::Damage)) Say(TEXT("item.durability"), Plain, { FString::FromInt(FMath::Max(F.MaxDamage - F.Damage, 0)), FString::FromInt(F.MaxDamage) });
		Put(MCPlainText(TEXT("minecraft:") + Item), Dark); if (F.Has.Num()) Say(TEXT("item.components"), Dark, { FString::FromInt(F.Has.Num()) });
	}
};
struct FPartTold { int32 Part; void (FTold::*Tell)(); }; // in the order of the lines
const FPartTold Told[] = {
	{ MCPart::FishPattern, &FTold::Fish }, { MCPart::Horn, &FTold::Horn }, { MCPart::Map, &FTold::Map }, { MCPart::Bees, &FTold::Bees }, { MCPart::Loot, &FTold::Loot }, { MCPart::Inside, &FTold::Inside }, { MCPart::Banner, &FTold::Banner }, { MCPart::Pot, &FTold::Pot }, { MCPart::Book, &FTold::Book }, { MCPart::Loaded, &FTold::Loaded },
	{ MCPart::Rocket, &FTold::Rocket }, { MCPart::Star, &FTold::Star }, { MCPart::Potion, &FTold::Potion }, { MCPart::Song, &FTold::Song }, { MCPart::Trim, &FTold::Trim }, { MCPart::Stored, &FTold::Stored }, { MCPart::Enchants, &FTold::Enchants }, { MCPart::Dyed, &FTold::Dyed }, { MCPart::Profile, &FTold::Profile }, { MCPart::Lore, &FTold::Lore },
	{ MCPart::Cube, &FTold::Cube }, { MCPart::Boosts, &FTold::Boosts }, { MCPart::Intangible, &FTold::Intangible }, { MCPart::Unbreakable, &FTold::Unbreakable }, { MCPart::SignFront, &FTold::Front }, { MCPart::SignBack, &FTold::Back }, { MCPart::Omen, &FTold::Omen }, { MCPart::Stew, &FTold::Stew }, { MCPart::BlockState, &FTold::Honey }, { MCPart::Creature, &FTold::Creature },
	{ -1, &FTold::Spawner }, { MCPart::Breaks, &FTold::Breaks }, { MCPart::PlaceOn, &FTold::PlaceOn } };
}
TArray<FMCRichText> MCItemTooltip_Lines(const FStack& S, bool bAdvanced, bool bCreative, bool bLoaded)
{
	FTold T(S, bAdvanced, bCreative, bLoaded); if (T.F.bNoTip && !bCreative) return {}; T.Put(T.Title(), RarityInk[T.Rarity()], T.Named()); T.Kind(); for (const FPartTold& P : Told) if (P.Part < 0 || T.Tells(P.Part)) (T.*P.Tell)(); if (bAdvanced) T.Advanced();
	if (const UMCConnection* C = MCSound_Connection(); C && !bLoaded && !C->HasEnabledFeature(TEXT("minecraft:vanilla"))) T.Say(TEXT("item.disabled"), Red); return MoveTemp(T.Lines);
}
int32 MCItemTooltip_Wrap(const FStack& S, TArray<FMCRichText>& Out, int32 Width)
{
	int32 Head = 0; for (const FMCRichText& T : MCItemTooltip_Lines(S, GMCOptions.Get(TEXT("advancedItemTooltips")) != 0, false)) { TArray<FMCRichText> Rows; MCGui_SplitLine(T, Width, Rows); if (!Head) Head = Rows.Num(); Out.Append(Rows); } return Head;
}
int32 MCPotion_Color(int32 Potion, const TArray<FIntPoint>& Custom) // every effect weighs as much as its level
{
	TArray<FFacts::FEffect> All; MCPotion_Effects(Potion, All); for (const FIntPoint& E : Custom) { FFacts::FEffect& X = All.AddDefaulted_GetRef(); X.Id = E.X; X.Level = E.Y; }
	FIntVector Sum(0, 0, 0); int32 Weight = 0; for (const FFacts::FEffect& E : All) if (const FMCEffectInfo* I = MCEffect_Info(E.Id)) { const int32 W = E.Level + 1; Sum += FIntVector(I->Color >> 16 & 255, I->Color >> 8 & 255, I->Color & 255) * W; Weight += W; } return Weight ? Sum.X / Weight << 16 | Sum.Y / Weight << 8 | Sum.Z / Weight : -1;
}
