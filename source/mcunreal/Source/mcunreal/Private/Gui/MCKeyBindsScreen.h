// Q141: the key binds screen, ported from CL/gui/screens/options/controls/KeyBindsScreen.java over
// KeyBindsList.java (ContainerObjectSelectionList, item height 20, row width 340) laid out by
// HeaderAndFooterLayout (header 33, footer 33). Key mappings come from GMCOptions (Player/MCOptions.h).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "InputCoreTypes.h"
#include "Gui/MCGuiOps.h"

// KeyMapping.getTranslatedKeyMessage = key.getDisplayName (KeyMapping.java:178-180); the bound key's display text
// ("P" for key.keyboard.p). Defined at MCKeyBindsScreen.cpp:15, file scope. Used by the other-players toast (MCToasts.cpp).
FMCRichText MCBoundKeyMessage(const FString& KeyName);

struct FMCKeyBindsScreen
{
	TArray<int32> Rows;             // GMCOptions.Keys indices in KeyBindsList ctor order: cloned + Arrays.sort (KeyBindsList.java:28-29)
	int32 SelectedKey = INDEX_NONE; // selectedKey (KeyBindsScreen.java:19) as a GMCOptions.Keys index, -1 = null
	double LastKeySelection = 0.0;  // lastKeySelection millis (KeyBindsScreen.java:20, set at :102)
	TFunction<void()> OnChanged;    // fired after a key changed or was reset (resetMappingAndUpdateButtons, KeyBindsList.java:49-53)

	void Layout(int32 NewGuiW, int32 NewGuiH);                  // repositionElements + refreshEntries (KeyBindsScreen.java:53-56,58-60)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // title, list, footer buttons, conflict tooltip
	bool Click(double Mx, double My, int32 Button);             // mouseClicked (KeyBindsScreen.java:76-85) then the widgets
	bool KeyPressed(const FKey& Key);                           // keyPressed (KeyBindsScreen.java:88-108)
	void Wheel(double ScrollY);                                 // list scroll (AbstractScrollArea.java:28-35), scrollRate 20 / 2 (AbstractSelectionList.java:40)
	void Drag(int32 Mx, int32 My, double dY);                   // scroll-bar drag (AbstractScrollArea.java:38-55)
	void Release() { bScrolling = false; }                      // onRelease (:57-60)

private:
	int32 GuiW = 0, GuiH = 0;
	double ScrollAmount = 0.0; // scrollAmount (AbstractScrollArea.java:17)
	bool bScrolling = false;   // scrolling: the scroll bar was grabbed (AbstractScrollArea.java:18,70-73)
	int32 LastMx = 0, LastMy = 0; // graphics.mouseX()/mouseY() for the wheel (AbstractScrollArea.java:122,130)
	int32 HoverCollisionY = 0;    // y of the hovered conflicting change button, for the tooltip position
	FString HoverNames;           // comma-separated conflicting key names for the tooltip (KeyBindsList.java:163-178)

	int32 ListY() const { return 33; }                        // headerHeight default 33 (HeaderAndFooterLayout.java:11,22)
	int32 ListH() const { return GuiH - 66; }                 // contentHeight = screen.height - headerHeight - footerHeight (:85-87)
	int32 RowLeft() const { return GuiW / 2 - 170; }          // getX() + width / 2 - rowWidth / 2, rowWidth 340 (AbstractSelectionList.java:379-381; KeyBindsList.java:60-62)
	int32 ScrollBarX() const { return RowLeft() + 340 + 6 + 2; } // getRowRight() + scrollbarWidth() + 2 (AbstractSelectionList.java:292-294); width 6 (AbstractScrollArea.java:149)
	int32 RowTop(int32 Index) const;                          // repositionEntries (AbstractSelectionList.java:139-148); every row is 20 high (KeyBindsList.java:21,26)
	int32 ContentHeight() const { return Rows.Num() * 20 + 4; } // sum of entry heights + 4 (AbstractSelectionList.java:194-202)
	int32 MaxScroll() const;                                  // max(0, contentHeight - height) (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const;                             // resizing scrollbar (AbstractScrollArea.java:99-103)
	int32 ScrollBarY() const;                                 // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount);                   // clamp to 0..maxScrollAmount (AbstractScrollArea.java:66-68)
	void BuildRows();                                         // sort like KeyBindsList.java:28-46
};