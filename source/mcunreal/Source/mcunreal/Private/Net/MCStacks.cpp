#include "Net/MCStacks.h"
#include "Net/MCMods.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemTooltip.h"
#include "MCUnreal.h"
#include "Net/MCConnection.h"
#include "Net/MCItemHash.h"
#include "Net/MCRegistryData.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"
#include "World/MCParticles.h"
using namespace MCItemIcons;

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

namespace
{
using FStack = FMCHudState::FSlot;
constexpr int32 DeepestStack = 24; // bundles in bundles

// How the bytes of a part lie one after the other. v: a VarInt; b, i, d: 1, 4, 8 bytes; u: a text; t: a tree of data; s: a sound; h: a set of blocks or kinds; m: a modifier; e: an effect of a potion; c: what eating does; n: a pattern;
// q: a player's profile; p: the parts of another stack. ? before something: a byte says whether it is there. *: a count comes first. ( ): several as one.
const TCHAR* ShapeOf(uint8 Kind)
{
	switch (Kind)
	{
	case MC_COMP_UNIT: return TEXT("");
	case MC_COMP_VARINT: case MC_COMP_REG_VARINT: return TEXT("v");
	case MC_COMP_BOOL: return TEXT("b");
	case MC_COMP_FLOAT: case MC_COMP_INT32: return TEXT("i");
	case MC_COMP_IDENT: return TEXT("u");
	case MC_COMP_HOLDER_SET: return TEXT("h");
	case MC_COMP_NBT_TAGGED: return TEXT("t");
	case MC_COMP_NBT_LIST: return TEXT("*t");
	case MC_COMP_ENCH_MAP: case MC_COMP_STEW: return TEXT("*(vv)");
	case MC_COMP_FOOD: return TEXT("vib");
	case MC_COMP_CONSUMABLE: return TEXT("iv?sb*c");
	case MC_COMP_TOOL: return TEXT("*(h?i?b)ivb");
	case MC_COMP_WEAPON: return TEXT("vi");
	case MC_COMP_ATTRMOD: return TEXT("*m");
	case MC_COMP_EQUIPPABLE: return TEXT("v?s?u?u?hbbbbb?s");
	case MC_COMP_SWING: return TEXT("vv");
	case MC_COMP_BLOCK_STATE: return TEXT("*(uu)");
	case MC_COMP_LODESTONE: return TEXT("?(ud)b");
	case MC_COMP_TYPED_ENTITY: return TEXT("vt");
	case MC_COMP_SIGN_TEXT: return TEXT("tttt?(tttt)vb");
	case MC_COMP_FIREWORKS: return TEXT("v*(v*i*ibb)");
	case MC_COMP_FIREWORK_EXP: return TEXT("v*i*ibb");
	case MC_COMP_BANNER_PATTERNS: return TEXT("*(nv)");
	case MC_COMP_POTION: return TEXT("?v?i*e?u");
	case MC_COMP_BEE_LIST: return TEXT("*(vtvv)");
	case MC_COMP_ITEM_TEMPLATE: return TEXT("vvp");
	case MC_COMP_ITEM_TEMPLATE_LIST: return TEXT("*(vvp)");
	case MC_COMP_USE_COOLDOWN: return TEXT("i?u");
	case MC_COMP_USE_EFFECTS: return TEXT("bbi");
	case MC_COMP_DEATH_PROT: return TEXT("*c");
	case MC_COMP_ATTACK_RANGE: return TEXT("iiiiii");
	case MC_COMP_PIERCING: return TEXT("bb?s?s");
	case MC_COMP_KINETIC: return TEXT("vv?(vii)?(vii)?(vii)ii?s?s");
	case MC_COMP_BLOCKS_ATKS: return TEXT("ii*(i?hii)iii?h?s?s");
	case MC_COMP_TOOLTIP_DISPLAY: return TEXT("bb*v");
	case MC_COMP_CMD: return TEXT("*i*b*u*i");
	case MC_COMP_PROFILE: return TEXT("q");
	case MC_COMP_POT_DECORATIONS: return TEXT("?(vvp)?(vvp)?(vvp)?(vvp)");
	default: return nullptr;
	}
}

enum class EPart : uint8 { Other, Damage, MaxDamage, Map, Glint, Dye, Model, Frame, BaseColor, Name, Enchants, Attack, Charged, Bundle, Instrument, Trim, Draft, Book };
const TPair<const TCHAR*, EPart> Special[] = { { TEXT("damage"), EPart::Damage }, { TEXT("max_damage"), EPart::MaxDamage }, { TEXT("map_id"), EPart::Map }, { TEXT("enchantment_glint_override"), EPart::Glint }, { TEXT("dyed_color"), EPart::Dye },
	{ TEXT("item_model"), EPart::Model }, { TEXT("tooltip_style"), EPart::Frame }, { TEXT("base_color"), EPart::BaseColor }, { TEXT("custom_name"), EPart::Name }, { TEXT("enchantments"), EPart::Enchants }, { TEXT("attack_animation"), EPart::Attack },
	{ TEXT("charged_projectiles"), EPart::Charged }, { TEXT("bundle_contents"), EPart::Bundle }, { TEXT("instrument"), EPart::Instrument }, { TEXT("trim"), EPart::Trim }, { TEXT("writable_book_content"), EPart::Draft }, { TEXT("written_book_content"), EPart::Book } };

struct FPart { FString Name; const TCHAR* Shape = nullptr; uint8 Kind = 255; EPart Which = EPart::Other; bool bLong = false; }; // bLong: its bytes are described in MCItemHash.cpp, which has to understand them anyway

FPart PartOf(FString Name)
{
	static const TSet<FString> Long = { TEXT("intangible_projectile"), TEXT("dispense_behavior"), TEXT("can_place_on"), TEXT("can_break"), TEXT("provides_trim_material"), TEXT("jukebox_playable"), TEXT("painting/variant"), TEXT("mob_visibility"), TEXT("container"), TEXT("compostable"), TEXT("cooking_fuel"),
		TEXT("brewing_fuel"), TEXT("instrument"), TEXT("trim") };
	Name.RemoveFromStart(TEXT("minecraft:")); FPart P; P.bLong = Long.Contains(Name);
	for (const FCCompType& T : GCompTypes) if (Name == T.Name) { P.Kind = T.Kind; P.Shape = ShapeOf(T.Kind); break; }
	for (const auto& S : Special) if (Name == S.Key) P.Which = S.Value;
	if (P.Which == EPart::Draft) P.Shape = TEXT("*(u?u)"); else if (P.Which == EPart::Book) P.Shape = TEXT("u?uuv*(t?t)b"); else if (Name == TEXT("break_sound")) P.Shape = TEXT("s");
	P.Name = MoveTemp(Name); return P;
}

// The parts by their number, looked up once and not for every stack.
const TArray<FPart>& PartList(const FMCRegistries* All)
{
	static const TArray<FPart> Built = [] { TArray<FPart> L; for (const FCCompType& T : GCompTypes) L.Add(PartOf(FString(T.Name))); for (const auto& Mod : MCMods_Parts(TEXT("part"))) { if (Mod.Key >= 0 && Mod.Key < 65536 && L.Num() <= Mod.Key) L.SetNum(Mod.Key + 1); if (!L.IsValidIndex(Mod.Key)) continue; FPart& P = L[Mod.Key]; P.Name = Mod.Value.Name; P.Shape = Mod.Value.Shape == TEXT("!") ? nullptr : *Mod.Value.Shape; } return L; }();
	const auto* Sent = All ? All->Find(TEXT("minecraft:data_component_type")) : nullptr; if (!Sent || !Sent->Num()) return Built;
	static TArray<FPart> Theirs; static const void* From = nullptr; static int32 Version = -1;
	if (From != Sent->GetData() || Version != MCReg_Version() || Theirs.Num() != Sent->Num()) { From = Sent->GetData(); Version = MCReg_Version(); Theirs.Reset(); for (const auto& E : *Sent) Theirs.Add(PartOf(E.Key)); }
	return Theirs;
}

struct FMade // a stack and what is only needed until it is done
{
	FStack S; int32 Glint = -1, Enchants = 0, Bees = 0; TSharedPtr<TArray<FMCFireworkExplosion>> Fireworks;
	FMCPackComps& Pack() { if (!S.Ext.Pack) S.Ext.Pack = MakeShared<FMCPackComps>(); return *S.Ext.Pack; }
	void Finish() { S.Ext.bFoil = Glint >= 0 ? Glint == 1 : Enchants > 0; }
};

FString WithSigns(const FMCRichText& Text) // the look of each piece as § signs before it
{
	static const int32 Colors[16] = { 0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xFFAA00, 0xAAAAAA, 0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF };
	FString Out;
	for (const FMCTextRun& T : Text)
	{
		FString Look; const auto Sign = [&Look](TCHAR C) { Look += TCHAR(0xA7); Look += C; };
		if (T.bHasColor) for (int32 I = 0; I < 16; ++I) if (Colors[I] == (T.Color & 0xFFFFFF)) Sign(TEXT("0123456789abcdef")[I]);
		if (T.bBold) Sign('l'); if (T.bItalic) Sign('o'); if (T.bUnderlined) Sign('n'); if (T.bStrikethrough) Sign('m'); if (T.bObfuscated) Sign('k');
		Out += Look + T.Text; if (!Look.IsEmpty()) { Out += TCHAR(0xA7); Out += TEXT('r'); }
	}
	return Out;
}

struct FStackReader
{
	FMCReader& R; const FMCRegistries* All; int32 Deep = 0;

