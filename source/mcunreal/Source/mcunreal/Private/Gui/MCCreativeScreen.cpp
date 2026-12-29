// MCCreativeScreen.cpp — Q128 port of c264 CreativeModeInventoryScreen.java (CMIS) + ItemPickerMenu (same file :961-1045)
// + AbstractContainerScreen.java (ACS) + ItemTabButton.java + tabs/TabNavigationBar.java + EditBox.java + SlotWidget.java.
// CMIS = CreativeModeInventoryScreen.java, ACS = AbstractContainerScreen.java. Items arrive as wire view ids via the Items callback.
#include "Gui/MCCreativeScreen.h"
#include "World/MCPackItems.h"
#include "Gui/MCCreativeStacks.h" // Q343: MCCreative_VisibleTags — the search-tab tooltip tag lines (CMIS:130-135)
#include "Net/MCTagStore.h"       // Q343: GMCTags.Has — item.is(tag) at CMIS:132
#include "Gui/MCWheel.h"
#include "Gui/MCHudState.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCItemTooltip.h"   // Q192: MCItemTooltip_Lines for the creative slot tooltips
#include "Gui/MCItemProps.h"     // Q402: MCItem_MaxStack for the bundle weight fraction (BundleContents.java:80)
#include "Gui/MCScreen.h"        // Q192: GMCScr (Conn) for the RegName registry lookup; Q402: MCScr_IsBundleItem (:267)
#include "Net/MCConnection.h"    // Q192: UMCConnection::EntityStore
#include "Player/MCOptions.h"    // Q192: GMCOptions advancedItemTooltips (MCOptions.cpp:190)
#include "Generated/MCItemIcons.generated.h"
#include "Engine/Engine.h"                   // Q210: GEngine->GameViewport for the activator poll (Minecraft.java:2032-2033 isDown); MCWorldManager.cpp:1242 precedent
#include "Engine/GameViewportClient.h"       // Q210: UGameViewportClient definition for ->GetWorld() (Engine.h only forward-declares it; MCEntityActor.cpp:88 precedent)
#include "GameFramework/PlayerController.h"  // Q210: APlayerController::IsInputKeyDown (MCScreenWidget.cpp:422 precedent)
#include "InputCoreTypes.h"                  // Q210: EKeys::C / EKeys::X
#include "Misc/Paths.h"                      // Q210: FPaths::ProjectSavedDir() for hotbar.nbt (HotbarManager.java:25)
#include "Misc/FileHelper.h"                 // Q210: FFileHelper Load/SaveArrayToFile (NbtIo.read/write, HotbarManager.java:35,:64)
#include "Net/MCBuffer.h"                    // Q210: FNbtTag / FMCReader / FMCNbt_ReadTag for hotbar.nbt
#include "Net/MCProtocol.h"                  // Q210: MC264::DataVersion = 5136 (NbtUtils.addCurrentDataVersion, HotbarManager.java:56)
#include "Gui/MCHud.h"                       // Q210: GMCHud.Titles.SetActionBar for the "inventory.hotbarSaved" overlay (CMIS:846)
#include "World/MCItemModels.h"              // Q210: MCItemModels::IdOf registry name -> wire id (the "id" field, ItemStack.java:112)
#include "zlib.h"                            // Q210: gzip for hotbar.nbt (same direct-zlib path as MCMainMenu.cpp:62)

// --- Tab metadata from the generated table (Private/Generated/MCCreativeTabs.generated.inl:5-4282, registration order = ETab) ---
struct FMCCTabMeta
{
    uint8 Row = 0;          // 0 = TOP, 1 = BOTTOM (CreativeModeTab.Row ordinal; bar y CMIS:167,:172)
    uint8 Column = 0;       // column in the bar group (sprite index clamp(col,0,6)+1 CMIS:179)
    uint8 AlignRight = 0;   // TabNavigationBar.Align.RIGHT_OR_BOTTOM group (CMIS:193)
    const TCHAR* TitleKey = nullptr; // tab display name key (tooltip ItemTabButton.java:47, title CMIS:568)
    const TCHAR* IconName = nullptr; // tab icon jar path (CMIS:188 tab.getIconItem)
    const TCHAR* BgTexture = nullptr; // selectedTab.getBackgroundTexture blit (CMIS:783)
};
static FMCCTabMeta MCCTabMeta[FMCCreativeScreen::NUM_TABS];
static int32 MCCTabMetaCount = 0;
struct FMCCTabMetaInit // file-scope initializer; Row##Col is unique per tab (14 tabs, row/col pairs distinct)
{
    FMCCTabMetaInit(uint8 InRow, uint8 InCol, uint8 InAlignRight, const TCHAR* InTitle, const TCHAR* InIcon, const TCHAR* InBg)
    {
        FMCCTabMeta& M = MCCTabMeta[MCCTabMetaCount++];
        M.Row = InRow; M.Column = InCol; M.AlignRight = InAlignRight; M.TitleKey = InTitle; M.IconName = InIcon; M.BgTexture = InBg;
    }
};
#define MC_TAB(Name, TitleKey, IconName, Row, Col, Type, AlignRight, Bg) static FMCCTabMetaInit MCCTabMetaInit_##Row##Col((uint8)Row, (uint8)Col, (uint8)AlignRight, TEXT(TitleKey), TEXT(IconName), TEXT(Bg));
#define MC_ENTRY(Tab, Item)
#include "Generated/MCCreativeTabs.generated.inl"
#undef MC_TAB
#undef MC_ENTRY

// Q192: per-tab display items (the MC_ENTRY rows of the same table), resolved lazily; the tab index is the
// MC_TAB order = ETab (MCCreativeScreen.h:15-16). Java side: CreativeModeTab.contains = displayItemsSearchTab.contains (CreativeModeTab.java:116-118).
// Plain tables, no code per entry: a function with 4000 Add calls is too large for the optimizer (C4883).
struct FMCCTabEntry { const char* Tab; const char* Item; };
static const char* const MCCTabNames[] = {
#define MC_TAB(Name, TitleKey, IconName, Row, Col, Type, AlignRight, Bg) Name,
#define MC_ENTRY(Tab, Item)
#include "Generated/MCCreativeTabs.generated.inl"
#undef MC_TAB
#undef MC_ENTRY
};
static const FMCCTabEntry MCCTabEntries[] = {
#define MC_TAB(Name, TitleKey, IconName, Row, Col, Type, AlignRight, Bg)
#define MC_ENTRY(Tab, Item) { Tab, Item },
#include "Generated/MCCreativeTabs.generated.inl"
#undef MC_TAB
#undef MC_ENTRY
};

// CreativeModeTab.contains (CreativeModeTab.java:116-118): the stack (item, count 1) is in the tab's display items.
static bool MCItemInTab(int32 T, int32 Item)
{
    if (Item < 0 || Item >= (int32)MCItemIcons::GItemCount || T < 0 || T >= (int32)UE_ARRAY_COUNT(MCCTabNames)) return false;
    const char* Want = MCItemIcons::GItemNames[Item];
    for (const FMCCTabEntry& E : MCCTabEntries)
        if (FCStringAnsi::Strcmp(E.Item, Want) == 0 && FCStringAnsi::Strcmp(E.Tab, MCCTabNames[T]) == 0) return true;
    return false;
}

// --- Q210: saved hotbars (HotbarManager.java + player/inventory/Hotbar.java + CMIS handleHotbarLoadOrSave :826-850) ---
// GMCHotbarGroups mirrors HotbarManager.hotbars (HotbarManager.java:21): 9 groups (NUM_HOTBAR_GROUPS :18) of
// Inventory.getSelectionSize() = 9 stacks (Hotbar.java:23); a fresh Hotbar is 9 EMPTY_STACK (Hotbar.java:33-35).
// File-statics because HotbarManager is a Java singleton and the screen struct cannot own it (SelectTab/Key only).
static TArray<FMCHudState::FSlot> GMCHotbarGroups[9];
static bool GMCHotbarsLoaded = false; // HotbarManager.loaded (:22)

// menu.items (ItemPickerMenu.java:962): the HOTBAR tab reads HotbarMenuItems (refilled in SelectTab, CMIS:602-623;
// the owner Items callback is empty there, MCCreativeStacks.cpp:284-295); every other tab reads the callback.
static const TArray<FMCHudState::FSlot>& MCHB_MenuItems(const FMCCreativeScreen& S)
{
    const TArray<FMCHudState::FSlot>& FromStore = S.HotbarMenuItems;
    const TArray<FMCHudState::FSlot>& FromCallback = S.Items(S.Tab);
    return S.Tab == FMCCreativeScreen::HOTBAR ? FromStore : FromCallback;
}

