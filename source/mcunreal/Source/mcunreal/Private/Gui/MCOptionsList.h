// Q139: the scrolling options list, ported from CL/gui/components/OptionsList.java over ContainerObjectSelectionList/AbstractSelectionList (scroll bar, separators, list background) and layouts/HeaderAndFooterLayout.java.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

struct FMCOptionsList
{
	struct FRow { FString Left, Right, Header; bool bBig = false; }; // Left/Right = option keys ("" = empty slot); Header = header caption key, non-empty makes it a header row
	TArray<FRow> Rows;
	TFunction<void(const FString& Key)> OnChanged; // fired with the option key after a value changed (instance.set + options.save, OptionInstance.java:217-221)
	// Q418: whether the high_contrast resource pack is among the repository's available ids (ResourcePackRepository.getAvailableIds().contains, AccessibilityOptionsScreen.java:57-61); true default = the built-in pack is always discovered (ClientPackSource.java:30-43). Set by FMCOptionsScreens.
	bool bHighContrastAvailable = true;

	void Layout(int32 NewGuiW, int32 NewGuiH);                 // list = (0, headerHeight 33, GuiW, GuiH - 33 - 33) (OptionsList.java:21-25; HeaderAndFooterLayout.java:11,22,85-87)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // extractWidgetRenderState order (AbstractSelectionList.java:216-223)
	bool Click(int32 Mx, int32 My, bool bShift);               // AbstractContainerWidget.mouseClicked:73-76 -> widget onClick/onPress
	void Drag(int32 Mx, int32 My, double dY);                  // scroll-bar drag (AbstractScrollArea.java:38-55) or slider onDrag (ASB:139-143,154-161)
	void Letgo() { bScrolling = false; DragRow = INDEX_NONE; }  // Release without the sound
	void Release();                                             // onRelease (AbstractScrollArea.java:58-60; ASB:149-153)
	void Wheel(double ScrollY);                                 // cycle button under the mouse first (AbstractCycleButton.java:82-90), else list scroll (AbstractScrollArea.java:28-35)

	// Q385: keyboard focus state, set by FMCOptionsScreens before Draw; Draw marks the focused row widget (AW:223-230 isHighlighted).
	int32 FocusRow = INDEX_NONE, FocusChild = -1; // the focused row and the child index inside it (-1 = focus outside the list)
	bool bKeyboardFocus = false;                  // the last input was the keyboard (AW:226; ASB:37)
	bool bFocusArmed = false;                     // the focused slider's canChangeValue (ASB:28), mirrored from FMCOptionsScreens
	double GetScroll() const { return ScrollAmount; }           // scrollAmount() for the mirror in FMCOptionsScreens
	void ScrollBy(double Amount);                                // scroll(amount) (AbstractSelectionList.java:281-283)
	void ScrollToEntry(int32 EntryY, int32 EntryH);              // scrollToEntry (AbstractSelectionList.java:254-264)
	void SetScrollAmount(double NewAmount);                      // clamp to 0..maxScrollAmount (AbstractScrollArea.java:66-68); Q418 list.setScrollAmount(0.0) on ctrl+wheel GUI scale (VideoSettingsScreen.java:282)

private:
	int32 GuiW = 0, GuiH = 0;
	double ScrollAmount = 0.0; // scrollAmount (AbstractScrollArea.java:17)
	bool bScrolling = false;   // scrolling: the scroll bar was grabbed (AbstractScrollArea.java:18,70-73)
	int32 DragRow = INDEX_NONE, DragSlot = 0; // row/slot of the slider being dragged (ASB:29 dragging)
	int32 LastMx = 0, LastMy = 0;             // graphics.mouseX()/mouseY() for the wheel and the scroll-bar hover (AbstractScrollArea.java:122,130)

	int32 ListY() const { return 33; }                           // headerHeight default 33 (HeaderAndFooterLayout.java:11,22)
	int32 ListH() const { return GuiH - 66; }                    // contentHeight = screen.height - headerHeight - footerHeight (HeaderAndFooterLayout.java:85-87)
	int32 RowLeft() const { return GuiW / 2 - 155; }             // getX() + width / 2 - rowWidth / 2 with rowWidth 310 (AbstractSelectionList.java:379-381; OptionsList.java:63-65,157)
	int32 ScrollBarX() const { return RowLeft() + 310 + 6 + 2; } // getRowRight() + scrollbarWidth() + 2 (AbstractSelectionList.java:292-294); width 6 (AbstractScrollArea.java:149)
	int32 RowHeight(int32 Index) const;                          // 25 default (OptionsList.java:18,22); header rows paddingTop + 18 (:56-60)
	int32 RowTop(int32 Index) const;                             // repositionEntries (AbstractSelectionList.java:139-148)
	int32 ContentHeight() const;                                 // sum of the entry heights + 4 (AbstractSelectionList.java:194-202)
	int32 MaxScroll() const;                                     // max(0, contentHeight - height) (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const;                                // resizing scrollbar (AbstractScrollArea.java:99-103)
	int32 ScrollBarY() const;                                    // (AbstractScrollArea.java:109-113)
};

struct FMCOption;
FString MCGenericLabel(const FString& Name, const FString& Value); // "name: value"
FString MCOptionValueText(const FMCOption& O);                     // the translated value
// Q385: slider/cycle conversions shared with FMCOptionsScreens keyboard navigation.
double MCOptionToSlider(const FMCOption& O);                       // IntRangeBase.toSliderValue (OptionInstance.java:336-342) / UnitDouble (OptionInstance.java:615-621)
double MCOptionFromSlider(const FMCOption& O, double Slider);      // IntRangeBase.fromSliderValue (OptionInstance.java:344-350) / UnitDouble (OptionInstance.java:619-621)
bool MCOptionIsCycle(const FMCOption& O);                          // a cycle button (OptionInstance.Enum, LazyEnum, BOOLEAN_VALUES, ClampingLazyMaxIntRange), else a slider
bool MCOptionCycle(const FString& Key, int32 Delta);               // AbstractCycleButton.cycleValue (:68-74) on the option; false: nothing to cycle
bool MCOptionStep(const FMCOption& O, int32 Dir, double& NewValue); // next / previous of the integer ranges (OptionInstance.java:505-540): an arrow key on a slider moves by one step; false: a continuous slider
TArray<FString> MCSound_Devices();                                 // Sound/MCSoundEngine.cpp: SoundManager.getAvailableSoundDevices
void MCSound_Reload();                                             // Sound/MCSoundEngine.cpp: SoundManager.reload with the device and the directional audio of the options, then the click (Options.java:978-983)
int32 MCOptionCycleCount(const FMCOption& O);                      // BOOLEAN_VALUES 2 (OptionInstance.java:39) else EnumKeys (OptionInstance.java:286-306)
// Q417: the translation key of the option's hover tooltip (Options.java); "" = OptionInstance.noTooltip() (the field was built without a tooltip), show nothing.
FString MCOptionTooltipKey(const FString& Name, const FMCOption& O);
// Q418: whether the row's option widget is active. maxAnisotropyBit only when texture filtering is ANISOTROPIC (VideoSettingsScreen.java:178-181); highContrast only with the high_contrast pack available (AccessibilityOptionsScreen.java:57-61); rotateWithMinecart only with the minecart improvements feature (AccessibilityOptionsScreen.java:63-66,87-89); else true.
bool MCOptionRowActive(const FMCOptionsList& List, const FString& Key);