	// ---- over what nobody asks about ----

	static const TCHAR* Behind(const TCHAR* F) // the end of one unit
	{
		if (*F == 'y') return Behind(Behind(F + 1)); while (*F == '?' || *F == '*' || *F == 'o') ++F; if (*F != '(') return F + 1;
		int32 Open = 0; do { Open += (*F == '(') - (*F == ')'); ++F; } while (Open); return F;
	}
	void Stack() { if (R.ReadVarInt() > 0) { R.ReadVarInt(); Patch(nullptr); } }
	bool Tree() { FNbtTag T; return FMCNbt_ReadTag(R, T); }
	bool Unit(const TCHAR* F)
	{
		switch (*F)
		{
		case '?': return !R.ReadBool() || Unit(F + 1);
		case '*': { const int32 N = R.ReadVarInt(); if (N < 0 || N > R.Remaining()) return false; for (int32 I = 0; I < N; ++I) if (!Unit(F + 1)) return false; return true; }
		case '(': return Over(F + 1);
		case 'v': R.ReadVarInt(); return true;
		case 'b': R.Skip(1); return true;
		case 'i': R.Skip(4); return true;
		case 'd': R.Skip(8); return true;
		case 'u': R.SkipUtf(); return true;
		case 't': return Tree();
		case 's': R.SkipSound(); return true;
		case 'h': { const int32 N = R.ReadVarInt(); if (N == 0) R.SkipUtf(); else for (int32 I = 1; I < N && !R.Eof(); ++I) R.ReadVarInt(); return true; } // 0: a tag by its name, else one more than there are
		case 'm': Over(TEXT("vudvv")); return R.ReadVarInt() != 2 || Tree(); // 2: it has words of its own for the tooltip
		case 'e': Effect(nullptr); return true;
		case 'c': { static const TCHAR* const Does[] = { TEXT("*ei"), TEXT("h"), TEXT(""), TEXT("ib"), TEXT("s") }; const int32 K = R.ReadVarInt(); return K >= 0 && K < UE_ARRAY_COUNT(Does) && Over(Does[K]); }
		case 'n': MCReg_HolderName(TEXT("banner_pattern"), R); return true;
		case 'q': { FMCProfile P; P.Read(R); return true; }
		case 'p': return Patch(nullptr);
		// only in the values of mods
		case 'V': R.ReadVarLong(); return true;
		case 'l': { const int32 N = R.ReadVarInt(); if (N < 0 || N > R.Remaining()) return false; R.Skip(N); return true; }
		case 'k': Stack(); return true;
		case 'o': return R.ReadVarInt() != 0 || Unit(F + 1);
		case 'y': return Unit(R.ReadBool() ? F + 1 : Behind(F + 1));
		}
		return false;
	}
	bool Over(const TCHAR* F) { for (; *F && *F != ')'; F = Behind(F)) if (!Unit(F)) return false; return true; }