// Q210: NBT writer mirroring MCMainMenu.cpp:346-400 (the project has no shared writer; MCHB_ names unique for unity).
static void MCHB_WU16(TArray<uint8>& Out, uint16 V) { Out.Add((uint8)(V >> 8)); Out.Add((uint8)V); }
static void MCHB_WI32(TArray<uint8>& Out, int32 V)
{
    const uint32 U = (uint32)V;
    for (int32 I = 0; I < 4; ++I) Out.Add((uint8)(U >> (24 - I * 8)));
}
static void MCHB_WI64(TArray<uint8>& Out, int64 V)
{
    const uint64 U = (uint64)V;
    for (int32 I = 0; I < 8; ++I) Out.Add((uint8)(U >> (56 - I * 8)));
}
static void MCHB_WStr(TArray<uint8>& Out, const FString& S) // NBT string = short UTF-8 byte length + bytes (NbtIo.writeUtf)
{
    const FTCHARToUTF8 Conv(*S);
    MCHB_WU16(Out, (uint16)Conv.Length());
    Out.Append(reinterpret_cast<const uint8*>(Conv.Get()), Conv.Length());
}
static void MCHB_WTag(TArray<uint8>& Out, const FNbtTag& Tag) // payload only, no type/name prefix (MCMainMenu.cpp:363-400)
{
    switch (Tag.Type)
    {
    case ENbtType::End: break;
    case ENbtType::Byte: Out.Add((uint8)Tag.B); break;
    case ENbtType::Short: MCHB_WU16(Out, (uint16)Tag.S); break;
    case ENbtType::Int: MCHB_WI32(Out, Tag.I); break;
    case ENbtType::Long: MCHB_WI64(Out, Tag.L); break;
    case ENbtType::Float: { uint32 Bits; FMemory::Memcpy(&Bits, &Tag.F, 4); MCHB_WI32(Out, (int32)Bits); } break;
    case ENbtType::Double: { uint64 Bits; FMemory::Memcpy(&Bits, &Tag.D, 8); MCHB_WI64(Out, (int64)Bits); } break;
    case ENbtType::ByteArray: MCHB_WI32(Out, Tag.ByteArray.Num()); Out.Append(Tag.ByteArray); break;
    case ENbtType::String: MCHB_WStr(Out, Tag.Str); break;
    case ENbtType::List:
        Out.Add((uint8)(Tag.List.Num() > 0 && Tag.List[0] ? (uint8)Tag.List[0]->Type : (uint8)ENbtType::End)); // element type byte
        MCHB_WI32(Out, Tag.List.Num());
        for (const TUniquePtr<FNbtTag>& Child : Tag.List) if (Child) MCHB_WTag(Out, *Child);
        break;
    case ENbtType::Compound:
        for (const TPair<FString, TUniquePtr<FNbtTag>>& KV : Tag.Compound)
        {
            if (!KV.Value) continue;
            Out.Add((uint8)KV.Value->Type); // entry type, then the name, then the payload
            MCHB_WStr(Out, KV.Key);
            MCHB_WTag(Out, *KV.Value);
        }
        Out.Add((uint8)ENbtType::End); // CompoundTag.write closes every compound with a zero byte
        break;
    case ENbtType::IntArray:
        MCHB_WI32(Out, Tag.IntArray.Num());
        for (int32 V : Tag.IntArray) MCHB_WI32(Out, V);
        break;
    case ENbtType::LongArray:
        MCHB_WI32(Out, Tag.LongArray.Num());
        for (int64 V : Tag.LongArray) MCHB_WI64(Out, V);
        break;
    }
}
static bool MCHB_GzipDeflate(const TArray<uint8>& Plain, TArray<uint8>& OutGz) // mirrors MCMainMenu.cpp:404-420
{
    OutGz.SetNumUninitialized(Plain.Num() + Plain.Num() / 3 + 128); // deflate stored-block bound + gzip header/footer
    z_stream Stream;
    FMemory::Memzero(&Stream, sizeof(Stream));
    Stream.next_in = const_cast<Bytef*>(Plain.GetData());
    Stream.avail_in = Plain.Num();
    Stream.next_out = OutGz.GetData();
    Stream.avail_out = OutGz.Num();
    const int InitResult = deflateInit2(&Stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    const int RunResult = InitResult == Z_OK ? deflate(&Stream, Z_FINISH) : InitResult;
    const int32 OutLen = RunResult == Z_STREAM_END ? (int32)Stream.total_out : 0; // total_out is the truth, as MCMainMenu.cpp:415
    deflateEnd(&Stream);
    if (OutLen <= 0) return false;
    OutGz.SetNum(OutLen);
    return true;
}

// One hotbar stack -> item NBT (ItemStack.MAP_CODEC, ItemStack.java:111-122): "id" registry name string (:112),
// "count" int (optionalAlwaysPresentFieldOf intRange(1,99) default 1, :113-117), "components" optional compound
// (DataComponentPatch.CODEC.optionalFieldOf("components", EMPTY), :118-121). Empty stack -> empty compound
// (OPTIONAL_CODEC = optionalEmptyMap, ItemStack.java:123; Hotbar.java:26 EMPTY_STACK).
static void MCHB_WriteItem(FNbtTag& Out, const FMCHudState::FSlot& St)
{
    Out.Type = ENbtType::Compound;
    if (St.ItemId < 0 || St.Count <= 0) return; // Hotbar.java:26
    FNbtTag Id;
    Id.Type = ENbtType::String;
    Id.Str = FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[St.ItemId])); // "id" = registry name; GItemNames order = wire id (MCItemIcons.generated.h:1742)
    Out.Compound.Add(TEXT("id"), MakeUnique<FNbtTag>(MoveTemp(Id)));
    FNbtTag Count;
    Count.Type = ENbtType::Int;
    Count.I = St.Count;
    Out.Compound.Add(TEXT("count"), MakeUnique<FNbtTag>(MoveTemp(Count)));
    if (St.Ext.Patch.Num() > 0)
    {
        FNbtTag P; P.Type = ENbtType::ByteArray; P.ByteArray = St.Ext.Patch; // Q229: the same raw DataComponentPatch bytes WriteStack puts on the wire (MCConnection.cpp:4426)
        Out.Compound.Add(TEXT("mcunreal_patch"), MakeUnique<FNbtTag>(MoveTemp(P)));
    }
    FNbtTag Comps; // "components" only when a component is set (optionalFieldOf default EMPTY, ItemStack.java:118-121)
    Comps.Type = ENbtType::Compound;
    if (St.Damage != 0)
    {
        FNbtTag D; D.Type = ENbtType::Int; D.I = St.Damage; // "minecraft:damage" (MCHudState.h:72)
        Comps.Compound.Add(TEXT("minecraft:damage"), MakeUnique<FNbtTag>(MoveTemp(D)));
    }
    if (St.MaxDamage != 0)
    {
        FNbtTag D; D.Type = ENbtType::Int; D.I = St.MaxDamage; // "minecraft:max_damage" (MCHudState.h:73)
        Comps.Compound.Add(TEXT("minecraft:max_damage"), MakeUnique<FNbtTag>(MoveTemp(D)));
    }
    if (!St.CustomName.IsEmpty())
    {
        FNbtTag D; D.Type = ENbtType::String; D.Str = St.CustomName; // "minecraft:custom_name" (MCHudState.h:74, MCConnection.cpp:1869-1872)
        Comps.Compound.Add(TEXT("minecraft:custom_name"), MakeUnique<FNbtTag>(MoveTemp(D)));
    }
    if (!Comps.Compound.IsEmpty()) Out.Compound.Add(TEXT("components"), MakeUnique<FNbtTag>(MoveTemp(Comps)));
    // Q229: the raw wire Patch bytes (MCHudState.h:63-65) are kept in the "mcunreal_patch" byte array above; the rest
    // of Ext (charged/lodestone/map/dye/foil/books) is not re-encoded; vanilla would write every set component into "components".
}

// One item NBT -> stack (ItemStack.OPTIONAL_CODEC parse, Hotbar.java:41-44): any failure -> ItemStack.EMPTY.
// An unknown registry id, a wrong tag type or a count outside intRange(1,99) (ItemStack.java:112-117) all fail.
static FMCHudState::FSlot MCHB_ReadItem(const FNbtTag& Tag)
{
    FMCHudState::FSlot St;
    if (Tag.Type != ENbtType::Compound) return St; // not a map -> parse failure -> EMPTY (Hotbar.java:43-44)
    const FNbtTag* Id = Tag.Find(TEXT("id"));
    if (!Id || Id->Type != ENbtType::String) return St; // "id" is a required field (ItemStack.java:112)
    const int32 Item = MCItemModels::IdOf(Id->Str); // Item.CODEC registry lookup; -1 unknown -> failure
    if (Item < 0) return St;
    int32 N = 1; // optionalAlwaysPresentFieldOf default 1 (ItemStack.java:116)
    if (const FNbtTag* Count = Tag.Find(TEXT("count")))
    {
        if (Count->Type != ENbtType::Int) return St; // the codec int reads TAG_Int only
        N = Count->I;
    }
    if (N < 1 || N > 99) return St; // intRange(1, 99) (ItemStack.java:114)
    St.ItemId = Item;
    St.Count = N;
    if (const FNbtTag* Comps = Tag.Find(TEXT("components"))) // optionalFieldOf("components", EMPTY) (ItemStack.java:118-121)
    {
        if (Comps->Type == ENbtType::Compound)
        {
            if (const FNbtTag* D = Comps->Find(TEXT("minecraft:damage"))) if (D->Type == ENbtType::Int) St.Damage = D->I;
            if (const FNbtTag* D = Comps->Find(TEXT("minecraft:max_damage"))) if (D->Type == ENbtType::Int) St.MaxDamage = D->I;
            if (const FNbtTag* D = Comps->Find(TEXT("minecraft:custom_name"))) if (D->Type == ENbtType::String) St.CustomName = D->Str;
        }
    }
    if (const FNbtTag* Patch = Tag.Find(TEXT("mcunreal_patch"))) // Q229: raw DataComponentPatch bytes from MCHB_WriteItem; an old file without the tag keeps an empty Patch
    {
        if (Patch->Type == ENbtType::ByteArray) St.Ext.Patch = Patch->ByteArray;
    }
    return St;
}

// HotbarManager.load (HotbarManager.java:33-52): NbtIo.read(optionsFile) -> null when missing (:35-38);
// version = NbtUtils.getDataVersion(tag, 1343) (:40) and DataFixTypes.HOTBAR.updateToCurrentVersion (:41) — the
// project has no data fixers, skipped; keys "0".."8" via Hotbar.CODEC (fixedSize 9 list, Hotbar.java:24),
// failure -> fresh empty Hotbar (:43-48, warn "Failed to parse hotbar: {}"); the catch (:49-51) leaves them empty.
static void MCHB_LoadAll()
{
    for (int32 G = 0; G < 9; ++G) // hotbars = new Hotbar[9] (:21,:28-30)
    {
        GMCHotbarGroups[G].SetNum(9);
        for (int32 I = 0; I < 9; ++I) GMCHotbarGroups[G][I] = FMCHudState::FSlot(); // Hotbar() = nCopies(SIZE, EMPTY_STACK) (Hotbar.java:33-35)
    }
    const FString File = FPaths::ProjectSavedDir() / TEXT("hotbar.nbt"); // optionsFile = workingDirectory.resolve("hotbar.nbt") (:25); the card puts it in Saved
    TArray<uint8> Gz;
    if (!FFileHelper::LoadFileToArray(Gz, *File)) return; // NbtIo.read returns null (:36-38)
    TArray<uint8> Raw;
    Raw.SetNumUninitialized(Gz.Num() * 4 + 4096); // inflate headroom; hotbar.nbt is 9 groups of 9 small item maps
    z_stream Stream;
    FMemory::Memzero(&Stream, sizeof(Stream));
    Stream.next_in = const_cast<Bytef*>(Gz.GetData());
    Stream.avail_in = Gz.Num();
    Stream.next_out = Raw.GetData();
    Stream.avail_out = Raw.Num();
    const int InitResult = inflateInit2(&Stream, 16 + MAX_WBITS); // gzip wrapper (NbtIo.readCompressed), as MCMainMenu.cpp:442
    const int RunResult = InitResult == Z_OK ? inflate(&Stream, Z_FINISH) : InitResult;
    if (InitResult == Z_OK) inflateEnd(&Stream);
    const int32 RawLen = RunResult >= Z_OK ? (int32)Stream.total_out : 0;
    if (RawLen <= 0) return; // corrupt file: the catch at :49-51 leaves the hotbars empty
    Raw.SetNum(RawLen);
    FNbtTag Root;
    FMCReader Reader(Raw);
    if (!FMCNbt_ReadTag(Reader, Root, true)) return; // :35 NbtIo.read
    if (Root.Type != ENbtType::Compound) return;
    for (int32 G = 0; G < 9; ++G) // :43-48
    {
        const FNbtTag* Group = Root.Find(FString::Printf(TEXT("%d"), G)); // tag.get(String.valueOf(i)) (:45)
        if (!Group || Group->Type != ENbtType::List || Group->List.Num() != 9) continue; // Util.fixedSize(list, 9) (Hotbar.java:24) failure -> orElseGet :46-47
        for (int32 I = 0; I < 9; ++I)
        {
            if (!Group->List[I]) continue;
            GMCHotbarGroups[G][I] = MCHB_ReadItem(*Group->List[I]); // Hotbar.load parses each item, failure -> EMPTY (Hotbar.java:41-44)
        }
    }
}

// HotbarManager.save (HotbarManager.java:54-68): tag :56
// "DataVersion" = the current data version MC264::DataVersion 5136 (Net/MCProtocol.h:11); keys "0".."8" via
// Hotbar.CODEC.encodeStart (:57-62); NbtIo.write gzip (:64); encode failure -> EMPTY_STACK (Hotbar.java:56-59).
static bool MCHB_Save()
{
    FNbtTag Root;
    Root.Type = ENbtType::Compound;
    FNbtTag Version;
    Version.Type = ENbtType::Int;
    Version.I = MC264::DataVersion; // NbtUtils.addCurrentDataVersion (:56)
    Root.Compound.Add(TEXT("DataVersion"), MakeUnique<FNbtTag>(MoveTemp(Version)));
    for (int32 G = 0; G < 9; ++G) // :58-62
    {
        TUniquePtr<FNbtTag> Group = MakeUnique<FNbtTag>();
        Group->Type = ENbtType::List;
        for (int32 I = 0; I < 9; ++I)
        {
            TUniquePtr<FNbtTag> Item = MakeUnique<FNbtTag>();
            MCHB_WriteItem(*Item, GMCHotbarGroups[G][I]);
            Group->List.Add(MoveTemp(Item));
        }
        Root.Compound.Add(FString::Printf(TEXT("%d"), G), MoveTemp(Group)); // tag.put(String.valueOf(i), ...) (:61)
    }
    TArray<uint8> Plain;
    Plain.Add((uint8)ENbtType::Compound); // root tag type + empty name, NbtIo.writeCompressed (as MCMainMenu.cpp:471-473)
    MCHB_WU16(Plain, 0);
    MCHB_WTag(Plain, Root);
    TArray<uint8> OutGz;
    if (!MCHB_GzipDeflate(Plain, OutGz)) return false;
    return FFileHelper::SaveArrayToFile(OutGz, *(FPaths::ProjectSavedDir() / TEXT("hotbar.nbt"))); // NbtIo.write(tag, optionsFile) (:64)
}

// HotbarManager.get (HotbarManager.java:70-77): lazy load on first access.
static void MCHB_EnsureLoaded()
{
    if (!GMCHotbarsLoaded) { MCHB_LoadAll(); GMCHotbarsLoaded = true; } // :71-74
}

