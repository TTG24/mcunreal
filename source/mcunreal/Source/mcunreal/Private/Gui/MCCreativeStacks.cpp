// MCCreativeStacks.cpp — Q159: creative tab stacks from Generated/MCCreativeTabs.generated.inl
// (tabs/bodies per m264 CreativeModeTabs.java; entry values per the inl header comment).
// Patch wire format: VarInt positive count + VarInt negative count + per entry VarInt component type id
// + payload by that component's STREAM_CODEC (DataComponentPatch.java:64-93); type id = index into
// GCompTypes = DataComponents.java declaration order (MCItemIcons.generated.h:5178-5179, MCConnection.cpp:1624).
#include "Gui/MCCreativeStacks.h"
#include "Gui/MCItemTooltip.h" // MCPotion_Color
#include "Gui/MCCreativeScreen.h"
#include "Gui/MCTooltip.h"     // MCTextString via MCTooltipBox.h — the search-line join (SessionSearchTrees.java:50)
#include "Gui/MCScreen.h"      // GMCScr (Conn) for the RegName registry lookup (MCCreativeScreen.cpp:1127 precedent)
#include "Net/MCConnection.h"  // UMCConnection::EntityStore
#include "Net/MCBuffer.h"      // FMCWriter (WriteVarInt/WriteBool/WriteUtf)
#include "Net/MCTagStore.h"    // GMCTags — "#" tag search
#include "Generated/MCItemIcons.generated.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id); // MCConnection.cpp:3659: synced names in wire (network-id) order

// --- Raw entries from the inl: "item" or "item|component=value" (gen_creative.py mirrors CreativeModeTabs.java) ---
struct FMCCRawEntry { FString Item; FString Comp; FString Value; };
static TArray<FMCCRawEntry> GMCreativeRaw[FMCCreativeScreen::NUM_TABS];
static TArray<FMCHudState::FSlot> GMCreativeBuilt[FMCCreativeScreen::NUM_TABS];
static bool GMCreativeBuiltFlag[FMCCreativeScreen::NUM_TABS] = { false };

// Tab names in ETab order (MCCreativeScreen.h:16-21 = CreativeModeTabs.java:119-1737 registration order = inl MC_TAB order).
static const TCHAR* GMCreativeTabNames[FMCCreativeScreen::NUM_TABS] = {
    TEXT("building_blocks"), TEXT("colored_blocks"), TEXT("natural_blocks"), TEXT("functional_blocks"),
    TEXT("redstone_blocks"), TEXT("hotbar"), TEXT("search"), TEXT("tools_and_utilities"), TEXT("combat"),
    TEXT("food_and_drinks"), TEXT("ingredients"), TEXT("spawn_eggs"), TEXT("op_blocks"), TEXT("inventory") };

static int32 GMCreativeTabIndexOf(const TCHAR* Name)
{
    for (int32 I = 0; I < FMCCreativeScreen::NUM_TABS; ++I)
        if (FString(GMCreativeTabNames[I]) == Name) return I;
    return -1;
}

static void GMCreativeRaw_Add(const TCHAR* Tab, const TCHAR* Entry)
{
    const int32 T = GMCreativeTabIndexOf(Tab);
    if (T < 0) return;
    FMCCRawEntry E;
    FString S(Entry), Rest;
    if (S.Split(TEXT("|"), &E.Item, &Rest)) // "item|component=value"
    {
        FString CV;
        if (Rest.Split(TEXT("="), &E.Comp, &CV)) E.Value = CV;
    }
    else E.Item = S; // a plain item
    GMCreativeRaw[T].Add(MoveTemp(E));
}

// Every MC_ENTRY of the inl as one table row.
struct FMCCRawRow { const TCHAR* Tab; const TCHAR* Entry; };
#define MC_TAB(Name, TitleKey, IconName, Row, Col, Type, AlignRight, Bg)
#define MC_ENTRY(Tab, Item) { TEXT(Tab), TEXT(Item) },
static const FMCCRawRow GMCreativeRows[] = {
#include "Generated/MCCreativeTabs.generated.inl"
};
#undef MC_TAB
#undef MC_ENTRY

