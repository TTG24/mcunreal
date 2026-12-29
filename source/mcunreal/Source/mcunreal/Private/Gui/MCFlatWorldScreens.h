// Q216: CreateFlatWorldScreen.java + PresetFlatWorldScreen.java over ObjectSelectionList/AbstractSelectionList.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCTooltip.h" // MCLang (Gui/MCTooltip.h:28)

// One FlatLayerInfo: height + block registry name "minecraft:x" (FlatLayerInfo.java:12-29). Layers are bottom-to-top, the Java layersInfo order (FlatLevelGeneratorSettings.java:53).
struct FMCFlatLayer
{
	int32 Height = 1;
	FString Block = TEXT("minecraft:dirt");
};

// The parts of FlatLevelGeneratorSettings that neither screen shows but both pass on (FlatLevelGeneratorSettings.java:52-59, withBiomeAndLayers :113-134); the defaults are getDefault's (:207-219).
struct FMCFlatExtras
{
	TArray<FString> Structures = { TEXT("minecraft:strongholds"), TEXT("minecraft:villages") }; // structure_overrides
	bool bAllStructures = false; // structure_overrides is left out: every kind of structure
	bool bLakes = false, bFeatures = false;
};

// FlatLevelGeneratorSettings
struct FMCFlatWorldResult : FMCFlatExtras
{
	TArray<FMCFlatLayer> Layers;
	FString Biome = TEXT("minecraft:plains"); // DEFAULT_BIOME = Biomes.PLAINS (PresetFlatWorldScreen.java:54)
	FMCFlatWorldResult() = default;
	FMCFlatWorldResult(TArray<FMCFlatLayer> InLayers, const TCHAR* InBiome, TArray<FString> InStructures, bool bInFeatures, bool bInLakes) : Layers(MoveTemp(InLayers)), Biome(InBiome) { Structures = MoveTemp(InStructures); bFeatures = bInFeatures; bLakes = bInLakes; } // FlatLevelGeneratorPresets.register
};

// The generator-settings line of server.properties: the JSON FlatLevelGeneratorSettings.CODEC reads for level-type minecraft:flat
// (DedicatedServerProperties.java:145,267-297; codec fields FlatLevelGeneratorSettings.java:37-51: structure_overrides optional,
// layers required, lakes/features optionalAlwaysPresent default false, biome lenientOptional default plains — and without structure_overrides every kind of structure generates).
FString MCFlatGeneratorSettingsLine(const FMCFlatWorldResult& R);
FMCFlatWorldResult MCFlat_FromRecreate(const FString& Extra); // what MCWorldTool's recreate tells: "layers;biome" and, from a newer tool, ";structures or *;lakes;features"

// save (PresetFlatWorldScreen.java:161-175): layers joined with "," by FlatLayerInfo.toString + ";" + the biome registry identifier.
FString MCFlat_Save(const FMCFlatWorldResult& R);
// fromString (PresetFlatWorldScreen.java:127-159): "1*minecraft:dirt,2*minecraft:stone;minecraft:plains" -> settings; bad or empty input -> getDefault (FlatLevelGeneratorSettings.java:207-219).
// Structures, lakes and features come from Settings.
FMCFlatWorldResult MCFlat_FromString(const FString& Definition, const FMCFlatExtras& Settings = FMCFlatExtras());

// CreateFlatWorldScreen.java:27-272. The layer list shows the layers top-first (the reversed generator order, :132).
struct FMCFlatWorldScreen : FMCFlatExtras // the unseen part of generator: who opens the screen sets it, setConfig and applySettings take it along
{
	enum class EAction : uint8 { None, RemoveLayer, OpenPresets, Done, Cancel, Close, SelectUp, SelectDown };
	TArray<FMCFlatLayer> Layers; // generator.getLayersInfo(), bottom-to-top (:39,132)
	FString Biome = TEXT("minecraft:plains");
	int32 SelectedRow = -1; // children() index: 0 = HeaderEntry, 1 + i = the layer at display index i (:130-137); -1 = none
	double ScrollAmount = 0;
	bool bKeyboardFocus = false; // the list holds the keyboard focus: the selection outline is -1 (AbstractSelectionList.java:361)
	bool bScrolling = false;     // the scroll bar is grabbed (AbstractScrollArea.java:70-77)
	int32 GuiW = 427, GuiH = 240;

