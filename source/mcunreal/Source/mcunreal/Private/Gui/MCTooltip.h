// MCTooltip.h — LANG track: en_us language table lookup, container item tooltips,
// mob-effect HUD state + pure 0x88/0x50 parsers, custom-name store, mclangeff atlas.
//
// Language table: Tools/lang_build.py extracted assets/minecraft/lang/en_us.json
// (8805 keys) from G:/minecraftunreal/mc264-data/client-26.4.jar into
// Data/lang/en_us.json, taken from the player's own copy of Minecraft.
// Missing key -> the key itself: m264/net/minecraft/locale/Language.java:96-97
//   getOrDefault(elementId) = getOrDefault(elementId, elementId);
//   TranslatableContents.java:93 decompose() uses getOrDefault(key), no fallback.
//
// Effects: Net/MCConnection.cpp is owned by another worker and does NOT dispatch
//   CLIENTBOUND_UPDATE_MOB_EFFECT (0x88) / CLIENTBOUND_REMOVE_MOB_EFFECT (0x50).
//   The wire parsers below are pure functions (m264 ClientboundUpdateMobEffectPacket.java
//   :48-55 / ClientboundRemoveMobEffectPacket.java :10-17); the gate drives state via the
//   mc.lang.effects cvar. The 3-line MCConnection.cpp dispatch diff is noted in
//   QWEN4-REPORT.md.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCTooltipBox.h" // Q87: kept for the slot-tooltip work in MCScreenWidget.cpp (FMCGuiList / bundle view types)

class UTexture2D;

// --- Job 1: language lookup API ---
// Returns the en_us value for Key, UTF-8 -> UTF-16 decoded (mirrors
// Net/MCBuffer.h FMCReader::ReadUtf :150-190). Missing key -> Key itself
// (Language.java:96-97).
FString MCLang(const TCHAR* Key);
bool MCLang_Has(const TCHAR* Key); // English has this key
struct FMCLanguageRow { FString Code, Name, Region; bool bRightToLeft = false; };
const TArray<FMCLanguageRow>& MCLang_All(); FString MCLang_Code(); bool MCLang_RightToLeft();
FString MCLang_Selected(); // LanguageManager.getSelected: the chosen code, known or not (MCLang_Code: the one in use)
void MCLang_PacksChanged(); // onResourceManagerReload: the packs may bring or take away the chosen language
void MCLang_Select(const FString& Code); // then FMCGMCServerPacks::ApplyPackTextures or ApplyPackSounds

// Item display name via the descriptionId rules (m264 Item.java:391-397:
// BLOCK_DESCRIPTION_ID = ("block", ns, path), ITEM_DESCRIPTION_ID = ("item", ns, path),
// default ITEM). GItemNames holds bare jar paths; heuristic: prefer
// "block.minecraft.<path>" when that key exists in the lang table, else
// "item.minecraft.<path>". Cached per wire id.
FString MCLang_ItemName(int32 ItemId);

// --- Job 3: mob effect state ---
struct FMCLangEffect
{
	int32 EffectId = -1; // MobEffectIds.java registration order == network id == GEffectIcons index
	int32 Amplifier = 0; // 0-based; display level = amplifier + 1 (EffectsInInventory.java:126-127)
	int32 Duration = 0;  // remaining ticks, ticked down at 20 Hz; < 0 = infinite (MobEffectUtil.java:18-20)
	uint8 Flags = 0;     // bit0 AMBIENT, bit1 VISIBLE, bit2 SHOW_ICON, bit3 BLEND
	                    // (ClientboundUpdateMobEffectPacket.java:16-19)
};
extern TArray<FMCLangEffect> GMCLEffects;

// Pure parsers. Off = read cursor (consumed on success). Returns false on truncation.
// 0x88: VarInt entityId + VarInt effect holder id + VarInt amplifier + VarInt duration + byte flags.
bool MCLang_ParseUpdateMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId, int32& OutAmplifier, int32& OutDuration, uint8& OutFlags);
// 0x50: VarInt entityId + VarInt effect holder id.
bool MCLang_ParseRemoveMobEffect(const uint8* Data, int32 Len, int32& Off,
	int32& OutEntityId, int32& OutEffectId);

// Apply (upsert by effect id) / remove. Used by parser callers and the mc.lang.effects cvar.
void MCLang_ApplyEffect(int32 EffectId, int32 Amplifier, int32 Duration, uint8 Flags);
void MCLang_RemoveEffect(int32 EffectId);

// 20 Hz tick (called from UMCHudWidget::NativeTick): duration--, expiry removal,
// and mc.lang.effects / mc.lang.customname cvar change polling.
void MCLang_TickEffects();

// --- Job 2: custom names (CUSTOM_NAME component) ---
// DataComponents.java:131-133 CUSTOM_NAME; italic display via ItemStack.java:836-842
// getStyledHoverName (has(CUSTOM_NAME) -> hoverName.withStyle(ChatFormatting.ITALIC)).
// The 26.4 wire carries the component inside the item's DataComponentPatch, which this
// client's 0x13/0x15 parse does not retain (MCConnection.cpp is another worker's file),
// so the gate drives it via mc.lang.customname — applied to the slot under the cursor
// when the cvar changes. Keyed by open-screen menu slot index.
extern TMap<int32, FString> GMCSCustomNames;
void MCLang_SetCustomNameForHoveredSlot(const FString& Name);

// mclangeff.png atlas (Tools/lang_eff_build.py): tooltip background/frame 100x100
// (TooltipRenderUtil.java:8-9), effect backgrounds 24x24 (Hud.java:92-93), sheared
// italic ascii sheet 128x128 (BakedSheetGlyph.java:128-147), 41 effect icons 18x18.
// Loaded once, cached.
UTexture2D* MCLang_GetAtlas();

// --- Q87: container-screen slot tooltips (drawn by Gui/MCScreenWidget.cpp section 10) ---
// tooltip_style component (DataComponents.java:208-209, Identifier; read for the tooltip at Tooltip.java:79)
// keyed by menu slot index. MCConnection.cpp (another worker's file) discards the IDENT payload just like
// custom_name did, so the gate drives it via the mc.lang.tooltipstyle cvar — same pattern as GMCSCustomNames.
extern TMap<int32, FString> GMCSTooltipStyles;
void MCLang_SetTooltipStyleForHoveredSlot(const FString& Style);

// The slot tooltip box itself is Gui/MCTooltipBox.h: MCTooltip_Draw (MCTooltipBox.cpp:227-249) is the
// GuiGraphicsExtractor.tooltip() (:1234-1270) body, and its DefaultTooltipPositioner is the vanilla one here:
// SlotWidget.java:263 Tooltip.createForItem sets besideCursor = true (Tooltip.java:81), so
// WidgetTooltipHolder.java:76 picks DefaultTooltipPositioner, not MenuTooltipPositioner.