	void Effect(TArray<FIntPoint>* Seen) // its number and strength, when it has bubbles; a weaker one may wait behind it
	{
		const int32 Id = R.ReadVarInt(); bool bMore = true;
		for (bool bFirst = true; bMore && !R.Eof(); bFirst = false) { const int32 Strength = R.ReadVarInt(); R.ReadVarInt(); R.ReadBool(); const bool bShown = R.ReadBool(); R.ReadBool(); bMore = R.ReadBool(); if (bFirst && bShown && Seen) Seen->Emplace(Id, Strength); }
	}
	FMCFireworkExplosion Burst() { FMCFireworkExplosion B; B.Shape = R.ReadVarInt(); for (TArray<int32>* L : { &B.Colors, &B.FadeColors }) { const int32 N = R.ReadCount(4); L->Reserve(N); for (int32 I = 0; I < N; ++I) L->Add(R.ReadInt()); } B.bTrail = R.ReadBool(); B.bTwinkle = R.ReadBool(); return B; }
	FMCRichText Words() { FNbtTag T; return FMCNbt_ReadTag(R, T) ? MCHud_Text(T) : FMCRichText(); }

	// ---- what the game shows or reckons with ----

	bool Keep(const FPart& P, FMade& M)
	{
		FMCHudState::FItemExtra& X = M.S.Ext;
		switch (P.Kind)
		{
		case MC_COMP_VARINT:
		{
			const int32 V = R.ReadVarInt(); M.Pack().Values.Add(P.Name, FString::FromInt(V));
			if (P.Which == EPart::Damage) M.S.Damage = V; else if (P.Which == EPart::MaxDamage) M.S.MaxDamage = V; else if (P.Which == EPart::Map) X.MapId = V;
			return true;
		}
		case MC_COMP_BOOL: { const bool V = R.ReadBool(); M.Pack().Values.Add(P.Name, V ? TEXT("true") : TEXT("false")); if (P.Which == EPart::Glint) M.Glint = V; return true; }
		case MC_COMP_INT32: { const int32 V = R.ReadInt(); M.Pack().Values.Add(P.Name, FString::FromInt(V)); if (P.Which == EPart::Dye) X.Dye = V & 0xFFFFFF; return true; }
		case MC_COMP_IDENT: { const FString V = R.ReadUtf(); FMCPackComps& C = M.Pack(); if (P.Which == EPart::Model) C.Model = V; else if (P.Which == EPart::Frame) C.TooltipStyle = V; C.Values.Add(P.Name, V); return true; }
		case MC_COMP_REG_VARINT: if (P.Which != EPart::BaseColor) break; X.BaseColor = R.ReadVarInt(); return true;
		case MC_COMP_NBT_TAGGED:
			if (P.Which == EPart::Name) { M.S.CustomName = WithSigns(Words()); return true; }
			if (P.Which == EPart::Draft) { for (int32 N = R.ReadCount(); N > 0; --N) { X.Pages.Add(MCPlainText(R.ReadUtf())); if (R.ReadBool()) R.SkipUtf(); } return true; } // the second form: without bad words, for those who asked for it
			if (P.Which == EPart::Book) { X.BookTitle = R.ReadUtf(); if (R.ReadBool()) R.SkipUtf(); X.BookAuthor = R.ReadUtf(); R.ReadVarInt(); for (int32 N = R.ReadCount(); N > 0; --N) { X.Pages.Add(Words()); if (R.ReadBool() && !Tree()) return false; } R.ReadBool(); return true; }
			break;
		case MC_COMP_ENCH_MAP:
		{
			const bool bOn = P.Which == EPart::Enchants; const int32 N = R.ReadCount(2); if (bOn) M.Enchants = N; // the others are the ones that a book keeps
			for (int32 I = 0; I < N; ++I)
			{
				const FString Name = MCEntity_RegistryName(TEXT("minecraft:enchantment"), R.ReadVarInt()); const int32 Level = R.ReadVarInt(); (bOn ? M.Pack().Enchants : M.Pack().Stored).Add(Name, Level); if (!bOn) continue;
				if (const FNbtTag* Rules = MCReg_Find(TEXT("enchantment"), Name)) X.CrossbowTime = MCReg_ValueEffect(MCReg_Get(Rules, TEXT("effects.minecraft:crossbow_charge_time")), Level, X.CrossbowTime); else if (Name == TEXT("minecraft:quick_charge")) X.CrossbowTime -= 0.25f * Level;
			}
			return true;
		}
		case MC_COMP_CONSUMABLE: { FMCPackComps& C = M.Pack(); C.bConsume = true; C.ConsumeSeconds = R.ReadFloat(); C.ConsumeAnim = R.ReadVarInt(); return Over(TEXT("?sb*c")); }
		case MC_COMP_TOOL:
		{
			FMCPackComps& C = M.Pack(); C.ToolRules.Reset();
			for (int32 N = R.ReadCount(); N > 0; --N)
			{
				FMCPackComps::FToolRule& Rule = C.ToolRules.AddDefaulted_GetRef(); const int32 Blocks = R.ReadVarInt(); if (Blocks < 0 || Blocks > R.Remaining() + 1) return false;
				if (!Blocks) Rule.Tag = R.ReadUtf(); for (int32 I = 1; I < Blocks; ++I) Rule.Blocks.Add(R.ReadVarInt());
				if (R.ReadBool()) Rule.Speed = R.ReadFloat(); if (R.ReadBool()) Rule.Correct = R.ReadBool();
			}
			C.ToolSpeed = R.ReadFloat(); R.ReadVarInt(); C.bToolCreative = R.ReadBool(); return true;
		}
		case MC_COMP_EQUIPPABLE: { FMCPackComps& C = M.Pack(); C.bEquip = true; C.EquipSlot = R.ReadVarInt(); if (R.ReadBool()) R.SkipSound(); C.EquipAsset = R.ReadBool() ? R.ReadUtf() : FString(); C.Overlay = R.ReadBool() ? R.ReadUtf() : FString(); return Over(TEXT("?hbbbbb?s")); }
		case MC_COMP_SWING: { const int32 How = R.ReadVarInt(), Ticks = R.ReadVarInt(); FMCPackComps& C = M.Pack(); if (P.Which == EPart::Attack) { C.AttackType = How; C.AttackTicks = Ticks; } else { C.InteractType = How; C.InteractTicks = Ticks; } return true; }
		case MC_COMP_BLOCK_STATE: for (int32 N = R.ReadCount(2); N > 0; --N) { FString Key = R.ReadUtf(); M.Pack().BlockState.Add(MoveTemp(Key), R.ReadUtf()); } return true;
		case MC_COMP_LODESTONE: X.bLodestone = true; X.bLodestoneTarget = R.ReadBool(); if (X.bLodestoneTarget) { X.LodestoneDim = R.ReadUtf(); X.Lodestone = R.ReadBlock(); } R.ReadBool(); return true;
		case MC_COMP_FIREWORKS: R.ReadVarInt(); M.Fireworks = MakeShared<TArray<FMCFireworkExplosion>>(); for (int32 N = R.ReadCount(5); N > 0; --N) M.Fireworks->Add(Burst()); return true;
		case MC_COMP_FIREWORK_EXP: X.FireworkExplosion = Burst().Colors; return true;
		case MC_COMP_BANNER_PATTERNS: for (int32 N = R.ReadCount(2); N > 0; --N) { FString Pattern = MCReg_HolderName(TEXT("banner_pattern"), R); X.BannerPatterns.Emplace(MoveTemp(Pattern), R.ReadVarInt()); } return true;
		case MC_COMP_POTION:
		{
			TArray<FIntPoint> Seen; X.bHasPotion = true; if (R.ReadBool()) X.PotionId = R.ReadVarInt(); const bool bColor = R.ReadBool(); if (bColor) X.PotionColor = R.ReadInt() & 0xFFFFFF;
			for (int32 N = R.ReadCount(); N > 0; --N) Effect(&Seen); if (!bColor) X.PotionColor = MCPotion_Color(X.PotionId, Seen); if (R.ReadBool()) R.SkipUtf(); return true;
		}
		case MC_COMP_BEE_LIST: { FMCReader Count = R; M.Bees = Count.ReadVarInt(); break; }
		case MC_COMP_ITEM_TEMPLATE_LIST:
			if (P.Which != EPart::Charged && P.Which != EPart::Bundle) break;
			for (int32 N = R.ReadCount(4), I = 0; I < N; ++I)
			{
				const int32 Item = R.ReadVarInt(), Count = R.ReadVarInt();
				if (P.Which == EPart::Charged) { if (I == 0) X.Charged = MCItemModels::NameOf(Item).EndsWith(TEXT("firework_rocket")) ? 2 : 1; if (!Patch(nullptr)) return false; continue; }
				FMade In; if (!Patch(&In)) return false; FMCHudState::FMCBundleSlotEntry& B = X.BundleItems.AddDefaulted_GetRef(); B.ItemId = Item; B.Count = Count; B.bBees = In.Bees > 0; B.Nested = MoveTemp(In.S.Ext.BundleItems);
			}
			return true;
		case MC_COMP_BLOCKS_ATKS: M.Pack().bBlocks = true; break;
		case MC_COMP_CMD:
		{
			FMCPackComps& C = M.Pack(); for (int32 N = R.ReadCount(4); N > 0; --N) C.Floats.Add(R.ReadFloat()); for (int32 N = R.ReadCount(); N > 0; --N) C.Flags.Add(R.ReadBool());
			for (int32 N = R.ReadCount(); N > 0; --N) C.Strings.Add(R.ReadUtf()); for (int32 N = R.ReadCount(4); N > 0; --N) C.Colors.Add(R.ReadInt()); return true;
		}
		// The skin of a head and the sides of a pot travel where a banner has its patterns: whatever draws a stack hands those on, and neither can have patterns.
		case MC_COMP_PROFILE: { FMCProfile Who; Who.Read(R); X.BannerPatterns.RemoveAll([](const TPair<FString, int32>& B) { return B.Key.Contains(TEXT("/")); }); X.BannerPatterns.Emplace(MCSkin_Head(Who), 0); return true; }
		case MC_COMP_POT_DECORATIONS:
			for (const TCHAR* Side : { TEXT("back"), TEXT("left"), TEXT("right"), TEXT("front") }) if (R.ReadBool()) { const int32 Item = R.ReadVarInt(); R.ReadVarInt(); X.BannerPatterns.Emplace(FString::Printf(TEXT("pot/%s/%s"), Side, *MCItemModels::NameOf(Item)), 0); if (!Patch(nullptr)) return false; }
			return true;
		default: break;
		}
		return Over(P.Shape);
	}