	void Open(const TArray<FMCFlatLayer>& InLayers, const FString& InBiome) { SetConfig(InLayers, InBiome); SelectedRow = -1; ScrollAmount = 0; } // init: populateList + updateButtonValidity (:91-92)
	void SetConfig(const TArray<FMCFlatLayer>& InLayers, const FString& InBiome) { Layers = InLayers; Biome = InBiome; if (SelectedRow >= RowCount()) SelectedRow = RowCount() - 1; } // setConfig (:56-62): generator + resetRows + updateButtonValidity
	// Geometry. HeaderAndFooterLayout(this, 33, 64) (:36); the list takes y = headerHeight = 33 and height = getContentHeight = H - 33 - 64 (AbstractSelectionList.java:174-176, HeaderAndFooterLayout.java:85-87).
	int32 ListY() const { return 33; }
	int32 ListH() const { return FMath::Max(0, GuiH - 97); }
	int32 ListBottom() const { return ListY() + ListH(); }
	int32 RowWidth() const { return 220; } // getRowWidth default (AbstractSelectionList.java:396-398); neither flat screen overrides it
	int32 RowLeft() const { return GuiW / 2 - RowWidth() / 2; } // getRowLeft = getX + width/2 - rowWidth/2 (:379-381)
	int32 ScrollBarX() const { return RowLeft() + RowWidth() + 6 + 2; } // getRowRight + scrollbarWidth + 2 (:291-294)
	int32 RowCount() const { return Layers.Num() + 1; } // the HeaderEntry plus one row per layer (:130-137)
	int32 RowHeight(int32 Row) const { return Row == 0 ? 13 : 24; } // HeaderEntry (int)(9.0 * 1.5) = 13 (:131); defaultEntryHeight 24 (:126)
	int32 RowTop(int32 Row) const; // cumulative over the row heights from getFirstEntryY = getY + 2 - scroll (AbstractSelectionList.java:100-102,139-148)
	int32 ContentHeight() const { return 13 + 24 * Layers.Num() + 4; } // sum of the entry heights + 4 (:193-202)
	int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); } // (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const { return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32)); } // (AbstractScrollArea.java:99-103,149)
	int32 ScrollBarY() const { return MaxScroll() == 0 ? ListY() : FMath::Max(ListY(), (int32)ScrollAmount * (ListH() - ScrollerHeight()) / MaxScroll() + ListY()); } // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // clamped 0..maxScrollAmount (:66-68)
	int32 SelectedLayer() const { return SelectedRow >= 1 ? Layers.Num() - SelectedRow : -1; } // the Layers index of the selected row; -1 when the header or nothing is selected (hasValidSelection :112-114)
	void ScrollToSelected(); // setSelected scrolls when clipped (AbstractSelectionList.java:49-58) via scrollToEntry (:254-264)
	void DeleteLayer(); // deleteLayer (:154-163)
	bool HasValidSelection() const { return SelectedRow >= 1; } // getSelected instanceof LayerEntry (:112-114)
	void FooterButtons(TArray<FMCButton>& Out) const; // the two 150x20 button rows, spacing 8/4, centred in the 64px footer (:68-90)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // the caller draws L.MenuBackground first
	EAction Click(int32 Mx, int32 My);
	void Wheel(double ScrollY); // mouseScrolled, only over the list; scrollRate = defaultEntryHeight / 2 = 12 (AbstractSelectionList.java:40)
	EAction Key(int32 Vk); // Escape closes (Screen.java:135-138, onClose :116-119); arrows move the selection (ObjectSelectionList.java:22-46)
	void Char(TCHAR C) { } // charTyped: no widget on this screen takes characters (no EditBox in init :64-95)
};

