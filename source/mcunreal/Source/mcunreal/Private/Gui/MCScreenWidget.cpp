// MCScreenWidget.cpp — P5INV container screen painting. All geometry cites live in
// MCScreen.h / MCScreenWidget.h; this file transcribes them. Paint math (FB/S/GuiW/SS/DPF)
// is the proven MCHudWidget path (MCHudWidget.cpp:241-264, G1_base.png measured).
#include "Gui/MCScreenWidget.h"
#include "Net/MCRegistryData.h"
#include "World/MCPackItems.h"
#include "Gui/MCScreen.h"
#include "Gui/MCWheel.h"
#include "Gui/MCAnvilScreen.h"  // Q78: finished anvil screen struct (FMCAnvilScreen, Q26)
#include "Gui/MCEnchantScreen.h" // Q78: finished enchanting table struct (FMCEnchantScreen, Q23)
#include "Gui/MCLoomScreen.h"       // Q80: finished loom screen struct (FMCLoomScreen, Q38)
#include "Gui/MCStonecutterScreen.h" // Q80: finished stonecutter screen struct (FMCStonecutterScreen, Q38)
#include "Gui/MCBeaconScreen.h"   // Q82: finished beacon screen struct (FMCBeaconScreen)
#include "Gui/MCMerchantScreen.h" // Q82: finished merchant screen struct (FMCMerchantScreen)
#include "Gui/MCMachineScreens.h" // Q84: dispenser/shulker/hopper/crafter/brewing/furnace structs (Q40)
#include "Gui/MCSmallScreens.h"   // Q84: smithing/grindstone/cartography structs (Q39)
#include "Gui/MCMountScreen.h"    // Q86: finished mount screen struct (MCMount_Draw/MCMount_Slots)
#include "Entity/MCBabyDims.h"    // Q86: MCEntity_IsBaby for the canUseSlot predicates
#include "Entity/MCEntityKeys.generated.h" // Q86: AbstractHorse/TamableAnimal data keys 18
#include "Gui/MCGuiDraw.h"      // Q78: FMCGuiList -> Slate bridge (MCGui_Scale/List/Paint/Load)
#include "Gui/MCGuiOps.h"       // Q101: FMCGuiList ops / MCPlainText
#include "Gui/MCItemDecor.h"    // Q101: MCItemDecor_Draw (durability bar, count, cooldown overlay)
#include "Player/MCHand.h"      // Q101: GMCHand + MCItemViewId (same view id the HUD hotbar uses)
#include "World/MCItemModels.h" // Q101: MCItemModels::NameOf for the cooldown group
#include "Gui/MCMenuRules.h"
#include "Gui/MCItemProps.h"    // Q254: MCItem_MaxStack for the bundle weight fraction (BundleContents.java:80)
#include "Gui/MCHud.h"          // Q101: GMCHud.Cooldowns (the cooldown state the HUD hotbar draws with)
#include "Gui/MCHudState.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCIme.h" // MCIme_TypedChar
#include "Gui/MCEffectIcons.h" // Q255: MCEffects_DrawInventory — the active-effects column beside the inventory (EffectsInInventory.java:45-122)
#include "HAL/PlatformApplicationMisc.h"
#include "Gui/MCTooltipBox.h" // Q87: MCTooltip_Draw / MCTooltip_DrawBundle / FMCBundleView (box port, Q31)
#include "Gui/MCItemTooltip.h" // Q192: MCItemTooltip_Lines — the full item tooltip lines (Q191)
#include "Player/MCOptions.h"  // Q192: GMCOptions.Get("advancedItemTooltips") (MCOptions.cpp:190)
#include "Net/MCConnection.h"
#include "World/MCMapStore.h"    // Q320: MCMap_Find / FMCMap — the cartography mapId wiring (CS:48-57)
#include "Gui/MCItemValues.h"    // Q320: FMCItemValues — the loom banner_layer component (LS:124-139)
#include "Net/MCRecipeSync.h" // Q103: synced stonecutter recipe list + loom pattern lists (0x89)
#include "Sound/MCSoundManager.h" // Q133: MCSoundManager::PlayPlayer — recipe book toggle / repeat click sound (RBC:490)
#include "MCUnreal.h"
#include "Render/MCTextureUtil.h"
#include "Player/MCOwnBody.h"       // Q112: the own body, drawn in the inventory
#include "Entity/MCEntityStore.h"  // Q112: FMCEntityRecord / FMCMetaValue / FMCEquipItem for the portrait tick
#include "Gui/MCGuiEntity.h"       // Q112: MCGuiEntity_UiLight / Raster / FollowMouse (the inventory portrait)
#include "Gui/MCPortrait.h"        // Q185: FMCPortrait — the survival / creative / mount entity portraits
#include "Player/MCUnrealPlayerController.h" // Q185: FindEntityActor — the mount portrait's entity actor
#include "Entity/MCEntityActor.h"  // Q185: AMCEntityActor::GetVisual — the mount's FMCLivingVisual
#include "World/MCEnvironment.h"   // Q185: FMCEnvironment::GetGameTime — the mount portrait's tick
#include "Player/MCPhysics.h"      // Q112: GMCPlayer — authoritative own position, rotation and pose flags
#include "Engine/Texture2D.h" // complete UTexture2D: TObjectPtr<UTexture2D> -> UObject* qualification conversion at the SetResourceObject sites
#include "RHITypes.h" // complete FUpdateTextureRegion2D (RHITypes.h:127; Engine/Texture2D.h:23 only forward-declares it): the portrait UpdateTextureRegions below news/deletes it
#include "Generated/MCContainerSprites.generated.h"
#include "Generated/MCCont2Sprites.generated.h"
#include "Generated/MCCont3Sprites.generated.h"
#include "Generated/MCFont.generated.h"
#include "Generated/MCItemIcons.generated.h"
#include "Generated/MCLangEff.generated.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/SlateRenderer.h"
#include "Framework/Application/SlateApplication.h" // CONT2 JOB 0c: GetRenderer()->GetResourceHandle
#include "Layout/PaintGeometry.h"
#include "Styling/SlateBrush.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/ConsoleManager.h"

using namespace MCContainerSprites;
using namespace MCCont2Sprites;
using namespace MCCont3Sprites;
using namespace MCGFont;
using namespace MCItemIcons;

namespace
{
	int32 ScrCVarInt(const TCHAR* Name, int32 Default)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetInt() : Default;
	}

	// CONT3: string cvar (mc.inv.rename — anvil EditBox text).
	FString ScrCVarString(const TCHAR* Name, const TCHAR* Default)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? FString(CVar->GetString()) : FString(Default);
	}

	// Q386: held-key repeat for the polled container-screen keys (the PC's MCScreenKey gets IE_Repeat
	// from UE, MCUnrealPlayerController.cpp:1439, but the IsInputKeyDown polling here has no events):
	// fire on the down edge, then first repeat after 500 ms held, then every 33 ms.
	bool MCScr_KeyRepeat(bool bDown, bool bPrevDown, double NowMs, double& HoldStartMs, double& NextRepeatMs)
	{
		if (bDown && !bPrevDown) { HoldStartMs = NowMs; NextRepeatMs = NowMs + 500.0; return true; }
		if (bDown && NowMs >= NextRepeatMs) { NextRepeatMs = NowMs + 33.0; return true; }
		return false;
	}

	// CONT3: the cvar itself was never registered (FindConsoleObject failed for
	// 'mc.inv.rename'), so ScrCVarString always returned the default "" and the anvil
	// rename never fired. Register it here, bound to the storage NativeTick polls.
	FString GInvRenameText;
	TAutoConsoleVariable<FString> CVarInvRename(
		TEXT("mc.inv.rename"), GInvRenameText,
		TEXT("Anvil rename field text; synced to the server as ServerboundRenameItem (0x31) while the anvil screen is open."),
		ECVF_Default);

	// CONT3: mc.gui.scroll — Gui-side screen scroller (stonecutter recipe rows, loom
	// pattern rows, merchant trade rows; vanilla scrolls these with the wheel over the
	// open screen). The engine binds MouseScrollUp/Down to the hotbar (MCUnrealPlayer-
	// Controller.cpp, Player/** — not ours), so the cvar delta is the scroll input;
	// polled in NativeTick, +1 = one row down, -1 = one row up.
	int32 GGuiScrollCVar = 0;
	FAutoConsoleVariableRef CVarMCGuiScroll(
		TEXT("mc.gui.scroll"), GGuiScrollCVar,
		TEXT("GUI screen scroll rows for stonecutter/loom/merchant screens (+1 down, -1 up)."),
		ECVF_Default);

	// Q133: duplicate of MCUnrealPlayerController.cpp:1307-1327 GMCScrKeyTable (static in the PC's anon
	// namespace, not reusable). The container screens get no key routing from the PC — MCScreenKey
	// (:1334-1395) routes only InBed / GMCHud.bBookOpen / bSignOpen, Kind != CLOSED falls through — so
	// the widget edge-polls the keys itself and needs the same Base/Shifted char table.
	struct FMCScrBookKeyEntry { FKey Key; TCHAR Base; TCHAR Shifted; };
	const FMCScrBookKeyEntry GMCScrBookKeyTable[] = {
		{ EKeys::A, TEXT('a'), TEXT('A') }, { EKeys::B, TEXT('b'), TEXT('B') }, { EKeys::C, TEXT('c'), TEXT('C') },
		{ EKeys::D, TEXT('d'), TEXT('D') }, { EKeys::E, TEXT('e'), TEXT('E') }, { EKeys::F, TEXT('f'), TEXT('F') },
		{ EKeys::G, TEXT('g'), TEXT('G') }, { EKeys::H, TEXT('h'), TEXT('H') }, { EKeys::I, TEXT('i'), TEXT('I') },
		{ EKeys::J, TEXT('j'), TEXT('J') }, { EKeys::K, TEXT('k'), TEXT('K') }, { EKeys::L, TEXT('l'), TEXT('L') },
		{ EKeys::M, TEXT('m'), TEXT('M') }, { EKeys::N, TEXT('n'), TEXT('N') }, { EKeys::O, TEXT('o'), TEXT('O') },
		{ EKeys::P, TEXT('p'), TEXT('P') }, { EKeys::Q, TEXT('q'), TEXT('Q') }, { EKeys::R, TEXT('r'), TEXT('R') },
		{ EKeys::S, TEXT('s'), TEXT('S') }, { EKeys::T, TEXT('t'), TEXT('T') }, { EKeys::U, TEXT('u'), TEXT('U') },
		{ EKeys::V, TEXT('v'), TEXT('V') }, { EKeys::W, TEXT('w'), TEXT('W') }, { EKeys::X, TEXT('x'), TEXT('X') },
		{ EKeys::Y, TEXT('y'), TEXT('Y') }, { EKeys::Z, TEXT('z'), TEXT('Z') },
		{ EKeys::Zero, TEXT('0'), TEXT(')') }, { EKeys::One, TEXT('1'), TEXT('!') }, { EKeys::Two, TEXT('2'), TEXT('@') },
		{ EKeys::Three, TEXT('3'), TEXT('#') }, { EKeys::Four, TEXT('4'), TEXT('$') }, { EKeys::Five, TEXT('5'), TEXT('%') },
		{ EKeys::Six, TEXT('6'), TEXT('^') }, { EKeys::Seven, TEXT('7'), TEXT('&') }, { EKeys::Eight, TEXT('8'), TEXT('*') },
		{ EKeys::Nine, TEXT('9'), TEXT('(') },
		{ EKeys::SpaceBar, TEXT(' '), TEXT(' ') },
		{ EKeys::Slash, TEXT('/'), TEXT('?') }, { EKeys::Period, TEXT('.'), TEXT('>') }, { EKeys::Comma, TEXT(','), TEXT('<') },
		{ EKeys::Hyphen, TEXT('-'), TEXT('_') }, { EKeys::Equals, TEXT('='), TEXT('+') }, { EKeys::Semicolon, TEXT(';'), TEXT(':') },
		{ EKeys::Apostrophe, TEXT('\''), TEXT('"') }, { EKeys::Backslash, TEXT('\\'), TEXT('|') },
		{ EKeys::LeftBracket, TEXT('['), TEXT('{') }, { EKeys::RightBracket, TEXT(']'), TEXT('}') },
	};

	// Q133: duplicate of MCScreen.cpp's static MCScr_SendBookSettings — SB ServerboundRecipeBookChange-
	// SettingsPacket (GameProtocols.java:116 id 47 = 0x2F): VarInt book-type ordinal + BOOL isOpen +
	// BOOL isFiltering (RBC.sendUpdateSettings :627-634). The widget sends it for the R-repeat narrow
	// close (ARBS:482-484 -> setVisible :244), the same path MCScreen_Click's -1800 uses.
	void MCScr_SendBookSettings(UMCConnection* Conn, int32 BookType, bool bOpen, bool bFiltering)
	{
		FMCWriter W;
		W.WriteVarInt(BookType);
		W.WriteBool(bOpen);
		W.WriteBool(bFiltering);
		Conn->SendPlayPacket(0x2F, W.Data);
	}

	// Q423: GScrTickAcc/GScrPartial (the Q101 20 Hz partial tick, same remainder as UMCHudWidget
	// (MCHudWidget.cpp:57 TickAccum consumed 0.05 at a time, :70 partial = TickAccum / 0.05)) moved to
	// MCItemDecor.cpp as globals declared in MCItemDecor.h, so MCCreativeScreen.cpp / MCMerchantScreen.cpp
	// (earlier in the unity TU) read the same value; still updated in NativeTick (:329-331).

	// Q185: the entity portraits (FMCPortrait), each rasterized into one texture updated in place: the survival
	// inventory (the body MCOwnBody ticks), the creative inventory INVENTORY tab (the same body) and the mount screen (the mount).
	FMCPortrait GPortraitInv, GPortraitCreative, GPortraitMount;

	// Q211: the smithing armour stand preview portrait (SM:136-140), drawn by the MC_SCR_SMITHING block below.
	FMCPortrait GPortraitSmithing;

}
	// Q78: fill FMCEnchantScreen from GMCScr. Data-slot order per EnchantmentMenu.java:73-82:
	// costs (0-2), enchantmentSeed (3), enchantClue (4-6), levelClue (7-9), delivered by
	// 0x14 -> GMCScr.ContainerData (FindRef default 0). Lapis = menu slot 1 count
	// (getGoldCount, EnchantmentMenu.java:202-205); player level = GMCHudState.XpLevel
	// (0x6A); creative = abilities.instabuild.
	void MCScreen_FillEnchant(FMCEnchantScreen& E, UMCConnection* Conn) // also called by the click (MCScr_MenuButton)
	{
		const TMap<int32, int16>* D = GMCScr.ContainerData.Find(GMCScr.ContainerId);
		auto DAt = [D](int32 Id) -> int32 { const int16* V = D ? D->Find(Id) : nullptr; return V ? (int32)*V : 0; };
		for (int32 i = 0; i < 3; ++i) E.Costs[i] = DAt(i);
		E.Seed = DAt(3);
		for (int32 i = 0; i < 3; ++i) { E.Clue[i] = DAt(4 + i); E.ClueLevel[i] = DAt(7 + i); }
		const FMCHudState::FSlot* LapisSlot = MCScreen_GetSlot(1);
		E.Lapis = LapisSlot ? LapisSlot->Count : 0;
		E.PlayerLevel = GMCHudState.XpLevel;
		E.bCreative = Conn != nullptr && Conn->IsInstabuild(); // hasInfiniteMaterials = abilities.instabuild, what the server asks as well
	}

namespace {
	// java int ARGB (e.g. -8323296 = 0xFF80FF20) -> FColor. Q82: the last user (beacon
	// label) moved into FMCBeaconScreen::Draw, which takes java ARGB ints directly.

	// item wire id by lowercase name (local copy of the MCScreen.cpp:964-969 static scan).
	int32 MCScrC3_ItemId(const TCHAR* Name)
	{
		for (int32 i = 0; i < GItemCount; ++i)
			if (FString(UTF8_TO_TCHAR(GItemNames[i])) == Name)
				return i;
		return -1;
	}

	// Q78: MCScrC3_EnchantWords + FMCJavaRandom moved into MCEnchantScreen.cpp
	// (EnchantmentNames.java words + RandomSource.java transcription live with the struct).

	// Window.java:628-646 calculateScale — identical to MCHudWidget.cpp:79-91.
	int32 CalculateGuiScale(int32 FbW, int32 FbH, int32 /*MaxScale*/) { const FVector2D Fb(FbW, FbH); return MCGui_Scale(Fb, Fb).S; }


	UTexture2D* LoadScreenAtlas(const FString& Path, const TCHAR* TexName)
	{
		TArray<uint8> Png;
		if (!FFileHelper::LoadFileToArray(Png, *Path))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("Screen atlas: cannot read %s"), *Path);
			return nullptr;
		}
		int32 W = 0, H = 0;
		TArray<uint8> BGRA;
		if (!MCDecodePngToBGRA(Png, W, H, BGRA))
		{
			UE_LOG(LogMCUnreal, Warning, TEXT("Screen atlas: PNG decode failed (%s)"), *Path);
			return nullptr;
		}
		return MCCreateTextureFromBGRA(TexName, EMCVecTexPath::A_ManualMipFill,
			BGRA.GetData(), W, H, /*bEotf=*/false);
	}
}

void UMCScreenWidget::SetConnection(UMCConnection* InConnection)
{
	Connection = InConnection;
}

