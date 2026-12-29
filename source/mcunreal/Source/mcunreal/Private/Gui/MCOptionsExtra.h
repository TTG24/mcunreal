// Q194: four option screens missing from MCOptionsScreens — LanguageSelectScreen, CreditsAndAttributionScreen, TelemetryInfoScreen, FontOptionsScreen.
// Same style as FMCOptionsScreens: all drawing goes into FMCGuiList, each graphics call becomes one list call in Java order.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCOptionsList.h"
#include "Gui/MCEditBox.h"

// LanguageInfo record (LanguageInfo.java:8): region, name, bidirectional flag (codec default false, :13).
struct FMCLanguageInfo { FString Code, Region, Name; bool bBidirectional = false; };

// LanguageSelectScreen (options/LanguageSelectScreen.java): OptionsSubScreen with a 36-high header (title + search EditBox),
// the language ObjectSelectionList (18-high entries, 270-wide rows) and a 53-high footer (warning + font/Done buttons).
struct FMCLanguageScreen
{
	TArray<FMCLanguageInfo> Languages;   // caller fills; Open() adds the en_us default when empty
	FMCEditBox Search;                   // maxLength 32 (EditBox.java:42); its focus is the screen's initial one (LanguageSelectScreen.java:54-60)
	bool bCenter = false;                // the list was just made: the first Draw knows the size and centres the selected language; later sizes keep the scroll (repositionElements :84-89)
	FString SelectedCode;                // code of the selected entry, "" = none (LanguageSelectScreen.java:107-117)
	bool bListFocused = false;           // the list holds keyboard focus: selection outline -1 instead of -8355712 (AbstractSelectionList.java:361)
	double ScrollAmount = 0.0;           // scrollAmount (AbstractScrollArea.java:17)
	bool bScrolling = false;             // the scroll bar was grabbed (AbstractScrollArea.java:18,70-77)
	int32 MyGuiW = 0, MyGuiH = 0;        // gui size from the last Draw, for the Click/Drag/Wheel rectangles
	int32 LastSearchX = 0, LastSearchY = 17;   // search EditBox rectangle from the last Draw (EditBox.java:425-498)
	int32 LastFontX = 0, LastFontY = 0, LastDoneX = 0, LastDoneY = 0; // footer button rectangles from the last Draw (LanguageSelectScreen.java:76-80)
	bool bPendingClose = false;          // Done/Enter/double click -> onDone -> setScreen(lastScreen) (LanguageSelectScreen.java:91-102)
	bool bPendingFontScreen = false;     // the options.font button opens FontOptionsScreen (LanguageSelectScreen.java:77-79)

	void Open();
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My, bool bDoubleClick = false); // bDoubleClick = MouseButtonEvent's doubleClick flag (LanguageSelectScreen.java:175-186)
	void Drag(int32 Mx, int32 My, double dY);                 // scroll-bar drag (AbstractScrollArea.java:38-55)
	void Release();                                            // onRelease (AbstractScrollArea.java:58-60)
	void Wheel(double ScrollY);                                // list scroll (AbstractScrollArea.java:28-35), scrollRate 9 = 18/2 (LanguageSelectScreen.java:106)
	void Key(int32 Vk, bool bShift, bool bCtrl);               // Vk of FMCEditBox::Key, except 27 escape, 13 enter, 32 space, 38 up, 40 down
	void Char(TCHAR C);                                        // typed into the search box (EditBox value change -> filterEntries, LanguageSelectScreen.java:45-49)
	bool Back(); // true = close to lastScreen (escape -> onClose, OptionsSubScreen.java:69-75)

private:
	TArray<int32> FilteredIndices() const; // filterEntries (LanguageSelectScreen.java:120-142): name or region contains the filter, case-insensitive
	void ApplySelection();                 // onDone's languageManager.setSelected + options.languageCode (LanguageSelectScreen.java:92-99)
	void CenterScrollOnSelected();         // centerScrollOn (AbstractSelectionList.java:266-279)
	int32 ListY() const { return 36; }     // updateSize positions the list at the header height (AbstractSelectionList.java:174-176; LanguageSelectScreen.java:50)
	int32 ListH() const { return MyGuiH - 36 - 53; } // height - headerHeight - footerHeight (LanguageSelectScreen.java:106; HeaderAndFooterLayout.java:85-87)
	int32 RowLeft() const { return MyGuiW / 2 - 135; } // getX() + width / 2 - rowWidth / 2 with rowWidth 220 + 50 (AbstractSelectionList.java:379-381,396-398; LanguageSelectScreen.java:145-147)
	int32 ContentHeight() const;          // sum of the entry heights + 4 (AbstractSelectionList.java:194-202)
	int32 MaxScroll() const;              // max(0, contentHeight - height) (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const;         // resizing scrollbar (AbstractScrollArea.java:99-103)
	int32 ScrollBarX() const { return RowLeft() + 270 + 6 + 2; } // getRowRight() + scrollbarWidth() + 2 (AbstractSelectionList.java:292-294)
	int32 ScrollBarY() const;             // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount); // clamp to 0..maxScrollAmount (AbstractScrollArea.java:66-68)
	int32 EntryTop(int32 FilteredIndex) const; // list y + 2 - scrollAmount + index * 18 (AbstractSelectionList.java:100-112,139-148)
};

// CreditsAndAttributionScreen (CreditsAndAttributionScreen.java): title header, three 210-wide buttons, Done.
struct FMCCreditsAndAttributionScreen
{
	FMCRichText Title;                   // credits_and_attribution.screen.title (:13)
	int32 MyGuiW = 0, MyGuiH = 0;
	bool bPendingClose = false;          // Done -> onClose -> setScreen(lastScreen) (:33,48-50)
	bool bPendingCredits = false;        // the credits button opens WinScreen(false, back here) (:30,43-45); no link
	FString PendingLink;                 // attribution/licenses ConfirmLinkScreen URL (:31-32), empty = none