// PresetFlatWorldScreen.java:45-330. The preset list shows the VISIBLE tag presets in tag order (FlatLevelGeneratorPresetTagsProvider.java:18-27).
struct FMCFlatPresetScreen
{
	enum class EAction : uint8 { None, Select, Cancel, Close, SelectUp, SelectDown };
	struct FPreset { FString Key; FString Icon; FMCFlatWorldResult Settings; }; // key = the registry path, icon = the display item name, settings = preset.settings()
	static const FPreset* PresetTable(); // the nine presets, bottom-to-top layers (FlatLevelGeneratorPresets.java:80-184)
	FMCFlatWorldResult Settings; // the settings the list/selection currently holds; init: parent.settings() (:191)
	FMCEditBox Export;           // :181-182: EditBox(font, 50, 40, width - 100, 20, shareText), setMaxLength(1230)
	int32 Selected = -1;         // the selected preset row, -1 = none (getSelected :45-47)
	double ScrollAmount = 0;
	bool bKeyboardFocus = false, bScrolling = false, bEditFocus = false; // no widget is focused at init here (init :178-205 sets no focus)
	int32 GuiW = 427, GuiH = 240;

	FString Clipboard; // passed to FMCEditBox::Key (EditBox.java:285-357)
	void Open(const FMCFlatWorldResult& In); // init (:178-205): export.setValue(save(parent.settings())) — setValue moves the cursor to the end (EditBox.java:101-110)
	// Geometry: PresetsList super(minecraft, width, height - 117, 80, 24) (:239); no updateSize call, so the ctor geometry stands.
	int32 ListY() const { return 80; }
	int32 ListH() const { return FMath::Max(0, GuiH - 117); }
	int32 ListBottom() const { return ListY() + ListH(); }
	int32 RowWidth() const { return 220; } // getRowWidth default (AbstractSelectionList.java:396-398)
	int32 RowLeft() const { return GuiW / 2 - RowWidth() / 2; } // (:379-381)
	int32 ScrollBarX() const { return RowLeft() + RowWidth() + 6 + 2; } // (:291-294)
	int32 RowCount() const { return 9; } // the VISIBLE tag has nine presets (FlatLevelGeneratorPresetTagsProvider.java:19-27)
	int32 RowTop(int32 Row) const { return ListY() + 2 - (int32)ScrollAmount + 24 * Row; } // repositionEntries, itemHeight 24 (AbstractSelectionList.java:100-102,139-148)
	int32 ContentHeight() const { return 24 * RowCount() + 4; } // (AbstractSelectionList.java:193-202)
	int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); } // (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const { return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32)); } // (AbstractScrollArea.java:99-103,149)
	int32 ScrollBarY() const { return MaxScroll() == 0 ? ListY() : FMath::Max(ListY(), (int32)ScrollAmount * (ListH() - ScrollerHeight()) / MaxScroll() + ListY()); } // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // (:66-68)
	void ScrollToSelected(); // setSelected scrolls when clipped (AbstractSelectionList.java:49-58) via scrollToEntry (:254-264)
	void SelectPreset(int32 Row); // Entry.select (:308-313): setSelected, settings = preset.settings(), export.setValue(save(settings)), moveCursorToStart(false)
	bool SelectActive() const { return Selected >= 0 || Export.Value.Len() > 1; } // updateButtonValidity (:233-235)
	FMCFlatWorldResult MakeResult() const { return MCFlat_FromString(Export.Value, Settings); } // the select button (:194-198): fromString(export.getValue(), settings)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs);
	EAction Click(int32 Mx, int32 My);
	void Wheel(double ScrollY) { if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 12.0); } // mouseScrolled -> list (:207-210); scrollRate = 24 / 2 = 12 (AbstractSelectionList.java:40)
	EAction Key(int32 Vk, bool bShift, bool bCtrl); // Escape closes (:219-222); the edit box takes the keys while focused; Enter/Space on the list selects (:268-279)
	void Char(TCHAR C); // charTyped into the export box while it is focused (EditBox.java:369-383)
};