	bool Part(const FPart& P, FMade* M)
	{
		if (P.bLong)
		{
			if (M && P.Which == EPart::Instrument) { FMCReader Look = R; M->S.Ext.Instrument = MCReg_ReadHolder(TEXT("instrument"), Look); }
			if (M && P.Which == EPart::Trim) { FMCReader Look = R; M->S.Ext.TrimMaterial = MCReg_HolderName(TEXT("trim_material"), Look); M->S.Ext.TrimPattern = MCReg_HolderName(TEXT("trim_pattern"), Look); }
			int32 Hash = 0; bool bExact = true; return MCItemHash_Component(R, P.Name, Hash, bExact);
		}
		if (!P.Shape) { UE_LOG(LogMCUnreal, Warning, TEXT("STACK: nobody knows how '%s' is written, the rest of the packet is lost"), *P.Name); return false; }
		return M ? Keep(P, *M) : Over(P.Shape);
	}
	bool Parts(int32 Count, FMade* M)
	{
		const TArray<FPart>& List = PartList(All);
		for (int32 I = 0; I < Count; ++I)
		{
			const int32 Id = R.ReadVarInt(); if (!List.IsValidIndex(Id)) { UE_LOG(LogMCUnreal, Warning, TEXT("STACK: there is no part %d, the rest of the packet is lost"), Id); return false; }
			if (M) M->Pack().Has.Add(List[Id].Name); if (!Part(List[Id], M)) return false;
		}
		return true;
	}
	bool Patch(FMade* M) // the parts it has and those it has lost
	{
		if (Deep >= DeepestStack) return false; TGuardValue<int32> Deeper(Deep, Deep + 1);
		const int32 Has = R.ReadVarInt(), Lost = R.ReadVarInt(); if (!Parts(Has, M)) return false;
		for (int32 I = 0; I < Lost && !R.Eof(); ++I) { const int32 Id = R.ReadVarInt(); const TArray<FPart>& List = PartList(All); if (M && List.IsValidIndex(Id)) M->Pack().Gone.Add(List[Id].Name); }
		if (M) M->Finish(); return true;
	}
};
}

