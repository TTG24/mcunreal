// MCEnvAttributeScreen.h — Q393-f3: the F3+5 environment attribute screen. Port of
// CL/gui/screens/debug/DebugEnvironmentAttributeOptionsScreen.java (DEAOSS), opened from
// KeyboardHandler.java:273-281 (options.keyDebugEnvironmentAttributeOptions, keyboard 5, Options.java:733-735;
// P's binding: MCOptions.cpp:325). The gap it fills: queue/out/gaps_debug_text.txt entry 5 — the Help line
// advertises "[F3+5] Environment attributes" (MCDebugText.cpp:771) but the key did nothing.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCEditBox.h"

// The statically selected attribute (DebugEntryEnvironmentAttribute.java:21; getAttribute/setAttribute :23-29).
// Empty string = null. The Attributes tab's selection writes it (DEAOSS:148-153), the Layers tab reads it (:227).
extern FString GMCEnvAttrSelected;
int32 MCEnvAttrShape(const FString& Id); // 0 yes/no, 1 number, 2 anything else, 3 rgb, 4 argb (AttributeTypes)
const TCHAR* MCEnvAttrTypeName(const FString& Id); // without "minecraft:"

// One layer of the attribute (EnvironmentAttributeLayerValues.LayerValue: layerIndex + kind; built at
// EnvironmentAttributeSystem.java:372-391). Kind: 0 Constant, 1 Biome, 2 Timeline, 3 Time-based (weather),
// 4 Time-based (lightning flash) — kindName (:167-176); 3 and 4 both draw as "Time-based" (:172).
struct FMCMCEnvLayerDef
{
	int32 Index = -1; // the layerIndex the Layers tab toggles (:234, :254-257); the -1 "Base value" entry (:370) is not one
	uint8 Kind = 0;
};
const TCHAR* MCEnvLayerKindName(uint8 Kind); // kindName (EnvironmentAttributeSystem.java:167-176)

// The registry (EnvironmentAttributes.java:19-183) in registration order; register() gives every id the
// "minecraft:" namespace (:186-190), and the list shows the full identifiers (DEAOSS:134-140).
const TCHAR* const* MCEnvAttributeIds(int32& Count);

// The layers of AttrId in the current dimension, in the order EnvironmentAttributeSystem adds them:
// the dimension Constant layer when the dimension's attribute map has the attribute (addStaticLayers
// EnvironmentAttributeSystem.java:65-68, :79-81), the Biome layer when any biome provides it (:83-88),
// one Timeline layer per dimension timeline having a track for it (:71-77, :253-265), the weather
// Time-based layer when the attribute is in the WeatherAttributes set and the level can have weather
// (WeatherAttributes.java:13-43; P's stand-in for canHaveWeather is FMCEnvironment's Eval gate,
// MCEnvironment.cpp:203-205: skylight overworld), and finally the flash Time-based layers for
// sky_color / sky_light_factor (ClientLevel.java:272-279, added after addDefaultLayers :273).
// Data: Content/MCUnreal/Data/mcenv.json, the file FMCEnvironment::Load reads (MCEnvironment.cpp:62-115).
void MCEnvBuildLayers(const FString& AttrId, TArray<FMCMCEnvLayerDef>& OutLayers);
bool MCEnvLayerIsDisabled(const FString& AttrId, int32 LayerIndex);            // ValueSampler.isDisabled (EnvironmentAttributeSystem.java:333-335)
void MCEnvSetLayerDisabled(const FString& AttrId, int32 LayerIndex, bool bDisabled); // setLayerDisabled (:100-105, :318-331), via the debugger (EnvironmentAttributeDebugger.java)
bool MCEnvAnyLayerDisabled(const FString& AttrId); // FMCEnvironment::Eval passes over the switched-off layers