// Hotbar.storeFrom (Hotbar.java:49-63): inventory.getItem(i) for i = 0..SIZE-1 — the player hotbar = wire 36..44;
// encode failure -> EMPTY_STACK (:56-59); the project view stacks always encode (id + count only).
static void MCHB_StoreFrom(int32 Id)
{
    for (int32 I = 0; I < 9; ++I) GMCHotbarGroups[Id][I] = GMCHudState.Inventory[36 + I]; // :53-59
}

// Hotbar.isEmpty (Hotbar.java:65-77): true when every entry equals EMPTY_STACK (:26, encoded ItemStack.EMPTY).
static bool MCHB_GroupEmpty(int32 Id)
{
    for (int32 I = 0; I < 9; ++I)
    {
        const FMCHudState::FSlot& St = GMCHotbarGroups[Id][I];
        if (St.ItemId >= 0 && St.Count > 0) return false; // :66-70 not the empty stack
    }
    return true; // :72
}

// Q210: KeyMapping.getTranslatedKeyMessage = key.getDisplayName (KeyMapping.java:178-180); mirrors
// MCKeyBindsScreen.cpp:15-40 (InputConstants.java:305-321): single-char SDL name -> uppercased literal,
// else translatable(name); mouse and unknown handled as there.
static FString MCHB_KeyMessage(const FString& KeyName)
{
    if (KeyName.IsEmpty()) return FString();
    if (KeyName.StartsWith(TEXT("key.mouse.")))
    {
        const FString Value = MCLang(*KeyName);
        if (Value != KeyName) return Value; // Language.getInstance().has(name) (InputConstants.java:320)
        const FString Label = MCLang(TEXT("key.mouse"));
        int32 Dot = INDEX_NONE;
        KeyName.FindLastChar(TEXT('.'), Dot);
        return Dot != INDEX_NONE ? Label.Replace(TEXT("%1$s"), *KeyName.Mid(Dot + 1)) : Label; // translatable("key.mouse", value) (:320)
    }
    if (KeyName == TEXT("key.keyboard.unknown")) return MCLang(TEXT("key.keyboard.unknown")); // InputConstants.java:308-310
    const FString Suffix = KeyName.StartsWith(TEXT("key.keyboard.")) ? KeyName.Mid(13) : FString(); // only names of one character
    if (Suffix.Len() == 1 && (FChar::IsAlpha(Suffix[0]) || FChar::IsDigit(Suffix[0]))) return Suffix.ToUpper(); // single-char SDL name -> literal (:314-315)
    return MCLang(*KeyName); // translatable(keyboardTranslationKey(name)) (:316)
}

// The translated message of an options key mapping (CMIS:612-613,:843-844): GMCOptions key_<name> lines
// (MCOptions.cpp:292-301), current binding Key falling back to DefaultKey.
static FString MCHB_OptionKeyMessage(const TCHAR* MappingName)
{
    const FMCKeyMapping* KM = GMCOptions.FindKey(MappingName);
    return KM ? MCHB_KeyMessage(!KM->Key.IsEmpty() ? KM->Key : KM->DefaultKey) : FString();
}

// Component.translatable("inventory.hotbarInfo"/"inventory.hotbarSaved", [activator, keyMessage]) (CMIS:614,:845):
// MCLang returns the raw pattern (MCLang.generated.h:4318-4319); %1$s/%2$s are replaced in order.
static FString MCHB_LangArgs(const TCHAR* Key, const FString& A1, const FString& A2)
{
    FString S = MCLang(Key);
    S = S.Replace(TEXT("%1$s"), *A1);
    S = S.Replace(TEXT("%2$s"), *A2);
    return S;
}

// Icon wire id of a tab icon jar path; GItemNames order = wire id (MCItemIcons.generated.h:1742), cached per tab.
static int32 MCIconIdOf(int32 T)
{
    static int32 Cache[FMCCreativeScreen::NUM_TABS] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    if (Cache[T] < 0)
    {
        const TCHAR* Want = MCCTabMeta[T].IconName;
        Cache[T] = -1;
        for (int32 I = 0; I < (int32)MCItemIcons::GItemCount; ++I)
            if (FString(UTF8_TO_TCHAR(MCItemIcons::GItemNames[I])) == Want) { Cache[T] = I; break; }
    }
    return Cache[T];
}

static void MCPosOf(int32 GuiW, int32 GuiH, int32& Left, int32& Top)
{
    Left = (GuiW - 195) / 2; // ACS:118 (width - imageWidth) / 2, int division
    Top = (GuiH - 136) / 2;  // ACS:119 (height - imageHeight) / 2; screen 195x136 CMIS:153
}

// Tab button x: left group col*27 (TAB_WIDTH 26 + TAB_SPACING 1, CMIS:86-88,:169); right group right-aligned in the 195 bar,
// group width 2*26+1 = 53 -> x = Left + 195 - 53 + (col-5)*27 = Left + 142 + (col-5)*27 (TabNavigationBar.java:71,268-278 Align.RIGHT value 1.0)
static int32 MCCTabX(int32 Left, int32 T) { return Left + (MCCTabMeta[T].AlignRight ? 142 + (int32)(MCCTabMeta[T].Column - 5) * 27 : (int32)MCCTabMeta[T].Column * 27); }
static int32 MCCTabY(int32 Top, int32 T) { return Top + (MCCTabMeta[T].Row == 0 ? -28 : 132); } // top bar topPos-32+4 (CMIS:167), bottom topPos+136-4 (CMIS:172); height 32

// tabBarTop/Bottom.isMouseOver: true when a layout group rect contains the point (TabNavigationBar.java:107-115);
// groups: left 5*26+4 = 134 wide at Left, right 2*26+1 = 53 wide at Left+142 (FrameLayout right-align, TabNavigationBar.java:71)
static bool MCTabBarMouseOver(int32 Mx, int32 My, int32 Left, int32 Top)
{
    for (int32 Bar = 0; Bar < 2; ++Bar)
    {
        const int32 BY = Top + (Bar == 0 ? -28 : 132);
        if (My < BY || My >= BY + 32) continue;
        if ((Mx >= Left && Mx < Left + 134) || (Mx >= Left + 142 && Mx < Left + 195)) return true;
    }
    return false;
}

// CMIS:739-742 hasClickedOutside override: outside the 195x136 panel (ACS:433-435) and not over either tab bar; sets the field
static bool MCHasClickedOutside(FMCCreativeScreen& S, int32 Mx, int32 My, int32 Left, int32 Top)
{
    S.bHasClickedOutside = (Mx < Left || My < Top || Mx >= Left + 195 || My >= Top + 136) && !MCTabBarMouseOver(Mx, My, Left, Top);
    return S.bHasClickedOutside;
}

// CMIS:744-752 insideScrollbar: 14x112 strip at (Left+175, Top+18), selectedTab.canScroll() (INVENTORY tab: CreativeModeTabs.java:1735 noScrollBar)
static bool MCSInsideScrollbar(const FMCCreativeScreen& S, int32 Mx, int32 My, int32 Left, int32 Top)
{
    return S.Tab != FMCCreativeScreen::INVENTORY_TAB && Mx >= Left + 175 && My >= Top + 18 && Mx < Left + 189 && My < Top + 130;
}

// CMIS:594-596 canScroll: selectedTab.canScroll() (INVENTORY false) && menu.canScroll() = items.size() > 45 (ItemPickerMenu:1015-1017)
static bool MCCanScroll(const FMCCreativeScreen& S) { return S.Tab != FMCCreativeScreen::INVENTORY_TAB && MCHB_MenuItems(S).Num() > 45; }

static int32 MCRowCount(int32 Num) { return (Num + 8) / 9 - 5; } // ItemPickerMenu:984-986 calculateRowCount = positiveCeilDiv(items, 9) - 5
static int32 MCRowIndexOf(float Offs, int32 RowCount) { return FMath::Max((int32)(Offs * RowCount + 0.5f), 0); } // :988-990, (int) truncates toward zero
static float MCSubtractScroll(float Offs, double Input, int32 RowCount) { return FMath::Clamp(Offs - (float)(Input / RowCount), 0.0f, 1.0f); } // :996-998

// One menu slot. Idx = menu slot index (grid y*9+x ItemPickerMenu:972; hotbar row 45+x AbstractContainerMenu.java:74-78;
// inventory tab SlotWrapper index = invMenu slot i CMIS:660; destroy 0 CMIS:664). InvIdx = GMCHudState.Inventory index (-1 grid/destroy).
// Kind: 0 grid (CONTAINER), 1 hotbar row, 2 inventory tab, 3 destroy.
struct FMCSlotInfo
{
    int32 X = 0, Y = 0, Idx = -1, InvIdx = -1, Kind = 0;
};

// menu.slots in order: INVENTORY tab rebuilds slots i = 5..45 + destroy (CMIS:634-665), other tabs keep grid 45 + hotbar row 9 (ItemPickerMenu:970-976)
static void MCSlotList(const FMCCreativeScreen& S, TArray<FMCSlotInfo>& Out)
{
    Out.Reset();
    if (S.Tab == FMCCreativeScreen::INVENTORY_TAB)
    {
        for (int32 I = 5; I <= 45; ++I) // CMIS:636 invMenu.slots.get(i) for i = 5..45
        {
            FMCSlotInfo SI;
            SI.Idx = I;
            SI.InvIdx = I; // SlotWrapper(target, i, x, y) CMIS:660; inventoryMenu slot i = GMCHudState.Inventory[i]
            SI.Kind = 2;
            if (I < 9) { const int32 Pos = I - 5; SI.X = 54 + (Pos / 2) * 54; SI.Y = 6 + (Pos % 2) * 27; }       // armor CMIS:639-644
            else if (I == 45) { SI.X = 35; SI.Y = 20; }                                                          // offhand CMIS:645-647
            else { const int32 Pos = I - 9; SI.X = 9 + (Pos % 9) * 18; SI.Y = I >= 36 ? 112 : 54 + (Pos / 9) * 18; } // main/hotbar CMIS:648-657
            Out.Add(SI);
        }
        FMCSlotInfo Destroy;
        Destroy.X = 173; Destroy.Y = 112; Destroy.Idx = 0; Destroy.InvIdx = -1; Destroy.Kind = 3; // destroyItemSlot Slot(CONTAINER, 0, 173, 112) CMIS:664
        Out.Add(Destroy);
    }
    else
    {
        for (int32 Y = 0; Y < 5; ++Y)
            for (int32 X = 0; X < 9; ++X)
            {
                FMCSlotInfo SI;
                SI.X = 9 + X * 18; SI.Y = 18 + Y * 18; SI.Idx = Y * 9 + X; SI.Kind = 0; // CustomCreativeSlot(CONTAINER, y*9+x, ...) ItemPickerMenu:970-974
                Out.Add(SI);
            }
        for (int32 X = 0; X < 9; ++X)
        {
            FMCSlotInfo SI;
            SI.X = 9 + X * 18; SI.Y = 112; SI.Idx = 45 + X; SI.InvIdx = 36 + X; SI.Kind = 1; // addInventoryHotbarSlots(inventory, 9, 112) ItemPickerMenu:976, ACM:74-78; menu index 45+x, containerSlot x = hotbar wire slot 36+x
            Out.Add(SI);
        }
    }
}

static const FMCSlotInfo* MCSlotById(const TArray<FMCSlotInfo>& Slots, int32 Idx)
{
    for (const FMCSlotInfo& SI : Slots)
        if (SI.Idx == Idx) return &SI;
    return nullptr;
}

// Item wire id shown in a slot: grid cell via scrollTo (ItemPickerMenu:1000-1013, out of range = empty), else GMCHudState (Count <= 0 = empty)
static int32 MCGSlotItem(const FMCCreativeScreen& S, const FMCSlotInfo& SI, int32 RowToScroll)
{
    if (SI.Kind == 0)
    {
        const TArray<FMCHudState::FSlot>& TabItems = MCHB_MenuItems(S); // Q210: the HOTBAR tab reads HotbarMenuItems
        const int32 Src = (SI.Idx % 9) + ((SI.Idx / 9) + RowToScroll) * 9; // :1005
        return Src >= 0 && Src < TabItems.Num() ? TabItems[Src].ItemId : -1;     // :1006-1010 else ItemStack.EMPTY
    }
    if (SI.InvIdx < 0 || SI.InvIdx >= 46) return -1;
    const FMCHudState::FSlot& HS = GMCHudState.Inventory[SI.InvIdx];
    return HS.ItemId >= 0 && HS.Count > 0 ? HS.ItemId : -1;
}