bool MCStack_SkipShape(FMCReader& R, const FString& Shape) { return Shape != TEXT("!") && FStackReader{ R, nullptr }.Over(*Shape); }
bool MCStack_Read(FMCReader& R, const FMCRegistries* All, FStack& Out)
{
	Out = FStack(); const int32 Count = R.ReadVarInt(); if (Count <= 0) return true;
	FMade M; M.S.Count = Count; M.S.ItemId = R.ReadVarInt(); const uint8* const From = R.Here(); if (!FStackReader{ R, All }.Patch(&M)) return false;
	if (const int32 Bytes = (int32)(R.Here() - From); Bytes > 2 || From[0] || From[1]) M.S.Ext.Patch = TArray<uint8>(From, Bytes); // the bytes as they came: sent back when the stack is moved
	Out = MoveTemp(M.S); return true;
}

bool MCStack_FromPatch(const FMCRegistries* All, int32 Item, int32 Count, const TArray<uint8>& Patch, FStack& Out)
{
	FMade M; if (Patch.Num()) { FMCReader R(Patch); if (!FStackReader{ R, All }.Patch(&M)) return false; }
	M.S.ItemId = Item; M.S.Count = Count; M.S.Ext.Patch = Patch; Out = MoveTemp(M.S); return true;
}
bool MCConnection_StackFromPatch(const UMCConnection* Conn, int32 Item, int32 Count, const TArray<uint8>& Patch, FStack& Out) { return Conn && MCStack_FromPatch(&Conn->Registries, Item, Count, Patch, Out); }