	void Open();
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	void Key(int32 Vk, bool bShift, bool bCtrl); // escape closes (:48-50)
	bool Back(); // true = close to lastScreen
};

// One row of the TelemetryEventWidget content: the split lines of a MultiLineTextWidget (or a spacer when Lines is empty),
// Y/H relative to the container top, X already resolved (TelemetryEventWidget.java:128-163; AbstractLayout.java:76,83).
struct FMCTelemetryRow { TArray<FMCRichText> Lines; int32 X = 0, Y = 0, H = 0; bool bCentered = false; };

// TelemetryInfoScreen (telemetry/TelemetryInfoScreen.java) + TelemetryEventWidget (telemetry/TelemetryEventWidget.java):
// 81-high header (title, description, two buttons), the scrolling event list, footer (opt-in check box + two buttons).
struct FMCTelemetryInfoScreen
{
	bool bExtraTelemetryAvailable = true; // Minecraft.extraTelemetryAvailable (Minecraft.java:2400-2402): allowsTelemetry (no state here) && OPTIONAL_TELEMETRY_AVAILABLE user flag
	bool bOptInExtra = false;             // options.telemetryOptInExtra (TelemetryInfoScreen.java:65), read from GMCOptions in Open
	double ScrollAmount = 0.0;           // the event widget's scrollAmount (TelemetryInfoScreen.java:37,76)
	bool bScrolling = false;             // the event widget's scroll bar was grabbed (AbstractScrollArea.java:18,70-77)
	int32 MyGuiW = 0, MyGuiH = 0;
	int32 LastPrivX = 0, LastPrivY = 0, LastFeedX = 0, LastFeedY = 0;  // header button rectangles from the last Draw (TelemetryInfoScreen.java:56-58)
	int32 LastChkX = 0, LastChkY = 0, LastChkW = 0, LastChkH = 0;     // check box rectangle (Checkbox.java:37-38,43-59)
	int32 LastViewX = 0, LastViewY = 0, LastDoneX = 0, LastDoneY = 0; // footer button rectangles (TelemetryInfoScreen.java:71-73)
	bool bPendingClose = false;          // Done -> onClose -> setScreen(lastScreen) (TelemetryInfoScreen.java:73,127-129)
	bool bPendingOpenDataFolder = false; // the show-data button opens the log directory, Blaze3D.openPath (:72,122-124); no path state here
	FString PendingLink;                 // privacy/feedback ConfirmLinkScreen URL (:57-58,114-120), empty = none

	void Open();
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	void Drag(int32 Mx, int32 My, double dY); // scroll-bar drag (AbstractScrollArea.java:38-55)
	void Release();                           // onRelease (AbstractScrollArea.java:58-60)
	void Wheel(double ScrollY);               // event widget scroll (AbstractScrollArea.java:28-35), scrollRate 9 (TelemetryEventWidget.java:36)
	void Key(int32 Vk, bool bShift, bool bCtrl); // escape closes; up/down scroll the event widget (AbstractTextAreaWidget.java:48-60)
	bool Back(); // true = close to lastScreen

private:
	int32 FooterHeight() const { return bExtraTelemetryAvailable ? 50 : 33; } // 33 + Checkbox.getBoxSize 17 when extra telemetry is available (TelemetryInfoScreen.java:31-33; Checkbox.java:69-71)
	int32 EventWidgetX() const { return 20; }                  // the widget (width GuiW - 40) centred in the contents frame (:75; AbstractLayout.java:76)
	int32 EventWidgetY() const { return 81; }                  // min(headerHeight + 30, height - footerHeight - contentHeight) = headerHeight (HeaderAndFooterLayout.java:117-119)
	int32 EventWidgetW() const { return MyGuiW - 40; }         // (:75)
	int32 EventWidgetH() const { return MyGuiH - 81 - FooterHeight(); } // layout.getContentHeight() (:75,86; HeaderAndFooterLayout.java:85-87)
	int32 EventContentHeight() const; // innerHeight + totalInnerPadding 8 (AbstractTextAreaWidget.java:89-91,109-111)
	int32 EventMaxScroll() const;     // max(0, contentHeight - height) (AbstractScrollArea.java:83-85)
	int32 EventScrollerHeight() const; // resizing scrollbar (AbstractScrollArea.java:99-103)
	int32 EventScrollBarY() const;    // (AbstractScrollArea.java:109-113)
	void SetEventScrollAmount(double NewAmount); // clamp to 0..maxScrollAmount (AbstractScrollArea.java:66-68)
	void BuildEventRows(TArray<FMCTelemetryRow>& Out, int32 ContainerWidth) const; // buildContent/addEventType (TelemetryEventWidget.java:51-66,104-119)
};

// FontOptionsScreen (options/FontOptionsScreen.java): a plain OptionsSubScreen — title, the two-option row list, Done.
struct FMCFontOptionsScreen
{
	FMCOptionsList List;                  // the OptionsList of OptionsSubScreen (OptionsSubScreen.java:41)
	bool bPendingClose = false;           // Done -> onClose -> setScreen(lastScreen) (OptionsSubScreen.java:51-53,69-75)
	int32 MyGuiW = 0, MyGuiH = 0;

	void Open();
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	void Drag(int32 Mx, int32 My, double dY); // list scroll-bar/slider drag (FMCOptionsList)
	void Release();                           // onRelease (AbstractScrollArea.java:58-60)
	void Wheel(double ScrollY);               // list scroll (AbstractScrollArea.java:28-35)
	void Key(int32 Vk, bool bShift, bool bCtrl); // escape closes
	bool Back(); // true = close to lastScreen
};