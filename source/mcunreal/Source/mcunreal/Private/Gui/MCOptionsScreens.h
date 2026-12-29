#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCOptionsList.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCOptionsExtra.h" // Q196: Language / Credits / Telemetry / Font screens (Q194)
#include "Gui/MCPackScreen.h"   // Q196: the resource packs screen (Q195)
#include "Gui/MCFocusNav.h"     // Q385: the shared keyboard focus navigation (Screen.java:134-165)
#include "Gui/MCWinScreen.h"    // Q196: the credits button opens WinScreen(false, back here) (CreditsAndAttributionScreen.java:30,43-45)

// Q385: what each Nav.Items entry is; the sub page's screen children are the list, Done and the Accessibility link
// (OptionsSubScreen.java:41,51-53,79-85), the main page's are its header fov slider, online button, grid buttons and Done (OptionsScreen.java:110-134).
enum class EMCFocusKind : uint8 { List, Done, Link, FovSlider, Online, Grid };

// Port of CL gui/screens/options/* screens: main options grid + the sub screens and their rows.
// All drawing goes into FMCGuiList; each graphics call becomes one list call in Java order.
struct FMCOptionsScreens
{
	enum class EPage : uint8 { Main, Sound, Skin, Chat, Mouse, Controls, Online, Accessibility, Video, KeyBinds, Language, ResourcePacks, Telemetry, Credits, FontOptions, Look }; // Q196: the four new main-grid pages (OptionsScreen.java:60-77) + the Font page opened from Language (LanguageSelectScreen.java:77-79)
	EPage Page = EPage::Main;

	// Q196: the open page's own screen structs; Draw/Click/Key/Char/Wheel/Drag/Release dispatch to them.
	FMCLanguageScreen LanguageScreen;
	FMCPackScreen PackScreen;
	FMCTelemetryInfoScreen TelemetryScreen;
	FMCCreditsAndAttributionScreen CreditsScreen;
	FMCFontOptionsScreen FontScreen;
	FMCWinScreen CreditsWin;                       // the credits button opens WinScreen(false, back here) (CreditsAndAttributionScreen.java:43-45)
	bool bCreditsWinOpen = false;                  // the Win screen replaces the credits page while open

	void Open(EPage NewPage);
	bool Back(); // false = leave the options screen
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	void Drag(int32 Mx, int32 My, double dY);
	void Release();
	void Letgo(); // the page is gone while a slider or bar was held: nothing stays grabbed, no sound
	void Wheel(double ScrollY);
	bool KeyPress(const struct FKey& Key, bool bShift, bool bCtrl); // one key of the keyboard for the open page, but KeyBinds; false: not a key of a screen, its character may be typed
	bool bLeave = false;                          // the Done button of the main page was pressed with a key: the owner closes the screen
	void Key(int32 Vk, bool bShift, bool bCtrl); // Q196: Screen.keyPressed -> the open page; the Vk codes are the table of FMCGameScreens::Key (MCGameScreens.cpp:461-477)
	void FocusKey(int32 Vk, bool bShift);        // Q385: Main and sub pages keyboard focus (Screen.java:134-162)
	void Char(TCHAR C);                          // Q196: Screen.charTyped -> the search box of the open page (Screen.java:133-135)
	FMCLinkPage LinkPage;                          // a link screen opened from the page: accessibility guide, attribution, licenses, privacy statement, feedback (trusted), or the Xbox settings (privacy)
	TFunction<void()> LeaveTo;                     // set after Open(Chat): the chat page was opened by another screen, which is its lastScreen
	FMCFriendsConfirmPage FriendsAsk;              // FriendsListConfirmScreen of the online options
	bool LayerOpen() const { return LinkPage.bOpen || FriendsAsk.bOpen; } // one of the two is the open screen and paints its own background
	bool DrawsOwnBackground() const { return LayerOpen() || Page == EPage::Language || Page == EPage::Telemetry || Page == EPage::Credits || Page == EPage::FontOptions; } // the Q194 pages draw L.MenuBackground inside Draw (MCOptionsExtra.cpp:322,414); the Win screen draws its own (MCGameScreens.cpp:274); the Pack screen needs the caller's (MCPackScreen.h:37)

private:
	FMCOptionsList List;                                  // Q139 row list, contents area of OptionsSubScreen (OptionsSubScreen.java:36)
	FMCSlider FovSlider;                                  // fov slider button in the main screen header (OptionsScreen.java:51,120)
	bool bMirrorScrolling = false;                        // mirrors FMCOptionsList bScrolling for row geometry while dragging the scrollbar
	double MirrorScroll = 0.0;                            // mirrors FMCOptionsList ScrollAmount (its own copy, rows scroll with it)
	double LastMx = 0.0, LastMy = 0.0;                    // last mouse position, for the list's cycle-button-under-mouse wheel check (OptionsList.java:60-77)
	int32 MyGuiW = 0, MyGuiH = 0;                         // gui size from the last Draw, for the Click/Drag/Wheel rectangles
	EPage LastControlsFrom = EPage::Main;                 // ControlsScreen is opened from Main or from the Accessibility controls link (AccessibilityOptionsScreen.java:35)
	double StartupBackend = TNumericLimits<double>::Max(); // preferredGraphicsBackend at startup (Options.java:1059-1061)
	double StartupDXGI = TNumericLimits<double>::Max();   // preferDXGIPresent at startup (Options.java:1060-1061)
	double CreditsWinAccumMs = 0.0;                       // Q196: drives CreditsWin.Tick at 20 Hz like MCTickCombat (MCUnrealPlayerController.cpp:3290-3298)
	double LastCreditsWinMs = -1.0;                      // Q196: last Draw time for the credits Win tick