static void GMCreativeRaw_Load() // once, at the first use
{
    static bool bLoaded = false;
    if (bLoaded) return;
    bLoaded = true;
    for (const FMCCRawRow& R : GMCreativeRows) GMCreativeRaw_Add(R.Tab, R.Entry);
}

// --- id tables ---

// ItemId of a bare item name; GItemNames order = item wire id (MCItemIcons.generated.h, cached per name).
static int32 GMCreative_ItemId(const FString& Name)
{
    static TMap<FString, int32> Cache;
    if (const int32* Found = Cache.Find(Name)) return *Found;
    int32 Id = -1;
    for (int32 I = 0; I < (int32)MCItemIcons::GItemCount; ++I)
        if (FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[I])) == Name) { Id = I; break; }
    Cache.Add(Name, Id);
    return Id;
}

// Component type wire id by GCompTypes name (DataComponents.java order; -1 unknown).
static int32 GMCreative_CompTypeId(const TCHAR* Name)
{
    static TMap<FString, int32> Cache;
    const FString Key(Name);
    if (const int32* Found = Cache.Find(Key)) return *Found;
    int32 Id = -1;
    for (int32 I = 0; I < (int32)MCItemIcons::GCompTypeCount; ++I)
        if (FString(UTF8_TO_TCHAR(MCItemIcons::GCompTypes[I].Name)) == Key) { Id = I; break; }
    Cache.Add(Key, Id);
    return Id;
}

// Network id of a synced-registry entry by name (enchantment/instrument/painting_variant/banner_pattern).
// Synced order = wire order (MCConnection.cpp:1228-1246); names carry the namespace ("minecraft:kebab",
// cf. MCEntityRender.cpp:345 strips it). Dense scan stops past the last synced id.
static int32 GMCreative_RegId(const TCHAR* Registry, const FString& Name, bool& bPending)
{
    const FString Prefixed = FString(TEXT("minecraft:")) + Name;
    for (int32 Id = 0; Id < 4096; ++Id)
    {
        const FString N = MCEntity_RegistryName(Registry, Id);
        if (N.IsEmpty()) { bPending = true; return 0; } // registries not synced yet — rebuild later
        if (N == Name || N == Prefixed) return Id;
    }
    bPending = true;
    return 0;
}