bool MCStack_ReadPrice(FMCReader& R, const FMCRegistries* All, FStack& Out)
{
	const int32 Item = R.ReadVarInt(), Count = R.ReadVarInt(), Parts = R.ReadVarInt(); const uint8* const From = R.Here(); if (!FStackReader{ R, All }.Parts(Parts, nullptr)) return false;
	FMCWriter Patch; if (Parts > 0) { Patch.WriteVarInt(Parts); Patch.WriteVarInt(0); Patch.WriteBytes(From, (int32)(R.Here() - From)); }
	return MCStack_FromPatch(All, Item, Count, Patch.Data, Out);
}

bool MC_ReadItemPatch(FMCReader& R, const FMCRegistries* All, FMCEquipItem* Out)
{
	if (!Out) return FStackReader{ R, All }.Patch(nullptr);
	FMade M; if (!FStackReader{ R, All }.Patch(&M)) return false; FMCHudState::FItemExtra& X = M.S.Ext;
	Out->Damage = M.S.Damage; Out->CustomName = MoveTemp(M.S.CustomName); Out->Pack = MoveTemp(X.Pack); Out->Fireworks = MoveTemp(M.Fireworks); Out->FireworkExplosion = MoveTemp(X.FireworkExplosion);
	Out->Dye = X.Dye; Out->bFoil = X.bFoil; Out->MapId = X.MapId; Out->Charged = X.Charged; Out->bHasPotion = X.bHasPotion; Out->PotionColor = X.PotionColor; Out->BaseColor = X.BaseColor;
	Out->BannerPatterns = MoveTemp(X.BannerPatterns); Out->TrimMaterial = MoveTemp(X.TrimMaterial); Out->TrimPattern = MoveTemp(X.TrimPattern); return true;
}

bool MC_RecipeSkipTemplate(FMCReader& R, int32& Item, int32& Count) { Item = R.ReadVarInt(); Count = R.ReadVarInt(); return FStackReader{ R, nullptr }.Patch(nullptr); }
bool MCStack_SkipPart(FMCReader& R, int32 Id) { const TArray<FPart>& L = PartList(nullptr); return L.IsValidIndex(Id) && FStackReader{ R, nullptr }.Part(L[Id], nullptr); }