static int32 MCGGridRowToScroll(const FMCCreativeScreen& S) { return MCRowIndexOf(S.ScrollOffs, MCRowCount(MCHB_MenuItems(S).Num())); }

static bool MCGSlotHasItem(const FMCCreativeScreen& S, int32 Idx)
{
    TArray<FMCSlotInfo> All;
    MCSlotList(S, All);
    const FMCSlotInfo* SI = MCSlotById(All, Idx);
    return SI != nullptr && MCGSlotItem(S, *SI, MCGGridRowToScroll(S)) >= 0;
}

// recalculateQuickCraftRemaining (ACS:290-308)
static void MCRecalcQuickCraftRemaining(FMCCreativeScreen& S)
{
    const FMCHudState::FSlot Carried = GMCHudState.CarriedItem;
    if ((Carried.ItemId < 0 || Carried.Count <= 0) || !S.bQuickCrafting) return; // ACS:292
    // Vanilla compares against getMaxStackSize, which view ids do not carry; Carried.Count stands in for it.
    if (S.QuickCraftType == 2) { S.QuickCraftRemainder = Carried.Count; return; } // ACS:293-294 remainder = max stack
    S.QuickCraftRemainder = Carried.Count; // ACS:296
    TArray<FMCSlotInfo> All;
    MCSlotList(S, All);
    const int32 Place = S.QuickCraftType == 0 ? Carried.Count / FMath::Max(S.QuickCraftSlots.Num(), 1) : 1; // getQuickCraftPlaceCount ACM:746-753: type 0 floor(count/size), 1 -> 1 (type 2 returned above)
    for (int32 QIdx : S.QuickCraftSlots)
    {
        int32 Carry = 0;
        if (const FMCSlotInfo* SI = MCSlotById(All, QIdx))
        {
            if (SI->InvIdx >= 0 && SI->InvIdx < 46)
            {
                const FMCHudState::FSlot& HS = GMCHudState.Inventory[SI->InvIdx];
                Carry = HS.ItemId >= 0 && HS.Count > 0 ? HS.Count : 0; // ACS:300-301
            }
            else if (SI->Kind == 0) Carry = 1; // grid item count is 1 (CreativeModeTab.java:257)
        }
        const int32 NewCount = FMath::Min(Place + Carry, Carried.Count); // ACS:303 maxSize = min(carried max, slot max) unknown -> Carried.Count
        S.QuickCraftRemainder -= NewCount - Carry; // ACS:304
    }
}

static void MCSlotClicked(FMCCreativeScreen& S, int32 SlotId, int32 Button, FMCCreativeScreen::EClickInput Input);

// checkHotbarSwap (ACS:402-426): carried empty, slot = hovered ?? focused (ACS:407-410, :428-431), digit -> slotClicked(index, digit, SWAP) (:418-423).
// Returns the vanilla boolean: true when a key matched and slotClicked ran, whatever slotClicked did.
// The offhand mapping (keySwapOffhand, button 40, ACS:413-416) is not in EKey; digits only.
static bool MCSlotHotbarSwap(FMCCreativeScreen& S, int32 Digit, int32 Mx, int32 My, int32 GuiW, int32 GuiH)
{
    const FMCHudState::FSlot Carried = GMCHudState.CarriedItem;
    if (Carried.ItemId >= 0 && Carried.Count > 0) return false; // ACS:403-405 carried non-empty
    int32 SlotId = -1;
    const FMCCreativeScreen::FHit H = S.HitTest(Mx, My, GuiW, GuiH);
    if (H.Kind == FMCCreativeScreen::CK_CREATIVE_SLOT || H.Kind == FMCCreativeScreen::CK_INV_SLOT || H.Kind == FMCCreativeScreen::CK_DESTROY_SLOT) SlotId = H.Slot;
    else if (S.bKeyboardFocus && S.FocusedCreativeSlot >= 0) SlotId = S.FocusedCreativeSlot; // ACS:430 getFocusedSlotWidget fallback
    if (SlotId < 0) return false; // ACS:408-410 no slot widget
    MCSlotClicked(S, SlotId, Digit, FMCCreativeScreen::CI_SWAP); // ACS:418-423 slotClicked(hovered, index, i, SWAP)
    return true; // ACS:421 matched key -> true
}

// slotClicked (CMIS:284-418): recorded here, carried out by the owner. Only updateLastQuickMoved (CMIS:292-294, ACS:548-550) is done at once.
static void MCSlotClicked(FMCCreativeScreen& S, int32 SlotId, int32 Button, FMCCreativeScreen::EClickInput Input)
{
    // CMIS:321-323: slot != null && !slot.mayPickup(player) -> return, before every branch. CustomCreativeSlot.mayPickup
    // (:928-933): non-empty -> isItemEnabled(enabledFeatures) && !has(CREATIVE_SLOT_LOCK); empty -> true. The grid slots
    // (0..44, ItemPickerMenu :970-974) are the only CustomCreativeSlots; the one locked item is the HOTBAR paper
    // placeholder (:610-615), which sits at view index G*9+G of an empty group G (SelectTab :605-619).
    if (SlotId >= 0 && SlotId < 45 && S.Tab == FMCCreativeScreen::HOTBAR)
    {
        const TArray<FMCHudState::FSlot>& TabItems = MCHB_MenuItems(S);
        const int32 Src = (SlotId % 9) + ((SlotId / 9) + MCGGridRowToScroll(S)) * 9; // IPM:1005 scrollTo view index
        if (Src >= 0 && Src < TabItems.Num())
        {
            const FMCHudState::FSlot& V = TabItems[Src];
            if (V.ItemId >= 0 && V.Count > 0 && MCHB_GroupEmpty(Src / 9) && Src % 9 == Src / 9) return; // :611 CREATIVE_SLOT_LOCK
        }
    }
    if (Input == FMCCreativeScreen::CI_QUICK_MOVE)
    {
        TArray<FMCSlotInfo> Slots;
        MCSlotList(S, Slots);
        const FMCSlotInfo* Slot = MCSlotById(Slots, SlotId);
        S.LastQuickMovedItem = Slot ? MCGSlotItem(S, *Slot, MCGGridRowToScroll(S)) : -1;
        S.LastQuickMovedCount = S.LastQuickMovedItem < 0 ? 0 : Slot->InvIdx >= 0 ? GMCHudState.Inventory[Slot->InvIdx].Count : 1;
    }
    FMCCreativeScreen::FCall& Call = S.Calls.AddDefaulted_GetRef();
    Call.SlotId = SlotId; Call.Button = Button; Call.Input = Input; Call.bOutside = S.bHasClickedOutside;
}

void FMCCreativeScreen::SelectTab(int32 T)
{
    Tab = T;                      // showTab CMIS:599
    QuickCraftSlots.Reset();      // :600 quickCraftSlots.clear
    Search.Value.Empty(); Search.Cursor = Search.Highlight = Search.DisplayPos = 0;           // :670,:673 searchBox.setValue("")
    ScrollOffs = 0.0f;            // :677 scrollOffs = 0
    Search.bFocused = T == SEARCH; // as after the release of the click on the tab (:586-588); the box is hidden on the other tabs
    FocusedCreativeSlot = -1;     // :676 updateSlotWidgets rebuilds slot widgets, keyboard focus is lost
    bTabAnimPending = true;       // ItemTabButton.startAnimation :54-56 animationTime = 15 ticks = 750 ms, stamped on the next Draw
    // Q210 showTab (:601-626): CATEGORY display items come from the Items callback; the HOTBAR tab rebuilds
    // HotbarMenuItems here (CMIS:602-623: manager.get(hotbarIndex) per group 0..8, empty group -> 9 entries with a
    // PAPER placeholder at i == hotbarIndex, else the group's stacks).
    if (T == HOTBAR)
    {
        MCHB_EnsureLoaded(); // HotbarManager.get (HotbarManager.java:70-77) lazy-loads hotbar.nbt
        HotbarMenuItems.Reset();
        for (int32 G = 0; G < 9; ++G) // :605-623
        {
            if (MCHB_GroupEmpty(G)) // :607 hotbar.isEmpty()
            {
                for (int32 I = 0; I < 9; ++I) // :608-619
                {
                    FMCHudState::FSlot PH;
                    if (I == G) // :609 i == hotbarIndex -> PAPER placeholder
                    {
                        PH.ItemId = MCItemModels::IdOf(TEXT("paper")); // :610
                        PH.Count = 1;
                        // :611 CREATIVE_SLOT_LOCK (Unit.INSTANCE) has no field in FMCHudState::FSlot; the placeholder
                        // position (empty group G, i == G) marks it, and MCSlotClicked gates the click on it.
                        const FString SlotKey = MCHB_OptionKeyMessage(*FString::Printf(TEXT("key.hotbar.%d"), G + 1)); // :612 keyHotbarSlots[hotbarIndex]
                        const FString ActKey = MCHB_OptionKeyMessage(TEXT("key.saveToolbarActivator")); // :613 keySaveHotbarActivator
                        PH.CustomName = MCHB_LangArgs(TEXT("inventory.hotbarInfo"), ActKey, SlotKey); // :614 ITEM_NAME
                    }
                    HotbarMenuItems.Add(PH); // :615 add(placeholder) / :617 add(ItemStack.EMPTY)
                }
            }
            else
                for (int32 I = 0; I < 9; ++I) HotbarMenuItems.Add(GMCHotbarGroups[G][I]); // :621 menu.items.addAll(hotbar.load(registryAccess))
        }
    }
}

FMCCreativeScreen::FHit FMCCreativeScreen::HitTest(int32 Mx, int32 My, int32 GuiW, int32 GuiH) const
{
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    for (int32 T = 0; T < NUM_TABS; ++T) // tab buttons first (widget order: tab bars before searchBox, CMIS:197-210); exact rect AbstractWidget.java:321-323
    {
        if (T == OP_BLOCKS && !bOpTab) continue; // CreativeModeTabs.tabs() leaves it out without the permission
        const int32 TX = MCCTabX(Left, T), TY = MCCTabY(Top, T);
        if (Mx >= TX && Mx < TX + 26 && My >= TY && My < TY + 32)
            return { CK_TAB, T, -1, MCLang(MCCTabMeta[T].TitleKey) }; // tooltip = tab display name (ItemTabButton.java:47, CMIS:190)
    }
    TArray<FMCSlotInfo> Slots;
    MCSlotList(*this, Slots);
    for (const FMCSlotInfo& SI : Slots) // slot widget rect (slot.x + leftPos - 1, slot.y + topPos - 1, 18, 18) SlotWidget.java:45
    {
        const int32 SX = Left + SI.X, SY = Top + SI.Y;
        if (Mx >= SX - 1 && Mx < SX + 17 && My >= SY - 1 && My < SY + 17)
            return { SI.Kind == 0 ? CK_CREATIVE_SLOT : SI.Kind == 3 ? CK_DESTROY_SLOT : CK_INV_SLOT, -1, SI.Idx, FString() };
    }
    return FHit();
}

void FMCCreativeScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
    if (bTabAnimPending) { TabAnimMs = NowMs; bTabAnimPending = false; } // ItemTabButton.startAnimation (:54-56)
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    // Screen.java:446-448 background gradient, full screen
    L.Gradient(0, 0, GuiW, GuiH, -1072689136, -804253680);
    // CMIS:782 unselected tab buttons, then their icons (:812-820); selected tab is drawn after the background (:800-803)
    for (int32 T = 0; T < NUM_TABS; ++T)
    {
        if (T == OP_BLOCKS && !bOpTab) continue; // CreativeModeTabs.tabs() leaves it out without the permission
        if (T == Tab) continue;
        const int32 TX = MCCTabX(Left, T), TY = MCCTabY(Top, T);
        const FString Suffix = FString::Printf(TEXT("_%d"), FMath::Clamp((int32)MCCTabMeta[T].Column, 0, 6) + 1); // index = clamp(column, 0, 6) + 1 (CMIS:179)
        L.Sprite(FString::Printf(TEXT("container/creative_inventory/tab_%s_unselected%s"), MCCTabMeta[T].Row == 0 ? TEXT("top") : TEXT("bottom"), *Suffix), TX, TY, 26, 32); // CMIS:180-182
        const int32 Icon = MCIconIdOf(T);
        if (Icon >= 0) L.Item(Icon, TX + 5, TY + 8 + (MCCTabMeta[T].Row == 0 ? 1 : -1)); // icon offset ItemTabButton.java:73-76 (iconXOffset 0)
        // Q455: ItemTabButton.java:81-83 an unselected tab under the mouse asks the hand (AW:77-81 handleCursor; active stays true, AW:37,
        // isActive AW:233-234). Hovered = mouse as last input (AW:61-63) over the 26x32 rect (:321-323); the selected tab requests nothing.
        if (!GMCursorHidden && Mx >= TX && Mx < TX + 26 && My >= TY && My < TY + 32)
            MCGui_RequestCursor(EMCCursor::PointingHand);
    }
    // CMIS:783 selectedTab.getBackgroundTexture blit at (Left, Top), 195x136 from the 256 atlas
    L.Texture(MCCTabMeta[Tab].BgTexture, Left, Top, 0.0f, 0.0f, 195.0f, 136.0f, 256.0f, 256.0f);
    // CMIS:792-798 scroller (INVENTORY tab has no scroller; disabled sprite when !canScroll, :796)
    if (Tab != FMCCreativeScreen::INVENTORY_TAB)
    {
        const bool bCanScroll = MCCanScroll(*this);
        L.Sprite(bCanScroll ? TEXT("container/creative_inventory/scroller") : TEXT("container/creative_inventory/scroller_disabled"),
                 Left + 175, Top + 18 + (int32)(95.0f * ScrollOffs), 12, 15); // y = topPos + yscr2-yscr-17 = 18 + (int)(95*offs), :797
    }
    // Q455: CMIS:784-790 extractBackground: over the scrollbar strip (insideScrollbar :744-751, selectedTab.canScroll() included) the screen asks
    // RESIZE_NS while dragging (scrolling :98, set at :575 / cleared at :585), else POINTING_HAND when it can scroll, NOT_ALLOWED when it cannot.
    if (MCSInsideScrollbar(*this, Mx, My, Left, Top))
        MCGui_RequestCursor(!MCCanScroll(*this) ? EMCCursor::NotAllowed : (bScrolling ? EMCCursor::ResizeNS : EMCCursor::PointingHand));
    // CMIS:800-803 selected tab + icon with the squeeze animation (ItemTabButton.java:61-68)
    {
        const int32 TX = MCCTabX(Left, Tab), TY = MCCTabY(Top, Tab);
        const FString Suffix = FString::Printf(TEXT("_%d"), FMath::Clamp((int32)MCCTabMeta[Tab].Column, 0, 6) + 1);
        // squeeze: animationTime ticks down over 750 ms; squeeze = 1 + 0.1*sin(animTime/15*PI) (ItemTabButton.java:58-65), pose scale about the center (:61-68)
        const double Elapsed = NowMs - TabAnimMs;
        float Squeeze = 1.0f;
        if (Elapsed >= 0.0 && Elapsed < 750.0)
        {
            const float AnimTime = 15.0f * (1.0f - (float)(Elapsed / 750.0)); // ItemTabButton.java:87 animationTime decrement, 15 ticks at 20 tps
            Squeeze = 1.0f + 0.1f * FMath::Sin(AnimTime / 15.0f * (float)UE_DOUBLE_PI);
            L.Pivot((float)TX + 13.0f, (float)TY + 16.0f, 1.0f, Squeeze); // translate(centerX, centerY) scale(1, squeeze) translate(-center)
        }
        L.Sprite(FString::Printf(TEXT("container/creative_inventory/tab_%s_selected%s"), MCCTabMeta[Tab].Row == 0 ? TEXT("top") : TEXT("bottom"), *Suffix), TX, TY, 26, 32); // CMIS:183
        const int32 Icon = MCIconIdOf(Tab);
        if (Icon >= 0) L.Item(Icon, TX + 5, TY + 8 + (MCCTabMeta[Tab].Row == 0 ? 1 : -1));
        if (Elapsed >= 0.0 && Elapsed < 750.0) L.Restore();
    }
    // CMIS:805-809 INVENTORY entity portrait (EntityPortraitWidget): a 3D entity render, not a gui-list op — drawn in MCScreenWidget.cpp NativePaint via FMCPortrait (Q185).
    // Search box (CMIS:199-210, EditBox render :424-499; bordered = false so no sprite, :431)
    if (Tab == FMCCreativeScreen::SEARCH)
    {
        Search.X = Left + 82; Search.Y = Top + 6; Search.W = 80; Search.H = 9; Search.MaxLength = 50; Search.bBordered = false;
        Search.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
        Search.Draw(L, NowMs);
        // Q455: EditBox.java:486-488 the hovered search box asks IBEAM, or NOT_ALLOWED when not editable (bEditable stays true here, :46).
        // Hovered needs the mouse as the last input (AbstractWidget.java:61-63); the rect is the one set at :714 (CMIS:199). Search.Draw takes
        // no mouse, so the hit test lives here; the box (Top + 6..Top + 15) never overlaps the scrollbar strip (Top + 18..Top + 130).
        if (!GMCursorHidden && Mx >= Search.X && Mx < Search.X + Search.W && My >= Search.Y && My < Search.Y + Search.H)
            MCGui_RequestCursor(Search.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed);
    }
    // Title (CMIS:566-569 extractLabels, pose translate(leftPos, topPos) ACS:190-193); hidden on INVENTORY
    if (Tab != FMCCreativeScreen::INVENTORY_TAB)
        L.String(MCPlainText(MCLang(MCCTabMeta[Tab].TitleKey)), (float)Left + 8.0f, (float)Top + 6.0f, -12566464, false); // no shadow (:568)
    // Slots in menu.slots order (ACS:243-253 extractSlots; the widget pass TabNavigationBar/SlotWidget draws the identical ops again, collapsed here).
    const int32 RowToScroll = MCGGridRowToScroll(*this);
    const FMCHudState::FSlot Carried = GMCHudState.CarriedItem;
    const bool bQCPreview = bQuickCrafting && QuickCraftSlots.Num() > 1 && Carried.ItemId >= 0 && Carried.Count > 0; // ACS:268 quick-craft slot override
    TArray<FMCSlotInfo> Slots;
    MCSlotList(*this, Slots);
    for (const FMCSlotInfo& SI : Slots)
    {
        const int32 SX = Left + SI.X, SY = Top + SI.Y;
        const bool bHovered = Mx >= SX - 1 && Mx < SX + 17 && My >= SY - 1 && My < SY + 17; // SlotWidget.java:45 hover rect
        const bool bFocused = bKeyboardFocus && SI.Idx == FocusedCreativeSlot; // SlotWidget.java:100 keyboardFocused; vanilla focus is Tab navigation, see Click
        int32 Item = MCGSlotItem(*this, SI, RowToScroll);
        int32 Count = 0;
        if (Item >= 0)
        {
            if (SI.Kind != 0) Count = GMCHudState.Inventory[SI.InvIdx].Count;
            else if (Tab == FMCCreativeScreen::HOTBAR) // Q210: saved stacks keep their count; the PAPER placeholder is 1 (CMIS:610)
            {
                const int32 Src = (SI.Idx % 9) + ((SI.Idx / 9) + RowToScroll) * 9; // ItemPickerMenu:1005
                Count = Src >= 0 && Src < HotbarMenuItems.Num() ? HotbarMenuItems[Src].Count : 1;
            }
            else Count = 1; // grid item count is 1 (CreativeModeTab.java:257)
        }
        bool bOverride = false;
        if (bQCPreview && (SI.Kind == 1 || SI.Kind == 2)) // ACS:268-279 override with a carried-item preview; canDragTo excludes grid (CONTAINER), others reset at :287
        {
            bool bInQC = false;
            for (int32 QIdx : QuickCraftSlots) if (QIdx == SI.Idx) bInQC = true;
            if (bInQC)
            {
                bOverride = true;
                const int32 QCPlace = QuickCraftType == 2 ? Carried.Count : QuickCraftType == 0 ? Carried.Count / FMath::Max(QuickCraftSlots.Num(), 1) : 1; // getQuickCraftPlaceCount ACM:746-753
                int32 NewCount = QCPlace + (Item >= 0 ? Count : 0); // ACS:271-272 place count + carry
                if (NewCount > Carried.Count) NewCount = Carried.Count; // ACS:270,274-275 maxSize = min(carried max, slot max); view ids carry no max -> Carried.Count
                Item = Carried.ItemId;
                Count = NewCount;
            }
        }
        if (bHovered || bFocused) L.Sprite(TEXT("container/slot_highlight_back"), (float)SX - 4.0f, (float)SY - 4.0f, 24.0f, 24.0f); // SlotWidget.java:72 back highlight before the item (:99-103)
        if (Item < 0 && SI.Kind == 2 && (SI.InvIdx == 5 || SI.InvIdx == 6 || SI.InvIdx == 7 || SI.InvIdx == 8 || SI.InvIdx == 45)) // empty armor/offhand icon (SlotWidget.java:74-80, InventoryMenu.java:31-35,:64-74)
        {
            const TCHAR* EmptyIcon = SI.InvIdx == 5 ? TEXT("container/slot/helmet") : SI.InvIdx == 6 ? TEXT("container/slot/chestplate") : SI.InvIdx == 7 ? TEXT("container/slot/leggings") : SI.InvIdx == 8 ? TEXT("container/slot/boots") : TEXT("container/slot/shield");
            L.Sprite(EmptyIcon, SX, SY, 16.0, 16.0); // blitSprite(icon, itemX, itemY, 16, 16) SlotWidget.java:77
        }
        else if (Item >= 0)
        {
            if (bOverride) L.Fill(SX, SY, SX + 16.0, SY + 16.0, -2130706433); // overrideItemToRender fills behind the item (SlotWidget.java:83-84)
            const FMCHudState::FSlot* TSrc = bOverride ? &Carried : SI.Kind != 0 ? &GMCHudState.Inventory[SI.InvIdx] : nullptr; // creative grid stacks are defaults (no components); inventory/override slots carry the real stack's tints
            L.Item(Item, SX, SY, TSrc ? MCPackItem_With(MCItemModels::TintsOf(TSrc->Ext.Dye, TSrc->Ext.bHasPotion, TSrc->Ext.PotionColor, TSrc->Ext.FireworkExplosion, TSrc->Ext.bFoil, TSrc->Ext.BannerPatterns, TSrc->Ext.BaseColor), *TSrc, false) : FMCItemTints(), SI.X + SI.Y * 195); // SlotWidget.java:87,90-91 seed = slot.x + slot.y * containerWidth; the creative screen's imageWidth is 195 (CMIS:153, MCScreenWidget.cpp:406-407)
            // Q423: the full decorations of SlotWidget.java:94 itemDecorations (bar, cooldown, count) — the stack Java
            // renders: the carried override, the real inventory stack, or the tab's own menu stack (ItemPickerMenu:1005-1010,
            // same source as MCGSlotItem :507-509; the HOTBAR tab keeps the saved stacks with their real count/damage).
            FMCHudState::FSlot DecorStack;
            if (TSrc) DecorStack = *TSrc;
            else if (SI.Kind == 0)
            {
                const TArray<FMCHudState::FSlot>& TabItems = MCHB_MenuItems(*this);
                const int32 Src = (SI.Idx % 9) + ((SI.Idx / 9) + RowToScroll) * 9; // ItemPickerMenu:1005
                if (Src >= 0 && Src < TabItems.Num()) DecorStack = TabItems[Src];
            }
            const int32 DecorMaxD = DecorStack.MaxDamage > 0 ? DecorStack.MaxDamage
                : ((uint32)Item < MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[Item] : 0); // same fallback as MCScreenWidget.cpp:1831-1832
            int64 DecorWNum = 0, DecorWDen = 1; // Q423: bundle contents weight for the bar (BundleContents.java:73-81)
            if (MCScr_IsBundleItem(Item))
                for (const FMCHudState::FMCBundleSlotEntry& BE : DecorStack.Ext.BundleItems) MCItemBundleEntryWeight(BE, DecorWNum, DecorWDen);
            MCItemDecor_Draw(L, SX, SY, Count, DecorStack.Damage, DecorMaxD,
                GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(Item).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(DecorStack.Ext.Patch)), GScrPartial),
                FString(), (int32)DecorWNum, (int32)DecorWDen); // GGE:920-928; the USE_COOLDOWN group captured like MCActions.cpp:400-404
        }
        if (bHovered || bFocused) L.Sprite(TEXT("container/slot_highlight_front"), (float)SX - 4.0f, (float)SY - 4.0f, 24.0f, 24.0f); // front after the item, drawn even for empty slots (SlotWidget.java:95,:104)
    }
    // Carried item (ACS:201-241): at (mouseX - 8, mouseY - 8) (:233-234); quick-craft count = remainder when > 1 slots (:206-208)
    if (GMCHudState.CarriedItem.ItemId >= 0 && GMCHudState.CarriedItem.Count > 0)
    {
        const int32 CarryCount = bQuickCrafting && QuickCraftSlots.Num() > 1 ? QuickCraftRemainder : GMCHudState.CarriedItem.Count;
        L.Item(GMCHudState.CarriedItem.ItemId, Mx - 8, My - 8, MCPackItem_With(MCItemModels::TintsOf(GMCHudState.CarriedItem.Ext.Dye, GMCHudState.CarriedItem.Ext.bHasPotion, GMCHudState.CarriedItem.Ext.PotionColor, GMCHudState.CarriedItem.Ext.FireworkExplosion, GMCHudState.CarriedItem.Ext.bFoil, GMCHudState.CarriedItem.Ext.BannerPatterns, GMCHudState.CarriedItem.Ext.BaseColor), GMCHudState.CarriedItem, false, true)); // extractFloatingItem = item + decorations (:255-257); the stack's tint inputs
        // Q423: the full decorations of ACS:255-258 extractFloatingItem (item + itemDecorations), like MCScreenWidget.cpp:1925-1927.
        int64 CarryWNum = 0, CarryWDen = 1; // bundle contents weight for the carried stack's bar (BundleContents.java:73-81)
        if (MCScr_IsBundleItem(GMCHudState.CarriedItem.ItemId))
            for (const FMCHudState::FMCBundleSlotEntry& BE : GMCHudState.CarriedItem.Ext.BundleItems) MCItemBundleEntryWeight(BE, CarryWNum, CarryWDen);
        const int32 CarryMaxD = GMCHudState.CarriedItem.MaxDamage > 0 ? GMCHudState.CarriedItem.MaxDamage
            : ((uint32)GMCHudState.CarriedItem.ItemId < MCItemIcons::GItemCount ? MCItemIcons::GItemMaxDamage[GMCHudState.CarriedItem.ItemId] : 0); // same fallback as MCScreenWidget.cpp:1934-1935
        MCItemDecor_Draw(L, Mx - 8, My - 8, CarryCount, GMCHudState.CarriedItem.Damage, CarryMaxD,
            GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(GMCHudState.CarriedItem.ItemId).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(GMCHudState.CarriedItem.Ext.Patch)), GScrPartial),
            FString(), (int32)CarryWNum, (int32)CarryWDen); // GGE:920-928; the USE_COOLDOWN group captured like MCActions.cpp:400-404
    }
}