// DyeColor.java:23-38 enum order = banner-pattern dye varint.
static const TCHAR* GMCreative_DyeNames[16] = {
    TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"),
    TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"),
    TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") };

static int32 GMCreative_DyeId(const FString& Name)
{
    for (int32 I = 0; I < 16; ++I)
        if (FString(GMCreative_DyeNames[I]) == Name) return I;
    return 0;
}

// Potion ids = registration order (Potions.java:11-107 registers in PotionIds.java:8-55 order; not a synced registry).
static const TCHAR* GMCreative_PotionNames[48] = {
    TEXT("water"), TEXT("mundane"), TEXT("thick"), TEXT("awkward"), TEXT("night_vision"), TEXT("long_night_vision"),
    TEXT("invisibility"), TEXT("long_invisibility"), TEXT("leaping"), TEXT("long_leaping"), TEXT("strong_leaping"),
    TEXT("fire_resistance"), TEXT("long_fire_resistance"), TEXT("swiftness"), TEXT("long_swiftness"), TEXT("strong_swiftness"),
    TEXT("slowness"), TEXT("long_slowness"), TEXT("strong_slowness"), TEXT("turtle_master"), TEXT("long_turtle_master"),
    TEXT("strong_turtle_master"), TEXT("water_breathing"), TEXT("long_water_breathing"), TEXT("healing"), TEXT("strong_healing"),
    TEXT("harming"), TEXT("strong_harming"), TEXT("poison"), TEXT("long_poison"), TEXT("strong_poison"), TEXT("regeneration"),
    TEXT("long_regeneration"), TEXT("strong_regeneration"), TEXT("strength"), TEXT("long_strength"), TEXT("strong_strength"),
    TEXT("weakness"), TEXT("long_weakness"), TEXT("luck"), TEXT("slow_falling"), TEXT("long_slow_falling"), TEXT("wind_charged"),
    TEXT("weaving"), TEXT("oozing"), TEXT("infested"), TEXT("freezing"), TEXT("long_freezing") };

static int32 GMCreative_PotionId(const FString& Name)
{
    for (int32 I = 0; I < 48; ++I)
        if (FString(GMCreative_PotionNames[I]) == Name) return I;
    return 0; // water (PotionIds.java:8)
}

// Mob effect ids = registration order (MobEffects.java registers in MobEffectIds.java:8-48 order).
static const TCHAR* GMCreative_EffectNames[41] = {
    TEXT("speed"), TEXT("slowness"), TEXT("haste"), TEXT("mining_fatigue"), TEXT("strength"), TEXT("instant_health"),
    TEXT("instant_damage"), TEXT("jump_boost"), TEXT("nausea"), TEXT("regeneration"), TEXT("resistance"),
    TEXT("fire_resistance"), TEXT("water_breathing"), TEXT("invisibility"), TEXT("blindness"), TEXT("night_vision"),
    TEXT("hunger"), TEXT("weakness"), TEXT("poison"), TEXT("wither"), TEXT("health_boost"), TEXT("absorption"),
    TEXT("saturation"), TEXT("glowing"), TEXT("levitation"), TEXT("luck"), TEXT("unluck"), TEXT("slow_falling"),
    TEXT("conduit_power"), TEXT("dolphins_grace"), TEXT("bad_omen"), TEXT("hero_of_the_village"), TEXT("darkness"),
    TEXT("trial_omen"), TEXT("raid_omen"), TEXT("wind_charged"), TEXT("weaving"), TEXT("oozing"), TEXT("infested"),
    TEXT("breath_of_the_nautilus"), TEXT("freezing") };

static int32 GMCreative_EffectId(const FString& Name)
{
    for (int32 I = 0; I < 41; ++I)
        if (FString(GMCreative_EffectNames[I]) == Name) return I;
    return 0; // speed (MobEffectIds.java:8)
}

// --- one-component DataComponentPatch (DataComponentPatch.java:64-93) ---

// Patch = VarInt 1 (positive count) + VarInt 0 (negative count) + VarInt type id + payload by the
// component's STREAM_CODEC. bPending: a synced-registry name did not resolve yet (rebuild the tab later).
// bFoil: stored_enchantments present — creative enchanted books glint (MCConnection.cpp:3211 precedent).
static TArray<uint8> GMCreative_BuildPatch(const FMCCRawEntry& E, bool& bPending, bool& bFoil)
{
    bFoil = false; // bPending is the tab-wide accumulator — only set here, never cleared per entry
    TArray<uint8> Empty;
    if (E.Comp.IsEmpty()) return Empty; // no component -> empty patch (both counts 0, MCHudState.h:63-65)
    // inl key "painting_variant"; the component's wire name is "painting/variant" (DataComponents.java:422).
    const TCHAR* WireName = E.Comp == TEXT("painting_variant") ? TEXT("painting/variant") : *E.Comp;
    const int32 TypeId = GMCreative_CompTypeId(WireName);
    if (TypeId < 0) return Empty;
    FMCWriter W;
    W.WriteVarInt(1);
    W.WriteVarInt(0);
    W.WriteVarInt(TypeId);
    if (E.Comp == TEXT("stored_enchantments"))
    {
        // ItemEnchantments.java:38-40: VarInt count + (holder varint + VAR_INT level); values "name@level,..."
        TArray<FString> Parts;
        E.Value.ParseIntoArray(Parts, TEXT(","));
        W.WriteVarInt(Parts.Num());
        bFoil = true;
        for (const FString& P : Parts)
        {
            FString Name = P, LevelS;
            int32 Level = 1;
            if (P.Split(TEXT("@"), &Name, &LevelS)) Level = FCString::Atoi(*LevelS);
            W.WriteVarInt(GMCreative_RegId(TEXT("minecraft:enchantment"), Name, bPending));
            W.WriteVarInt(Level);
        }
    }
    else if (E.Comp == TEXT("potion_contents"))
    {
        // PotionContents.java:59-67: optional(varint Potion) + optional(INT color) + list(MobEffectInstance)
        // + optional(STRING_UTF8 custom name); creative entries: the potion only, no extra effects.
        W.WriteBool(true);
        W.WriteVarInt(GMCreative_PotionId(E.Value));
        W.WriteBool(false);
        W.WriteVarInt(0);
        W.WriteBool(false);
    }
    else if (E.Comp == TEXT("suspicious_stew_effects"))
    {
        // SuspiciousStewEffects.java:30-32,:66-68: VarInt count + (varint effect + VAR_INT duration); "effect@ticks,..."
        TArray<FString> Parts;
        E.Value.ParseIntoArray(Parts, TEXT(","));
        W.WriteVarInt(Parts.Num());
        for (const FString& P : Parts)
        {
            FString Name = P, TicksS;
            int32 Ticks = 0;
            if (P.Split(TEXT("@"), &Name, &TicksS)) Ticks = FCString::Atoi(*TicksS);
            W.WriteVarInt(GMCreative_EffectId(Name));
            W.WriteVarInt(Ticks);
        }
    }
    else if (E.Comp == TEXT("instrument"))
        W.WriteVarInt(1 + GMCreative_RegId(TEXT("minecraft:instrument"), E.Value, bPending)); // ByteBufCodecs.holder: id + 1; // REG_VARINT payload = VarInt id
    else if (E.Comp == TEXT("ominous_bottle_amplifier"))
        W.WriteVarInt(FCString::Atoi(*E.Value)); // VAR_INT amplifier (DataComponents.java:295)
    else if (E.Comp == TEXT("fireworks"))
    {
        // Fireworks.java:26-28: VAR_INT flightDuration + list(explosions); the creative entries carry no explosions.
        W.WriteVarInt(FCString::Atoi(*E.Value));
        W.WriteVarInt(0);
    }
    else if (E.Comp == TEXT("banner_patterns"))
    {
        // BannerPatternLayers.java:30-32,:88-89: VarInt count + (pattern holder varint + DyeColor enum varint);
        // values "pattern:dye,..." (DyeColor.java:23-38 order).
        TArray<FString> Parts;
        E.Value.ParseIntoArray(Parts, TEXT(","));
        W.WriteVarInt(Parts.Num());
        for (const FString& P : Parts)
        {
            const int32 Colon = P.Find(TEXT(":"));
            const FString Name = Colon == INDEX_NONE ? P : P.Left(Colon);
            const FString DyeS = Colon == INDEX_NONE ? FString() : P.Mid(Colon + 1);
            W.WriteVarInt(1 + GMCreative_RegId(TEXT("minecraft:banner_pattern"), Name, bPending)); // ByteBufCodecs.holder: id + 1
            W.WriteVarInt(GMCreative_DyeId(DyeS));
        }
    }
    else if (E.Comp == TEXT("block_state"))
    {
        // BlockItemStateProperties.java:28-33: VarInt count + (STRING_UTF8 key + STRING_UTF8 value); "property:value,..."
        TArray<FString> Parts;
        E.Value.ParseIntoArray(Parts, TEXT(","));
        W.WriteVarInt(Parts.Num());
        for (const FString& P : Parts)
        {
            const int32 Colon = P.Find(TEXT(":"));
            if (Colon == INDEX_NONE) { W.WriteUtf(P); W.WriteUtf(FString()); }
            else { W.WriteUtf(P.Left(Colon)); W.WriteUtf(P.Mid(Colon + 1)); }
        }
    }
    else if (E.Comp == TEXT("painting_variant"))
        W.WriteVarInt(1 + GMCreative_RegId(TEXT("minecraft:painting_variant"), E.Value, bPending)); // ByteBufCodecs.holder: id + 1; // REG_VARINT payload
    else
        return Empty; // component not among the creative-tab ones
    return MoveTemp(W.Data);
}

// Build one tab once: count 1 stacks (ItemPickerMenu.java:962-1045 display items), ItemId from GItemNames.
static void GMCreative_BuildTab(int32 T, bool& bPendingOut)
{
    GMCreativeRaw_Load();
    TArray<FMCHudState::FSlot>& Slots = GMCreativeBuilt[T];
    Slots.Reset();
    bPendingOut = false;
    for (const FMCCRawEntry& E : GMCreativeRaw[T])
    {
        FMCHudState::FSlot S;
        S.Count = 1;
        S.ItemId = GMCreative_ItemId(E.Item);
        bool bFoil = false;
        S.Ext.Patch = GMCreative_BuildPatch(E, bPendingOut, bFoil);
        S.Ext.bFoil = bFoil;
        if (E.Comp == TEXT("potion_contents")) { S.Ext.bHasPotion = true; S.Ext.PotionId = GMCreative_PotionId(E.Value); S.Ext.PotionColor = MCPotion_Color(S.Ext.PotionId); }
        Slots.Add(MoveTemp(S));
    }
}

const TArray<FMCHudState::FSlot>& MCCreative_Items(int32 Tab)
{
    static const TArray<FMCHudState::FSlot> Empty; // HOTBAR/INVENTORY tabs have no inl entries (showTab fills them, MCCreativeScreen.h:59)
    if (Tab < 0 || Tab >= FMCCreativeScreen::NUM_TABS) return Empty; // plain array, no IsValidIndex
    if (!GMCreativeBuiltFlag[Tab])
    {
        bool bPending = false;
        GMCreative_BuildTab(Tab, bPending);
        GMCreativeBuiltFlag[Tab] = !bPending; // retry next call while the synced registries have not arrived
    }
    return GMCreativeBuilt[Tab];
}

TArray<FString> MCCreative_VisibleTags(const FString& Text)
{
    // CMIS:527 lowercases the term; :535-538 '#' -> updateVisibleTags(searchTerm without '#').
    // CMIS:551-563: no ':' -> tag path contains the term; with ':' -> namespace contains the trimmed head
    // AND path contains the trimmed tail (matcher over the item tags, :562).
    TArray<FString> Out;
    const FString Term = Text.ToLower();
    if (!Term.StartsWith(TEXT("#"))) return Out;
    const FString Search = Term.RightChop(1); // :536 substring(1)
    const int32 Colon = Search.Find(TEXT(":"));
    const FString NsMatcher = Colon == INDEX_NONE ? FString() : Search.Left(Colon).TrimStartAndEnd();  // :557 trim
    const FString PathMatcher = Colon == INDEX_NONE ? Search : Search.Mid(Colon + 1).TrimStartAndEnd(); // :558-559 trim
    if (const TMap<FString, TArray<int32>>* Reg = GMCTags.Registries.Find(TEXT("minecraft:item")))
        for (const TPair<FString, TArray<int32>>& KV : *Reg)
        {
            const FString Key = KV.Key; // "namespace:path" (MCTagStore.h:11)
            const int32 KC = Key.Find(TEXT(":"));
            const FString Path = KC == INDEX_NONE ? Key : Key.Mid(KC + 1);
            const FString Ns = KC == INDEX_NONE ? FString() : Key.Left(KC);
            const bool bMatch = Colon == INDEX_NONE ? Path.Contains(Search) : Ns.Contains(NsMatcher) && Path.Contains(PathMatcher);
            if (bMatch) Out.Add(Key);
        }
    return Out;
}

// SessionSearchTrees.java:102-119 updateCreativeTooltips: FullTextSearchTree over the asCreative tooltip
// lines (:48-52: strip formatting, trim, drop empties, lowercased by SearchTree.plainText :22). Built once
// per item id and kept (1500+ stacks: typing must not stutter); Java rebuilds only on language change (:42-46).
static const FString& GMCreative_SearchText(int32 ItemId)
{
    static TMap<int32, FString> Cache;
    if (const FString* Found = Cache.Find(ItemId)) return *Found;
    FMCHudState::FSlot TS;
    TS.ItemId = ItemId;
    TS.Count = 1;
    auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
    {
        return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCCreativeScreen.cpp:1127
    };
    const TArray<FMCRichText> RawLines = MCItemTooltip_Lines(TS, false, true, RegName); // :107 Default.NORMAL.asCreative()
    FString Joined;
    for (const FMCRichText& Line : RawLines)
    {
        const FString S = MCTextString(Line).TrimStartAndEnd().ToLower(); // :50 stripFormatting + trim, :22 toLowerCase
        if (!S.IsEmpty()) Joined += S + TEXT("\n"); // :51 filter non-empty
    }
    return Cache.Add(ItemId, MoveTemp(Joined));
}

TArray<FMCHudState::FSlot> MCCreative_Search(const FString& Text)
{
    // CMIS:524-549 refreshSearchResults: term lowercased (:527 Locale.ROOT); empty -> all display items
    // (the inl "search" tab holds the full item list). scrollOffs = 0 is the screen's job (:534-548).
    const TArray<FMCHudState::FSlot>& All = MCCreative_Items(FMCCreativeScreen::SEARCH);
    TArray<FMCHudState::FSlot> Out;
    const FString Term = Text.ToLower();
    if (Term.IsEmpty()) { Out = All; return Out; }
    if (Term.StartsWith(TEXT("#")))
    {
        // CMIS:529-533 + SessionSearchTrees.java:85-96 IdSearchTree over itemStack.tags() locations.
        const TArray<FString> VisibleTags = MCCreative_VisibleTags(Text);
        for (const FMCHudState::FSlot& S : All)
        {
            if (S.ItemId < 0) continue;
            for (const FString& Tag : VisibleTags)
                if (GMCTags.Has(TEXT("minecraft:item"), Tag, S.ItemId)) { Out.Add(S); break; }
        }
        return Out;
    }
    // Name search (SessionSearchTrees.java:122-124 creativeNameSearch -> IdSearchTree.search :23-26):
    // no ':' -> plain text over the lowercased tooltip lines; with ':' -> namespace contains the trimmed
    // head AND path contains the trimmed tail (:25, IdentifierSearchTree), FullText merges the line search
    // over the path tail (FullTextSearchTree.java:24-29). All GItemNames are the minecraft namespace.
    const int32 Colon = Term.Find(TEXT(":"));
    for (const FMCHudState::FSlot& S : All)
    {
        if (S.ItemId < 0 || S.ItemId >= (int32)MCItemIcons::GItemCount) continue;
        const FString Path(UTF8_TO_TCHAR(MCItemIcons::GItemNames[S.ItemId]));
        if (Colon == INDEX_NONE)
        {
            if (GMCreative_SearchText(S.ItemId).Contains(Term)) Out.Add(S); // :19-21 searchPlainText over the lines
        }
        else
        {
            const FString NsMatcher = Term.Left(Colon).TrimStartAndEnd();    // :25 substring(0, colon).trim()
            const FString PathMatcher = Term.Mid(Colon + 1).TrimStartAndEnd(); // :25 substring(colon + 1).trim()
            if (FString(TEXT("minecraft")).Contains(NsMatcher) && Path.Contains(PathMatcher)
                && GMCreative_SearchText(S.ItemId).Contains(PathMatcher)) Out.Add(S); // :27 names = plainText over the path tail
        }
    }
    return Out;
}