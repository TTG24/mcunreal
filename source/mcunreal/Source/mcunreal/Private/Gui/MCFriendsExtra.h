// MCFriendsExtra.h: the screens around the friends list and the links of the options: ConfirmLinkScreen with trusted = true (CLS), PrivacyConfirmLinkScreen (PCL),
// FriendsListConfirmScreen (FLC), FriendOptionsScreen (FO) over PlayerOptionsScreen (POS), and the small widgets they share with MCFriendsScreen
// (SpriteIconButton SIB, LoadingButton LB). Each page is a layer inside the screen that opens it: while bOpen it is the open screen.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCFocusNav.h"

namespace MCLinks // CommonLinks.java
{
#if MC_PUBLIC // what is wrong with MCUnreal is not Mojang's business
	inline const TCHAR* const SnapshotBugs = TEXT("https://mcunreal.sommnas.org/feedback#bug");
	inline const TCHAR* const ReleaseFeedback = TEXT("https://mcunreal.sommnas.org/feedback#idea");
#else
	inline const TCHAR* const SnapshotBugs = TEXT("https://aka.ms/snapshotbugs?ref=game");
	inline const TCHAR* const ReleaseFeedback = TEXT("https://aka.ms/javafeedback?ref=game");
#endif
	inline const TCHAR* const AccessibilityHelp = TEXT("https://aka.ms/MinecraftJavaAccessibility");
	inline const TCHAR* const AccountSettings = TEXT("https://aka.ms/JavaAccountSettings");
	inline const TCHAR* const BuyJava = TEXT("https://aka.ms/BuyMinecraftJava");
	inline const TCHAR* const SymlinkHelp = TEXT("https://aka.ms/MinecraftSymLinks");
	inline const TCHAR* const PrivacySettings = TEXT("https://aka.ms/MinecraftJavaXboxPrivacyAndSafety");
}

bool MCFe_InWorld();                                                                   // minecraft.level != null: which background a screen draws
FMCRichText MCFe_WithLink(const TCHAR* Key, const TCHAR* LinkKey, int32 LinkColor, int32 BaseColor = -1); // a translation whose %s is an underlined link; colours 0xRRGGBB, -1 = none
int32 MCFe_Centered(FMCGuiList& L, const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 ARGB); // TextAlignment.CENTER, 9 a line; gives the Y after the last line
bool MCFe_LinkAt(const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 Mx, int32 My);          // the mouse is on an underlined run

// SpriteIconButton: ICON_ONLY, TEXT_ONLY or TEXT_AND_ICON, with the loading state of LoadingButton
struct FMCSpriteButton
{
	FMCButton B;                          // geometry, message, active, focus, tooltip
	FString Sprite, SpriteHighlighted;    // WidgetSprites; the second empty = the same
	int32 SW = 16, SH = 16; bool bIcon = true, bText = false, bLoading = false;
	void Set(int32 Id, int32 X, int32 Y, int32 W, const TCHAR* InSprite, const TCHAR* InHighlighted, int32 InSW, int32 InSH, const TCHAR* Tooltip);
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Hit(double Mx, double My) const { return !bLoading && B.Hit(Mx, My); }        // LB.isActive (:58-61)
	void Tooltip(FMCGuiList& L, int32 Mx, int32 My, double NowMs, int32 W, int32 H) const; // LB: gui.loading while loading
};

// ConfirmLinkScreen.confirmLinkNow(parent, uri) and PrivacyConfirmLinkScreen.confirmLinkNow: yes opens the address, every button goes back
struct FMCLinkPage
{
	bool bOpen = false, bPrivacy = false, bKeyboard = false; FString Url; FMCFocusNav Nav; TFunction<void()> OnClose; // setScreen(parentScreen)
	void Open(const FString& InUrl, bool bInPrivacy);
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift); // 41 or 27 escape, 9 Tab, 40 / 13 / 44 selection, the arrows
private:
	void Press(int32 Button);
};

// PopupScreen without a screen behind it (components/PopupScreen.java): 250 wide with 18 of border, texts and one row of buttons 12 apart
struct FMCPopupPage
{
	struct FChoice { FMCRichText Text; TFunction<void()> Press; };
	bool bOpen = false, bKeyboard = false; FMCRichText Title; TArray<FMCRichText> Messages; TArray<FChoice> Choices; TFunction<void()> OnClose; FMCFocusNav Nav; // OnClose: setScreen(null)
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift); // as FMCLinkPage::Key
private:
	void Press(int32 I); // -1 = onClose
};

// FriendsListConfirmScreen as OnlineOptionsScreen builds it (:44-66, :118-130)
struct FMCFriendsConfirmPage
{
	bool bOpen = false, bBusy = false, bKeyboard = false; FMCFocusNav Nav; FMCLinkPage Link;
	TFunction<void(bool)> Callback;    // callback.accept; the callback closes the page
	void Open(TFunction<void(bool)> InCallback);
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift);
private:
	TArray<FMCRichText> Lines; int32 TextX = 0, TextY = 0;
};

// FriendOptionsScreen: the player options with the friend's presence, the friend buttons and the question before a friend is removed
struct FMCFriendOptionsPage
{
	bool bOpen = false, bFriend = true; FGuid Id; FString Name; // bFriend false = the plain PlayerOptionsScreen of the social screen, whose status only says whether the player is on this server
	void Open(const FGuid& InId, const FString& InName, bool bInFriend = true);
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs);
	bool Click(int32 Mx, int32 My);
	bool Key(int32 Vk, bool bShift, bool bCtrl);
	bool Reporting() const;            // the report screens (GMCReportUi) lie over this one
private:
	bool bPopup = false, bAvatar = false, bKeyboard = false, bDraft = false; int32 LastAge = -1, LastMx = 0, LastMy = 0, LastScale = 0;
	FMCSpriteButton Friend, Accept, Decline; FMCButton Mute, Report, Done, NameBtn, PopYes, PopNo; FMCFocusNav Nav;
	void Press(int32 Button);
	void Buttons();
};