FMCCreativeScreen::EClickKind FMCCreativeScreen::Click(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, bool bDoubleClickIn, int32 GuiW, int32 GuiH)
{
    using FKind = EClickKind;
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    // CMIS:573-576 mouseClicked: left + !INVENTORY + insideScrollbar -> start scrolling
    if (Button == 0 && Tab != FMCCreativeScreen::INVENTORY_TAB && MCSInsideScrollbar(*this, Mx, My, Left, Top))
    {
        bScrolling = MCCanScroll(*this); // :575 scrolling = canScroll()
        return FKind::CK_SCROLLER;
    }
    // Widget pass first (CMIS:197-210 add order: slot groups, tabBarTop, tabBarBottom, searchBox); tabs consume the click (TabNavigationBar.java:118-125 onClick)
    for (int32 T = 0; T < NUM_TABS; ++T)
    {
        if (T == OP_BLOCKS && !bOpTab) continue; // CreativeModeTabs.tabs() leaves it out without the permission
        const int32 TX = MCCTabX(Left, T), TY = MCCTabY(Top, T);
        if (Mx >= TX && Mx < TX + 26 && My >= TY && My < TY + 32)
        {
            SelectTab(T);                    // tabManager.setCurrentTab -> showTab (CMIS:598-679)
            LastClickSlot = -1;              // ACS:343 getHoveredSlot is null over a tab
            bDoubleClick = bDoubleClickIn;   // ACS:342 lastClickSlotWidget == null
            bSkipNextRelease = false;        // ACS:344
            bHasClickedOutside = MCHasClickedOutside(*this, Mx, My, Left, Top); // ACS:354 still runs (super result ignored); false over a bar
            return FKind::CK_TAB;
        }
    }
    // searchBox widget (CMIS:210, EditBox onClick :406-413): click inside focuses it
    if (Tab == FMCCreativeScreen::SEARCH && Mx >= Left + 82 && Mx < Left + 162 && My >= Top + 6 && My < Top + 15)
    {
        Search.bFocused = true; Search.Click((double)Mx, bShift);
        LastClickSlot = -1;
        bDoubleClick = bDoubleClickIn;
        bSkipNextRelease = false;
        bHasClickedOutside = MCHasClickedOutside(*this, Mx, My, Left, Top); // ACS:354; false inside the panel
        return FKind::CK_NONE;
    }
    // ACS:341-344 slot widget under the mouse (null over tabs/search/empty space)
    const FHit H = HitTest(Mx, My, GuiW, GuiH);
    const int32 SlotWidgetId = (H.Kind == FKind::CK_CREATIVE_SLOT || H.Kind == FKind::CK_INV_SLOT || H.Kind == FKind::CK_DESTROY_SLOT) ? H.Slot : -1;
    bDoubleClick = (LastClickSlot == SlotWidgetId) && bDoubleClickIn; // ACS:342-343
    LastClickSlot = SlotWidgetId;
    bSkipNextRelease = false; // ACS:344
    bKeyboardFocus = false; Search.bFocused = false; // the last input is the mouse now; the clicked widget takes the focus
    // Vanilla focus comes from Tab/arrow FocusNavigation (Screen.java), not clicks; Click is the only focus source here,
    // so clicking a grid slot stands in for keyboard focus, keeping tryScrollGrid (CMIS:492-511) and the ACS:430 fallback live.
    if (H.Kind == FKind::CK_CREATIVE_SLOT) FocusedCreativeSlot = SlotWidgetId;
    // ACS:345-347 !left && !right && !cloning -> checkHotbarSwap mouse: Button is only 0/1 here, unreachable in vanilla, skipped.
    if (bQuickCrafting) return FKind::CK_NONE; // ACS:349-351 isQuickCrafting -> return true, no slotClicked
    bHasClickedOutside = MCHasClickedOutside(*this, Mx, My, Left, Top); // ACS:354 -> CMIS:739-742
    int32 SlotId;
    if (bHasClickedOutside) SlotId = -999;                        // ACS:355
    else if (SlotWidgetId < 0) return FKind::CK_NONE; // ACS:357-358 slotWidget == null -> return true
    else SlotId = SlotWidgetId;                                   // ACS:361
    const int32 Btn = bCtrl ? 1 : Button;                         // getContainerClickButton ACS:333-335
    if (GMCHudState.CarriedItem.ItemId < 0 || GMCHudState.CarriedItem.Count <= 0) // carried empty ACS:364 -> tryPickUpItem (:373-387)
    {
        // bCtrl plays the vanilla keyPickItem cloning role (middle mouse, ACS:340) and also forces buttonNum 1 (ACS:333-335)
        const EClickInput Input = bCtrl ? CI_CLONE : SlotId == -999 ? CI_THROW : bShift ? CI_QUICK_MOVE : CI_PICKUP;
        bSkipNextRelease = true; // ACS:386
        { MCSlotClicked(*this, SlotId, Btn, Input); return SlotId == -999 ? FKind::CK_OUTSIDE : H.Kind; }
    }
    // setupQuickCrafting ACS:367, :389-400
    bQuickCrafting = true;
    QuickCraftButton = Btn;
    QuickCraftSlots.Reset(); // :391
    QuickCraftType = Button == 1 ? 1 : bCtrl ? 2 : 0; // :392-399 right -> 1, cloning -> 2, left -> 0
    return FKind::CK_NONE;
}

FMCCreativeScreen::EClickKind FMCCreativeScreen::Release(int32 Mx, int32 My, int32 Button, bool bShift, bool bCtrl, int32 GuiW, int32 GuiH)
{
    using FKind = EClickKind;
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    const int32 Btn = bCtrl ? 1 : Button; // getContainerClickButton ACS:333-335
    MCHasClickedOutside(*this, Mx, My, Left, Top); // CMIS:583-588 / ACS:453 re-evaluated at the release position
    if (Button == 0)
    {
        bScrolling = false; // CMIS:584-585
        if (!bHasClickedOutside && Tab == FMCCreativeScreen::SEARCH) Search.bFocused = true; // CMIS:586-588 focus searchBox
    }
    // ACS:451-459 slotId: outside -> -999, hovered slot -> index, else -1
    const FHit H = HitTest(Mx, My, GuiW, GuiH);
    const bool bIsSlot = H.Kind == FKind::CK_CREATIVE_SLOT || H.Kind == FKind::CK_INV_SLOT || H.Kind == FKind::CK_DESTROY_SLOT;
    const int32 SlotId = bHasClickedOutside ? -999 : bIsSlot ? H.Slot : -1;
    FMCSlotInfo SlotInfo;
    const FMCSlotInfo* SI = nullptr;
    {
        TArray<FMCSlotInfo> All;
        MCSlotList(*this, All);
        SI = MCSlotById(All, SlotId);
        if (SI != nullptr) SlotInfo = *SI;
    }
    // handleDoublePress ACS:461-465, :489-512: slot widget + doubleclick + getContainerClickButton == 0 + container != CONTAINER
    // (canTakeItemForPickAll ItemPickerMenu:1030-1032, so grid Kind 0 and destroy Kind 3 are excluded)
    if (SI != nullptr && bDoubleClick && Btn == 0 && SlotInfo.Kind != 0 && SlotInfo.Kind != 3)
    {
        bDoubleClick = false;    // ACS:462
        bQuickCrafting = false;  // ACS:463
        if (!bShift) { MCSlotClicked(*this, SlotId, Btn, CI_PICKUP_ALL); return SlotId == -999 ? FKind::CK_OUTSIDE : H.Kind; } // ACS:492-493 slotClicked(PICKUP_ALL)
        if (LastQuickMovedItem < 0) return FKind::CK_NONE; // ACS:494 !lastQuickMoved.isEmpty() false: nothing clicked, still handled
        // ACS:495-505 shift: QUICK_MOVE every slot of the same container group with a matching item
        TArray<FMCSlotInfo> All;
        MCSlotList(*this, All);
        const int32 RowToScroll = MCGGridRowToScroll(*this);
        for (const FMCSlotInfo& CSI : All)
        {
            // container groups (ACS:500): {grid Kind 0, destroy Kind 3} = CONTAINER, {hotbar row Kind 1, inventory tab Kind 2} = player inventory
            const bool bSameContainer = (SlotInfo.Kind == 0 || SlotInfo.Kind == 3) == (CSI.Kind == 0 || CSI.Kind == 3);
            if (!bSameContainer) continue;
            const int32 Item = MCGSlotItem(*this, CSI, RowToScroll);
            if (Item < 0 || Item != LastQuickMovedItem) continue; // ACS:498-499 hasItem && isSameItem(lastQuickMoved)
            // canItemQuickReplace ignoreSize = true (ACM:739-744): same item -> count <= max; max stack unknown from view ids -> assume true
            MCSlotClicked(*this, CSI.Idx, Btn, CI_QUICK_MOVE); // ACS:502 slotClicked(target.index, button, QUICK_MOVE)
        }
        return H.Kind;
    }
    // ACS:467-472 quick-crafting released with a mismatched button: cancel
    if (bQuickCrafting && QuickCraftButton != Btn)
    {
        bQuickCrafting = false;
        QuickCraftSlots.Reset();
        bSkipNextRelease = true;
        return FKind::CK_NONE;
    }
    if (bSkipNextRelease) { bSkipNextRelease = false; return FKind::CK_NONE; } // ACS:474-477: flag only, quickCraftSlots kept
    if (bQuickCrafting && !QuickCraftSlots.IsEmpty()) // ACS:479-480 quickCraftToSlots :701-712
    {
        MCSlotClicked(*this, -999, 0 | QuickCraftType << 2, CI_QUICK_CRAFT); // :702 getQuickcraftMask(0, type)
        for (int32 QIdx : QuickCraftSlots) MCSlotClicked(*this, QIdx, 1 | QuickCraftType << 2, CI_QUICK_CRAFT); // :704-707
        MCSlotClicked(*this, -999, 2 | QuickCraftType << 2, CI_QUICK_CRAFT); // :710
        QuickCraftSlots.Reset(); // :711
    }
    else if (GMCHudState.CarriedItem.ItemId >= 0 && GMCHudState.CarriedItem.Count > 0) // ACS:481-483 releaseCarriedItem :514-525
    {
        const EClickInput Input = bCtrl ? CI_CLONE : (SlotId != -999 && bShift) ? CI_QUICK_MOVE : CI_PICKUP; // :516-521 cloning = keyPickItem, bCtrl plays that role
        MCSlotClicked(*this, SlotId, Btn, Input);
    }
    bQuickCrafting = false; // ACS:485
    return SlotId == -999 ? FKind::CK_OUTSIDE : H.Kind;
}

