// MCDebugOptionsScreen.h — Q356: the F3+F6 debug options screen. Port of CL/gui/screens/debug/DebugOptionsScreen.java (DOSC),
// opened from KeyboardHandler.java:259-271 (key.debug.debugOptions, default F6, Options.java:715) while the debug modifier is held.
// Entry statuses live in GMCDebugEntries (port of DebugScreenEntryList.java, saved in debug-profile.json, :43 — the folder the
// options are saved in, FPaths::ProjectSavedDir, MCGameScreens.cpp:465). Profiles from DebugScreenEntries.java:128-162.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCEditBox.h"

// DebugScreenEntryStatus.java:7-9 ordinal order; serialized names "alwaysOn"/"inOverlay"/"never" (:7-9 getSerializedName).
enum { MCDEStatusAlwaysOn = 0, MCDEStatusInOverlay = 1, MCDEStatusNever = 2 };
// DebugScreenProfile.java:7-8; serialized names "default"/"performance" (:23-25). -1 = no profile (DebugScreenEntryList.java:66,101).
enum { MCDProfileDefault = 0, MCDProfilePerformance = 1 };

// One registered entry (DebugScreenEntries.java:12-62, registration :69-126). Category: DebugEntryCategory.java:7-12 —
// 0 SCREEN_TEXT (sortKey 1.0, default, DebugScreenEntry.java:14-15), 1 RENDERER (sortKey 2.0, every DebugEntryNoop, :33-34).
// Allowed: isAllowed(reducedDebugInfo) — 0 default !reduced (DebugScreenEntry.java:10-12, and Noop(false) :10-12,28-30),
// 1 always true (the overrides listed in DebugScreenEntries' entries), 2 env attributes: !reduced && canUseRestrictedDebugFeatures
// (DebugEntryEnvironmentAttribute.java:32-34, DebugScreenEntries.java:120-125; P has no restricted-features flag, FMCDebugInput
// defaults bRestrictedFeatures true).
struct FMCMDebugEntryDef
{
	const TCHAR* Name;      // identifier path, ResourceKey "minecraft:<name>" (DebugScreenEntries.java:65-67)
	uint8 Category;         // 0 SCREEN_TEXT, 1 RENDERER
	uint8 Allowed;          // 0 default, 1 always, 2 env attribute
};
const FMCMDebugEntryDef* MCDebugEntryDefs(int32& Count); // the registry in DebugScreenEntries.java:70-125 order
bool MCDebugEntryAllowed(const TCHAR* Name, bool bReduced); // entry.isAllowed(reducedDebugInfo) (DebugScreenEntry.java:10-12 and the overrides)

// Minecraft.debugEntries: DebugScreenEntryList.java. allStatuses (:34), profile (:37, null = custom), isOverlayVisible (:36).
struct FMCMDebugEntryList
{
	TMap<FString, int32> Statuses; // allStatuses (:34): path -> MCDEStatus*
	int32 Profile = MCDProfileDefault; // :37; -1 custom (resetStatuses :66, setStatus :101)

	void Load();                                          // :48-75: no file -> resetToProfile(DEFAULT) (:50-53); parse failure -> DEFAULT + save (:68-72)
	void Save();                                          // :179-191: {"profile":"<name>"} or {"custom":{...}} (SerializedOptions :193-204)
	void ResetToProfile(int32 P);                         // :82-85
	void LoadProfile(int32 P);                            // :87-90
	int32 GetStatus(const FString& Name) const;           // :92-94, missing = NEVER
	void SetStatus(const FString& Name, int32 Status);    // :100-105: profile = null, put, rebuild, save
	bool IsUsingProfile(int32 P) const { return Profile == P; } // :175-177
	bool AnyAlwaysOn() const;
	// rebuildCurrentList (:155-169): ALWAYS_ON, or IN_OVERLAY while the overlay is visible, and isAllowed(reduced).
	// P draws the overlay only while it is visible (MCHudWidget.cpp:126), so the visibility gate lives in MCDebug_Lines.
	bool IsEnabledByStatus(const FString& Name) const;
};
extern FMCMDebugEntryList GMCDebugEntries;

// The screen (DOSC). Layout: HeaderAndFooterLayout header 61, footer 33 (:45); option column 350 wide (getRowWidth :285-287),
// item height 20 (:266); search box 350/3 = 116 wide (:62); profile buttons 120 (:102), done 60 (:75), footer spacing 4 (:69).
struct FMCMDebugOptionsScreen
{
	bool bOpen = false;          // KeyboardHandler.java:267, :260-261
	FMCEditBox Search;           // searchBox (:62), hint SEARCH (:64), responder -> updateSearch (:63)
	FString Filter;              // the search value (updateSearch :293 uses the raw value, contains is case-sensitive)
	double ScrollAmount = 0.0;   // OptionList scroll (ContainerObjectSelectionList)
	bool bScrolling = false;     // scroll bar grabbed
	int32 GuiW = 0, GuiH = 0;    // last Draw's size; Click/Wheel use it
	TArray<int32> Rows;          // rows drawn last: < 0 = category header with the category id, >= 0 = entry table index
	int32 ContentRows = 0;       // rows * 20

	void Open();                 // init state: fresh search box (:62), scroll reset, profiles per GMCDebugEntries (:103)
	void UpdateSearch();         // :293-311: clear, sorted registry filtered by category + name contains, category headers on change
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button);
	void Wheel(double ScrollY);
	void Drag(int32 Mx, int32 My, double dY);
	bool Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip); // Clip = the system clipboard for the edit box copy/paste (EditBox.java:331-341), as GameRules.Key
	void Char(TCHAR C);

	int32 ContentX() const { return GuiW / 2 - 175; } // the 350-wide column centred (ContainerObjectSelectionList)
	int32 ListTop() const { return 61; }              // header height (DOSC:45)
	int32 ListH() const { return GuiH - 61 - 33; }    // content height between header 61 and footer 33 (:45)
	int32 RowTop(int32 Index) const { return ListTop() + Index * 20 - (int32)ScrollAmount; } // ITEM_HEIGHT 20 (:266)
	int32 MaxScroll() const { return FMath::Max(0, ContentRows - ListH()); }
	int32 ScrollerHeight() const;                                  // AbstractScrollArea.java:99-113, same as MCSocialScreen.cpp:75-80
	int32 ScrollBarY() const;                                      // (:109-113)
	void SetScrollAmount(double NewAmount);                        // clampScrollAmount (:66-68)
};
extern FMCMDebugOptionsScreen GMCDebugOptionsScreen;