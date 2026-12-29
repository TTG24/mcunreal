// MCErrorScreens.h — Q276: ErrorScreen, DatapackLoadFailureScreen, OutOfMemoryScreen, AccessibilityOnboardingScreen
// (CL/gui/screens). Layout numbers cited to S/c264/net/minecraft/client/gui/screens/*.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCConfirmScreens.h" // FMCAlertScreen for the safe-mode-failed alert (WorldOpenFlows.java:502-514)

// ErrorScreen.java:15-48: own gradient background instead of the menu one (:41-43), title StringWidget centred at
// (width/2, 90) (:36), message = MultiLineLabel.create(font, messageText, width - 50) (:27) drawn with
// visitLines(CENTER, width/2, 110, 9) (:37), one GUI_CANCEL button 200x20 at (width/2 - 100, 140) -> setScreen(null)
// (:28-30). shouldCloseOnEsc false (:46-48): escape does nothing.
struct FMCErrorScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title, MessageText; // ctor args (:20-23): selectWorld.unable_to_load + the LevelStorageException message
	mutable TArray<FMCRichText> Lines; // MCGui_Split(MessageText, GuiW - 50) (:27), rebuilt in Draw; mutable so const Draw can refill it
	FMCRichText CancelText;         // gui.cancel (GUI_CANCEL, :28)
	FMCButton CancelButton;         // 200x20 at (GuiW/2 - 100, 140) (:28-30)
	TFunction<void()> OnCancel;     // setScreen(null) (:29), the caller returns to where it came from

	void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InMessage);
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk); // shouldCloseOnEsc false (:46-48), always false
};

// DatapackLoadFailureScreen.java:12-46: title = datapackFailure.title (:16-20); message = getTitle() itself
// (:25, MultiLineLabel.create(font, getTitle(), width - 50)) centred at (width/2, 70) lineHeight 9 (:37-41),
// no title StringWidget is drawn. safeMode button 150x20 at (width/2 - 155, height/6 + 96) -> safeModeCallback (:26-30),
// GUI_BACK 150x20 at (width/2 - 155 + 160, height/6 + 96) -> cancelCallback (:31-33). shouldCloseOnEsc false (:44-46).
struct FMCDatapackLoadFailureScreen
{
	int32 GuiW = 0, GuiH = 0;
	bool bInWorld = true;            // extractBackground default (Screen.java:446-456); opened while a world load is pending
	FMCRichText MessageText;         // getTitle() = datapackFailure.title (:16-20,25)
	mutable TArray<FMCRichText> Lines; // MCGui_Split(MessageText, GuiW - 50) (:25), rebuilt in const Draw
	FMCRichText SafeModeText, BackText; // datapackFailure.safeMode (:26) / gui.back (:31)
	FMCButton SafeModeButton, BackButton; // both 150x20 (:26,31)
	TFunction<void()> OnSafeMode;    // safeModeCallback (:26-30): retry the world load in safe mode
	TFunction<void()> OnCancel;      // cancelCallback (:31-33): safeClose + back to where we came from

	void Open(int32 W, int32 H);     // size + labels from datapackFailure.title / datapackFailure.safeMode / gui.back; keeps the callbacks
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk);              // shouldCloseOnEsc false (:44-46), always false
};

// OutOfMemoryScreen.java:9-39: HeaderAndFooterLayout with header 33, footer 33 (:14); title StringWidget in the
// header (:22); message = FocusableTextWidget.builder(outOfMemory.message, font).maxWidth(300) (MESSAGE_WIDTH :12-13,23)
// in the contents; footer LinearLayout.horizontal().spacing(8) (:24) with GUI_TO_TITLE -> new TitleScreen (:25) and
// menu.quit -> minecraft.stop() (:26), buttons 150x20. shouldCloseOnEsc false (:37-39).
struct FMCOutOfMemoryScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText Title;               // outOfMemory.title (:11-12,22)
	FMCRichText MessageText;         // outOfMemory.message (:12-13,23)
	mutable TArray<FMCRichText> Lines; // MCGui_Split(MessageText, 300) (:13,23 maxWidth), rebuilt in const Draw
	FMCRichText ToTitleText, QuitText; // gui.toTitle (:25) / menu.quit (:26)
	FMCButton ToTitleButton, QuitButton; // both 150x20 (:25-26)
	TFunction<void()> OnToTitle;     // :25
	TFunction<void()> OnQuit;        // minecraft.stop() (:26)

	void Open(int32 W, int32 H);     // size + labels; keeps the callbacks
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk);              // shouldCloseOnEsc false (:37-39), always false
};