int32 MCBundle_ShownCount(int32 NumItems); // Gui/MCScreenWidget.cpp
bool FMCCreativeScreen::WheelBundle(int32 Mx, int32 My, double X, double Y, int32 GuiW, int32 GuiH)
{
    int32 Left, Top; MCPosOf(GuiW, GuiH, Left, Top); TArray<FMCSlotInfo> All; MCSlotList(*this, All);
    for (const FMCSlotInfo& SI : All)
    {
        if (Mx < Left + SI.X - 1 || Mx >= Left + SI.X + 17 || My < Top + SI.Y - 1 || My >= Top + SI.Y + 17) continue; FMCHudState::FSlot* Slot = nullptr; // AbstractContainerScreen.isHovering: 16 x 16 and a pixel around it
        if (SI.Kind == 0) { TArray<FMCHudState::FSlot>& List = const_cast<TArray<FMCHudState::FSlot>&>(MCHB_MenuItems(*this)); const int32 At = (SI.Idx % 9) + ((SI.Idx / 9) + MCGGridRowToScroll(*this)) * 9; if (List.IsValidIndex(At)) Slot = &List[At]; } else if (SI.InvIdx >= 0 && SI.InvIdx < 46) Slot = &GMCHudState.Inventory[SI.InvIdx];
        if (!Slot || Slot->Count <= 0 || !MCScr_IsBundleItem(Slot->ItemId)) return false; const int32 Shown = MCBundle_ShownCount(Slot->Ext.BundleItems.Num()); if (Shown <= 0) return false;
        static FMCScrollWheel Hand; const int32 Wheel = FMCScrollWheel::Turn(Hand.Add(X, Y)); if (!Wheel) return true; int32 Sel = FMath::Max(-1, Slot->Ext.BundleSelected - (Wheel > 0 ? 1 : -1)); while (Sel < 0) Sel += Shown; while (Sel >= Shown) Sel -= Shown; // ScrollWheelHandler.getNextScrollWheelSelection (:31-44)
        if (Sel != Slot->Ext.BundleSelected) { Slot->Ext.BundleSelected = Sel; if (GMCScr.Conn && SI.Kind != 0) { FMCWriter W; W.WriteVarInt(SI.Idx); W.WriteVarInt(Sel); GMCScr.Conn->SendPlayPacket(0x03, W.Data); } } // ServerboundSelectBundleItemPacket; what lies in the list is not the player's yet
        return true;
    }
    return false;
}

void FMCCreativeScreen::Scroll(int32 Mx, int32 My, double ScrollY, int32 GuiW, int32 GuiH)
{
    // super.mouseScrolled (CMIS:725) runs first; widgets here (tab bars, search box) do not consume scroll.
    if (!MCCanScroll(*this)) return; // CMIS:729-731
    ScrollOffs = MCSubtractScroll(ScrollOffs, ScrollY, MCRowCount(MCHB_MenuItems(*this).Num())); // CMIS:733 subtractInputFromScroll
}

void FMCCreativeScreen::Drag(int32 Mx, int32 My, int32 GuiW, int32 GuiH)
{
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    if (bScrolling) // CMIS:755-766 mouseDragged: scrolling -> map mouse y to scrollOffs
    {
        ScrollOffs = FMath::Clamp(((float)My - (Top + 18) - 7.5f) / 97.0f, 0.0f, 1.0f); // :756-761, 97 = 112 - 15 scroller height
        return;
    }
    // ACS:438-447 quick-craft drag: shouldAddSlotToQuickCraft (:691-699); CMIS:763-764 else -> super
    if (!bQuickCrafting) return; // ACS:692 isQuickCrafting
    if (bDoubleClick) return;    // ACS:698 !doublePress
    const FMCHudState::FSlot Carried = GMCHudState.CarriedItem;
    if (Carried.ItemId < 0 || Carried.Count <= 0) return; // :693 carried non-empty
    if (Carried.Count <= QuickCraftSlots.Num() && QuickCraftType != 2) return; // :694 count > quickCraftSlots.size() || type == 2
    const FHit H = HitTest(Mx, My, GuiW, GuiH);
    if (H.Kind != CK_INV_SLOT) return; // canDragTo container != CONTAINER (ItemPickerMenu:1034-1036): grid (0) and destroy (3) excluded
    TArray<FMCSlotInfo> All;
    MCSlotList(*this, All);
    const FMCSlotInfo* SI = MCSlotById(All, H.Slot);
    if (SI == nullptr) return;
    // canItemQuickReplace ignoreSize = true (ACM:739-744): empty -> true; same item -> always true here (size ignored)
    int32 Carry = 0;
    if (SI->InvIdx >= 0 && SI->InvIdx < 46)
    {
        const FMCHudState::FSlot& HS = GMCHudState.Inventory[SI->InvIdx];
        Carry = HS.ItemId >= 0 && HS.Count > 0 ? HS.Count : 0;
    }
    else if (SI->Kind == 0) Carry = 1; // grid items count 1 (CreativeModeTab.java:257)
    const int32 Item = MCGSlotItem(*this, *SI, MCGGridRowToScroll(*this));
    if (Carry > 0 && Item != Carried.ItemId) return; // isSameItemSameComponents with ignoreSize
    for (int32 QIdx : QuickCraftSlots) if (QIdx == H.Slot) return; // ACS:442-444 dedup
    QuickCraftSlots.Add(H.Slot); // ACS:446 addSlotToQuickCraft
    MCRecalcQuickCraftRemaining(*this); // ACS:447 recalculateQuickCraftRemaining
}

bool FMCCreativeScreen::Key(int32 Key, bool bDown, bool bCtrl, int32 Mx, int32 My, int32 GuiW, int32 GuiH)
{
    bIgnoreTextInput = false; // CMIS:465
    if (Key == EK_UP || Key == EK_DOWN) bKeyboardFocus = true; // KeyboardHandler setLastInputType(KEYBOARD_ARROW)
    // tryScrollGrid CMIS:466-468, :492-511: canScroll + focused grid slot
    if (MCCanScroll(*this) && bKeyboardFocus && FocusedCreativeSlot >= 0 && FocusedCreativeSlot < 45) // :494 CustomCreativeSlot (grid 0..44)
    {
        const int32 Row = FocusedCreativeSlot / 9; // CustomCreativeSlot.row() :924-926
        const int32 RowCount = MCRowCount(MCHB_MenuItems(*this).Num()); // Q210: the HOTBAR tab scrolls over HotbarMenuItems
        const float Old = ScrollOffs;
        if (bDown && Row >= 3) ScrollOffs = MCSubtractScroll(ScrollOffs, -1.0, RowCount); // :497-500 isDown
        if (!bDown && Row < 2) ScrollOffs = MCSubtractScroll(ScrollOffs, 1.0, RowCount);  // :502-505 isUp
        if (Old != ScrollOffs) return true; // :507
    }
    const int32 Digit = Key >= EK_DIGIT_1 && Key <= EK_DIGIT_9 ? Key - EK_DIGIT_1 : -1;
    // Q210: Minecraft.handleKeybinds (:2031-2043) polls the activators at the digit consumeClick (:2034):
    // savePressed = options.keySaveHotbarActivator.isDown() (:2032), loadPressed = keyLoadHotbarActivator.isDown() (:2033);
    // with an activator down -> CreativeModeInventoryScreen.handleHotbarLoadOrSave(this, i, loadPressed, savePressed) (:2040).
    // The card maps C = save, X = load (the MCOptions.cpp:292-293 defaults). Key() only sees presses, so the held
    // activator is polled here (the MCScreenWidget.cpp:422 IsInputKeyDown precedent); a remapped binding is not consulted.
    // Vanilla :2037 only reaches :2040 with the screen closed; the card routes it through the open screen's Key().
    if (Digit >= 0 && bDown)
    {
        UWorld* GameW = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetWorld() : nullptr; // MCWorldManager.cpp:1242 precedent
        APlayerController* PC = GEngine ? GEngine->GetFirstLocalPlayerController(GameW) : nullptr;
        const bool bSavePressed = PC != nullptr && PC->IsInputKeyDown(EKeys::C);
        const bool bLoadPressed = PC != nullptr && PC->IsInputKeyDown(EKeys::X);
        if (bSavePressed || bLoadPressed)
        {
            HotbarLoadOrSave(Digit, bLoadPressed, bSavePressed);
            return true;
        }
    }
    if (Tab != FMCCreativeScreen::SEARCH) // CMIS:470-478
    {
        if (Key == EK_CHAT) // :471-475 keyChat: ignore text input, switch to the search tab, focus the search box
        {
            bIgnoreTextInput = true;
            SelectTab(FMCCreativeScreen::SEARCH);
            Search.bFocused = true;
            return true;
        }
    }
    else // CMIS:479-488 SEARCH tab
    {
        const FHit H = HitTest(Mx, My, GuiW, GuiH);
        const bool bDoQuickSwap = H.Kind != CK_CREATIVE_SLOT || MCGSlotHasItem(*this, H.Slot); // :480-481 !isCreativeSlot(hovered) || hovered.hasItem()
        if (Digit >= 0 && bDoQuickSwap && MCSlotHotbarSwap(*this, Digit, Mx, My, GuiW, GuiH)) // :483 checkHotbarKeyPressed
        {
            bIgnoreTextInput = true; // :484-485
            return true;
        }
    }
    // super.keyPressed = ACS:557-616. ACS:562 Screen.keyPressed dispatches to widgets first: TabNavigationBar ctrl+digit
    // (TabNavigationBar.java:228-238); the top bar is added before the bottom bar (CMIS:197-198) but both hold the same 7-tab bar logic.
    if (bCtrl && Digit >= 0)
    {
        SelectTab(FMath::Min(Digit, 6)); // :232 clamp(0, size-1) with the bar's 7 tabs, :244-247 floorMod(digit-1, 10); top bar added first (CMIS:197)
        return true;
    }
    if (CapturesInput()) return true; // ACS:558-560: a focused search box keeps every other key
    // ACS:563-566 keyInventory -> onClose: the caller owns window closing, nothing to do here.
    if (Digit >= 0) MCSlotHotbarSwap(*this, Digit, Mx, My, GuiW, GuiH); // ACS:568 checkHotbarKeyPressed, result ignored (:615)
    // ACS:569-597 middle-click selection, doubleKeyPress tracking (250 ms, :576-581) and the :595-597 quick-craft add are not ported:
    // Key has no middle button, and a focused slot is always a grid slot here, which canDragTo (ItemPickerMenu:1034-1036) rejects at :697.
    // ACS:584-613: slotWidget = focused slot, overridden by a hovered slot that has an item (:602-605)
    int32 SlotId = bKeyboardFocus ? FocusedCreativeSlot : -1; // :585, :599
    const FHit H2 = HitTest(Mx, My, GuiW, GuiH);
    if ((H2.Kind == CK_CREATIVE_SLOT || H2.Kind == CK_INV_SLOT || H2.Kind == CK_DESTROY_SLOT) && MCGSlotHasItem(*this, H2.Slot)) SlotId = H2.Slot; // :602-605
    if (SlotId >= 0)
    {
        if (Key == EK_PICK) { MCSlotClicked(*this, SlotId, 0, CI_CLONE); return true; }        // ACS:608-609 keyPickItem
        if (Key == EK_DROP) { MCSlotClicked(*this, SlotId, bCtrl ? 1 : 0, CI_THROW); return true; } // ACS:610-611 keyDrop, getContainerClickButton
    }
    return false;
}