	// Q385: keyboard focus state. Nav holds the screen-level children; a focused list row child is FocusRow/FocusChild.
	FMCFocusNav Nav;                                       // children in insertion order, Focused index or -1 (CEH:148-176)
	TArray<uint8> FocusKinds;                              // EMCFocusKind per Nav.Items entry, parallel array
	bool bKbFocus = false;                                 // last input was the keyboard (AW:226; ASB:37); false on mouse input
	int32 FocusRow = INDEX_NONE, FocusChild = -1;         // the focused row child inside the list (-1 = focus outside the list)
	bool bSliderArmed = false;                            // the focused row slider's canChangeValue (ASB:28): Enter/Space toggles, Tab arms (ASB:93-103)
	int32 ExclMode = -1; bool bExclDrag = false;          // the Video exclusive fullscreen slider (row 1 child 0, VideoSettingsScreen.java:119-156): index of the monitor's mode, -1 = the current one
	void DragExcl(int32 Mx); void ApplyExcl();

	void TakeLinks();                                     // the link a page has just asked for opens the ConfirmLinkScreen over it
	void RebuildFocus();                                  // rebuild Nav.Items + FocusKinds for Page (widgets laid out in Draw)
	void PressOverlay(int32 Id);                          // overlay button Id 1-9 click action, shared by Click and the keyboard press
	int32 RowChildCount(int32 Row) const;                 // focusable children of the row (OptionsList.Entry.children, OptionsList.java:155-169)
	bool RowChildRect(int32 Row, int32 Child, int32& CX, int32& CY, int32& CW, int32& CH, FString& Key, int32& OverlayId) const; // child geometry; Key = option key or "", OverlayId = -1 or Id
	bool RowChildIsSlider(int32 Row, int32 Child) const;          // the row child is a slider (option Float/Int or the Video exclusive slider)
	bool RowChildActive(int32 Row, int32 Child) const;   // Q418: the row child's widget is active and takes keyboard focus (AbstractWidget.java:164-170 nextFocusPath null when !active); MCOptionRowActive for option children
	void FocusRowChild(int32 Row, int32 Child);           // focus a row child + setSelected -> scrollToEntry (ASL:49-58,254-264)
	void DescendIntoList(int32 StartDir, int32 Index);          // ContainerObjectSelectionList.nextFocusPath arrow branch (COSL.java:37-70)

	void BuildRows();                                     // fills List.Rows for Page, in Java order
	void OverlayButtons(TArray<FMCButton>& Out) const;    // the row widgets that are not GMCOptions rows, positioned on their rows
	int32 TitleWCache = 0;                                // title width from the last Draw, for the Click rectangles
	double VideoScroll = 0.0;                             // where the video page stood when our own was opened
	int32 LookRow() const;                                // Video: the row of the button to our own page
	int32 RowTop(int32 Index) const;                      // list row top Y, replicating FMCOptionsList::RowTop
	int32 ContentHeight() const;
	int32 MaxScroll() const;
	int32 ScrollerHeight() const;
	bool IsRestartRequired() const;                       // Options.isRestartRequiredToApplyVideoSettings (Options.java:1059-1061)
	void SyncFov();                                       // writes FovSlider.Value back into GMCOptions "fov"
	void DrawMain(FMCGuiList& L, int32 Mx, int32 My, double NowMs);
	void DrawSub(FMCGuiList& L, int32 Mx, int32 My, double NowMs);
	void CommitPacks();                                   // Q196: onClose -> commit -> GMCOptions.Strings "resourcePacks" (PackSelectionScreen.java:92-96; PackSelectionModel.java:52-59)
	void LoadSavedPacks();                                // Q196: the saved selection applied after PackScreen.Open() (the repository reads options.resourcePacks, PackSelectionModel.java:37-40)
	void OpenCreditsWin();                                // Q196: Win.Open(false, ...) with the same text files as OpenWin (MCGameScreens.cpp:598-600)
};