// AccessibilityOnboardingScreen.java:26-188: HeaderAndFooterLayout header initTitleYPos() = 90 (:42,106-108), footer 33.
// Contents = vertical LinearLayout (rowSpacing 0, cells alignHorizontallyCenter + padding 4, :59-60) holding the title
// FocusableTextWidget (maxWidth 374 = TEXT_WIDGET_WIDTH :35, cell padding 8, :61) above a GridLayout (cell padding 4,
// :62-63) filled by RowHelper(2) (:64) with narrator (:65-69, only when narrator().createButton succeeds; active =
// narratorAvailable = narrator.isActive() :53,67), sound (SpriteIconButton options.sounds, icon/music_notes 16x16, :71-76),
// accessibility (CommonButtons.accessibility(150), icon/accessibility 15x15, label accessibility.onboarding.accessibility.button,
// CB:17-25, :77) and language (CommonButtons.language(150), icon/language 15x15, CB:7-14, :78-82); footer Continue 150x20
// -> onClose (:83). Fade: fadeInStart on the first update, fade = elapsed/2000, widgetAlpha = clampedMap(fade, 0.5, 1, 0, 1)
// (:139-155); Continue/onClose override starts fadeOutStart (:111-115), fade = 1 - elapsed/1000 (FADE_OUT_TIME :34),
// at fade <= 0 close(true, onClose): options.onboardingAccessibilityFinished() (Options.java:1498-1501) + Narrator.clear()
// + the runnable (:121-128,157-169). Logo drawn over everything at alpha 1.0 (:173-176, LogoRenderer.java:31-41,
// keepLogoThroughFade :36). Narration: 40-tick delay then narrator.say(accessibility.onboarding.screen.narrator) (:178-187).
struct FMCAccessibilityOnboardingScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCRichText TitleText;           // accessibility.onboarding.screen.title (:30)
	TArray<FMCRichText> TitleLines;  // MCGui_Split(TitleText, 374) (:35,61)
	bool bNarratorPresent = true;    // narrator().createButton(options) instanceof CycleButton (:65); the option is always registered (Player/MCOptions.cpp:103)
	bool bNarratorAvailable = false; // narrator.isActive() (:53,67) -> GMCOptions narrator value
	bool bNarrated = false;          // hasNarrated (:39,179-185)
	bool bEasterEgg = false;         // LogoRenderer.showEasterEgg, rolled once per instance (LogoRenderer.java:23)
	float NarratorTimer = 0.0f;      // timer (:40,180-181), Java float
	bool bCloseRequested = false;    // Continue/escape -> onClose override sets fadeOutStart on the next tick (:83,111-115)
	bool bFinished = false;          // close(true, onClose) already ran (:121-128)
	double FadeAlpha = 1.0;          // widgetAlpha from fadeWidgets (:145,154,159,168)
	double FadeInStart = 0.0;        // fadeInStart (:44), 0 = not started yet (:139-141)
	bool bFadingIn = true;           // fadingIn (:45,147)
	double FadeOutStart = 0.0;       // fadeOutStart (:46,112-114), 0 = not started (:157)
	FMCRichText NarratorText, SoundText, AccessibilityText, LanguageText, ContinueText; // button labels (:65-83)
	FMCButton NarratorButton, SoundButton, AccessibilityButton, LanguageButton, ContinueButton; // all 150x20 (:65-83)
	TFunction<void()> OnFinished;    // options.onboardingAccessibilityFinished(): onboardAccessibility = false + save (Options.java:1498-1501)
	TFunction<void()> OnClose;       // the ctor runnable (:41,118): navigation after the fade out
	TFunction<void()> OnNarrator;    // narrator cycle: instance.set(value) + options.save() (OptionInstance.java:213-222)
	TFunction<void()> OnSound, OnAccessibility, OnLanguage; // closeAndSetScreen targets: Sound/Accessibility/Language options screens (:72,77,80)

	void Open(int32 W, int32 H);     // size + title/labels from lang; bNarratorAvailable from the narrator option (:53); keeps the callbacks
	void Tick(double NowMs);         // tick (:131-134) -> narration delay (:178-187); update (:137-170) fades
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk);              // escape 41 -> onClose override (:111-115): starts the fade out, Screen.onClose (Screen.java:214-216)
};

// Q276 open points. ErrorScreen: MCMenu_FillWorldList root-listing failure (WorldSelectionList.java:242-244
//
// LevelStorageSource.LOAD_FOLDER_ACCESS_MESSAGE = selectWorld.load_folder_access, LevelStorageSource.java:96,207-224).
// DatapackLoadFailureScreen: MCMenu_TickBundledServer death branch (WorldOpenFlows.java:497-501 analog).
// Onboarding: MCMainMenu NativeTick title-open block (Gui.java:424-431 analog), gated on the onboardAccessibility
// option AND -mconboarding. OutOfMemoryScreen: Minecraft.java:953-963 OOM catch has no P analog yet, defined only.
// The safe-mode retry that fails also opens an AlertScreen (WorldOpenFlows.java:502-514:
// datapackFailure.safeMode.failed.title/.description, GUI_BACK, shouldCloseOnEsc true).
extern FMCAlertScreen GMCMenuSafeModeFailed;
extern bool GMCMenuSafeModeFailedOpen;
extern FMCErrorScreen GMCMenuError;
extern bool GMCMenuErrorOpen;
extern FMCDatapackLoadFailureScreen GMCMenuDatapackFailure;
extern bool GMCMenuDatapackFailureOpen;
extern FMCOutOfMemoryScreen GMCMenuOutOfMemory;
extern bool GMCMenuOutOfMemoryOpen;
extern FMCAccessibilityOnboardingScreen GMCMenuOnboarding;
extern bool GMCMenuOnboardingOpen;