// The screen (DEAOSS). Layout: MenuTabBar header with the Attributes/Layers tabs (:65-70, header height =
// bar bottom + 3, :87), HeaderAndFooterLayout footer 33 with the Done button (:71, as DOSC:45); rowWidth =
// min(width - 20, 310) (:98-100); attribute rows 15 high (:43 ITEM_HEIGHT, list itemHeight :119), layer rows
// 25 high (:44, :216) holding a rowWidth x 20 on/off toggle (:248-258, :263); the Attributes tab adds a
// rowWidth x 15 search box (:190, :202) above the list, list top = area.top + 15 + 3 (:203, SPACING :41).
struct FMCMCEnvAttributeScreen
{
	bool bOpen = false;            // KeyboardHandler.java:277
	int32 Tab = 0;                 // 0 Attributes, 1 Layers (:67-68); init selects tab 0 (:73)
	FMCEditBox Search;             // the search box (:190), hint SEARCH (:39), responder -> filterEntries (:194)
	FString Filter;                // the search value (filterEntries :131, matches :108-110)
	double ScrollAmount = 0.0;     // the list scroll (AbstractSelectionList)
	bool bScrolling = false;       // scroll bar grabbed
	bool bListFocused = false;     // a row was clicked last: its outline is white
	double OtherScroll = 0.0;      // the scroll of the tab that is not shown
	int32 GuiW = 0, GuiH = 0;      // last Draw's size; Click/Wheel use it
	TArray<FString> Rows;          // the attribute rows drawn last: Rows[0] = "(none)" (:133), then the filtered, sorted registry (:134-143)
	TArray<FMCMCEnvLayerDef> Layers; // the Layers tab entries (refreshEntries :225-242), refreshed on every layout (:286-291)
	int32 ContentRows = 0;         // rows * 15 (Attributes) or * 25 (Layers)

	void Open();                  // init (:64-75): tab 0 (:73), fresh search box, selection = the entry equal to GMCEnvAttrSelected (:122-123)
	void UpdateSearch();          // filterEntries (:131-146): "(none)" first, registry filtered by matches (:108-110), sorted by name (:142)
	void RefreshLayers();         // LayerList.refreshEntries (:225-242): the selected attribute's layers with layerIndex >= 0 (:234)
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button);
	void Wheel(double ScrollY);
	void Drag(int32 Mx, int32 My, double dY);
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); // Clip = the system clipboard for the edit box (EditBox.java:331-341)
	void Char(TCHAR C);

	int32 RowWidth() const { return FMath::Min(GuiW - 20, 310); } // rowWidth (:98-100)
	int32 ContentX() const { return GuiW / 2 - RowWidth() / 2; }  // the rowWidth column centred (ObjectSelectionList)
	int32 HeaderH() const { return 27; }  // the 24-high MenuTabBar (MenuTabBar.java:18) + 3 (repositionElements :86-87)
	int32 TabW() const { return (FMath::Min(400, GuiW) - 28) / 2; } // MenuTabBar.arrangeElements (MenuTabBar.java:49-61), rounded up to even below
	int32 TabWidth() const { return (TabW() + 1) / 2 * 2; }
	int32 TabX() const { return ((GuiW - (FMath::Min(400, GuiW) - 28)) / 2 + 1) / 2 * 2; }
	void SelectTab(int32 NewTab);  // selectTab: the new tab lays itself out, its list keeps its own scroll
	int32 ListTop() const { return Tab == 0 ? HeaderH() + 15 + 3 : HeaderH(); } // AttributesTab.doLayout (:201-206); LayersTab (:286-291) has no search box
	int32 ListH() const { return Tab == 0 ? GuiH - HeaderH() - 33 - 15 - 3 : GuiH - HeaderH() - 33; } // the tab area minus the search row (:204) and the 33 footer (:71)
	int32 RowH() const { return Tab == 0 ? 15 : 25; } // ITEM_HEIGHT / LAYER_ITEM_HEIGHT (:43-44)
	int32 RowTop(int32 Index) const { return ListTop() + 2 + Index * RowH() - (int32)ScrollAmount; } // getFirstEntryY = y + 2
	int32 MaxScroll() const { return FMath::Max(0, ContentRows - ListH()); }
	int32 ScrollerHeight() const;                                  // AbstractScrollArea.java:99-113, as MCDebugOptionsScreen.cpp:361-366
	int32 ScrollBarY() const;                                      // (:109-113)
	void SetScrollAmount(double NewAmount);                        // clampScrollAmount (:66-68)
};
extern FMCMCEnvAttributeScreen GMCEnvAttributeScreen;