void UMCScreenWidget::EnsureContainerAtlas()
{
	if (ContainerAtlasTexture) return;
	ContainerAtlasTexture = LoadScreenAtlas(
		FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mccontainers.png"), TEXT("mccontainers"));
	if (ContainerAtlasTexture)
		UE_LOG(LogMCUnreal, Log, TEXT("Screen container atlas loaded %dx%d"),
			GContainerAtlasWidth, GContainerAtlasHeight);
}

void UMCScreenWidget::EnsureFontAtlas()
{
	if (FontAtlasTexture) return;
	FontAtlasTexture = LoadScreenAtlas(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcfont.png"), TEXT("mcfont_scr"));
}

void UMCScreenWidget::EnsureItemAtlas()
{
	if (ItemAtlasTexture) return;
	ItemAtlasTexture = LoadScreenAtlas(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mcitems.png"), TEXT("mcitems_scr"));
}

// CONT2 JOB 1: mccont2.png — furnace/crafting/brewing bg + flame/arrow/bubble sprites
// (Tools/cont2_build.py -> Generated/MCCont2Sprites.generated.h, jar cites in header).
void UMCScreenWidget::EnsureCont2Atlas()
{
	if (Cont2AtlasTexture) return;
	Cont2AtlasTexture = LoadScreenAtlas(
		FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mccont2.png"), TEXT("mccont2_scr"));
	if (Cont2AtlasTexture)
		UE_LOG(LogMCUnreal, Log, TEXT("Screen cont2 atlas loaded %dx%d"),
			GCont2AtlasWidth, GCont2AtlasHeight);
}

// CONT3: mccont3.png — the 15 container bgs + widget sprites + SG font + banner
// patterns + mob effect icons (Tools/cont3_build.py -> MCCont3Sprites.generated.h).
void UMCScreenWidget::EnsureCont3Atlas()
{
	if (Cont3AtlasTexture) return;
	Cont3AtlasTexture = LoadScreenAtlas(
		FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/mccont3.png"), TEXT("mccont3_scr"));
	if (Cont3AtlasTexture)
		UE_LOG(LogMCUnreal, Log, TEXT("Screen cont3 atlas loaded %dx%d"),
			GCont3AtlasWidth, GCont3AtlasHeight);
}

// ---- Q254: bundle helpers (scroll / hover-off / tooltip fill below) ----
// BundleContents.getNumberOfItemsToShow (BundleContents.java:87-93): n entries -> 12 available
// (11 when n > 12), minus the empty cells of the last row of 4 (row = n % 4; empty = row == 0 ? 0 : 4 - row).
int32 MCBundle_ShownCount(int32 NumItems)
{
	const int32 Avail = NumItems > 12 ? 11 : 12;
	const int32 Row = NumItems % 4;
	const int32 Empty = Row == 0 ? 0 : 4 - Row;
	return FMath::Min(NumItems, Avail - Empty);
}

// Q423: MCBundle_AddFraction/MCBundle_EntryWeight moved verbatim to MCItemDecor.cpp as MCItemBundleAddFraction/
// MCItemBundleEntryWeight (declared in MCItemDecor.h), so the hotbar / creative / merchant draw calls share one copy.

void UMCScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Q101: keep the 20 Hz partial-tick remainder for the cooldown overlay — exact UMCHudWidget
	// math (MCHudWidget.cpp:57 min(accum+dt, 0.5), :59 consume 0.05, :70 clamp(accum/0.05, 0, 1)).
	GScrTickAcc = FMath::Min(GScrTickAcc + InDeltaTime, 0.5f);
	while (GScrTickAcc >= 0.05f) GScrTickAcc -= 0.05f;
	GScrPartial = FMath::Clamp(GScrTickAcc / 0.05f, 0.0f, 1.0f);
	EnsureContainerAtlas();
	EnsureFontAtlas();
	EnsureItemAtlas();
	EnsureCont2Atlas(); // CONT2
	EnsureCont3Atlas(); // CONT3
	// Q86: mirror the connection into GMCScr — MCScreen_OpenInventory's E-while-riding gate
	// and MCScreen_OpenMount need it (P has no global screen connection, same pattern as the
	// GMCDeathConnection/GMCMenuConnection mirrors).
	GMCScr.Conn = Connection.Get();

	// Q134: containerTick creative <-> survival swap while the inventory is open
	// (CreativeModeInventoryScreen.java:277-279, InventoryScreen.java:25-34).
	MCScreen_CreativeTick(Connection.Get());

	// CONT3 anvil: mc.inv.rename drives the EditBox (AnvilScreen.java :1120-1140 —
	// onNameChanged sends ServerboundRenameItem 0x31 whenever slot 0 holds an item).
	if (GMCScr.Kind == MC_SCR_ANVIL && Connection.IsValid())
	{
		MCAnvil_Tick(); GMCHud.XpStart = GMCHudState.TickCount; // AnvilScreen.containerTick (:49-52): the experience bar stays in front
		static FString Last; if (GInvRenameText != Last) { Last = GInvRenameText; FMCEditBox& B = GMCScr.AnvilBox; B.Value = Last; B.Cursor = B.Highlight = Last.Len(); MCAnvil_NameChanged(); } // tests only: the keys come in through MCScreenKey
	}

	// Q78: enchanting table book animation at 20 Hz — EnchantmentScreen.java:88
	// containerTick; tickBook reads the menu costs/seed, so fill the struct first.
	if (GMCScr.Kind == MC_SCR_ENCHANT)
	{
		static float EnchantTickAcc = 0.f;
		EnchantTickAcc += InDeltaTime;
		while (EnchantTickAcc >= 0.05f) // one Minecraft tick = 1/20 s
		{
			EnchantTickAcc -= 0.05f;
			MCScreen_FillEnchant(GMCScr.Enchant, Connection.Get());
			const FMCHudState::FSlot* ItemSlot = MCScreen_GetSlot(0);
			const bool bHasItem = (ItemSlot != nullptr && ItemSlot->Count > 0);
			// Stack identity for Tick's `last` comparison (EnchantmentScreen.java:44,111-144);
			// Tick only tests != LastItemHash, any stable composite works.
			const int32 ItemHash = bHasItem ? (ItemSlot->ItemId * 1000003 + ItemSlot->Count * 31 + ItemSlot->Damage) : 0;
			GMCHud.XpStart = GMCHudState.TickCount; // ES:87 containerTick: player.experienceDisplayStartTick = player.tickCount, every tick while the screen is open
			GMCScr.Enchant.Tick(bHasItem, ItemHash);
		}
	}

	// Q84: smithing cycling empty-slot icons at 20 Hz — SmithingScreen.java:110-117
	// containerTick: templateIcon ticks the constant EMPTY_SLOT_SMITHING_TEMPLATES list (SM:34-37,
	// handled inside ContainerTick), baseIcon/additionalIcon tick the template item's lists
	// (SM:115-116), empty when slot 0 holds no SmithingTemplateItem (SM:119-122). The wire carries
	// no components, so the template type comes from the slot 0 item name: netherite upgrade ->
	// createNetheriteUpgradeIconList/MaterialList (SmithingTemplateItem.java:132-150), any
	// *_armor_trim_smithing_template -> createTrimmableArmorIconList/MaterialIconList (STI:98-108,
	// 122-130; all 21 trim templates register with createArmorTrimTemplate, Items.java:2768-2820).
	if (GMCScr.Kind == MC_SCR_SMITHING)
	{
		static float SmithingTickAcc = 0.f;
		SmithingTickAcc += InDeltaTime;
		while (SmithingTickAcc >= 0.05f) // one Minecraft tick = 1/20 s
		{
			SmithingTickAcc -= 0.05f;
			TArray<FString> SmithBase, SmithAdd;
			FMCHudState::FSlot* TplSlot = MCScreen_GetSlot(0); // SMN:58 slot 0 = template
			if (TplSlot != nullptr && TplSlot->Count > 0 && TplSlot->ItemId >= 0)
			{
				const FString TplName = MCItemModels::NameOf(TplSlot->ItemId);
				if (TplName.EndsWith(TEXT("netherite_upgrade_smithing_template"))) // ItemIds.java:429
				{
					SmithBase = { TEXT("container/slot/helmet"), TEXT("container/slot/sword"), TEXT("container/slot/chestplate"),
						TEXT("container/slot/pickaxe"), TEXT("container/slot/leggings"), TEXT("container/slot/axe"),
						TEXT("container/slot/boots"), TEXT("container/slot/hoe"), TEXT("container/slot/shovel"),
						TEXT("container/slot/nautilus_armor"), TEXT("container/slot/spear") }; // STI:132-146
					SmithAdd = { TEXT("container/slot/ingot") }; // STI:148-150
				}
				else if (TplName.Contains(TEXT("armor_trim_smithing_template")))
				{
					SmithBase = { TEXT("container/slot/helmet"), TEXT("container/slot/chestplate"),
						TEXT("container/slot/leggings"), TEXT("container/slot/boots") }; // STI:122-124
					SmithAdd = { TEXT("container/slot/ingot"), TEXT("container/slot/redstone_dust"),
						TEXT("container/slot/lapis_lazuli"), TEXT("container/slot/quartz"), TEXT("container/slot/diamond"),
						TEXT("container/slot/emerald"), TEXT("container/slot/amethyst_shard") }; // STI:126-130
				}
			}
			GMCScr.Smithing.ContainerTick(SmithBase, SmithAdd); // SM:113-116
		}
	}

	// CONT3 screen scrollers: mc.gui.scroll cvar delta -> GMCScr scroll rows (clamps
	// match the hit-test clamps in MCScreen.cpp MCScr_HitTest stonecutter/loom/merchant).
	{
		static int32 LastScrollCVar = 0;
		const int32 Cur = ScrCVarInt(TEXT("mc.gui.scroll"), 0);
		const int32 Delta = Cur - LastScrollCVar;
		LastScrollCVar = Cur; const double WheelX = GMCContainerWheelX; GMCContainerWheelX = 0.0; // the wheel pushed to the side: only a bundle takes it
		if (Delta != 0 || WheelX != 0.0)
		{
			// Q254 gap5: scroll over a bundle cycles its selected item — SlotWidget.java:125-129
			// mouseScrolled (slot.hasItem() + BundleMouseActions.matches) -> onMouseScrolled
			// (BundleMouseActions.java:29-46); the widget consumes the scroll when handled, so the
			// screen scrollers below only run when the bundle did not. cvar +1 = one notch down =
			// vanilla scrollY -1 (same sign convention as the stonecutter).
			bool bBundleScrollHandled = false;
			{
				int32 BHitX = 0, BHitY = 0;
				const int32 BHover = MCScreen_HitTestSlot(BHitX, BHitY);
				FMCHudState::FSlot* BSlot = BHover >= 0 ? MCScreen_GetSlot(BHover) : nullptr;
				if (BSlot && BSlot->Count > 0 && MCScr_IsBundleItem(BSlot->ItemId))
				{
					const int32 BSize = BSlot->Ext.BundleItems.Num();
					const int32 BShown = MCBundle_ShownCount(BSize); // BundleMouseActions.java:30-33 amountOfShownItems == 0 -> false
					if (BShown > 0)
					{
						bBundleScrollHandled = true;
						static FMCScrollWheel BundleWheel; const int32 Wheel = FMCScrollWheel::Turn(BundleWheel.Add(WheelX, (double)-Delta));
						if (Wheel != 0)
						{
							// ScrollWheelHandler.getNextScrollWheelSelection (:31-44)
							const int32 Step = Wheel > 0 ? 1 : -1; // :32 (int) Math.signum(wheel)
							int32 NewSel = BSlot->Ext.BundleSelected - Step; // :33 currentSelected -= step
							NewSel = FMath::Max(-1, NewSel);                 // :34 Math.max(-1, ...)
							while (NewSel < 0) NewSel += BShown;             // :36-38
							while (NewSel >= BShown) NewSel -= BShown;       // :40-42
							if (NewSel != BSlot->Ext.BundleSelected) // :40 selectedItem != updatedSelectedItem
							{
								BSlot->Ext.BundleSelected = NewSel; // :63 local BundleItem.toggleSelectedItem prediction (in-bounds, != current -> set, BundleContents.java:254-256)
								if (GMCScr.Conn) // :61 connection != null && selectedItem < getNumberOfItemsToShow (NewSel < BShown always)
								{
									FMCWriter W; W.WriteVarInt(BHover); W.WriteVarInt(NewSel);
									GMCScr.Conn->SendPlayPacket(0x03, W.Data); // ServerboundSelectBundleItemPacket (GameProtocols.java:66 id 3)
								}
							}
						}
					}
				}
			}
			if (!bBundleScrollHandled && Delta != 0) // the bundle widget consumed the scroll when it handled one
			{
				// Q376: ContainerEventHandler.mouseScrolled (:79-81) scrolls only the child under the
				// mouse; on a container screen that child is the ScrollableLayout.Container scroll area
				// (ScrollableLayout.java:163 extends AbstractScrollArea; AbstractWidget.isMouseOver
				// :173-175 covers the whole list rect), so the pointer anywhere in the rect scrolls.
				const int32 SwMx = (int32)GMCScr.CursorGuiX, SwMy = (int32)GMCScr.CursorGuiY;
				switch (GMCScr.Kind)
				{
				case MC_SCR_STONECUTTER:
				{
					// Q80: FMCStonecutterScreen::Scroll (ASA:30,66-68; rate 18, SS:120); cvar +1 = one row down.
					const int32 ScLeft = (GMCScr.LastGuiW - 176) / 2, ScTop = (GMCScr.LastGuiH - 166) / 2; // 176x166 ACS defaults (MCStonecutterScreen.cpp:27)
					const int32 ScAreaW = FMath::Max(FMath::Min(GMCScr.Stonecutter.ResultItemIds.Num(), 4) * 16, 64) + 3 + 12; // SL:95-99; SS:120-122
					if (SwMx >= ScLeft + 52 && SwMx < ScLeft + 52 + ScAreaW && SwMy >= ScTop + 15 && SwMy < ScTop + 15 + 54) // rect SS:125-127
						GMCScr.Stonecutter.Scroll((double)-Delta);
					break;
				}
				case MC_SCR_LOOM:
				{
					// Q80: FMCLoomScreen::Scroll, rate 14 (LS:192); same sign as the stonecutter.
					const int32 LmLeft = (GMCScr.LastGuiW - 176) / 2, LmTop = (GMCScr.LastGuiH - 166) / 2; // 176x166 ACS defaults (LS:70; MCLoomScreen.cpp:126)
					const int32 LmAreaW = FMath::Max(FMath::Min(GMCScr.Loom.PatternSprites.Num(), 4) * 14, 56) + 3 + 12; // SL:95-99; LS:192-193
					if (SwMx >= LmLeft + 60 && SwMx < LmLeft + 60 + LmAreaW && SwMy >= LmTop + 13 && SwMy < LmTop + 13 + 56) // rect LS:197-199
						GMCScr.Loom.Scroll((double)-Delta);
					break;
				}
				case MC_SCR_MERCHANT:
				{
					// Q82: FMCMerchantScreen::Wheel (ASA:28-35, rate 20 — ScrollOff -= Delta*20); cvar
					// +1 = one row down = ScrollOff +20, so pass -Delta. GMCScr.MerchantScroll mirrors
					// the struct's pixel ScrollOff (hit-test + MCScreen_FillMerchant read it).
					const int32 McLeft = (GMCScr.LastGuiW - 276) / 2, McTop = (GMCScr.LastGuiH - 166) / 2; // 276x166 (MerchantScreen.java:67)
					if (SwMx >= McLeft + 5 && SwMx < McLeft + 5 + 95 && SwMy >= McTop + 18 && SwMy < McTop + 18 + 139) // rect MS:219-221; width 88 + 1 + 6 (MCMerchantScreen.cpp:75-77)
					{
						GMCScr.Merchant.Wheel((double)-Delta);
						GMCScr.MerchantScroll = GMCScr.Merchant.ScrollOff;
					}
					break;
				}
				default: break;
				}
			}
			UE_LOG(LogMCUnreal, Log, TEXT("Screen scroll %d -> stonecutter=%.1f loom=%.1f merchant=%d (kind %d)"),
				Delta, GMCScr.Stonecutter.ScrollAmount, GMCScr.Loom.ScrollAmount, GMCScr.MerchantScroll, (int32)GMCScr.Kind);
		}

		// Q254 gap6: unselect the hovered bundle when the mouse leaves the slot — SlotWidget.java:140-144
		// onStopHovering (fires when the hovered widget changes, AbstractWidget.java:60-66; also on close,
		// AbstractContainerScreen.java:720-724) -> BundleMouseActions.java:49-51 -> :68-70 unselect =
		// local toggleSelectedItem(-1) + ServerboundSelectBundleItemPacket(slot, -1) (:60-66).
		{
			static int32 PrevBundleHover = -1;
			int32 BOffX = 0, BOffY = 0;
			const int32 BNow = MCScreen_HitTestSlot(BOffX, BOffY);
			int32 BCur = -1;
			if (BNow >= 0)
			{
				if (const FMCHudState::FSlot* BNowSlot = MCScreen_GetSlot(BNow); BNowSlot && BNowSlot->Count > 0 && MCScr_IsBundleItem(BNowSlot->ItemId)) BCur = BNow;
			}
			if (PrevBundleHover >= 0 && PrevBundleHover != BCur)
			{
				if (FMCHudState::FSlot* BPrev = MCScreen_GetSlot(PrevBundleHover))
				{
					BPrev->Ext.BundleSelected = -1;
					if (GMCScr.Conn) { FMCWriter W; W.WriteVarInt(PrevBundleHover); W.WriteVarInt(-1); GMCScr.Conn->SendPlayPacket(0x03, W.Data); }
				}
			}
			PrevBundleHover = BCur;
		}
	}

	// Q319 entry 4: merchant repeat trade (MerchantScreen.keyPressed :114-117, tryRepeatTrade :124-132):
	// keyRepeatRecipeOrTrade = R (Options.java:666, scancode 21); the PC routes no R to container screens,
	// so edge-poll it here like the book keys (the book R path below is gated on MCScreen_HasBook — the
	// merchant screen is not a book screen). mouseClicked :119-122 matchesMouse is dead for a keyboard
	// mapping (no mouse button bound). tryRepeatTrade: no selected trade -> false; else
	// playButtonClickSound + selectTrade(selectedOfferIndex) — the MCScreen_Click -1500 branch
	// (MCScreen.cpp:1474-1529) is exactly selectTrade (sound :1481 + selection + tryMoveItems +
	// ServerboundSelectTrade 0x34 :1527), so reuse it instead of duplicating.
	if (GMCScr.Kind == MC_SCR_MERCHANT)
	{
		static bool PrevMerchantR = false;
		APlayerController* PCMer = GetOwningPlayer();
		const bool bR = PCMer != nullptr && PCMer->IsInputKeyDown(MCBoundKey(TEXT("key.repeatRecipeOrTrade")));
		if (bR && !PrevMerchantR && GMCScr.MerchantSelected >= 0) // hasSelectedTrade (MerchantScreen.java:125)
			MCScreen_Click(-1500 - GMCScr.MerchantSelected, 0, 0, GMCScr.Conn); // selectTrade(selectedOfferIndex) (:129)
		PrevMerchantR = bR;
	}

	// Q319 entry 1: survival keyboard slot handling (ACS.keyPressed :569-597 + keyReleased :618-646).
	// The PC routes only digits/F/Q to container screens (Q253 MCUnrealPlayerController.cpp:2069-2102:
	// digit + F hotbar-swap = checkHotbarSwap :402-426, Q = keyDrop THROW :610-611 — EXISTS, not redone);
	// Space (the selection key) and Tab focus are edge-polled here like the book keys. keyPickItem is
	// middle mouse (Options.java:671) — its CLONE (:608-609) already runs through the PC's middle-mouse
	// press (MCInvRouteClick bCloning, MCUnrealPlayerController.cpp:1590-1623). getFocusedSlotWidget
	// (ACS:652-659) stand-in: bKbFocus = last input was a key, KbFocusSlot = Tab walk or the last clicked
	// slot (LastClickSlot, set by the PC press handler :1608).
	if (GMCScr.Kind != MC_SCR_CLOSED && !GMCScr.bCreative && GMCScr.Conn != nullptr)
	{
		APlayerController* PCKb = GetOwningPlayer();
		if (PCKb != nullptr)
		{
			static bool PrevKbMouse[3] = {};
			static bool PrevKbKeys[6] = {};
			const bool bKbMouse[3] = { PCKb->IsInputKeyDown(EKeys::LeftMouseButton), PCKb->IsInputKeyDown(EKeys::RightMouseButton), PCKb->IsInputKeyDown(EKeys::MiddleMouseButton) };
			for (int32 i = 0; i < 3; ++i)
				if (bKbMouse[i] && !PrevKbMouse[i]) { GMCScr.bKbFocus = false; GMCScr.KbFocusSlot = GMCScr.LastClickSlot; } // mouse input type (ACS:653): focus follows the clicked slot
			// Q386: double click on the anvil rename field selects the word (EditBox.java:408-409 -> selectWord :397-403).
			// The PC dispatches every press to AnvilBox.Click without the flag (MCScreen.cpp:1538 via hit code -1600),
			// so the second left press within 250 ms re-clicks here with bDouble (MouseHandler.java:98-105 rule,
			// same 250 ms test as MCUnrealPlayerController.cpp:1732).
			static double AnvilLastClickMs = -1000000.0;
			if (bKbMouse[0] && !PrevKbMouse[0] && GMCScr.Kind == MC_SCR_ANVIL)
			{
				int32 AnvilHitX = 0, AnvilHitY = 0;
				const double AnvilNowMs = FPlatformTime::Seconds() * 1000.0;
				if (MCScreen_HitTestSlot(AnvilHitX, AnvilHitY) == -1600) // the rename field rect (MCScreen.cpp:2255-2262)
				{
					const bool bAnvilDouble = AnvilNowMs - AnvilLastClickMs < 250.0;
					AnvilLastClickMs = AnvilNowMs;
					if (bAnvilDouble && GMCScr.AnvilBox.bEditable) { GMCScr.AnvilBox.bFocused = true; GMCScr.AnvilBox.Click(GMCScr.CursorGuiX, false, true); }
				}
			}
			for (int32 i = 0; i < 3; ++i) PrevKbMouse[i] = bKbMouse[i];
			const bool bKbKeys[6] = { PCKb->IsInputKeyDown(EKeys::SpaceBar), PCKb->IsInputKeyDown(EKeys::Tab), PCKb->IsInputKeyDown(EKeys::Up), PCKb->IsInputKeyDown(EKeys::Down), PCKb->IsInputKeyDown(EKeys::Left), PCKb->IsInputKeyDown(EKeys::Right) };
			const int32 KbSlotCount = MCScreen_SlotCount();
			const double KbNowMs = FPlatformTime::Seconds() * 1000.0; // Util.getMillis() (ACS:577,:579)
			// Q386: Tab and the arrows repeat while held (first after 500 ms, then every 33 ms, MCScr_KeyRepeat);
			// Space stays down-edge only — the selection press block below consumes its edge.
			static double KbHoldStartMs[6] = {}, KbNextRepeatMs[6] = {};
			for (int32 i = 0; i < 6; ++i)
			{
				// Tab (i == 1) and the arrows (i == 2..5) fire on the down edge and then repeat while held
				// (MCScr_KeyRepeat); Space (i == 0) stays down-edge only — the selection press block consumes its edge.
				const bool bKbFire = (i != 0) ? MCScr_KeyRepeat(bKbKeys[i], PrevKbKeys[i], KbNowMs, KbHoldStartMs[i], KbNextRepeatMs[i])
				                              : (bKbKeys[i] && !PrevKbKeys[i]);
				if (!bKbFire) continue;
				GMCScr.bKbFocus = true; // any key press switches the input type to keyboard (ACS:653)
				if (i == 1 && KbSlotCount > 0) GMCScr.KbFocusSlot = GMCScr.KbFocusSlot < 0 ? 0 : (GMCScr.KbFocusSlot + 1) % KbSlotCount; // Tab focus walk stand-in (first Tab focuses slot 0)
			}
			const bool bKbShift = PCKb->IsInputKeyDown(EKeys::LeftShift) || PCKb->IsInputKeyDown(EKeys::RightShift);
			const bool bKbCtrl = PCKb->IsInputKeyDown(EKeys::LeftControl) || PCKb->IsInputKeyDown(EKeys::RightControl);
			const int32 KbFocus = (GMCScr.bKbFocus && !GMCScr.AnvilBox.bFocused && !GMCScr.Book.SearchBox.bFocused && GMCScr.KbFocusSlot >= 0 && GMCScr.KbFocusSlot < KbSlotCount) ? GMCScr.KbFocusSlot : -1;
			// ACS:575-582 on every !repeat press: doubleKeyPress = same slot + same key within 250 ms,
			// then the tracking fields update (lastKeyPressTime/SlotWidget/Key).
			for (int32 i = 0; i < 6; ++i)
			{
				if (!bKbKeys[i] || PrevKbKeys[i]) continue;
				GMCScr.bKbDoublePress = KbFocus >= 0 && KbFocus == GMCScr.LastKeyPressSlot && GMCScr.LastKeyPressKey == i
					&& KbNowMs - GMCScr.LastKeyPressTime < 250.0; // :576-578
				GMCScr.LastKeyPressTime = KbNowMs;  // :579
				GMCScr.LastKeyPressSlot = KbFocus;  // :580
				GMCScr.LastKeyPressKey = i;         // :581
			}
			if (bKbKeys[0] && !PrevKbKeys[0])
			{
				GMCScr.bSkipNextRelease = false; // :570-572 selectionPressed clears skipNextRelease
				if (KbFocus >= 0)
				{
					if (!GMCScr.bQuickCrafting) // :586 selection && !isQuickCrafting
					{
						const int32 KbBtn = bKbCtrl ? 1 : 0; // getContainerClickButton(KeyEvent) (ACS:333-335): ctrl = whole stack
						const bool bKbCloning = false;       // :587 alt + hasInfiniteMaterials — the creative screen handles its own keys; no instabuild flag outside it
						if (GMCScr.Carried.Count <= 0)
						{
							// tryPickUpItem (ACS:373-387): CLONE / QUICK_MOVE (shift) / PICKUP, then skipNextRelease = true (:386).
							MCScreen_Click(KbFocus, KbBtn, bKbCloning ? 3 : (bKbShift ? 1 : 0), GMCScr.Conn);
							GMCScr.bSkipNextRelease = true;
						}
						else MCScreen_QuickCraftSetup(!bKbCtrl, bKbCtrl, bKbCloning, KbBtn); // :590-592 setupQuickCrafting (ACS:389-400)
					}
					// :595-597 shouldAddSlotToQuickCraft (ACS:691-698, with the !doublePress term) + recalculateQuickCraftRemaining (inside DragAdd).
					if (!GMCScr.bKbDoublePress) MCScreen_QuickCraftDragAdd(KbFocus);
				}
			}
			if (!bKbKeys[0] && PrevKbKeys[0])
			{
				// ACS.keyReleased :618-646 on the selection key (isSelection also covers Enter — not polled).
				const int32 KbBtn = bKbCtrl ? 1 : 0;
				if (MCScreen_HandleDoublePress(KbFocus, GMCScr.bKbDoublePress, bKbShift, KbBtn, GMCScr.Conn)) // handleDoublePress :489-512 (PICKUP_ALL / shift QUICK_MOVE loop)
				{
					GMCScr.bKbDoublePress = false; // :626
					GMCScr.bQuickCrafting = false; // :627
				}
				else if (GMCScr.bSkipNextRelease) GMCScr.bSkipNextRelease = false; // :631-634 consume
				else if (GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num() > 0) MCScreen_QuickCraftToSlots(GMCScr.Conn); // :636-637 quickCraftToSlots (ACS:701-712)
				else if (KbFocus >= 0 && GMCScr.Carried.Count > 0) MCScreen_Click(KbFocus, KbBtn, bKbShift ? 1 : 0, GMCScr.Conn); // :638-642 QUICK_MOVE (shift) / PICKUP
				GMCScr.bQuickCrafting = false; // :644
			}
			for (int32 i = 0; i < 6; ++i) PrevKbKeys[i] = bKbKeys[i];
		}
	}

	// ---- Q133: recipe book (AbstractRecipeBookScreen.java). Keys: the PC does not route any key to
	// container screens (MCScreenKey MCUnrealPlayerController.cpp:1334-1395 routes only InBed /
	// GMCHud.bBookOpen / bSignOpen; Kind != CLOSED falls through doing nothing), so every book key is
	// edge-polled here via IsInputKeyDown (the same APlayerController call the PC uses, :1274, :1337-1338).
	// Escape comes through the PC instead (MCInvCloseKey -> MCScreen_BookEscape).
	// Wheel: vanilla scrolls the recipe grid (RBP:87-95 ScrollableLayout), but 20 buttons of 25x25
	// (RecipeButton.java:48) in 5 columns = exactly the 100px grid height (RBP:90) — nothing to scroll,
	// the wheel is a no-op over the book. P's wheel is a PC binding (MCHotbarNext/Prev
	// MCUnrealPlayerController.cpp:1425-1426) that cycles hotbar slots here; the panel itself has no
	// wheel API (pages turn via its arrow buttons, fed by Click). Accepted divergence.
	if (MCScreen_HasBook(GMCScr.Kind))
	{
		APlayerController* PC = GetOwningPlayer();
		const bool bShift = PC != nullptr && (PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift));
		const bool bCtrl = PC != nullptr && (PC->IsInputKeyDown(EKeys::LeftControl) || PC->IsInputKeyDown(EKeys::RightControl));

		// ARBS.containerTick :190-193 -> RBC.tick :382-394: sync bOpen FROM the store settings, then
		// recompute the collections. RecipeButton.update (RB:59-73) clears newly-shown fitting entries
		// that willHighlight via LocalPlayer.removeRecipeHighlight (LocalPlayer.java:426-431), which sends
		// SB RecipeBookSeenRecipePacket (GameProtocols.java:117 id 48 = 0x30, body = VarInt RecipeDisplayId).
		// The panel Tick drops the highlights (MCRecipeBookPanel.cpp:293-298), so snapshot the highlighted
		// ids before the tick and send 0x30 for the ones it cleared.
		TArray<int32> HighlightedBefore;
		if (GMCScr.Book.bOpen)
			for (const FMCRecipeBookEntry& Entry : FMCRecipeBook::Entries())
				if (Entry.bHighlight) HighlightedBefore.Add(Entry.Id);
		GMCScr.Book.bCtrlHeld = bCtrl; GMCScr.Book.Tick();
		if (UMCConnection* Conn = GMCScr.Conn)
		{
			for (const int32 Id : HighlightedBefore)
			{
				const FMCRecipeBookEntry* Entry = FMCRecipeBook::Find(Id);
				if (Entry != nullptr && Entry->bHighlight) continue; // still highlighted (not newly shown)
				FMCWriter W;
				W.WriteVarInt(Id);
				Conn->SendPlayPacket(0x30, W.Data); // LocalPlayer.java:429
			}
		}

		// Key edges. Indices: 0 T, 1 R, 2-12 edit-box keys (BackSpace..Enter), 13-16 Ctrl+A/C/V/X.
		static bool PrevBookKeys[17] = {};
		const bool bT = PC != nullptr && PC->IsInputKeyDown(EKeys::T);
		const bool bR = PC != nullptr && PC->IsInputKeyDown(MCBoundKey(TEXT("key.repeatRecipeOrTrade")));
		const bool bBk = PC != nullptr && PC->IsInputKeyDown(EKeys::BackSpace);
		const bool bDel = PC != nullptr && PC->IsInputKeyDown(EKeys::Delete);
		const bool bHome = PC != nullptr && PC->IsInputKeyDown(EKeys::Home);
		const bool bEnd = PC != nullptr && PC->IsInputKeyDown(EKeys::End);
		const bool bRight = PC != nullptr && PC->IsInputKeyDown(EKeys::Right);
		const bool bLeft = PC != nullptr && PC->IsInputKeyDown(EKeys::Left);
		const bool bDown = PC != nullptr && PC->IsInputKeyDown(EKeys::Down);
		const bool bUp = PC != nullptr && PC->IsInputKeyDown(EKeys::Up);
		const bool bPgUp = PC != nullptr && PC->IsInputKeyDown(EKeys::PageUp);
		const bool bPgDn = PC != nullptr && PC->IsInputKeyDown(EKeys::PageDown);
		const bool bEnter = PC != nullptr && PC->IsInputKeyDown(EKeys::Enter);
		const bool bCtrlA = bCtrl && PC != nullptr && PC->IsInputKeyDown(EKeys::A);
		const bool bCtrlC = bCtrl && PC != nullptr && PC->IsInputKeyDown(EKeys::C);
		const bool bCtrlV = bCtrl && PC != nullptr && PC->IsInputKeyDown(EKeys::V);
		const bool bCtrlX = bCtrl && PC != nullptr && PC->IsInputKeyDown(EKeys::X);
		const bool bEdges[17] = { bT, bR, bBk, bDel, bHome, bEnd, bRight, bLeft, bDown, bUp, bPgUp, bPgDn, bEnter, bCtrlA, bCtrlC, bCtrlV, bCtrlX };

		if (bEdges[0] && !PrevBookKeys[0] && GMCScr.Book.bOpen && !GMCPlayer.bSpectator) // ARBS:125 visible && !spectator
		{
			// ARBS.keyPressed :135-138 keyChat(T) && focusSearchBox (RBC:533-541): search box exists,
			// not focused and the overlay hidden -> focus it and ignore THIS press's text (ignoreTextInput
			// RBC:535; the matching charTyped 't' is dropped, RBC:556-562). Already focused -> the char
			// types into the box (super.charTyped -> EditBox.java:369-383 via RBC:556-562).
			if (!GMCScr.Book.SearchBox.bFocused && !GMCScr.Book.bOverlay) GMCScr.Book.SearchBox.bFocused = true;
			else GMCScr.Book.Char(TEXT('t'));
		}
		if (bEdges[1] && !PrevBookKeys[1] && GMCScr.Book.bOpen && !GMCScr.Book.SearchBox.bFocused && !GMCPlayer.bSpectator) // ARBS:141-147 tryRepeatLastRecipe gates on !spectator
		{
			// ARBS:141-143 keyRepeatRecipeOrTrade(R) && !isInputCaptured() (Screen.java: focused widget !=
			// null — the search box is the only one) && tryRepeatLastRecipe(event.hasShiftDown()).
			// RBC.repeatLastRecipe :488-496: lastRecipe != null -> playButtonClickSound + tryPlaceRecipe
			// (lastRecipe, useMaxItems = hasShiftDown); tryPlaceRecipe :475-486 -> SB 0x27.
			if (GMCScr.Book.LastPlacedRecipe >= 0)
			{
				MCSoundManager::PlayUi(TEXT("ui.button.click"), 1.0f); // RBC:490 playButtonClickSound -> SimpleSoundInstance.forUI (AbstractWidget.java:181-183): Ui source, vol 0.25 (PlayUi default)
				const FMCRecipeBookPanel::EClick Res = GMCScr.Book.TryPlace(GMCScr.Book.LastPlacedRecipe);
				if (Res == FMCRecipeBookPanel::EClick::PlaceRecipe)
				{
					if (GMCScr.Conn != nullptr)
					{
						FMCWriter W; // same body as MCScreen.cpp MCScreen_Click -1800: GameProtocols.java:108 id 39 = 0x27
						W.WriteVarInt(GMCScr.ContainerId);
						W.WriteVarInt(GMCScr.Book.ClickedRecipe);
						W.WriteBool(GMCScr.bShift); // useMaxItems = event.hasShiftDown() (ARBS:143); GMCScr.bShift kept by the PC shift bindings (:1235-1236)
						GMCScr.Conn->SendPlayPacket(0x27, W.Data);
					}
					if (!GMCScr.Book.bOpen && GMCScr.Conn != nullptr) // narrow place closes the book (RBC:482-484 -> setVisible :244 sendUpdateSettings)
						MCScr_SendBookSettings(GMCScr.Conn, GMCScr.Book.BookType, false, GMCScr.Book.FilteringNow() != 0);
				}
			}
		}
		if (GMCScr.Book.bOpen && !GMCPlayer.bSpectator) // RBC.keyPressed :546 + charTyped :560 gate on visible && !spectator
		{
			// Edit-box keys (RBC.keyPressed :544-547 -> focused search box, EditBox.java:285-357). Vk codes
			// follow the PC's Book & Quill mapping (MCUnrealPlayerController.cpp:1356-1368), which
			// FMCEditBox speaks (MCHudChat.cpp:212-215).
			static const int32 BookVk[11] = { 8, 127, 1073741898, 1073741901, 1073741903, 1073741904, 1073741905, 1073741906, 1073741899, 1073741902, 13 };
			// Q386: the edit keys repeat while held (Backspace, arrows, Home/End etc. — first after 500 ms,
			// then every 33 ms, MCScr_KeyRepeat), as the PC's IE_Repeat binding does for the other screens.
			static double BookHoldStartMs[17] = {}, BookNextRepeatMs[17] = {};
			const double BookNowMs = FPlatformTime::Seconds() * 1000.0;
			for (int32 i = 0; i < 11; ++i)
				if (MCScr_KeyRepeat(bEdges[2 + i], PrevBookKeys[2 + i], BookNowMs, BookHoldStartMs[2 + i], BookNextRepeatMs[2 + i]))
				{
					FString Clip;
					GMCScr.Book.Key(BookVk[i], bShift, bCtrl, Clip);
				}
			// Ctrl+A/C/V/X clipboard shortcuts (IWM:66-79; the PC's mapping :1367-1368 -> 'a','c','v','x').
			static const int32 CtrlVk[4] = { 97, 99, 118, 120 };
			for (int32 i = 0; i < 4; ++i)
				if (bEdges[13 + i] && !PrevBookKeys[13 + i])
				{
					FString Clip; if (CtrlVk[i] == 118) FPlatformApplicationMisc::ClipboardPaste(Clip);
					const FString HadClip = Clip;
					GMCScr.Book.Key(CtrlVk[i], bShift, true, Clip);
					if (CtrlVk[i] != 118 && Clip != HadClip) FPlatformApplicationMisc::ClipboardCopy(*Clip);
				}
			// Characters (PC :1370-1372): Ctrl+char is a shortcut, not text (IWM:66-79). Only polled while
			// the search box is focused — the box is the only text receiver (RBC.charTyped :556-562 ->
			// EditBox.java:369-383) and Char() re-checks the focus anyway.
			static bool PrevBookChars[UE_ARRAY_COUNT(GMCScrBookKeyTable)] = {};
			if (!bCtrl || FMCBoxInput::Alt()) // AltGr is Ctrl+Alt
			{
				for (int32 i = 0; i < UE_ARRAY_COUNT(GMCScrBookKeyTable); ++i)
				{
					const bool bKeyDn = PC != nullptr && PC->IsInputKeyDown(GMCScrBookKeyTable[i].Key);
					// Q386: held letters repeat too (first after 500 ms, then every 33 ms, MCScr_KeyRepeat).
					static double CharHoldStartMs[UE_ARRAY_COUNT(GMCScrBookKeyTable)] = {}, CharNextRepeatMs[UE_ARRAY_COUNT(GMCScrBookKeyTable)] = {};
					if (MCScr_KeyRepeat(bKeyDn, PrevBookChars[i], BookNowMs, CharHoldStartMs[i], CharNextRepeatMs[i])) GMCScr.Book.Char(MCIme_TypedChar(GMCScrBookKeyTable[i].Base, GMCScrBookKeyTable[i].Shifted, bShift));
					PrevBookChars[i] = bKeyDn;
				}
			}
		}
		for (int32 i = 0; i < 17; ++i) PrevBookKeys[i] = bEdges[i];
	}
}

// Q86: fill FMCMountInput (MCMountScreen.h) from GMCScr + the mount entity record.
// Every canUseSlot subclass checked (card rule 2):
//   LivingEntity.canUseSlot = true (LivingEntity.java:2288-2290).
//   AbstractHorse.canUseSlot (AbstractHorse.java:224-226): SADDLE = isAlive && !isBaby &&
//   isTamed; every other slot falls through to super (true). isTamed = getFlag(2) of
//   DATA_ID_FLAGS (AbstractHorse.java:172-174). Overrides returning true unconditionally:
//   Horse.java:228-230, Llama.java:303-305, SkeletonHorse.java:179-181, ZombieHorse.java:171-173.
//   Camel extends AbstractHorse with isTamed() always true (Camel.java:631-633); donkey/mule
//   (AbstractChestedHorse.java:32) add no override.
//   AbstractNautilus.canUseSlot (AbstractNautilus.java:155-157): SADDLE and BODY =
//   isAlive && !isBaby && isTame; isTame = (flags & 4) of DATA_FLAGS_ID (TamableAnimal.java:115-117).
static void MCScr_FillMountInput(FMCMountInput& In)
{
	In.bNautilus = GMCScr.bNautilus;
	In.InventoryColumns = GMCScr.InventoryColumns;
	const FMCEntityRecord* Rec = (GMCScr.Conn != nullptr) ? GMCScr.Conn->EntityStore.Find(GMCScr.MountEntityId) : nullptr;
	const FString T = Rec ? Rec->TypeName : FString();
	// instanceof Llama (HorseInventoryMenu.java:28,34); TraderLlama.java:27 extends Llama.
	In.bLlama = (T == TEXT("llama") || T == TEXT("trader_llama"));
	// EntityTypeTags.CAN_EQUIP_SADDLE (EntityTypeTagsProvider.java:221-234): horse,
	// skeleton_horse, zombie_horse, donkey, mule, pig, strider, camel, camel_husk, nautilus,
	// zombie_nautilus — llamas are NOT in the tag (HorseInventoryMenu.java:25).
	In.bCanEquipSaddle = (T == TEXT("horse") || T == TEXT("skeleton_horse") || T == TEXT("zombie_horse")
		|| T == TEXT("donkey") || T == TEXT("mule") || T == TEXT("pig") || T == TEXT("strider")
		|| T == TEXT("camel") || T == TEXT("camel_husk") || T == TEXT("nautilus") || T == TEXT("zombie_nautilus"));
	// EntityTypeTags.CAN_WEAR_HORSE_ARMOR (EntityTypeTagsProvider.java:236): horse, zombie_horse.
	In.bCanWearHorseArmor = (T == TEXT("horse") || T == TEXT("zombie_horse"));
	if (Rec == nullptr) { In.bCanUseSaddle = false; In.bCanUseArmor = false; return; }
	const bool bAlive = Rec->Health() > 0.f;   // LivingEntity.isAlive = getHealth() > 0
	const bool bBaby = MCEntity_IsBaby(*Rec, T);
	auto MetaInt = [Rec](int32 Key) -> int32 { const FMCMetaValue* V = Rec->Metadata.Find(Key); return V ? V->IntVal : 0; };
	if (In.bNautilus)
	{
		const bool bTame = (MetaInt(MCKey::TamableAnimal::DATA_FLAGS_ID) & 4) != 0; // TamableAnimal.java:115-117
		In.bCanUseSaddle = bAlive && !bBaby && bTame; // AbstractNautilus.java:155-157 (SADDLE)
		In.bCanUseArmor = bAlive && !bBaby && bTame;  // AbstractNautilus.java:155-157 (BODY)
	}
	else
	{
		// Every AbstractHorse subclass: non-SADDLE slots fall through to LivingEntity (true).
		In.bCanUseArmor = true;
		const bool bOverrideTrue = (T == TEXT("horse") || T == TEXT("llama") || T == TEXT("trader_llama")
			|| T == TEXT("skeleton_horse") || T == TEXT("zombie_horse"));
		if (bOverrideTrue) In.bCanUseSaddle = true; // the four canUseSlot overrides + Horse itself
		else if (T == TEXT("camel") || T == TEXT("camel_husk")) In.bCanUseSaddle = bAlive && !bBaby; // Camel.java:631-633 isTamed true
		else In.bCanUseSaddle = bAlive && !bBaby && (MetaInt(MCKey::AbstractHorse::DATA_ID_FLAGS) & 2) != 0; // AbstractHorse.java:224-226,172-174
	}
}

int32 UMCScreenWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!ContainerAtlasTexture || GMCScr.Kind == MC_SCR_CLOSED) return LayerId;
	GMCursorFrame = EMCCursor::Default; // Q455: GuiGraphicsExtractor.java:105 — the frame's pendingCursor starts at DEFAULT when the screen's GUI list is filled

	const FVector2D FB(MCGui_WindowSize(OutDrawElements)); // the framebuffer, as in the HUD (the allotted size is divided by the DPI scale)
	const int32 FbW = FMath::RoundToInt32(FB.X);
	const int32 FbH = FMath::RoundToInt32(FB.Y);
	const int32 ScaleCVar = ScrCVarInt(TEXT("mc.gui.scale"), 0);
	const int32 S = CalculateGuiScale(FbW, FbH, ScaleCVar);
	const int32 GuiW = FMath::CeilToInt((float)FbW / (float)S); // Window.java:720-723
	const int32 GuiH = FMath::CeilToInt((float)FbH / (float)S);
	if (S != LastLoggedScale)
	{
		LastLoggedScale = S;
		UE_LOG(LogMCUnreal, Log, TEXT("Screen GUI scale s=%d (gui %dx%d from fb %dx%d)"), S, GuiW, GuiH, FbW, FbH);
	}
	const FVector2D WinPx = MCGui_WindowSize(OutDrawElements);
	const float DPF = (WinPx.X > 0.f) ? (FB.X / (float)WinPx.X) : 1.f;
	const float SS = (float)S / DPF;

	// GMCScr bookkeeping: gui grid of the last paint (hit-testing origin) + gui cursor.
	GMCScr.LastGuiW = GuiW;
	GMCScr.LastGuiH = GuiH;
	if (!GMCScr.bCursorGuiOverride && GMCScr.bMouseValid && WinPx.X > 0.f)
	{
		// window px -> gui px: the window maps 1:1 to the framebuffer, gui = fb/S.
		GMCScr.CursorGuiX = GMCScr.MouseWinX * (float)GuiW / WinPx.X;
		GMCScr.CursorGuiY = GMCScr.MouseWinY * (float)GuiH / WinPx.Y;
	}

	// --- geometry (AbstractContainerScreen.java:92,:118-119) ---
	const bool bInv = (GMCScr.Kind == MC_SCR_INVENTORY);
	// Q134: the inventory screen is the creative one (CreativeModeInventoryScreen.java, 195x136):
	// it draws everything itself through FMCCreativeScreen::Draw, so the survival inventory bg,
	// slot passes, title and carried stack below are skipped.
	const bool bCreativeInv = bInv && GMCScr.bCreative;
	// CONT2: furnace/crafting/brewing are single 176x166 textures (AbstractFurnaceScreen.java:44
	// blit 0,0,176,166; CraftingScreen.java:31-36; BrewingStandScreen extractBackground same).
	const bool bC2 = (GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_CRAFTING || GMCScr.Kind == MC_SCR_BREWING);
	// Q86: mount screen bg = 176x166 from a 256x256 texture (AbstractMountInventoryScreen.java:26-28,
	// AbstractContainerScreen 3-arg ctor default imageWidth/imageHeight).
	const bool bMount = (GMCScr.Kind == MC_SCR_MOUNT);
	// CONT3: SHULKER..MERCHANT (6..20) all draw their own mccont3 bg; sizes per super(...):
	// shulker 176x167 (ShulkerBoxScreen.java:14), hopper 176x133 (HopperScreen.java:14),
	// beacon 230x219 (BeaconScreen.java:46), merchant 276x166 (MerchantScreen.java:67),
	// everything else the AbstractContainerScreen default 176x166.
	const bool bC3 = ((uint8)GMCScr.Kind >= (uint8)MC_SCR_SHULKER && (uint8)GMCScr.Kind <= (uint8)MC_SCR_MERCHANT);
	int32 ImgW = 176;
	int32 ImgH = (bInv || bC2 || bMount) ? 166 : (114 + GMCScr.Rows * 18);  // ContainerScreen.java:16
	int32 TopH = (bInv || bC2 || bMount) ? 166 : (GMCScr.Rows * 18 + 17);   // ContainerScreen.java:25
	if (bC3)
	{
		switch (GMCScr.Kind)
		{
		case MC_SCR_SHULKER: ImgW = 176; ImgH = 167; break;
		case MC_SCR_HOPPER:  ImgW = 176; ImgH = 133; break;
		case MC_SCR_BEACON:  ImgW = 230; ImgH = 219; break;
		case MC_SCR_MERCHANT: ImgW = 276; ImgH = 166; break;
		default:             ImgW = 176; ImgH = 166; break;
		}
		TopH = ImgH;
	}
	// Q133: ARBS.updateScreenPositions :66-74 — a visible book on a not-too-narrow width shifts the
	// container right; isWidthTooNarrow = screenWidth < 379 (RBC:81,134,145).
	int32 Left = (GuiW - ImgW) / 2;
	const int32 Top = (GuiH - ImgH) / 2;
	// Q134: the creative screen extends AbstractContainerScreen, NOT AbstractRecipeBookScreen — no book.
	const bool bBook = !bCreativeInv && MCScreen_HasBook(GMCScr.Kind); // Q133: inventory, crafting, furnace, blast furnace, smoker
	if (bBook && GMCScr.Book.bOpen && GuiW >= 379)
		Left = 177 + (GuiW - ImgW - 200) / 2; // ARBS:68, int division truncates (CardError#3)
	// Q133: narrow + visible = extractBackground ONLY (ARBS.extractRenderState :81-85) — no contents,
	// no slots, no ghost recipes, no title/labels, no slot hover (getHoveredSlot :173-175 returns null);
	// the carried item is still drawn (:90, outside the branch).
	const bool bBookNarrowOpen = bBook && GMCScr.Book.bOpen && GuiW < 379;

	// Q86: mount screen struct inputs + slot list, built once per paint (MCMountScreen.cpp
	// MCMount_Slots mirrors HorseInventoryMenu.java:22-48 / NautilusInventoryMenu.java:17-31).
	FMCMountInput MountIn;
	TArray<FMCMountSlot> MountSlots;
	if (bMount)
	{
		MCScr_FillMountInput(MountIn);
		MCMount_Slots(MountIn, MountSlots);
	}

	// Q80: AbstractScrollArea drag-scroll — mouseDragged while scrolling (ASA:38-55) plus the
	// updateScrolling press/release that sets/clears scrolling (ASA:58-60,70-73). The player
	// controller only routes clicks, so the button state and the cursor delta are read here.
	if ((GMCScr.Kind == MC_SCR_STONECUTTER || GMCScr.Kind == MC_SCR_LOOM)
		&& GMCScr.bMouseValid && WinPx.Y > 0.f)
	{
		int32 DragCount, DragRate, DragAreaX, DragAreaY, DragAreaH;
		if (GMCScr.Kind == MC_SCR_STONECUTTER)
		{
			DragCount = GMCScr.Stonecutter.ResultItemIds.Num(); DragRate = 18; // rate 18 (SS:120)
			DragAreaX = Left + 52; DragAreaY = Top + 15; DragAreaH = 54;       // SS:68,125-127
		}
		else
		{
			DragCount = GMCScr.Loom.PatternSprites.Num(); DragRate = 14; // rate 14 (LS:192)
			DragAreaX = Left + 60; DragAreaY = Top + 13; DragAreaH = 56; // LS:89,197-199
		}
		// Area width + scrollbar geometry, same math as the structs' Draw (SL:95-99; ASA:105-113).
		const int32 DragRows = (DragCount + 3) / 4; // GL:88
		const int32 DragMax = FMath::Max(0, DragRows * DragRate - DragAreaH); // ASA:83-85
		const int32 DragCell = (DragRate == 18) ? 16 : 14; // button width (SS:39; LS:172)
		const int32 DragMin = (DragRate == 18) ? 64 : 56;  // area min width (SS:120-122; LS:192-193)
		const int32 DragBarX = DragAreaX + (FMath::Max(FMath::Min(DragCount, 4) * DragCell, DragMin) + 3 + 12) - 12; // ASA:105-107
		const bool bHeld = FMCBoxInput::PressedIn(DragBarX, DragAreaY, DragBarX + 13, DragAreaY + DragAreaH); double& DragScroll = GMCScr.Kind == MC_SCR_STONECUTTER ? GMCScr.Stonecutter.ScrollAmount : GMCScr.Loom.ScrollAmount;
		(GMCScr.Kind == MC_SCR_STONECUTTER ? GMCScr.Stonecutter.bScrolling : GMCScr.Loom.bScrolling) = bHeld; // the cursor over the bar
		FMCBoxInput::Bar(&DragScroll, DragScroll, DragBarX, DragAreaY, DragAreaH, DragMax, 15, 12); // ASA:38-55; scroller height 15 (:99-103)
	}

	// Q82: merchant trade-list drag-scroll (AbstractScrollArea.java:38-55,70-77):
	// FMCMerchantScreen::Drag starts/continues the drag while the cursor is over the
	// scrollbar (SbX = left+94, area top+18, 139 tall — MCMerchantScreen.cpp); mouse release
	// clears bDragging (ASA:70-73), same as the stonecutter/loom block above.
	if (GMCScr.Kind == MC_SCR_MERCHANT && GMCScr.bMouseValid && WinPx.Y > 0.f)
	{
		static double Exact = 0.0; if ((int32)Exact != GMCScr.Merchant.ScrollOff) Exact = GMCScr.Merchant.ScrollOff; // scrollAmount is a double: slow drags add up
		GMCScr.Merchant.bDragging = GMCScr.Merchant.MaxScroll() > 0 && FMCBoxInput::PressedIn(Left + 94, Top + 18, Left + 101, Top + 157);
		FMCBoxInput::Bar(&GMCScr.Merchant, Exact, Left + 94, Top + 18, 139, GMCScr.Merchant.MaxScroll(), 27); GMCScr.Merchant.ScrollOff = (int32)Exact; // scroller height 27
		GMCScr.MerchantScroll = GMCScr.Merchant.ScrollOff; // mirror back (hit-test + fill)
	}

	// Q134: creative mouseDragged (CreativeModeInventoryScreen.java:755-766): scroller grab maps the
	// cursor Y to scrollOffs (absolute, idempotent per frame), else the quick-craft drag adds slots.
	// bScrolling is set/cleared by Click/Release (CMIS:574-576,:584-585) routed from the controller;
	// Java fires mouseDragged per mouse move while a button is held — same effect per paint frame.
	if (bCreativeInv && GMCScr.bMouseValid)
	{
		if (FMCBoxInput::Held() || (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Num() > 0)) // any button: the right one spreads single items (MouseHandler.java:303)
			GMCScr.Creative.Drag((int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, GuiW, GuiH);
	}

	// P5INV diag: throttled state dump while a screen is open.
	static int32 ScrDbgPaints = 0;
	if (GMCScr.Kind != MC_SCR_CLOSED && (++ScrDbgPaints % 300) == 0)
	{
		UE_LOG(LogMCUnreal, Log, TEXT("MCScreen dbg: paint#%d kind=%d bInv=%d title='%s' font=%s cont=%s items=%s Left=%d Top=%d SS=%.4f carried=%d"),
			ScrDbgPaints, (int32)GMCScr.Kind, bInv ? 1 : 0, *GMCScr.Title,
			FontAtlasTexture ? TEXT("Y") : TEXT("N"), ContainerAtlasTexture ? TEXT("Y") : TEXT("N"),
			ItemAtlasTexture ? TEXT("Y") : TEXT("N"), Left, Top, SS, GMCScr.Carried.Count);
	}

	// --- brushes / draw helpers (same proven paths as MCHudWidget.cpp:286-384) ---
	auto DrawSpr = [&](const FCContainerSprite* Sp, int32 X, int32 Y, int32 W, int32 H,
		FLinearColor Tint = FLinearColor::White)
	{
		if (!Sp) return;
		FSlateBrush Brush;
		Brush.SetResourceObject(ContainerAtlasTexture);
		Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
		Brush.SetUVRegion(FBox2f(FVector2f(Sp->U0, Sp->V0), FVector2f(Sp->U1, Sp->V1)));
		const FPaintGeometry Geo(FVector2f((float)X * SS, (float)Y * SS), FVector2f((float)W * SS, (float)H * SS), 1.0f);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None, Tint);
	};

	// P5INV layer fix: same-texture MakeBox elements coalesce into ONE batch created at the
	// first element's position (ElementBatcher), so mcfont_scr boxes added AFTER the bg sprite
	// (mccontainers batch) still painted before it and were buried (preview fill + title
	// invisible in gi1c/gi1d/gi1e while the step-1 overlay — same texture, added before bg —
	// dimmed correctly). Elements that must sit above the bg therefore get LayerId+1.
	auto FillRect = [&](int32 X, int32 Y, int32 W, int32 H, FColor Color, int32 InLayer = 0)
	{
		FSlateBrush Brush;
		Brush.ImageSize = FVector2D((float)W, (float)H);
		if (FontAtlasTexture)
		{
			Brush.SetResourceObject(FontAtlasTexture);
			// solid-white 4x4 texel block at (234,104) — MCHudWidget.cpp:313-325
			Brush.SetUVRegion(FBox2f(FVector2f(234.0f / 512.0f, 104.0f / 1024.0f),
				FVector2f(238.0f / 512.0f, 108.0f / 1024.0f)));
		}
		const FPaintGeometry Geo(FVector2f((float)X * SS, (float)Y * SS), FVector2f((float)W * SS, (float)H * SS), 1.0f);
		FSlateDrawElement::MakeBox(OutDrawElements, InLayer ? InLayer : LayerId, Geo, &Brush, ESlateDrawEffect::None, FLinearColor(Color));
	};

	auto DrawText = [&](const TCHAR* Str, int32 X, int32 Y, FColor Color, int32 InLayer = 0)
	{
		// P5INV diag: throttled glyph-lookup dump.
		static int32 ScrDbgTexts = 0;
		if (GMCScr.Kind != MC_SCR_CLOSED && (++ScrDbgTexts % 300) == 0)
		{
			const FCGFontGlyph* G0 = GFontFindGlyph((uint16)Str[0]);
			UE_LOG(LogMCUnreal, Log, TEXT("MCScreen dbg: DrawText '%s' at (%d,%d) font=%s firstGlyph=%s"),
				Str, X, Y, FontAtlasTexture ? TEXT("Y") : TEXT("N"),
				G0 ? *FString::Printf(TEXT("kind=%d W=%d adv=%d top=%d uv=(%.4f,%.4f)-(%.4f,%.4f)"),
					(int32)G0->Kind, G0->W, G0->Advance, G0->Top, G0->U0, G0->V0, G0->U1, G0->V1)
				: TEXT("null"));
		}
		if (!FontAtlasTexture) return;
		int32 MX = X;
		for (const TCHAR* P = Str; *P; ++P)
		{
			const FCGFontGlyph* G = GFontFindGlyph((uint16)*P);
			if (!G) G = &GFontGlyphs[0x5F];
			if (G->Kind != FONT_GLYPH_SPACE && G->W > 0)
			{
				FSlateBrush Brush;
				Brush.SetResourceObject(FontAtlasTexture);
				Brush.ImageSize = FVector2D((float)G->W, (float)G->H);
				Brush.SetUVRegion(FBox2f(FVector2f(G->U0, G->V0), FVector2f(G->U1, G->V1)));
				const FPaintGeometry Geo(FVector2f((float)MX * SS, (float)(Y + G->Top) * SS),
					FVector2f((float)G->W * SS, (float)G->H * SS), 1.0f);
				FSlateDrawElement::MakeBox(OutDrawElements, InLayer ? InLayer : LayerId, Geo, &Brush, ESlateDrawEffect::None,
					FLinearColor(Color));
			}
			MX += G->Advance;
		}
	};

	// Q101: the old hand-drawn DrawItemIcon (mcitems_scr icon + hsv durability bar + mcfont_scr
	// count) is gone — slot items, decorations and the carried stack go through FMCGuiList
	// (L.Item with the HUD's MCItemViewId + MCItemDecor_Draw, MCItemDecor.h:85-87) below.

	// 1. Screen.extractTransparentBackground (Screen.java:502-504): fillGradient(0, 0, width,
	// height, -1072689136, -804253680) — vertical gradient, top -> bottom over the whole window.
	// FMCGuiList::InGameBackground is that exact call (MCGuiOps.h:64). Painted below the bg
	// batches: LayerId+1 puts it over the old dim layer, the reassign lifts everything after.
	{
		const FMCGuiScale GS = MCGui_Scale(FB, WinPx);
		FMCGuiList L = MCGui_List();
		L.InGameBackground(GuiW, GuiH);
		LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId + 1) + 1; // the panels go on a layer of their own: within one layer Slate may reorder by texture
	}

	// CONT3: mccont3.png full-sprite + partial-blit helpers (same math as DrawSpr /
	// DrawSprSrc but against Cont3AtlasTexture, LayerId+1 over the bg batch). Q78: defined
	// before section 2 so the enchant bg pass can draw the empty lapis slot icon.
	auto DrawC3 = [&](EMCCont3Sprite Spr, int32 X, int32 Y, int32 W, int32 H)
	{
		if (!Cont3AtlasTexture) return;
		const FCCont3Sprite* Sp = GCont3SpriteFor(Spr);
		if (!Sp) return;
		FSlateBrush Brush;
		Brush.SetResourceObject(Cont3AtlasTexture);
		Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
		Brush.SetUVRegion(FBox2f(FVector2f(Sp->U0, Sp->V0), FVector2f(Sp->U1, Sp->V1)));
		const FPaintGeometry Geo(FVector2f((float)X * SS, (float)Y * SS), FVector2f((float)W * SS, (float)H * SS), 1.0f);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, Geo, &Brush, ESlateDrawEffect::None, FLinearColor::White);
	};

	auto DrawC3Src = [&](EMCCont3Sprite Spr, int32 SrcX, int32 SrcY, int32 SrcW, int32 SrcH,
		int32 DX, int32 DY, int32 DW, int32 DH)
	{
		if (!Cont3AtlasTexture || SrcW <= 0 || SrcH <= 0 || DW <= 0 || DH <= 0) return;
		const FCCont3Sprite* Sp = GCont3SpriteFor(Spr);
		if (!Sp) return;
		const float SU = (Sp->U1 - Sp->U0) / (float)Sp->W;
		const float SV = (Sp->V1 - Sp->V0) / (float)Sp->H;
		FSlateBrush Brush;
		Brush.SetResourceObject(Cont3AtlasTexture);
		Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
		Brush.SetUVRegion(FBox2f(
			FVector2f(Sp->U0 + SrcX * SU, Sp->V0 + SrcY * SV),
			FVector2f(Sp->U0 + (SrcX + SrcW) * SU, Sp->V0 + (SrcY + SrcH) * SV)));
		const FPaintGeometry Geo(FVector2f((float)DX * SS, (float)DY * SS), FVector2f((float)DW * SS, (float)DH * SS), 1.0f);
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, Geo, &Brush, ESlateDrawEffect::None, FLinearColor::White);
	};

	// 2. background
	if (bInv && !bCreativeInv) // Q134: creative draws its own 195x136 tab background in Creative.Draw (CMIS:783)
	{
		DrawSpr(GContainerSpriteFor(MC_CSPR_INV_BG), Left, Top, 176, 166); // InventoryScreen.java:73-79
	}
	else if (bC2)
	{
		// Q84: furnace + brewing draw through the finished structs (MCMachineScreens.h) — the
		// struct Draw blits textures/gui/container/{furnace,brewing_stand}.png (GUI atlas key,
		// build_gui_atlas.py packs gui textures under 'textures/'+path) plus the flame/arrow/
		// bubble widgets (AbstractFurnaceScreen.java:44-64, BrewingStandScreen.java:35-60).
		// Data slots per Java menu order: AbstractFurnaceMenu.java:148-166 (0 burnRemaining,
		// 1 burnDuration, 2 cookProgress, 3 cookDuration); BrewingStandMenu.java:118-131
		// (0 brewingTicks, 1 fuel, 2 totalTicks, 3 totalFuel). Delivered by 0x14 -> ContainerData.
		if ((GMCScr.Kind == MC_SCR_FURNACE || GMCScr.Kind == MC_SCR_BREWING) && MCGui_Load())
		{
			const FMCGuiScale GS = MCGui_Scale(FB, WinPx);
			FMCGuiList L = MCGui_List();
			const TMap<int32, int16>* C2Data = GMCScr.ContainerData.Find(GMCScr.ContainerId);
			auto C2D = [C2Data](int32 Id) -> int32 { const int16* V = C2Data ? C2Data->Find(Id) : nullptr; return V ? (int32)*V : 0; };
			if (GMCScr.Kind == MC_SCR_FURNACE)
			{
				// Constructor sprites: FurnaceScreen.java:14-16 (furnace.png + lit/burn progress).
				FMCAbstractFurnaceScreen Furn;
				Furn.Texture = TEXT("textures/gui/container/furnace.png");
				Furn.LitSprite = TEXT("container/furnace/lit_progress");
				Furn.BurnSprite = TEXT("container/furnace/burn_progress");
				Furn.DataLitTicks = C2D(0);
				Furn.DataLitDuration = C2D(1);
				Furn.DataBurnCurrent = C2D(2);
				Furn.DataBurnTotal = C2D(3);
				Furn.Draw(L, Left, Top);
			}
			else // MC_SCR_BREWING
			{
				FMCBrewingStandScreen Brew;
				Brew.BrewingTicks = C2D(0);
				Brew.Fuel = C2D(1);
				Brew.TotalBrewingTicks = C2D(2);
				Brew.TotalFuel = C2D(3);
				Brew.Draw(L, Left, Top);
			}
			LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
		}
		else if (Cont2AtlasTexture)
		{
			// CONT2: single-texture container bg (jar textures/gui/container/*.png, 256x256 sheet
			// with the 176x166 widget at 0,0; Tools/cont2_build.py SPRITES cites). Crafting table
			// keeps the mccont2 bg (no finished struct); furnace/brewing fall back here when the
			// GUI atlas is not loaded.
			const EMCCont2Sprite BgOf = (GMCScr.Kind == MC_SCR_FURNACE) ? MC_C2SPR_FURN_BG
				: (GMCScr.Kind == MC_SCR_CRAFTING) ? MC_C2SPR_CRAFT_BG : MC_C2SPR_BREW_BG;
			const FCCont2Sprite* Sp = GCont2SpriteFor(BgOf);
			FSlateBrush Brush;
			Brush.SetResourceObject(Cont2AtlasTexture);
			Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
			Brush.SetUVRegion(FBox2f(FVector2f(Sp->U0, Sp->V0), FVector2f(Sp->U1, Sp->V1)));
			const FPaintGeometry Geo(FVector2f((float)Left * SS, (float)Top * SS), FVector2f(176.f * SS, 166.f * SS), 1.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None, FLinearColor::White);
		}
	}
	else if (bC3)
	{
		// Q78: anvil + enchanting table draw through the finished structs (FMCAnvilScreen /
		// FMCEnchantScreen) at the bg point — vanilla draws bg + widgets BEFORE slots
		// (AbstractContainerScreen.java:186-195 extractContents: renderables -> labels ->
		// extractSlots; Screen.java:118-124 extractBackground first). MCGui_Paint ops land
		// at LayerId+1, the same layer the slot items below use, added later -> items on top.
		// Q80: stonecutter + loom joined the same path (FMCStonecutterScreen / FMCLoomScreen).
		// Q84: dispenser/shulker/hopper/crafter/grindstone/smithing/cartography + blast furnace/
		// smoker joined (MCMachineScreens.h / MCSmallScreens.h structs).
		if ((GMCScr.Kind == MC_SCR_ANVIL || GMCScr.Kind == MC_SCR_ENCHANT
			|| GMCScr.Kind == MC_SCR_STONECUTTER || GMCScr.Kind == MC_SCR_LOOM
			|| GMCScr.Kind == MC_SCR_BEACON || GMCScr.Kind == MC_SCR_MERCHANT
			|| GMCScr.Kind == MC_SCR_DISPENSER || GMCScr.Kind == MC_SCR_SHULKER
			|| GMCScr.Kind == MC_SCR_HOPPER || GMCScr.Kind == MC_SCR_CRAFTER
			|| GMCScr.Kind == MC_SCR_GRINDSTONE || GMCScr.Kind == MC_SCR_SMITHING
			|| GMCScr.Kind == MC_SCR_CARTOGRAPHY || GMCScr.Kind == MC_SCR_BLAST_FURNACE
			|| GMCScr.Kind == MC_SCR_SMOKER) && MCGui_Load())
		{
			const FMCGuiScale GS = MCGui_Scale(FB, WinPx); // same S/GuiW/PerPx as the widget's S/SS
			FMCGuiList L = MCGui_List();
			if (GMCScr.Kind == MC_SCR_ANVIL)
			{
				// Cost = data slot 0 (AnvilMenu.java:32 field, :52 addDataSlot); slots 0/1/2 =
				// left/right/result (AnvilScreen.java:45,85,107,113).
				const TMap<int32, int16>* AnvilData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				const int32 AnvilCost = AnvilData ? (int32)AnvilData->FindRef(0) : 0;
				FMCHudState::FSlot* AnvilSlot0 = MCScreen_GetSlot(0);
				FMCHudState::FSlot* AnvilSlot1 = MCScreen_GetSlot(1);
				FMCHudState::FSlot* AnvilSlot2 = MCScreen_GetSlot(2);
				const UMCConnection* ConnRaw = Connection.Get();
				const bool bCreative = (ConnRaw != nullptr && ConnRaw->JoinGameGameType == MC264::GT_CREATIVE);
				FMCAnvilScreen Anvil;
				Anvil.Cost = AnvilCost;
				Anvil.PlayerLevel = GMCHudState.XpLevel;   // 0x6A level
				Anvil.bCreative = bCreative;
				Anvil.bHasLeft = (AnvilSlot0 != nullptr && AnvilSlot0->Count > 0);
				Anvil.bHasRight = (AnvilSlot1 != nullptr && AnvilSlot1->Count > 0);
				Anvil.bHasResult = (AnvilSlot2 != nullptr && AnvilSlot2->Count > 0);
				Anvil.bCanPickup = FMCAnvilScreen::MayPickup(AnvilCost, GMCHudState.XpLevel, bCreative); // AnvilMenu.java:69-71
				Anvil.Name = GMCScr.AnvilRenameText;      // EditBox value (AnvilScreen.java:36-43)
				Anvil.Draw(L, Left, Top, [](const FString& Key) { return MCLang(*Key); }); // MCLang(const TCHAR*) MCTooltip.h:27
				{ FMCEditBox& B = GMCScr.AnvilBox; B.X = Left + 62; B.Y = Top + 24; B.W = 103; B.H = 12; B.Width = [](const FString& T) { return MCGui_Width(MCPlainText(T)); }; B.Draw(L, FPlatformTime::Seconds() * 1000.0); if ((int32)GMCScr.CursorGuiX >= B.X && (int32)GMCScr.CursorGuiX < B.X + B.W && (int32)GMCScr.CursorGuiY >= B.Y && (int32)GMCScr.CursorGuiY < B.Y + B.H) MCGui_RequestCursor(B.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); } // AnvilScreen.java:36; EditBox.java:486-487: hovered -> IBEAM when editable, NOT_ALLOWED otherwise (name box editable by default)
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_ENCHANT)
			{
				MCScreen_FillEnchant(GMCScr.Enchant, Connection.Get()); // refresh data slots for this paint
				GMCScr.Enchant.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);
				// Empty lapis slot icon: Slot.getNoItemIcon = container/slot/lapis_lazuli
				// (EnchantmentMenu.java:33,68-70), 16x16 at the slot pos (35,47) (EnchantmentMenu.java:61,
				// blitted at itemX/itemY in SlotWidget.java:75-77); GUI-atlas sprite, not the mccont3 sheet.
				FMCHudState::FSlot* LapisSlot = MCScreen_GetSlot(1);
				if (LapisSlot && LapisSlot->Count <= 0)
					L.Sprite(TEXT("container/slot/lapis_lazuli"), Left + 35, Top + 47, 16, 16);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
				// Q226: the 3D book of extractBackground (ES:96 -> extractBook ES:100-109, GuiBookModelRenderer.java),
				// drawn like the smithing armour stand (SM:136-140): portrait texture over the bg, at ++LayerId, under
				// the slot list painted at LayerId + 1 below. Rect (left+14, top+14) 38x31 gui px (ES:104-107), scale 40 (ES:108).
				if (UTexture2D* BookTex = GMCScr.Enchant.DrawBook(Left, Top, S, GScrPartial))
				{
					FSlateBrush BookBrush;
					BookBrush.SetResourceObject(BookTex);
					BookBrush.ImageSize = FVector2D(38.f * S, 31.f * S); // the picture is (X1-X0) * guiScale wide (MCPortrait.cpp:48)
					const FPaintGeometry BookGeo(FVector2f((float)(Left + 14) * SS, (float)(Top + 14) * SS),
						FVector2f(38.f * SS, 31.f * SS), 1.0f);
					FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, BookGeo, &BookBrush, ESlateDrawEffect::None, FLinearColor::White);
				}
				// Q445: ES:146-154 tickTooltipAndActiveState setTooltip on the three EnchantmentOptionButton widgets —
				// also an inactive one (ES:150-151, active is a separate line); AW:73-75 shows a widget tooltip while
				// hovered, and unlike the slot tooltips (SlotWidget.java:109) there is no carried-item gate here.
				const int32 EnchHover = GMCScr.Enchant.ButtonAt(Left, Top, (double)GMCScr.CursorGuiX, (double)GMCScr.CursorGuiY);
				if (EnchHover >= 0)
				{
					// handleCursor (AB:34, AW:77-81): EnchantmentOptionButton extends Button; active = costs[i] > 0 && (goldCount >= i+1 && experienceLevel >= costs[i] || hasInfiniteMaterials) (ES:151-152) -> hand, else not allowed.
					const bool bEnchActive = GMCScr.Enchant.Costs[EnchHover] > 0 && ((GMCScr.Enchant.Lapis >= EnchHover + 1 && GMCScr.Enchant.PlayerLevel >= GMCScr.Enchant.Costs[EnchHover]) || GMCScr.Enchant.bCreative);
					MCGui_RequestCursor(bEnchActive ? EMCCursor::PointingHand : EMCCursor::NotAllowed);
					auto EnchName = [](int32 Id, int32 Level) -> FString
					{
						// Enchantment.getFullname (Enchantment.java:173-186), as the item tooltip's enchantment lines
						// (MCItemTooltip.cpp:230-260): registry name -> "enchantment.<ns>.<path>" lang key, then
						// " " + enchantment.level.N unless level 1 of a max-level-1 enchantment (Enchantment.java:181-183).
						const FString Full = GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(TEXT("minecraft:enchantment"), Id) : FString(); // MCEntityStore.h:143
						if (Full.IsEmpty()) return FString(); if (MCReg_Find(TEXT("enchantment"), Full)) return MCTextString(MCReg_EnchantName(Id, Level)); // description and max_level of a data pack
						FString Name = MCLang(*(FString(TEXT("enchantment.")) + (Full.Contains(TEXT(":")) ? Full : TEXT("minecraft:") + Full).Replace(TEXT(":"), TEXT(".")).Replace(TEXT("/"), TEXT("."))));
						const bool bMaxOne = MCReg_EnchantMax(Full) == 1; // by name: the server orders the registry
						if (Level != 1 || !bMaxOne) Name += TEXT(" ") + MCLang(*FString::Printf(TEXT("enchantment.level.%d"), Level));
						return Name;
					};
					TArray<FMCRichText> EnchRaw;
					GMCScr.Enchant.Tooltip(EnchHover, EnchName, EnchRaw); // ES:150 Tooltip.create(EMPTY) when no clue, else ES:166-198 getTooltip
					TArray<FMCRichText> EnchLines;
					for (const FMCRichText& EnchLine : EnchRaw)
					{
						TArray<FMCRichText> EnchOut;
						MCGui_SplitLine(EnchLine, 170, EnchOut); // Tooltip.splitTooltip (Tooltip.java:142-144), 170 = MAX_WIDTH (Tooltip.java:22)
						EnchLines.Append(EnchOut);
					}
					FMCGuiList EnchTip; EnchTip.Width = L.Width; // over the book picture, like the loom tooltip below
					MCTooltip_Draw(EnchTip, GMCScr.LastGuiW, GMCScr.LastGuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, EnchLines, FString(), 0); // Tooltip.create(message): title null, extraSpaceAfterTitle false (Tooltip.java:35-37,59-61,92-99)
					if (EnchLines.Num() && EnchTip.Ops.Num()) LayerId = MCGui_Paint(EnchTip, GS, OutDrawElements, LayerId);
				}
			}
			else if (GMCScr.Kind == MC_SCR_STONECUTTER)
			{
				// Q103: recipe list from the synced update_recipes packet (FMCRecipeSync) replaces
				// the old static GStonecutterRecipes approximation. Rebuild when the input item or
				// the synced list changes = StonecutterMenu.slotsChanged/setupRecipeList
				// (StonecutterMenu.java:128-145); a new list resets the scroll (SS:135-142 fresh
				// layout per input change). Input slot 0 (SM:60); selected index = data slot 0 (SM:89-91).
				static int32 LastInputItemId = -2;
				static int32 LastRecipeGen = -1;
				const FMCHudState::FSlot* ScInput = MCScreen_GetSlot(0);
				const int32 ScInputId = (ScInput != nullptr && ScInput->Count > 0) ? ScInput->ItemId : -1;
				const int32 RecipeGen = FMCRecipeSync::SyncGeneration();
				if (ScInputId != LastInputItemId || RecipeGen != LastRecipeGen)
				{
					LastInputItemId = ScInputId;
					LastRecipeGen = RecipeGen;
					GMCScr.Stonecutter.ResultItemIds = FMCRecipeSync::StonecutterFor(ScInputId);
					GMCScr.Stonecutter.ScrollAmount = 0;
					GMCScr.Stonecutter.bScrolling = false;
				}
				const TMap<int32, int16>* ScData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				const int16* ScRaw = ScData ? ScData->Find(0) : nullptr;
				GMCScr.Stonecutter.SelectedIndex = ScRaw ? (int32)*ScRaw : -1; // getSelectedRecipeIndex, -1 = none (SM:89-91)
				GMCScr.Stonecutter.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_BEACON)
			{
				// Q82: beacon draws through FMCBeaconScreen::Draw (BeaconScreen.java:242-256
				// extractContents — beacon.png bg blit, tier/upgrade/confirm/cancel buttons,
				// centred primary/secondary labels, deco payment items, hover tooltips).
				MCScreen_FillBeacon();
				GMCScr.Beacon.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY,
					[](const FString& Key) { return MCLang(*Key); },
					[](const FString& Name) { return MCScrC3_ItemId(*Name); });
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_MERCHANT)
			{
				// Q82: merchant draws through FMCMerchantScreen::Draw (MerchantScreen.java
				// :1609-1936 — villager.png bg, trade rows + arrows/discount/out-of-stock,
				// scroller, title, XP bar).
				MCScreen_FillMerchant();
				GMCScr.Merchant.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY,
					MCPlainText(GMCScr.Title), [](const FString& Key) { return MCLang(*Key); });
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_DISPENSER)
			{
				// Q84: DispenserScreen.java:14-19 — dispenser.png bg blit, no widgets (slots only).
				FMCDispenserScreen Disp;
				Disp.Draw(L, Left, Top);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_SHULKER)
			{
				// Q84: ShulkerBoxScreen.java:14-19 — shulker_box.png 176x167 bg blit, no widgets.
				FMCShulkerBoxScreen Shul;
				Shul.Draw(L, Left, Top);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_HOPPER)
			{
				// Q84: HopperScreen.java:14-19 — hopper.png 176x133 bg blit, no widgets.
				FMCHopperScreen Hopp;
				Hopp.Draw(L, Left, Top);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_CRAFTER)
			{
				// Q84: CrafterScreen.java:1371-1466 — crafter.png bg, redstone indicator 16x16 at
				// (xo+97,yo+35) ON when data slot 9 (CrafterMenu.java:67 addDataSlot powered),
				// disabled-slot overlays 18x18 over grid slots with data 0-8 == 1 (CrafterMenu.java:52,63).
				FMCCrafterScreen Crafter;
				Crafter.Data.SetNum(10);
				const TMap<int32, int16>* CfData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				for (int32 i = 0; i < 10; ++i)
					Crafter.Data[i] = CfData ? (int32)CfData->FindRef(i) : 0;
				Crafter.Draw(L, Left, Top);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_GRINDSTONE)
			{
				// Q84: GrindstoneScreen.java:19-27 — grindstone.png bg + error icon 28x21 at
				// (xo+92,yo+31) when (slot(0)||slot(1)) has an item and slot(2) does not (GS:24-25).
				FMCGrindstoneScreen Grind;
				FMCHudState::FSlot* Gr0 = MCScreen_GetSlot(0);
				FMCHudState::FSlot* Gr1 = MCScreen_GetSlot(1);
				FMCHudState::FSlot* Gr2 = MCScreen_GetSlot(2);
				Grind.bHasSlot0 = (Gr0 != nullptr && Gr0->Count > 0);
				Grind.bHasSlot1 = (Gr1 != nullptr && Gr1->Count > 0);
				Grind.bHasResult = (Gr2 != nullptr && Gr2->Count > 0);
				Grind.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, 0, GScrPartial);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_SMITHING)
			{
				// Q84: SmithingScreen.java:130-141 extractBackground — smithing.png bg, recipe error
				// icon (SM:189-194; data slot 0 = hasRecipeError, SmithingMenu.java:50,202-204),
				// cycling template/base/additional icons (CSB:35-53; tick state advanced at 20 Hz in
				// NativeTick -> GMCScr.Smithing). Partial = the 20 Hz cooldown remainder (CSB:47-52).
				FMCSmithingScreen& Smith = GMCScr.Smithing;
				const TMap<int32, int16>* SmData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				Smith.bRecipeError = (SmData != nullptr && SmData->FindRef(0) != 0); // SM:191 recipeHasError
				FMCHudState::FSlot* Sm0 = MCScreen_GetSlot(0);
				FMCHudState::FSlot* Sm1 = MCScreen_GetSlot(1);
				FMCHudState::FSlot* Sm2 = MCScreen_GetSlot(2);
				Smith.bSlot0HasItem = (Sm0 != nullptr && Sm0->Count > 0); // CSB:37 slot.hasItem()
				Smith.bSlot1HasItem = (Sm1 != nullptr && Sm1->Count > 0);
				Smith.bSlot2HasItem = (Sm2 != nullptr && Sm2->Count > 0);
				Smith.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, 0, GScrPartial);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
				// Q211: the armour stand picture, SM:136-140: graphics.entity(armorStandPreview, 25.0F, ARMOR_STAND_TRANSLATION,
				// ARMOR_STAND_ANGLE, null, Left + 121, Top + 20, Left + 161, Top + 80) (rect SM:55-58), drawn inside
				// extractBackground — over the bg + cycling icons above, under the slot list painted at LayerId + 1 below,
				// the vanilla order. State: entityType ARMOR_STAND (SM:68), showBasePlate false / showArms true (SM:69-70),
				// xRot 25 (SM:71), bodyRot 210 (SM:72); lightCoords 15728880 = block light 15 / sky light 15 (GG:1021),
				// the same full bright Light (240,240) as the mount portrait.
				FMCHudState::FSlot* Sm3 = MCScreen_GetSlot(3); // slot 3 = result (SMN:61); SM:77,145-146 updateArmorStandPreview(menu.getSlot(3).getItem())
				Smith.Preview.UpdateFromItem((Sm3 != nullptr && Sm3->Count > 0 && Sm3->ItemId > 0) ? Sm3->ItemId : -1); // SM:150-187
				static TUniquePtr<FMCLivingVisual> GSmithStandVis; // "minecraft:armor_stand" visual (MCEntityRender.cpp:93-99, bMob false)
				if (!GSmithStandVis) GSmithStandVis = FMCLivingVisual::Create(TEXT("minecraft:armor_stand"));
				if (GSmithStandVis)
				{
					FMCEntityRecord SRec; // synthetic record: nothing on the wire feeds the preview stand
					FMCMetaValue SFlags; SFlags.IntVal = 12; // showArms bit 4 (SM:70) | no base plate bit 8 (SM:69) -> (F & 8) == 0 (MCEntityRender.cpp:203-206)
					SRec.Metadata.Add(MCKey::ArmorStand::DATA_CLIENT_FLAGS, SFlags);
					if (Sm3 != nullptr && Sm3->Count > 0 && Sm3->ItemId > 0)
					{
						SRec.Equip[Smith.Preview.EquipIdx].ItemId = Sm3->ItemId; // SM:163-181: the piece lands in the slot its Equippable.slot() names
						SRec.Equip[Smith.Preview.EquipIdx].Count = Sm3->Count;
					}
					GSmithStandVis->Tick(SRec); // armor stand branch (MCEntityRender.cpp:146): Body = Head = YRot = 0, the render state rotation comes from PortraitRot
					const FMCArmorStandPreview SP = Smith.GetArmorStandPreview(Left, Top); // SM:136-139 rect, SM:52-56 pose values
					float SRot[3] = { Smith.Preview.BodyRot, 0.0F, Smith.Preview.XRot }; // render state bodyRot/xRot (SM:71-72), yRot default 0
					FMCLivingVisual* SVis = GSmithStandVis.Get();
					GPortraitSmithing.TexName = TEXT("mcsmitport");
					// Tick = slot 3 stack hash: vanilla re-runs updateArmorStandPreview on slotChanged (SM:143-148).
					// ZRad PI / XRad 25 deg = ARMOR_STAND_ANGLE qz(PI)*qx(25 deg), X first (SM:53); Translation.Y = 1 (SM:52).
					if (UTexture2D* STex = GPortraitSmithing.UpdateFixedPose(SP.X0, SP.Y0, SP.X1, SP.Y1, SP.Scale,
						(float)Smith.Preview.Translation.Y, FMath::DegreesToRadians(180.0F), FMath::DegreesToRadians(25.0F), // ARMOR_STAND_TRANSLATION (SM:52), ARMOR_STAND_ANGLE (SM:53)
						(double)S, (uint32)(Sm3 ? Sm3->ItemId * 131 + Sm3->Count : -1), SRot,
						[SVis](const FMCPose& Outer, const float* Rot, FMCItemMeshes& Out) { return SVis->EmitTo(Outer, 1.0f, FVector2D(240, 240), Out, Rot); }))
					{
						FSlateBrush SBrush;
						SBrush.SetResourceObject(STex);
						SBrush.ImageSize = FVector2D((float)GPortraitSmithing.W, (float)GPortraitSmithing.H);
						const FPaintGeometry SGeo(FVector2f((float)SP.X0 * SS, (float)SP.Y0 * SS),
							FVector2f((float)(SP.X1 - SP.X0) * SS, (float)(SP.Y1 - SP.Y0) * SS), 1.0f);
						FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, SGeo, &SBrush, ESlateDrawEffect::None, FLinearColor::White);
					}
				}
			}
			else if (GMCScr.Kind == MC_SCR_CARTOGRAPHY)
			{
				// Q84: CartographyTableScreen.java:34-67 — cartography_table.png bg + map sprites
				// (CS:69-97). Additional-item flags from slot 1 (CS:39-42: map/paper/glass pane).
				// Q320 entry 3: MAP_ID is on the wire — slot Ext.MapId from the map_id component
				// (MCConnection.cpp:2216, default -1 MCHudState.h:66); CS:44 map.get(MAP_ID) != null.
				// mapData = MCMap_Find(mapId) (CS:48-49 MapItem.getSavedData); locked/scale from FMCMap
				// (CS:50 mapData.locked, CS:57 mapData.scale >= 4).
				FMCCartographyTableScreen Carto;
				FMCHudState::FSlot* Ct0 = MCScreen_GetSlot(0);
				FMCHudState::FSlot* Ct1 = MCScreen_GetSlot(1);
				const int32 CtMapId = MCScrC3_ItemId(TEXT("map"));
				const int32 CtPaperId = MCScrC3_ItemId(TEXT("paper"));
				const int32 CtPaneId = MCScrC3_ItemId(TEXT("glass_pane"));
				const int32 CtId1 = (Ct1 != nullptr && Ct1->Count > 0) ? Ct1->ItemId : -1;
				Carto.bIsScaling = (CtId1 == CtPaperId);    // CS:41
				Carto.bIsDuplication = (CtId1 == CtMapId);  // CS:40
				Carto.bIsLocking = (CtId1 == CtPaneId);     // CS:42
				const bool bCtHasItem0 = (Ct0 != nullptr && Ct0->Count > 0);
				Carto.MapId = bCtHasItem0 ? Ct0->Ext.MapId : -1;   // CS:43-44: the slot-0 MAP_ID component
				Carto.bHasMapId = (Carto.MapId >= 0);              // CS:47 mapId != null
				const FMCMap* CtMapData = (Carto.MapId >= 0) ? MCMap_Find(Carto.MapId) : nullptr; // CS:48-49 getSavedData != null
				Carto.bHasMapData = (CtMapData != nullptr);
				Carto.bMapDataLocked = (CtMapData != nullptr) && CtMapData->bLocked;  // CS:50 mapData.locked
				Carto.bMapScaleGe4 = (CtMapData != nullptr) && CtMapData->Scale >= 4; // CS:57 mapData.scale >= 4
				// CS:57 !map.is(ItemTags.EXTENDABLE_MAPS): the tag holds FILLED_MAP only (VanillaItemTagsProvider.java:206),
				// so "not extendable" = the slot-0 item name is not "filled_map".
				FString CtName0;
				if (bCtHasItem0 && Ct0->ItemId >= 0 && Ct0->ItemId < (int32)MCItemIcons::GItemCount)
					CtName0 = UTF8_TO_TCHAR(MCItemIcons::GItemNames[Ct0->ItemId]);
				Carto.bMapNotExtendable = (CtName0 != TEXT("filled_map"));
				Carto.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, 0, GScrPartial);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else if (GMCScr.Kind == MC_SCR_BLAST_FURNACE || GMCScr.Kind == MC_SCR_SMOKER)
			{
				// Q84: same AbstractFurnaceScreen flame math (AbstractFurnaceScreen.java:47-64) with
				// the blast furnace / smoker constructor sprites (BlastFurnaceScreen.java:12-16,
				// SmokerScreen.java:12-16); data slots AbstractFurnaceMenu.java:148-166.
				FMCAbstractFurnaceScreen Furn;
				const bool bBlast = (GMCScr.Kind == MC_SCR_BLAST_FURNACE);
				Furn.Texture = bBlast ? TEXT("textures/gui/container/blast_furnace.png") : TEXT("textures/gui/container/smoker.png");
				Furn.LitSprite = bBlast ? TEXT("container/blast_furnace/lit_progress") : TEXT("container/smoker/lit_progress");
				Furn.BurnSprite = bBlast ? TEXT("container/blast_furnace/burn_progress") : TEXT("container/smoker/burn_progress");
				const TMap<int32, int16>* BfData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				auto BfD = [BfData](int32 Id) -> int32 { const int16* V = BfData ? BfData->Find(Id) : nullptr; return V ? (int32)*V : 0; };
				Furn.DataLitTicks = BfD(0);
				Furn.DataLitDuration = BfD(1);
				Furn.DataBurnCurrent = BfD(2);
				Furn.DataBurnTotal = BfD(3);
				Furn.Draw(L, Left, Top);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			}
			else // MC_SCR_LOOM
			{
				// Q103: pattern list from the pattern-slot item — LoomMenu.getSelectablePatterns
				// (LoomMenu.java:135-142): empty slot → the 32 no_item_required tag-order names
				// (FMCRecipeSync jar table); a pattern item → its single PROVIDES_BANNER_PATTERNS
				// pattern. List only exists when banner AND dye are filled (LoomMenu.slotsChanged
				// :153,191-195 → List.of()). Rebuild + scroll reset when the list changes.
				// Sprite ids "entity/banner/<asset>" per Sheets.getBannerSprite (Sheets.java:132-134).
				static int32 LastPatternItemId = -2;
				static int32 LastFillKey = -1;
				static int32 LastPatternGen = -1;
				FMCHudState::FSlot* LmBanner = MCScreen_GetSlot(0);    // LM:64 banner slot
				FMCHudState::FSlot* LmDye = MCScreen_GetSlot(1);       // LM:70 dye slot
				FMCHudState::FSlot* LmPattern = MCScreen_GetSlot(2);   // LM:76 pattern slot
				GMCScr.Loom.bBannerFilled = (LmBanner != nullptr && LmBanner->Count > 0);    // LS:102-104
				GMCScr.Loom.bDyeFilled = (LmDye != nullptr && LmDye->Count > 0);             // LS:106-108
				GMCScr.Loom.bPatternFilled = (LmPattern != nullptr && LmPattern->Count > 0); // LS:110-112
				const int32 LmPatternId = (LmPattern != nullptr && LmPattern->Count > 0) ? LmPattern->ItemId : -1;
				const int32 LmFillKey = (GMCScr.Loom.bBannerFilled ? 1 : 0) | (GMCScr.Loom.bDyeFilled ? 2 : 0);
				const int32 PatternGen = FMCRecipeSync::SyncGeneration() * 31 + (LmPatternId > 0 ? (int32)FCrc::MemCrc32(LmPattern->Ext.Patch.GetData(), LmPattern->Ext.Patch.Num()) : 0);
				if (LmPatternId != LastPatternItemId || LmFillKey != LastFillKey || PatternGen != LastPatternGen)
				{
					LastPatternItemId = LmPatternId;
					LastFillKey = LmFillKey;
					LastPatternGen = PatternGen;
					GMCScr.Loom.PatternSprites.Reset();
					if (LmFillKey == 3) // LoomMenu.java:153 — patterns only with banner AND dye
						for (const FString& PName : FMCRecipeSync::LoomPatternsFor(LmPatternId, LmPatternId > 0 ? &LmPattern->Ext.Patch : nullptr))
							GMCScr.Loom.PatternSprites.Add(FString::Printf(TEXT("entity/banner/%s"), *PName));
					// LS:153-185 initPatterns: the scroll is kept across a rebuild (patternScrollAmount refreshed from the
					// area while showingPatterns, LS:155-157,184) and the new area clamps it (setScrollAmount LS:183,
					// ASA:66-68); a new screen starts at 0, reset at open (MCScreen.cpp:1178). ScrollAmount is pixels.
					{
						const int32 LmRows = (GMCScr.Loom.PatternSprites.Num() + 3) / 4; // 4 columns (LS:50,164)
						const int32 LmMax = FMath::Max(0, LmRows * 14 - 56); // ASA:83-85, content height rows*14 (GL:88)
						if (LmRows > 0) GMCScr.Loom.ScrollAmount = FMath::Clamp(GMCScr.Loom.ScrollAmount, 0.0, (double)LmMax); // LS:154-157: kept while no patterns are shown
					}
					GMCScr.Loom.bScrolling = false;
				}
				const TMap<int32, int16>* LmData = GMCScr.ContainerData.Find(GMCScr.ContainerId);
				const int16* LmRaw = LmData ? LmData->Find(0) : nullptr;
				GMCScr.Loom.SelectedIndex = LmRaw ? (int32)*LmRaw : -1; // getSelectedBannerPatternIndex (LM:202-204)
				// Q320 entry 5: banner_layer IS on the wire (FMCItemValues::BannerPatterns from Ext.Patch,
				// BannerPatternLayers.java:30-32,88-89). containerChanged (LS:124-151): empty result stack ->
				// resultBannerPatterns null (LS:126-127); hasMaxPatterns = banner layers >= 6 (LS:135-136) ->
				// resultBannerPatterns null (LS:137-139). Preview gate LS:114: resultBannerPatterns != null
				// && !hasMaxPatterns && flag != null (the flag is baked in init, LS:78-79).
				UTexture2D* GMCscrLoomBannerFlag(int32 X0, int32 Y0, int32 GuiScale, const TArray<TPair<int32, int32>>& Patterns, int32 BaseDye); // MCLoomScreen.cpp
				int32 GMCscrLoomDyeOf(const FString& Name); // MCLoomScreen.cpp — DyeColor ordinal by name
				FMCItemValues LmBannerVals, LmResultVals;
				const FMCHudState::FSlot* LmResSlot = MCScreen_GetSlot(3); // LM:82 result slot = menu slot 3 (banner 0, dye 1, pattern 2)
				if (LmBanner != nullptr && LmBanner->Count > 0) LmBannerVals.Read(*LmBanner, [](const FNbtTag& T) { return MCHud_Text(T); });
				const bool bLmHasMax = LmBannerVals.bHasBannerPatterns && LmBannerVals.BannerPatterns.Num() >= 6; // LS:135-136 layers().size() >= 6
				if (LmResSlot != nullptr && LmResSlot->Count > 0) LmResultVals.Read(*LmResSlot, [](const FNbtTag& T) { return MCHud_Text(T); });
				GMCScr.Loom.bHasMaxPatterns = bLmHasMax;
				const bool bLmShowPreview = (LmResSlot != nullptr && LmResSlot->Count > 0) && !bLmHasMax; // LS:114,126-139
				GMCScr.Loom.bShowPreview = bLmShowPreview;
				GMCScr.Loom.Draw(L, Left, Top, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);
				LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
				// The 3D flag (LS:118 graphics.bannerPattern) MakeBoxed over the painted GUI like the smithing
				// armour stand. Base colour = BannerItem.getColor (LS:115): the result item name "<color>_banner"
				// (DyeColor.java:23-38 names match the banner items); white default (LS:170 getOrDefault).
				if (bLmShowPreview)
				{
					int32 LmBaseDye = 0; // DyeColor.WHITE (LS:170)
					if (LmResSlot->ItemId >= 0 && LmResSlot->ItemId < (int32)MCItemIcons::GItemCount)
					{
						const FString LmResName(UTF8_TO_TCHAR(MCItemIcons::GItemNames[LmResSlot->ItemId]));
						if (LmResName.EndsWith(TEXT("_banner"))) LmBaseDye = FMath::Max(0, GMCscrLoomDyeOf(LmResName.LeftChop(7))); // "<color>_banner" -> "<color>"
					}
					const TArray<TPair<int32, int32>> LmPatterns = LmResultVals.bHasBannerPatterns ? LmResultVals.BannerPatterns : TArray<TPair<int32, int32>>(); // LS:129 getOrDefault(BANNER_PATTERNS, EMPTY)
					if (UTexture2D* LmFlagTex = GMCscrLoomBannerFlag(Left, Top, S, LmPatterns, LmBaseDye))
					{
						FSlateBrush LmFlagBrush;
						LmFlagBrush.SetResourceObject(LmFlagTex);
						LmFlagBrush.ImageSize = FVector2D(20.f * S, 40.f * S); // the picture is (X1-X0) x guiScale (MCPortrait.cpp:48), as the enchanting book
						const FPaintGeometry LmFlagGeo(FVector2f((float)(Left + 141) * SS, (float)(Top + 8) * SS),
							FVector2f(20.f * SS, 40.f * SS), 1.0f); // x0 = leftPos+141, y0 = topPos+8, 20x40 (LS:116-118)
						FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, LmFlagGeo, &LmFlagBrush, ESlateDrawEffect::None, FLinearColor::White);
					}
				}
				{
					FMCGuiList LmTip; LmTip.Width = L.Width; // the tooltip lies over the flag
					GMCScr.Loom.DrawTooltip(LmTip, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);
					if (LmTip.Ops.Num()) LayerId = MCGui_Paint(LmTip, GS, OutDrawElements, LayerId);
				}
			}
		}
		else if (Cont3AtlasTexture)
		{
			// CONT3: single mccont3.png bg per screen kind (Tools/cont3_build.py crops:
			// beacon/blast_furnace/cartography/crafter/dispenser/grindstone/hopper/loom/
			// shulker/smithing/smoker/stonecutter + villager crop).
			static const EMCCont3Sprite Cont3Bg[15] = {
				MC_C3SPR_SHULKER_BG, MC_C3SPR_HOPPER_BG, MC_C3SPR_DISPENSER_BG, MC_C3SPR_CRAFTER_BG,
				MC_C3SPR_ANVIL_BG, MC_C3SPR_GRINDSTONE_BG, MC_C3SPR_SMITHING_BG, MC_C3SPR_STONECUTTER_BG,
				MC_C3SPR_LOOM_BG, MC_C3SPR_CARTOGRAPHY_BG, MC_C3SPR_ENCHANTING_BG, MC_C3SPR_BEACON_BG,
				MC_C3SPR_BLAST_FURNACE_BG, MC_C3SPR_SMOKER_BG, MC_C3SPR_VILLAGER_BG
			};
			const FCCont3Sprite* Sp = GCont3SpriteFor(Cont3Bg[(uint8)GMCScr.Kind - (uint8)MC_SCR_SHULKER]);
			FSlateBrush Brush;
			Brush.SetResourceObject(Cont3AtlasTexture);
			Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
			Brush.SetUVRegion(FBox2f(FVector2f(Sp->U0, Sp->V0), FVector2f(Sp->U1, Sp->V1)));
			const FPaintGeometry Geo(FVector2f((float)Left * SS, (float)Top * SS),
				FVector2f((float)ImgW * SS, (float)ImgH * SS), 1.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId, Geo, &Brush, ESlateDrawEffect::None, FLinearColor::White);
		}
	}
	else if (bMount)
	{
		// Q86: mount bg through the finished struct — MCMount_Draw blits horse.png/nautilus.png
		// 176x166 from 256x256 at (Left,Top) + chest sprite + saddle/armor backdrops
		// (AbstractMountInventoryScreen.java:24-46). Same MCGui path as the bC2/bC3 structs.
		if (MCGui_Load())
		{
			const FMCGuiScale GS = MCGui_Scale(FB, WinPx);
			FMCGuiList L = MCGui_List();
			MCMount_Draw(L, Left, Top, MountIn);
			LayerId = MCGui_Paint(L, GS, OutDrawElements, LayerId);
			// Q185: the mount portrait (AbstractMountInventoryScreen.java:41): (xo+26, yo+18)-(xo+78, yo+70)
			// = 52x52 gui px, size 17, offsetY 0.25, the mount GMCScr.MountEntityId points at. BoxH/EyeH =
			// boundingBoxHeight/scale and eyeHeight/scale (EntityPortraitWidget.java:88-107); MCEntity_Box
			// already includes the scale, and mounts do not override the eye height, so 0.85 of it
			// (precedent MCEntityActor.cpp:307-308). Tick = the game time the visual ticks with. Drawn at
			// this layer: over the mount bg, under the slot list painted below (vanilla order, AMIS:41).
			if (AMCUnrealPlayerController* MPC = Cast<AMCUnrealPlayerController>(GetOwningPlayer()))
			{
				const FMCEntityRecord* MRec = GMCScr.Conn ? GMCScr.Conn->EntityStore.Find(GMCScr.MountEntityId) : nullptr;
				AMCEntityActor* MActor = MRec ? MPC->FindEntityActor(GMCScr.MountEntityId) : nullptr;
				FMCLivingVisual* MVis = MActor ? MActor->GetVisual() : nullptr;
				if (MRec && MVis)
				{
					const float MScale = MRec->Scale(); // LivingEntity.getScale, clamped >= 0.0625 (MCEntityStore.h:91)
					const float MBoxH = MCEntity_Box(*MRec).Y / MScale;
					const FMCMetaValue* MPoseM = MRec->Metadata.Find(MCKey::Entity::DATA_POSE);
					const int32 MPose = MPoseM ? MPoseM->IntVal : 0; // the pose ordinal MCOwnBody.cpp:43 writes for the player
					GPortraitMount.TexName = TEXT("mcmountport");
					if (UTexture2D* MTex = GPortraitMount.Update(Left + 26, Top + 18, Left + 78, Top + 70, 17.0F, 0.25F,
						FVector2D((float)GMCScr.CursorGuiX, (float)GMCScr.CursorGuiY), (double)S, MBoxH, MBoxH * 0.85F,
						(uint32)FMCEnvironment::Get().GetGameTime(), MPose,
						[MVis](const FMCPose& Outer, const float* Rot, FMCItemMeshes& Out) { return MVis->EmitTo(Outer, 1.0f, FVector2D(240, 240), Out, Rot); })) // like MCOwnBody_Portrait (MCOwnBody.cpp:57-60)
					{
						FSlateBrush MBrush;
						MBrush.SetResourceObject(MTex);
						MBrush.ImageSize = FVector2D((float)GPortraitMount.W, (float)GPortraitMount.H);
						const FPaintGeometry MGeo(FVector2f((float)(Left + 26) * SS, (float)(Top + 18) * SS),
							FVector2f(52.f * SS, 52.f * SS), 1.0f);
						FSlateDrawElement::MakeBox(OutDrawElements, ++LayerId, MGeo, &MBrush, ESlateDrawEffect::None, FLinearColor::White);
					}
				}
			}
		}
	}
	else
	{
		const FCContainerSprite* TopSpr = GContainerSpriteFor(GMCScr.Rows <= 3 ? MC_CSPR_CHEST_TOP_3 : MC_CSPR_CHEST_TOP_6);
		DrawSpr(TopSpr, Left, Top, 176, GMCScr.Rows * 18 + 17);   // ContainerScreen.java:25
		DrawSpr(GContainerSpriteFor(MC_CSPR_CHEST_BOTTOM), Left, Top + GMCScr.Rows * 18 + 17, 176, 96); // :26
	}

	// Q84: the hand-made furnace / blast furnace / smoker flame + arrow blocks and the brewing
	// fuel bar + brew arrow + bubbles block (and the DrawSprSrc partial-blit helper that only
	// they used) are gone — FMCAbstractFurnaceScreen::Draw and FMCBrewingStandScreen::Draw
	// (MCMachineScreens.cpp) paint the same widgets from the struct pass above
	// (AbstractFurnaceScreen.java:44-64, BrewingStandScreen.java:35-60).

	// CONT2 brewing empty-slot icons (SlotWidget.java:74-80: blitSprite getNoItemIcon 16x16 at
	// slot x+1,y+1 when empty; BrewingStandMenu.java:19-20,149-151,207-209: potion slots 0-2 =
	// container/slot/potion, fuel slot 4 = container/slot/brewing_fuel).
	if (GMCScr.Kind == MC_SCR_BREWING && Cont2AtlasTexture)
	{
		for (int32 Si = 0; Si < 5; ++Si)
		{
			if (Si != 0 && Si != 1 && Si != 2 && Si != 4) continue; // ingredient slot 3: no icon
			FMCHudState::FSlot* SlotP = MCScreen_GetSlot(Si);
			int32 SX, SY;
			if (!SlotP || SlotP->Count > 0 || !MCScreen_SlotGeom(Si, SX, SY)) continue;
			const EMCCont2Sprite IconSpr = (Si == 4) ? MC_C2SPR_SLOT_BREWING_FUEL : MC_C2SPR_SLOT_POTION;
			const FCCont2Sprite* Sp = GCont2SpriteFor(IconSpr);
			FSlateBrush Brush;
			Brush.SetResourceObject(Cont2AtlasTexture);
			Brush.ImageSize = FVector2D((float)Sp->W, (float)Sp->H);
			Brush.SetUVRegion(FBox2f(FVector2f(Sp->U0, Sp->V0), FVector2f(Sp->U1, Sp->V1)));
			const FPaintGeometry Geo(FVector2f((float)(Left + SX + 1) * SS, (float)(Top + SY + 1) * SS),
				FVector2f(16.f * SS, 16.f * SS), 1.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, Geo, &Brush, ESlateDrawEffect::None, FLinearColor::White);
		}
	}

	// 3. inventory player preview — InventoryScreen.java:76-78: the player is rendered at
	// (xo+26, yo+8)-(xo+75, yo+78) = 49x70 gui px, size 30, offsetY 0.0625 (EntityPortraitWidget.java:78-83).
	// The body, its pose, gear and swing are those of MCOwnBody; the lights are ENTITY_IN_UI (Lighting.java:21-22,42).
	// Q133: the portrait is a renderable widget of extractContents — skipped when the book is open and narrow (ARBS:81-85).
	if (bInv && !bBookNarrowOpen)
	{
		// the box itself is part of the background picture (inventory.png is black there)
		const int32 PPose = MCOwnBody_Pose(); // Avatar.java:21-40: bounding box height and eye height of the pose
		const float PBoxH = PPose == 5 ? 1.5F : PPose == 1 || PPose == 3 ? 0.6F : 1.8F, PEyeH = PPose == 5 ? 1.27F : PPose == 1 || PPose == 3 ? 0.4F : 1.62F;
		GPortraitInv.TexName = TEXT("mcinvport");
		if (UTexture2D* PTex = GPortraitInv.Update(Left + 26, Top + 8, Left + 75, Top + 78, 30.0F, 0.0625F,
			FVector2D((float)GMCScr.CursorGuiX, (float)GMCScr.CursorGuiY), (double)S, PBoxH, PEyeH, MCOwnBody_TickCount(), PPose,
			[](const FMCPose& Outer, const float* Rot, FMCItemMeshes& Out) { return MCOwnBody_Portrait(Outer, Rot, Out); }))
		{
			FSlateBrush PBrush;
			PBrush.SetResourceObject(PTex);
			PBrush.ImageSize = FVector2D((float)GPortraitInv.W, (float)GPortraitInv.H);
			const FPaintGeometry PGeo(FVector2f((float)(Left + 26) * SS, (float)(Top + 8) * SS),
				FVector2f(49.f * SS, 70.f * SS), 1.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, PGeo, &PBrush, ESlateDrawEffect::None, FLinearColor::White);
		}
	}

	const int32 N = MCScreen_SlotCount();

	// Q101: one FMCGuiList in AbstractContainerScreen order — extractSlotHighlightBack,
	// extractSlots (SlotWidget.java:68-97), extractLabels (:260-263), extractCarriedItem
	// (:201-241, mouse -8,-8) — painted once below with MCGui_Paint at LayerId+1 (over the
	// section-2 mccontainers/mccont2/mccont3 bg batches).
	FMCGuiList L = MCGui_List();
	const FMCGuiScale GSList = MCGui_Scale(FB, WinPx);

	// Q134: the creative screen draws itself here — gradient, tab bar, 195x136 background, scroller,
	// search box, tab title, slots (FMCCreativeScreen::Draw, CreativeModeInventoryScreen.java:780-820)
	// and the carried stack (:370-379 below use GMCHudState.CarriedItem, not GMCScr.Carried).
	if (bCreativeInv)
		GMCScr.Creative.Draw(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY,
			FPlatformTime::Seconds() * 1000.0);
	if (bCreativeInv) // Q330: trim overlays on the creative slot icons and the carried stack, at the positions
	{                   // FMCCreativeScreen::Draw drew them (MCCreativeScreen.cpp:710-765), under the tooltips below
		const int32 CLeft = (GuiW - 195) / 2, CTop = (GuiH - 136) / 2; // MCPosOf (MCCreativeScreen.cpp:401-404)
		const FMCCreativeScreen& CS = GMCScr.Creative;
		const FMCHudState::FSlot& CCarried = GMCHudState.CarriedItem;
		const bool bCQC = CS.bQuickCrafting && CS.QuickCraftSlots.Num() > 1 && CCarried.ItemId >= 0 && CCarried.Count > 0; // overrideItemToRender gate (MCCreativeScreen.cpp:707,:728)
		if (CS.Tab == FMCCreativeScreen::INVENTORY_TAB)
		{
			for (int32 I = 5; I <= 45; ++I) // slots 5..45 = GMCHudState.Inventory[I] (MCCreativeScreen.cpp:459-468, CMIS:636-657)
			{
				int32 SX, SY;
				if (I < 9) { const int32 Pos = I - 5; SX = 54 + (Pos / 2) * 54; SY = 6 + (Pos % 2) * 27; }         // armor
				else if (I == 45) { SX = 35; SY = 20; }                                                            // offhand
				else { const int32 Pos = I - 9; SX = 9 + (Pos % 9) * 18; SY = I >= 36 ? 112 : 54 + (Pos / 9) * 18; } // main/hotbar
				const FMCHudState::FSlot& HS = GMCHudState.Inventory[I];
				if (bCQC && CS.QuickCraftSlots.Contains(I)) MCItemTrim_Draw(L, CCarried.ItemId, CCarried.Ext.TrimMaterial, CLeft + SX, CTop + SY); // the override shows the carried stack (:727-741)
				else if (HS.ItemId >= 0 && HS.Count > 0) MCItemTrim_Draw(L, HS.ItemId, HS.Ext.TrimMaterial, CLeft + SX, CTop + SY);
			}
		}
		else
		{
			if (CS.Tab == FMCCreativeScreen::HOTBAR) // the grid shows the saved stacks (MCCreativeScreen.cpp:504,:599-621), which keep their TRIM holder;
			{                                        // other tabs' grid stacks are defaults without one (MCCreativeStacks, :751)
				const TArray<FMCHudState::FSlot>& TabItems = CS.HotbarMenuItems;
				const int32 RowCount = (TabItems.Num() + 8) / 9 - 5;              // MCRowCount (MCCreativeScreen.cpp:441)
				const int32 Row = FMath::Max((int32)(CS.ScrollOffs * RowCount + 0.5f), 0); // MCRowIndexOf (:442), (int) truncates
				for (int32 Idx = 0; Idx < 45; ++Idx) // grid cell (9 + x*18, 18 + y*18) (:480); item = TabItems[(Idx%9) + ((Idx/9)+Row)*9] (:505)
				{
					const int32 Src = (Idx % 9) + ((Idx / 9) + Row) * 9;
					if (Src < 0 || Src >= TabItems.Num()) continue;               // :506 else ItemStack.EMPTY, no icon (:748)
					const FMCHudState::FSlot& GS = TabItems[Src];
					if (GS.ItemId >= 0) MCItemTrim_Draw(L, GS.ItemId, GS.Ext.TrimMaterial, CLeft + 9 + (Idx % 9) * 18, CTop + 18 + (Idx / 9) * 18);
				}
			}
			for (int32 X = 0; X < 9; ++X) // hotbar row, real inventory stacks (MCCreativeScreen.cpp:483-487,:751)
			{
				const FMCHudState::FSlot& HS = GMCHudState.Inventory[36 + X];
				if (bCQC && CS.QuickCraftSlots.Contains(45 + X)) MCItemTrim_Draw(L, CCarried.ItemId, CCarried.Ext.TrimMaterial, CLeft + 9 + X * 18, CTop + 112);
				else if (HS.ItemId >= 0 && HS.Count > 0) MCItemTrim_Draw(L, HS.ItemId, HS.Ext.TrimMaterial, CLeft + 9 + X * 18, CTop + 112);
			}
		}
		if (CCarried.ItemId >= 0 && CCarried.Count > 0) // the carried stack at the cursor (MCCreativeScreen.cpp:762-765)
			MCItemTrim_Draw(L, CCarried.ItemId, CCarried.Ext.TrimMaterial, (int32)GMCScr.CursorGuiX - 8, (int32)GMCScr.CursorGuiY - 8);
	}
	if (bCreativeInv) // Q192: creative tooltips (CMIS:121-150 tooltipProvider), ops join L before the single paint below
		GMCScr.Creative.DrawTooltip(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);

	// Q255: EffectsInInventory — active effects beside the inventory screen, survival AND creative only (never over a container:
	// InventoryScreen.java:57-60 and CreativeModeInventoryScreen.java:768-772 call effects.extractRenderState before super,
	// no other screen has the field). Drawn first, so slots/labels/carry go over it in vanilla's order.
	if (bInv)
	{
		// xo = leftPos + imageWidth + 2 (EffectsInInventory.java:46); creative leftPos/imageWidth/topPos are the 195x136 MCPosOf
		// (MCCreativeScreen.cpp:401-404, CMIS:153), survival the 176x166 Left/Top above (ContainerScreen.java:16,25).
		const int32 EffLeft = bCreativeInv ? (GuiW - 195) / 2 : Left;
		const int32 EffImgW = bCreativeInv ? 195 : ImgW;
		const int32 EffTop = bCreativeInv ? (GuiH - 136) / 2 : Top;
		GMCScr.bSeesEffects = GuiW - (EffLeft + EffImgW + 2) >= 32; // EffectsInInventory.canSeeEffects (:38-42): with no room the HUD keeps its icons
		TArray<FMCEffectView> InvFx;
		for (const FMCLangEffect& FE : GMCLEffects) InvFx.Add({ FE.EffectId, FE.Duration, FE.Amplifier, (FE.Flags & 1) != 0, (FE.Flags & 4) != 0 }); // same mapping as the HUD (MCHud.cpp:765)
		MCEffects_DrawInventory(L, InvFx, EffLeft + EffImgW + 2, EffTop, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);
	}

	// 5. hover highlight back (SlotWidget.java:31-32,:99-104): sprite 24x24 at
	// (slot.x+leftPos-4, slot.y+topPos-4).
	int32 HoverSlotX = 0, HoverSlotY = 0;
	// Q133: getHoveredSlot :173-175 — narrow + visible book = no slot hovered at all (kills sections 5, 7 and 10).
	// Q134: creative slots are hit-tested and highlighted inside Creative.Draw, not here.
	const int32 HoverIdx = (bBookNarrowOpen || bCreativeInv) ? -1 : MCScreen_HitTestSlot(HoverSlotX, HoverSlotY);
	const bool bHasHover = (HoverIdx >= 0);
	// Q86: SlotWidget.java:69 gates the ENTIRE extractWidgetRenderState on slot.isActive() —
	// an inactive mount saddle/armor slot draws no highlights, no icon, no item. MountSlots
	// covers the menu half only; inv-half slots (i >= MenuHalf) are always active.
	const bool bHoverInactive = bMount && HoverIdx >= 0
		&& MountSlots.IsValidIndex(HoverIdx) && !MountSlots[HoverIdx].bActive;
	if (bHasHover && !bHoverInactive)
		L.Sprite(TEXT("container/slot_highlight_back"), Left + HoverSlotX - 4, Top + HoverSlotY - 4, 24, 24); // SlotWidget.java:31

	// 6. slot items + decorations + empty-slot icons (SlotWidget.java:68-97).
	// Q133: narrow + visible book skips extractContents -> extractSlots draws no slot items at all (ARBS:81-85).
	const int32 MenuHalf = MCScreen_MenuHalfCount();
	const int32 Sel = FMath::Clamp(GMCHudState.SelectedSlot, 0, 8);
	const int32 SlotDrawN = (bBookNarrowOpen || bCreativeInv) ? 0 : N; // Q134: creative slots drawn by Creative.Draw
	for (int32 i = 0; i < SlotDrawN; ++i)
	{
		FMCHudState::FSlot* SlotP = MCScreen_GetSlot(i);
		int32 X, Y;
		if (!SlotP || !MCScreen_SlotGeom(i, X, Y)) continue;
		const int32 SX = Left + X, SY = Top + Y;
		// Q86: inactive mount slot -> draw nothing at all (SlotWidget.java:69 isActive gate).
		if (bMount && MountSlots.IsValidIndex(i) && !MountSlots[i].bActive) continue;
		// Q253: updateQuickCrafting (AbstractContainerScreen.java:265-288) — while dragging a spread
		// with > 1 slot, each quick-craft slot renders the carried stack with its preview count
		// (overrideItemToRender :279); yellow override count when it exceeds the slot limit (:274-277).
		FMCHudState::FSlot DrawSlot = *SlotP;
		int32 DrawCount = SlotP->Count;
		FString CountOverride;
		bool bQCPreview = false;
		if (!bCreativeInv && GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num() > 1
			&& GMCScr.QuickCraftSlots.Contains(i) && GMCScr.Carried.Count > 0
			&& MCScreen_CanItemQuickReplace(i, GMCScr.Carried, true)) // canItemQuickReplace (:269); canDragTo is always true (ACM:755-757)
		{
			const int32 QCMaxS = MCMenu_SlotMax(i, GMCScr.Carried); // :270 min(carried max stack, slot.getMaxStackSize(carried))
			const int32 QCCarry = SlotP->Count > 0 ? SlotP->Count : 0; // :271
			DrawCount = MCScreen_QuickCraftPlaceCount(GMCScr.QuickCraftSlots.Num(), GMCScr.QuickCraftingType, GMCScr.Carried) + QCCarry; // :272
			if (DrawCount > QCMaxS) { DrawCount = QCMaxS; CountOverride = FString::Printf(TEXT("§e%d"), QCMaxS); } // :274-277 yellow
			DrawSlot = GMCScr.Carried; DrawSlot.Count = DrawCount; // overrideItemToRender(carried.copyWithCount(newCount), ...) (:279)
			bQCPreview = true;
		}
		if (SlotP->Count <= 0 && !bQCPreview)
		{
			// SlotWidget.java:70-77: empty -> getNoItemIcon 16x16 at itemX/itemY (slot.x+leftPos,
			// SlotWidget.java:45,:70-71,:77), then highlight front. InventoryMenu.java:31-35,:72-74:
			// armor 5-8 helmet/chestplate/leggings/boots, offhand 45 shield. (Enchant lapis slot 1
			// and brewing potion/fuel icons already drawn in the section-2 pass — not repeated here.)
			static const TCHAR* const ArmorIcons[4] = { TEXT("container/slot/helmet"), TEXT("container/slot/chestplate"), TEXT("container/slot/leggings"), TEXT("container/slot/boots") };
			const TCHAR* NoIcon = nullptr;
			if (bInv && i >= 5 && i <= 8) NoIcon = ArmorIcons[i - 5];
			else if (bInv && i == 45) NoIcon = TEXT("container/slot/shield");
			// Q86: mount empty icons — saddle container/slot/saddle, body armor llama/horse/
			// nautilus_armor_inventory (MCMountScreen.cpp MCMount_Slots; ArmorSlot.getNoItemIcon
			// ArmorSlot.java:64-66); blitted 16x16 at (x+1, y+1) (SlotWidget.java:70-71,:75-77).
			if (bMount && MountSlots.IsValidIndex(i) && !MountSlots[i].EmptyIcon.IsEmpty())
				L.Sprite(MountSlots[i].EmptyIcon, SX + 1, SY + 1, 16, 16);
			if (NoIcon) L.Sprite(NoIcon, SX, SY, 16, 16);
			continue;
		}
		if (DrawSlot.ItemId < 0) continue;
		// Same view id + bUsing gate as the HUD hotbar (MCHud.cpp:585-591): the inv-half slot the
		// hand uses. Non-inventory screens: container slots have no inventory mapping (MCScreen.cpp
		// GetSlot), the inv half maps to Inventory[9+i]/Inventory[36+(i-27)].
		const int32 InvIdx = bInv ? i : (i < MenuHalf ? -1 : (i - MenuHalf < 27 ? 9 + (i - MenuHalf) : 36 + (i - MenuHalf - 27)));
		const bool bUse = GMCHand.bUsing && InvIdx == (GMCHand.UseHand ? 45 : 36 + Sel);
		const int32 MaxD = DrawSlot.MaxDamage > 0 ? DrawSlot.MaxDamage
			: ((uint32)DrawSlot.ItemId < GItemCount ? GItemMaxDamage[DrawSlot.ItemId] : 0);
		const FMCItemTints ST = MCPackItem_With(MCItemModels::TintsOf(DrawSlot.Ext.Dye, DrawSlot.Ext.bHasPotion, DrawSlot.Ext.PotionColor, DrawSlot.Ext.FireworkExplosion, DrawSlot.Ext.bFoil, DrawSlot.Ext.BannerPatterns, DrawSlot.Ext.BaseColor), DrawSlot, bUse); // the stack's tint inputs (Dye.java:19, Potion.java:25-26, Firework.java:26-48); Q337 banner layers + base colour from the same stack
		if (!MCItemBundle_Draw(L, DrawSlot, SX, SY)) L.Item(MCItemViewId(DrawSlot, bUse, GMCHand.UsedTicks()), SX, SY, ST, X + Y * ImgW); // MCHand.h:23; seed = slot.x + slot.y * containerWidth (SlotWidget.java:87), containerWidth = imageWidth (AbstractContainerScreen.java:127)
		MCItemTrim_Draw(L, DrawSlot.ItemId, DrawSlot.Ext.TrimMaterial, SX, SY); // Q330: the trim is part of the item model (SlotWidget.java:90-91), under the decorations
		int64 SlotWNum = 0, SlotWDen = 1; // Q423: bundle contents weight for the bar (BundleContents.java:73-81); non-bundles keep 0/1
		if (MCScr_IsBundleItem(DrawSlot.ItemId))
			for (const FMCHudState::FMCBundleSlotEntry& BE : DrawSlot.Ext.BundleItems) MCItemBundleEntryWeight(BE, SlotWNum, SlotWDen);
		MCItemDecor_Draw(L, SX, SY, DrawCount, DrawSlot.Damage, MaxD,
			GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(DrawSlot.ItemId).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(DrawSlot.Ext.Patch)), GScrPartial), CountOverride, (int32)SlotWNum, (int32)SlotWDen); // Q423: the cooldown group of the USE_COOLDOWN component (ItemCooldowns.java:47-51), same capture as MCActions.cpp:400-404
	}

	// 7. hover highlight front, over the items (SlotWidget.java:32,:95). Q86: same inactive
	// gate as the back highlight — SlotWidget.java:69 wraps both (:72,:95) in isActive().
	if (bHasHover && !bHoverInactive)
		L.Sprite(TEXT("container/slot_highlight_front"), Left + HoverSlotX - 4, Top + HoverSlotY - 4, 24, 24); // SlotWidget.java:32

	// Q133: ARBS:114-117 extractSlots -> super.extractSlots then extractGhostRecipe(leftPos, topPos,
	// isBiggerResultSlot()); isBiggerResultSlot :119-121 defaults true, InventoryScreen.java:68-70 the
	// only override (false). Skipped when narrow + visible (extractSlots never runs, ARBS:81-85).
	if (bBook && !bBookNarrowOpen)
		GMCScr.Book.DrawGhosts(L, Left, Top, !bInv);

	// Q84: the old CONT3 per-screen hand-drawn widget block (crafter redstone + disabled-slot
	// overlays, grindstone/smithing error icons, smithing template icon, cartography map sprites)
	// is gone — every CONT3 kind now draws its widgets through the section-2 struct pass
	// (FMCCrafterScreen/FMCGrindstoneScreen/FMCSmithingScreen/FMCCartographyTableScreen/
	// FMCAbstractFurnaceScreen + dispenser/shulker/hopper in MCScreenWidget.cpp section 2;
	// CrafterScreen.java:1371-1466, GrindstoneScreen.java:71-80, SmithingScreen.java:130-141,
	// CartographyTableScreen.java:34-97).

	// 8. title. 26.4 AbstractContainerScreen.java:102-103: titleLabelX=8, titleLabelY=6;
	// :261 draws it at (titleLabelX, titleLabelY) color 0xFF404040, shadow=false.
	// InventoryScreen.java:19-20 overrides: title = translatable("container.crafting")
	// ("Crafting") and titleLabelX = 97. CONT2 per-kind titleLabelX: crafting 29
	// (CraftingScreen.java:20-23), furnace/brewing centered
	// ((imageWidth - font.width(title))/2 — AbstractFurnaceScreen.java:37-40,
	// BrewingStandScreen.java:24-27). Q82: beacon draws NO title (BeaconScreen extractLabels
	// has no super call — only the centred primary/secondary labels, drawn by
	// FMCBeaconScreen::Draw); merchant draws its own title (MerchantScreen.java startX =
	// 49+276/2-Tw/2, FMCMerchantScreen::Draw) — the section-2 pass covers both.
	// Q133: the title lives in extractContents — skipped when narrow + visible book (ARBS:81-85).
	// Q134: creative screen draws its own tab title inside Creative.Draw (CMIS.java:812-813 renderTabTitle).
	if (!bBookNarrowOpen && !bCreativeInv && !GMCScr.Title.IsEmpty() && GMCScr.Kind != MC_SCR_BEACON && GMCScr.Kind != MC_SCR_MERCHANT)
	{
		int32 TX = Left + 8;
		int32 TY = Top + 6;
		if (bInv) TX = Left + 97;
		else if (GMCScr.Kind == MC_SCR_CRAFTING) TX = Left + 29;
		else if (bC2) TX = Left + (ImgW - (int32)GFontWidth(*GMCScr.Title)) / 2;
		// CONT3 per-kind titleLabelX/Y overrides:
		else if (GMCScr.Kind == MC_SCR_ANVIL) TX = Left + 60;               // AnvilScreen.java titleLabelX=60
		else if (GMCScr.Kind == MC_SCR_SMITHING) { TX = Left + 44; TY = Top + 15; } // SmithingScreen.java :729-730
		else if (GMCScr.Kind == MC_SCR_LOOM) TY = Top + 4;                  // LoomScreen titleLabelY -= 2
		else if (GMCScr.Kind == MC_SCR_STONECUTTER) TY = Top + 5;           // StonecutterScreen titleLabelY--
		else if (GMCScr.Kind == MC_SCR_CARTOGRAPHY) TY = Top + 4;           // CartographyTableScreen titleLabelY -= 2
		else if (GMCScr.Kind == MC_SCR_DISPENSER || GMCScr.Kind == MC_SCR_CRAFTER)
			TX = Left + (ImgW - (int32)GFontWidth(*GMCScr.Title)) / 2;      // centered (init override)
		L.String(MCPlainText(GMCScr.Title), TX, TY, -12566464, false); // AbstractContainerScreen.java:261 color 0xFF404040 shadow=false
	}

	// 8b. CONT2 JOB 0b: "Inventory" label above the player rows on every container screen
	// (AbstractContainerScreen.java:104-105 inventoryLabelX=8, inventoryLabelY=imageHeight-94;
	// :262 extractLabels draws playerInventoryTitle = inventory.getDisplayName() =
	// translatable("container.inventory"), color 0xFF404040 shadow=false).
	{
		const FString InvLabel = MCLang(TEXT("container.inventory"));
		// CONT3: MerchantScreen.java inventoryLabelX=107; default 8. Q82: beacon draws no
		// inventory label either (BeaconScreen extractLabels has no super call).
		const int32 InvLabelX = (GMCScr.Kind == MC_SCR_MERCHANT) ? 107 : 8;
		if (!bBookNarrowOpen && GMCScr.Kind != MC_SCR_BEACON && !bInv) // InventoryScreen.java:52-54 draws the title only; Q133: labels live in extractContents (ARBS:81-85)
			L.String(MCPlainText(InvLabel), Left + InvLabelX, Top + ImgH - 94, -12566464, false); // AbstractContainerScreen.java:262
	}

	// Q133: recipe book toggle button + panel. The button is a renderable widget of extractContents
	// (ARBS.initButton :45-59 adds it at getRecipeBookButtonPosition), the panel draws on the next
	// stratum (ARBS:87-88 RBC.extractRenderState), the carried item after that (:90). Narrow + visible
	// skips the whole widget pass (:81-85), so the button is hidden then and every click is consumed.
	if (bBook && !bBookNarrowOpen)
	{
		int32 BtnX = 0, BtnY = 0;
		MCScreen_BookButtonPos(GMCScr.Kind, Left, GuiH, BtnX, BtnY); // per-screen getRecipeBookButtonPosition
		const int32 BookMouseX = (int32)GMCScr.CursorGuiX, BookMouseY = (int32)GMCScr.CursorGuiY;
		// ImageButton(x, y, 20, 18, RECIPE_BUTTON_SPRITES, ...) (ARBS:216); sprites recipe_book/button +
		// button_highlighted (RBC:70-71), the highlighted one while hovered (WidgetSprites isHighlighted).
		const bool bBtnHover = BookMouseX >= BtnX && BookMouseX < BtnX + 20 && BookMouseY >= BtnY && BookMouseY < BtnY + 18;
		L.Sprite(bBtnHover ? TEXT("recipe_book/button_highlighted") : TEXT("recipe_book/button"), BtnX, BtnY, 20, 18);
		if (bBtnHover) MCGui_RequestCursor(EMCCursor::PointingHand); // handleCursor (AB:34, AW:77-81): RecipeBookToggleButton extends ImageButton -> Button, active -> hand when hovered (ARBS:205-216).
		// Panel (ARBS:88); Draw recomputes PanelX/PanelY/bNarrow from GuiW/GuiH (RBC:145-147) and no-ops while closed.
		GMCScr.Book.Draw(L, GuiW, GuiH, BookMouseX, BookMouseY, FPlatformTime::Seconds() * 1000.0);
		// Deferred tooltip "gui.recipebook.tooltip" (ARBS:206 TOOLTIP, :217 setTooltip), same box as section 10.
		if (bBtnHover)
		{
			TArray<FMCRichText> BtnTipLines;
			MCGui_Split(MCPlainText(MCLang(TEXT("gui.recipebook.tooltip"))), 170, BtnTipLines); // Tooltip.splitTooltip (:148-150)
			MCTooltip_Draw(L, GuiW, GuiH, BookMouseX, BookMouseY, BtnTipLines, FString(), BtnTipLines.Num());
		}
	}

	// 9. carried stack at the cursor (AbstractContainerScreen.java:233-234: mouseX-8, mouseY-8;
	// :255-258 extractFloatingItem = graphics.item + itemDecorations). Q134: creative screen draws its
	// own carried stack at (Mx-8, My-8) inside Creative.Draw (MCCreativeScreen.cpp :629), from
	// GMCHudState.CarriedItem — skipped here so it is not drawn twice.
	static struct { bool bOn = false; float X = 0, Y = 0; double Ms = 0; } GScrGlide; // carriedItemAnim* (AbstractContainerScreen.java:86-89)
	if (GMCScr.Carried.Count <= 0) GScrGlide.bOn = false;
	if (!bCreativeInv && GMCScr.Carried.Count > 0 && GMCScr.Carried.ItemId >= 0)
	{
		int32 CX = (int32)GMCScr.CursorGuiX - 8, CY = (int32)GMCScr.CursorGuiY - 8;
		if (int32 KSx = 0, KSy = 0; GMCScr.bKbFocus && !GMCScr.AnvilBox.bFocused && !GMCScr.Book.SearchBox.bFocused && GMCScr.KbFocusSlot >= 0 && GMCScr.KbFocusSlot < MCScreen_SlotCount() && MCScreen_SlotGeom(GMCScr.KbFocusSlot, KSx, KSy))
		{
			// the keyboard was used last: the stack glides to the focused slot, widget x + 2, y - 2 with the widget one pixel out of the slot (:211-229; SlotWidget.java:44)
			const float ToX = Left + KSx + 1, ToY = Top + KSy - 3; const double KNow = FPlatformTime::Seconds() * 1000.0;
			if (GScrGlide.bOn) { const float K = 1.0f - (float)FMath::Exp(-(KNow - GScrGlide.Ms) / 50.0); GScrGlide.X += K * (ToX - GScrGlide.X); GScrGlide.Y += K * (ToY - GScrGlide.Y); }
			else { GScrGlide.X = ToX; GScrGlide.Y = ToY; GScrGlide.bOn = true; }
			GScrGlide.Ms = KNow; CX = FMath::FloorToInt32(GScrGlide.X + 0.5f); CY = FMath::FloorToInt32(GScrGlide.Y + 0.5f);
		}
		else GScrGlide.bOn = false;
		const int32 CarriedMax = GMCScr.Carried.MaxDamage > 0 ? GMCScr.Carried.MaxDamage
			: ((uint32)GMCScr.Carried.ItemId < GItemCount ? GItemMaxDamage[GMCScr.Carried.ItemId] : 0);
		// Q253: extractCarriedItem (AbstractContainerScreen.java:206-208) — while quick-crafting
		// with > 1 dragged slot, the floating stack is drawn with the preview remainder count.
		int32 CarriedDrawCount = GMCScr.Carried.Count;
		if (GMCScr.bQuickCrafting && GMCScr.QuickCraftSlots.Num() > 1) CarriedDrawCount = GMCScr.QuickCraftRemaining;
		FMCHudState::FSlot CarriedDraw = GMCScr.Carried;
		CarriedDraw.Count = CarriedDrawCount;
		const FMCItemTints CT = MCPackItem_With(MCItemModels::TintsOf(CarriedDraw.Ext.Dye, CarriedDraw.Ext.bHasPotion, CarriedDraw.Ext.PotionColor, CarriedDraw.Ext.FireworkExplosion, CarriedDraw.Ext.bFoil, CarriedDraw.Ext.BannerPatterns, CarriedDraw.Ext.BaseColor), CarriedDraw, false, true); // the carried stack's tint inputs; Q337 banner layers + base colour from the same stack
		if (!MCItemBundle_Draw(L, CarriedDraw, CX, CY)) L.Item(MCItemViewId(CarriedDraw, false, GMCHand.UsedTicks()), CX, CY, CT);
		MCItemTrim_Draw(L, CarriedDraw.ItemId, CarriedDraw.Ext.TrimMaterial, CX, CY); // Q330: trim over the carried stack (ACS:233-234), under the decorations
		int64 CarriedWNum = 0, CarriedWDen = 1; // Q423: bundle contents weight for the carried stack's bar (BundleContents.java:73-81)
		if (MCScr_IsBundleItem(GMCScr.Carried.ItemId))
			for (const FMCHudState::FMCBundleSlotEntry& BE : GMCScr.Carried.Ext.BundleItems) MCItemBundleEntryWeight(BE, CarriedWNum, CarriedWDen);
		MCItemDecor_Draw(L, CX, CY, CarriedDrawCount, GMCScr.Carried.Damage, CarriedMax,
			GMCHud.Cooldowns.Percent(MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(GMCScr.Carried.ItemId).Replace(TEXT("minecraft:"), TEXT("")), MCItemCooldownPatchGroup(GMCScr.Carried.Ext.Patch)), GScrPartial),
			FString(), (int32)CarriedWNum, (int32)CarriedWDen); // Q423: USE_COOLDOWN group like the slots (ItemCooldowns.java:47-51)
	}
	// 10. slot tooltip (LANG JOB 2; Q87: the finished box from Gui/MCTooltipBox.h). Vanilla 26.4 chain:
	//  - SlotWidget.java:107-115: the tooltip pass runs when the slot widget is hovered; empty slots show
	//    no tooltip (SlotWidget.java:245-252 forEmptySlot -> null) and filled slots skip while the cursor
	//    carries an item (:109 carried.isEmpty() gate).
	//  - Lines: ClientTextTooltip.java:16-27 — one line per component, getHeight()=10, color -1, shadow=true.
	//    Q192: the lines are MCItemTooltip_Lines (Gui/MCItemTooltip.h, Q191 port of ItemStack.getTooltipLines
	//    + addDetailsToTooltip, CM ItemStack.java:865 on); the name line keeps the TASK-LANG2 item 3 order:
	//    mc.lang.customname cvar override (GMCSCustomNames, keyed by menu slot, applied to HoverTS.CustomName),
	//    then the item's own custom_name entry (FSlot.CustomName, plumbed from 0x13/0x15), then the lang
	//    descriptionId name (Item.java:391-397); italic whenever a custom name exists (ItemStack.java:836-842).
	//  - Positioner: SlotWidget.java:263 Tooltip.createForItem sets besideCursor = true (Tooltip.java:81), so
	//    WidgetTooltipHolder.java:76 picks DefaultTooltipPositioner -> MCTooltip_Draw's position (mouseX+12, mouseY-12).
	//  - linesBeforeExtraSpace = the title's line count (Tooltip.java:81 extraSpaceAfterTitle, :92-99
	//    cachedTitleLineCount; splitLines defaults true TooltipDisplay.java:35, split at 170 px Tooltip.java:143):
	//    the single name line = 1, and with one line hasExtraSpace stays false (GuiGraphicsExtractor.java:1243),
	//    so h = 10 - 2 = 8 (ClientTextTooltip.getHeight = 10, :20-22).
	//  - Style: tooltip_style component (DataComponents.java:208-209 Identifier; read for the tooltip at
	//    Tooltip.java:79) -> TooltipRenderUtil.java:31,:35 sprite variants; cvar-fed GMCSTooltipStyles
	//    (MCTooltip.h), empty = the default tooltip/background|frame sprites.
	//  - Carried gate: SlotWidget.java:109 skips filled slots while the cursor carries an item, unless the item's
	//    tooltip image shows with an item in hand — ClientBundleTooltip.java:54-56 returns true, every other
	//    component defaults false (ClientTooltipComponent.java:26-28), so only bundles are exempt.
	//  - Bundles: BundleItem.java:242-247 getTooltipImage -> BundleTooltip (MCTooltip_DrawBundle,
	//    width 96, ClientBundleTooltip.java:56-58). Q254 gap10: the view is filled from the bundle_contents
	//    component captured into FSlot.Ext.BundleItems by MCConnection.cpp (was always empty).
	// The ops go into L before the single paint below, so the tooltip draws over the container content in
	// vanilla's deferred-tooltip order (Screen.java:118-124).
	if (bHasHover && HoverIdx >= 0 && HoverIdx < N)
	{
		FMCHudState::FSlot* HoverSlot = MCScreen_GetSlot(HoverIdx);
		if (HoverSlot && HoverSlot->Count > 0 && HoverSlot->ItemId >= 0)
		{
			const bool bIsBundle = MCItemModels::NameOf(HoverSlot->ItemId).EndsWith(TEXT("bundle")) /* all 17 BundleItems; the names are short */;
			if (bIsBundle || !(GMCScr.Carried.Count > 0 && GMCScr.Carried.ItemId >= 0)) // :109 carried gate, bundles exempt (:54-56)
			{
				FMCHudState::FSlot HoverTS = *HoverSlot;
				const FString* Custom = GMCSCustomNames.Find(HoverIdx); // mc.lang.customname cvar override (TASK-LANG2 item 3), stands in for CustomName
				if (Custom != nullptr && !Custom->IsEmpty()) HoverTS.CustomName = *Custom;
				const bool bAdvanced = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Options.java advancedItemTooltips (MCOptions.cpp:190)
				auto RegName = [](const TCHAR* Registry, int32 Id) -> FString
				{
					return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // MCEntityStore.h:143
				};
				TArray<FMCRichText> RawLines = MCItemTooltip_Lines(HoverTS, bAdvanced, false, RegName); // ItemStack.getTooltipLines + addDetailsToTooltip (CM ItemStack.java:865 on), Q191
				if (GMCScr.MenuTypeId == 8 && HoverIdx >= 0 && HoverIdx < 27) // JukeboxScreen.createSlotTooltip: the disc the playlist takes next (JukeboxBlockEntity.findNextPlaylistPosition)
				{
					const int32 From = FMath::Clamp((int32)GMCScr.ContainerData.FindRef(GMCScr.ContainerId).FindRef(0), -1, 27); int32 Next = -1;
					for (int32 o = 1; o <= 27 && Next < 0; ++o) { const FMCHudState::FSlot* D = MCScreen_GetSlot((From + o) % 27); if (D && D->Count > 0 && MCItemModels::NameOf(D->ItemId).Contains(TEXT("music_disc_"))) Next = (From + o) % 27; }
					if (Next == HoverIdx) RawLines.Add(MCPlainText(MCLang(TEXT("record.playingNext"))));
				}
				const FString* SlotStyle = GMCSTooltipStyles.Find(HoverIdx); // tooltip_style component (cvar-fed); absent = default sprites
				const FString Style = SlotStyle ? *SlotStyle : HoverTS.Ext.Pack ? HoverTS.Ext.Pack->TooltipStyle : FString();
				const int32 MouseX = (int32)GMCScr.CursorGuiX, MouseY = (int32)GMCScr.CursorGuiY; // WidgetTooltipHolder.java:60 mouseX/mouseY
				TArray<FMCRichText> Lines;
				int32 TitleLines = 0;
				for (const FMCRichText& RawLine : RawLines)
				{
					TArray<FMCRichText> Out;
					MCGui_SplitLine(RawLine, 170, Out); // Tooltip.splitTooltip (:148-150), every line
					if (!TitleLines) TitleLines = Out.Num(); // linesBeforeExtraSpace = the wrapped title line count (Tooltip.java:81,:92-99)
					Lines.Append(Out);
				}
				if (bIsBundle)
				{
					// Q254 gap10: fill the view from the captured bundle_contents component. Items in wire order:
					// shownItems = items().sublist(0, shown) (ClientBundleTooltip.java:131-134) and the slot lookup
					// indexes Items[shown - slotNumber] (:152), so Items[0] = the first wire entry.
					FMCBundleView BundleView;
					for (const FMCHudState::FMCBundleSlotEntry& BE : HoverSlot->Ext.BundleItems)
						BundleView.Items.Add(TPair<int32, int32>(BE.ItemId, BE.Count));
					BundleView.Selected = HoverSlot->Ext.BundleSelected; // BundleItem.getSelectedItemIndex (BundleItem.java:180-182)
					// weight = computeContentWeight sum (BundleContents.java:54-71), the same fraction the progress
					// bar draws (ClientBundleTooltip.java:118 extractProgressbar with the weight numerator/denominator).
					int64 BundleWNum = 0, BundleWDen = 1;
					for (const FMCHudState::FMCBundleSlotEntry& BE : HoverSlot->Ext.BundleItems) MCItemBundleEntryWeight(BE, BundleWNum, BundleWDen); // Q423: shared with the draw calls (MCItemDecor.cpp)
					BundleView.WeightNum = (int32)BundleWNum; BundleView.WeightDen = (int32)BundleWDen;
					MCTooltip_DrawBundle(L, GuiW, GuiH, MouseX, MouseY, Lines, BundleView, Style, TitleLines);
				}
				else
				{
					MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, Lines, Style, TitleLines); // GuiGraphicsExtractor.tooltip() :1234-1270
				}
			}
		}
		else if (HoverSlot && HoverSlot->Count <= 0)
		{
			if (GMCScr.Kind == MC_SCR_SMITHING)
			{
				// Q211: SM:81-93 overrides updateSlotWidgets, so every smithing slot gets defaultTooltipWithCustomEmpty
				// (this::createEmptySlotTooltip) (SM:87) instead of the ARBS:105 recipe book ghost provider: empty slots
				// show createEmptySlotTooltip (SM:95-108), not the ghost below. Slot 0 always MISSING_TEMPLATE_TOOLTIP
				// (SM:38,96-97); slots 1/2 the template's base/additions description, but only when slot 0 holds a
				// SmithingTemplateItem (SM:99-107,119-122 getTemplateItem instanceof); every other slot -> null.
				FMCHudState::FSlot* SmT0 = MCScreen_GetSlot(0);
				const FString SmTplName = (SmT0 != nullptr && SmT0->Count > 0 && SmT0->ItemId > 0) ? MCItemModels::NameOf(SmT0->ItemId) : FString();
				const bool bHasTemplate = !SmTplName.IsEmpty(); // SM:121 instanceof SmithingTemplateItem, told apart by the name as in ContainerTick (:349-357)
				FString TipKey;
				if (HoverIdx == 0) TipKey = TEXT("container.upgrade.missing_template_tooltip"); // SM:38,96-97
				else if (bHasTemplate && HoverIdx == 1)
					TipKey = SmTplName.EndsWith(TEXT("netherite_upgrade_smithing_template"))
						? TEXT("item.minecraft.smithing_template.netherite_upgrade.base_slot_description")   // STI:49-51, getter STI:164-166
						: TEXT("item.minecraft.smithing_template.armor_trim.base_slot_description");         // STI:35-37
				else if (bHasTemplate && HoverIdx == 2)
					TipKey = SmTplName.EndsWith(TEXT("netherite_upgrade_smithing_template"))
						? TEXT("item.minecraft.smithing_template.netherite_upgrade.additions_slot_description") // STI:52-54, getter STI:168-170
						: TEXT("item.minecraft.smithing_template.armor_trim.additions_slot_description");        // STI:38-40
				if (!TipKey.IsEmpty()) // SM:100-101,105,107 null -> no tooltip at all on this screen
				{
					TArray<FMCRichText> TipLines;
					MCGui_Split(MCPlainText(MCLang(*TipKey)), 170, TipLines); // Tooltip.splitTooltip (:148-150)
					MCTooltip_Draw(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, TipLines, FString(), TipLines.Num());
				}
			}
			else
			{
				// Q133 ghost tooltip on EMPTY slots: SlotWidget.java:109 — the carried gate only applies to
				// filled slots, empty ones always updateTooltip; ARBS:105 defaultTooltipWithCustomEmpty ->
				// RBC.getGhostSlotTooltip :430-432 -> GS.getTooltip :66-75 = getTooltipFromItem lines of the
				// ghost item (GS:72-74 getItem(slotSelectTime.currentIndex()), currentIndex = Time/30 floor,
				// same value DrawGhosts uses, MCRecipeBookPanel.cpp:811).
				const int32 GhostIdx = FMath::FloorToInt(GMCScr.Book.Time / 30.0f);
				for (const FMCRecipeBookPanel::FGhostSlot& GSlot : GMCScr.Book.Ghosts)
				{
					if (GSlot.Items.Num() == 0 || GSlot.X != HoverSlotX || GSlot.Y != HoverSlotY) continue; // GS:67 keyed by slot position
					const int32 GhostItem = GSlot.Items[GhostIdx % GSlot.Items.Num()]; // GS:80 getItem
					// GS:72-74: the FULL tooltip of the ghost item — Screen.getTooltipFromItem (Screen.java:260-264)
					// = getTooltipLines(level context, player, advancedItemTooltips ? ADVANCED : NORMAL), no asCreative.
					FMCHudState::FSlot GhostTS;
					GhostTS.ItemId = GhostItem;
					GhostTS.Count = 1;
					const bool bGhostAdv = GMCOptions.Get(TEXT("advancedItemTooltips")) != 0.0; // Screen.java:262
					auto GhostRegName = [](const TCHAR* Registry, int32 Id) -> FString
					{
						return GMCScr.Conn ? GMCScr.Conn->EntityStore.ResolveRegistryName(Registry, Id) : FString(); // :1929
					};
					const TArray<FMCRichText> GhostRaw = MCItemTooltip_Lines(GhostTS, bGhostAdv, false, GhostRegName); // GS:73
					TArray<FMCRichText> GhostLines;
					int32 GhostTitle = 0;
					for (const FMCRichText& GhostLine : GhostRaw)
					{
						TArray<FMCRichText> GhostOut;
						MCGui_SplitLine(GhostLine, 170, GhostOut); // Tooltip.splitTooltip (:148-150)
						if (!GhostTitle) GhostTitle = GhostOut.Num(); // GS:74 title = joinLines(lines) — the first (name) line's wrapped count
						GhostLines.Append(GhostOut);
					}
					if (GhostLines.Num()) MCTooltip_Draw(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, GhostLines, FString(), GhostTitle);
					break;
				}
			}
		}
	}

	if (bBookNarrowOpen) GMCScr.Book.Draw(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY, FPlatformTime::Seconds() * 1000.0); // ARBS:81-85: a narrow window shows only the book
	if (bBook) GMCScr.Book.DrawTooltip(L, GuiW, GuiH, (int32)GMCScr.CursorGuiX, (int32)GMCScr.CursorGuiY);

	// One paint of the whole list at LayerId+1 — over the bg batches (mccontainers/mccont2/
	// mccont3 and the mcfont_scr/mcitems_scr fallbacks); the section-10 tooltip ops are part of the same list.
	LayerId = MCGui_Paint(L, GSList, OutDrawElements, LayerId + 1);

	// Q185: creative inventory INVENTORY-tab portrait (CreativeModeInventoryScreen.java:805-809):
	// (leftPos+73, topPos+6)-(leftPos+105, topPos+49) = 32x43 gui px, size 20, offsetY 0.0625, the own
	// player. leftPos/topPos are the creative screen's own 195x136 MCPosOf (MCCreativeScreen.cpp:50-54),
	// not the 176-wide survival Left/Top. Vanilla draws it in extractBackground (under the slots); here it
	// goes over the single list paint — the rect touches no INVENTORY-tab slot (armor x54..72/108..126
	// y6..51, offhand x35..53 y20..38, main inventory y>=54, MCCreativeScreen.cpp:114-115), so only the
	// carried stack under the cursor inside the rect would differ.
	if (bCreativeInv && GMCScr.Creative.Tab == FMCCreativeScreen::INVENTORY_TAB)
	{
		const int32 CLeft = (GuiW - 195) / 2, CTop = (GuiH - 136) / 2; // MCPosOf (MCCreativeScreen.cpp:50-54)
		const int32 CPose = MCOwnBody_Pose(); // Avatar.java:21-40: bounding box height and eye height of the pose
		const float CBoxH = CPose == 5 ? 1.5F : CPose == 1 || CPose == 3 ? 0.6F : 1.8F, CEyeH = CPose == 5 ? 1.27F : CPose == 1 || CPose == 3 ? 0.4F : 1.62F;
		GPortraitCreative.TexName = TEXT("mccreateport");
		if (UTexture2D* CTex = GPortraitCreative.Update(CLeft + 73, CTop + 6, CLeft + 105, CTop + 49, 20.0F, 0.0625F,
			FVector2D((float)GMCScr.CursorGuiX, (float)GMCScr.CursorGuiY), (double)S, CBoxH, CEyeH, MCOwnBody_TickCount(), CPose,
			[](const FMCPose& Outer, const float* Rot, FMCItemMeshes& Out) { return MCOwnBody_Portrait(Outer, Rot, Out); }))
		{
			FSlateBrush CBrush;
			CBrush.SetResourceObject(CTex);
			CBrush.ImageSize = FVector2D((float)GPortraitCreative.W, (float)GPortraitCreative.H);
			const FPaintGeometry CGeo(FVector2f((float)(CLeft + 73) * SS, (float)(CTop + 6) * SS),
				FVector2f(32.f * SS, 43.f * SS), 1.0f);
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 1, CGeo, &CBrush, ESlateDrawEffect::None, FLinearColor::White);
		}
	}

	GMCursorApplied = GMCursorFrame; // Q455: Gui.java:252 — the frame's last request is applied when the Gui render ends
	return LayerId;
}

FCursorReply UMCScreenWidget::NativeOnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return MCGui_CursorReply();
}