bool FMCCreativeScreen::Char(uint16 C)
{
    if (bIgnoreTextInput) return false; // CMIS:446-448 charTyped: no reset here; reset happens at keyPressed :465 / keyReleased :515
    if (Tab != FMCCreativeScreen::SEARCH) return false;           // :450-451 only the search tab takes text
    if (!Search.bFocused) return false;
    const FString Had = Search.Value;
    Search.Char((TCHAR)C);
    if (Search.Value != Had) ScrollOffs = 0.0f; // refreshSearchResults (:524-549)
    return true;
}

// Q210: handleHotbarLoadOrSave (CMIS:826-850); Index = hotbar group 0..8 (keyHotbarSlots[index], CMIS:843).
void FMCCreativeScreen::HotbarLoadOrSave(int32 Index, bool bLoadPressed, bool bSavePressed)
{
    if (Index < 0 || Index > 8) return;
    MCHB_EnsureLoaded(); // manager.get(index) (CMIS:830, HotbarManager.java:70-77)
    if (bLoadPressed) // :831-840
    {
        // :832 originalItems = hotbar.load(registries): the group's parsed stacks (GMCHotbarGroups[Index], Hotbar.java:37-47)
        for (int32 I = 0; I < 9; ++I) // :834 Inventory.getSelectionSize() = 9 (Hotbar.java:23)
        {
            GMCHudState.Inventory[36 + I] = GMCHotbarGroups[Index][I]; // :836 player.getInventory().setItem(i, itemStack); inventory slot i = wire 36+i
            if (GMCScr.Conn) GMCScr.Conn->SendSetCreativeModeSlot((int16)(36 + I), GMCHudState.Inventory[36 + I]); // :837 handleCreativeModeItemAdd(itemStack, 36 + i)
        }
        // :840 player.inventoryMenu.broadcastChanges(): CreativeInventoryListener.java:15-17 sends handleCreativeModeItemAdd
        // for every slot changed since the last broadcast; the loop above already sent 36..44, nothing extra to send.
    }
    else if (bSavePressed) // :841-848
    {
        MCHB_StoreFrom(Index); // :842 hotbar.storeFrom(player.getInventory(), registries) (Hotbar.java:49-63)
        const FString SlotKey = MCHB_OptionKeyMessage(*FString::Printf(TEXT("key.hotbar.%d"), Index + 1)); // :843 keyHotbarSlots[index]
        const FString ActKey = MCHB_OptionKeyMessage(TEXT("key.loadToolbarActivator")); // :844 keyLoadHotbarActivator
        const FMCRichText Msg = MCPlainText(MCHB_LangArgs(TEXT("inventory.hotbarSaved"), ActKey, SlotKey)); // :845 translatable("inventory.hotbarSaved", [activator, keyMessage])
        GMCHud.Titles.SetActionBar(Msg, false); // :846 hud.setOverlayMessage(message, false) (MCTitles.cpp:102-105)
        // :847 narrator.saySystemNow(message): the project has no narrator, skipped.
        MCHB_Save(); // :848 manager.save()
    }
}

// Q423: the Q402 MCCTBundleAddFraction/MCCTBundleEntryWeight duplicates removed — the shared MCItemBundleAddFraction/
// MCItemBundleEntryWeight live in MCItemDecor.cpp (declared in MCItemDecor.h, visible here through Gui/MCHud.h).

// Q192: creative tooltips (CMIS:121-150 tooltipProvider), called by MCScreenWidget.cpp after Creative.Draw.
void FMCCreativeScreen::DrawTooltip(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My)
{
    int32 Left, Top;
    MCPosOf(GuiW, GuiH, Left, Top);
    auto Show = [&](const TArray<FMCRichText>& Raw, const FMCBundleView* Bundle = nullptr) // wrap every line at 170 (Tooltip.splitTooltip :148-150), then the box
    {
        TArray<FMCRichText> Wrapped;
        int32 TitleLines = 0;
        for (const FMCRichText& RawLine : Raw)
        {
            TArray<FMCRichText> Out;
            MCGui_SplitLine(RawLine, 170, Out);
            if (!TitleLines) TitleLines = Out.Num(); // linesBeforeExtraSpace = the wrapped title line count (Tooltip.java:81,:92-99)
            Wrapped.Append(Out);
        }
        if (!Wrapped.Num()) return;
        if (Bundle) MCTooltip_DrawBundle(L, GuiW, GuiH, Mx, My, Wrapped, *Bundle, FString(), TitleLines); // Tooltip.createForItem (:146) with getTooltipImage (BundleItem.java:242-247)
        else MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Wrapped, FString(), TitleLines);
    };
    for (int32 T = 0; T < NUM_TABS; ++T) // tab buttons first (widget order CMIS:197-210); rect as HitTest (:249-255)
    {
        if (T == OP_BLOCKS && !bOpTab) continue; // CreativeModeTabs.tabs() leaves it out without the permission
        const int32 TX = MCCTabX(Left, T), TY = MCCTabY(Top, T);
        if (Mx >= TX && Mx < TX + 26 && My >= TY && My < TY + 32)
        {
            Show(TArray<FMCRichText>{ MCPlainText(MCLang(MCCTabMeta[T].TitleKey)) }); // tooltip = the tab display name (ItemTabButton.java:47, CMIS:190)
            return;
        }
    }
    const int32 RowToScroll = MCGGridRowToScroll(*this);
    const FMCHudState::FSlot Carried = GMCHudState.CarriedItem;
    const bool bCarrying = Carried.ItemId >= 0 && Carried.Count > 0;
    TArray<FMCSlotInfo> Slots;
    MCSlotList(*this, Slots);
    for (const FMCSlotInfo& SI : Slots) // slot hover rect (Draw :332, SlotWidget.java:45)
    {
        const int32 SX = Left + SI.X, SY = Top + SI.Y;
        if (!(Mx >= SX - 1 && Mx < SX + 17 && My >= SY - 1 && My < SY + 17)) continue;
        if (SI.Kind == 3) { Show(TArray<FMCRichText>{ MCPlainText(MCLang(TEXT("inventory.binSlot"))) }); return; } // destroyItemSlot (CMIS:664)
        const int32 Item = MCGSlotItem(*this, SI, RowToScroll);
        if (Item < 0) return;      // empty slot: forEmptySlot -> null tooltip (SlotWidget.java:245-252)
        if (bCarrying) return;     // SlotWidget.java:109 carried gate on filled slots
        FMCHudState::FSlot TS;
        if (SI.Kind == 0) // grid slot: the tab's own full stack (ItemPickerMenu:1000-1013, as MCGSlotItem :151-156)
        {
            const TArray<FMCHudState::FSlot>& TabItems = MCHB_MenuItems(*this); // Q210: the HOTBAR tab reads HotbarMenuItems
            const int32 Src = (SI.Idx % 9) + ((SI.Idx / 9) + RowToScroll) * 9;
            if (Src >= 0 && Src < TabItems.Num()) TS = TabItems[Src];
        }
        else if (SI.InvIdx >= 0 && SI.InvIdx < 46) TS = GMCHudState.Inventory[SI.InvIdx]; // hotbar row / INVENTORY tab
        const bool bAdvanced = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // CMIS:125 options.advancedItemTooltips (MCOptions.cpp:190)
        auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
        {
            return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143
        };
        TArray<FMCRichText> Lines = MCItemTooltip_Lines(TS, bAdvanced, SI.Kind == 0, RegName); // CMIS:126-127 getTooltipLines; :126 asCreative() only for CustomCreativeSlot (grid Kind 0)
        // CMIS:128: the augmented lines show when non-empty and (!isSingleCategoryTab || !isCreativeSlot) —
        // on a CATEGORY tab the grid slot itself keeps the plain lines, the hotbar/inventory slots get the tab names
        const bool bSingleCategory = Tab != FMCCreativeScreen::HOTBAR && Tab != FMCCreativeScreen::SEARCH && Tab != FMCCreativeScreen::INVENTORY_TAB; // Type.CATEGORY vs HOTBAR/SEARCH/INVENTORY (inl MC_TAB Type strings)
        if (!Lines.IsEmpty() && (!bSingleCategory || SI.Kind != 0))
        {
            if (Tab == SEARCH && SI.Kind == 0) // CMIS:130 isSearchTab && isCreativeSlot (CustomCreativeSlot = grid slot)
            {
                // CMIS:131-135: every visible tag (updateVisibleTags :551-563 over the current search term)
                // the item is in gets a DARK_PURPLE "#namespace:path" line at index 1.
                const TArray<FString> VisTags = MCCreative_VisibleTags(Search.Value); // visibleTags (CMIS:105, filled :538)
                for (const FString& Tag : VisTags)
                {
                    if (!GMCTags.Has(TEXT("minecraft:item"), Tag, Item)) continue; // :132 item.is(tag)
                    FMCRichText TagLine = MCPlainText(TEXT("#") + Tag); // :133 Component.literal("#" + tag.location())
                    for (FMCTextRun& Run : TagLine) { Run.bHasColor = true; Run.Color = 0xAA00AA; } // :133 DARK_PURPLE = 11141290 (TextColor.java:25)
                    Lines.Insert(TagLine, 1); // :133 add(1, ...)
                }
            }
            int32 At = 1; // CMIS:138
            for (int32 T = 0; T < NUM_TABS; ++T) // CMIS:140-144: every tab except SEARCH that contains the item
            {
                if (T == SEARCH) continue; // :141 tab.getType() != Type.SEARCH
                if (!MCItemInTab(T, Item)) continue; // :141 tab.contains(item) (CreativeModeTab.java:116-118)
                FMCRichText TabLine = MCPlainText(MCLang(MCCTabMeta[T].TitleKey));
                for (FMCTextRun& Run : TabLine) { Run.bHasColor = true; Run.Color = 0x5555FF; } // :142 withStyle(ChatFormatting.BLUE)
                Lines.Insert(TabLine, At); // :142 linesToDisplay.add(i++, ...)
                ++At;
            }
        }
        // Q402: bundle picture when Java passes getTooltipImage (BundleItem.java:242-247) — every *bundle item,
        // same gate as the in-game screen tooltip (MCScreenWidget.cpp:1980, :2004-2018).
        const bool bIsBundle = MCItemModels::NameOf(Item).EndsWith(TEXT("bundle"));
        if (bIsBundle)
        {
            FMCBundleView BundleView;
            for (const FMCHudState::FMCBundleSlotEntry& BE : TS.Ext.BundleItems) BundleView.Items.Add(TPair<int32, int32>(BE.ItemId, BE.Count));
            BundleView.Selected = TS.Ext.BundleSelected; // BundleItem.getSelectedItemIndex (BundleItem.java:180-182)
            int64 BundleWNum = 0, BundleWDen = 1;
            for (const FMCHudState::FMCBundleSlotEntry& BE : TS.Ext.BundleItems) MCItemBundleEntryWeight(BE, BundleWNum, BundleWDen); // Q423: shared with the draw calls (MCItemDecor.cpp)
            BundleView.WeightNum = (int32)BundleWNum; BundleView.WeightDen = (int32)BundleWDen;
            Show(Lines, &BundleView);
        }
        else Show(Lines);
        return;
    }
}