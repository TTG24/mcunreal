// MCFriendsExtra.h: small pages that lie over another one: a question about a link, a message with some buttons, the question whether to use the list of friends, and what one can do with a friend.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

namespace MCLinks
{
#if MC_PUBLIC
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

bool MCFe_InWorld();                                                                                                    // which background a page has
FMCRichText MCFe_WithLink(const TCHAR* Key, const TCHAR* LinkKey, int32 LinkColor, int32 BaseColor = -1);                // a sentence with an underlined link in it; -1: no colour of its own
int32 MCFe_Centered(FMCGuiList& L, const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 ARGB); bool MCFe_LinkAt(const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 Mx, int32 My); // gives the Y after the last line; the mouse is on the underlined part

struct FMCSpriteButton // a button with a picture, with words, or with both
{
	FMCButton B; FString Sprite, SpriteHighlighted; int32 SW = 16, SH = 16; bool bIcon = true, bText = false, bLoading = false; // Loading: three dots instead of it all
	void Set(int32 Id, int32 X, int32 Y, int32 W, const TCHAR* InSprite, const TCHAR* InHighlighted, int32 InSW, int32 InSH, const TCHAR* Tooltip); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const; void Tooltip(FMCGuiList& L, int32 Mx, int32 My, double NowMs, int32 W, int32 H) const;
	bool Hit(double Mx, double My) const { return !bLoading && B.Hit(Mx, My); }
};

struct FMCSmallPage // a page with a few parts that can be pressed
{
	bool bOpen = false, bKeyboard = false; FMCFocusNav Nav; virtual ~FMCSmallPage() {}
	virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) = 0; virtual bool Click(int32 Mx, int32 My); virtual bool Key(int32 Vk, bool bShift);
protected:
	virtual void Press(int32 Id) = 0; virtual void Escape() = 0; void Begin(int32 W, int32 H) { Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset(); } void Fresh() { bOpen = true; bKeyboard = false; Nav.Items.Reset(); Nav.Focused = -1; }
	bool Stands() const { return bKeyboard && Nav.Focused == Nav.Items.Num(); } void Part(int32 Id, const FMCButton& B, bool bWorks = true) { Nav.Items.Add({ B.X, B.Y, B.W, B.H, bWorks, Id }); } void Button(FMCGuiList& L, int32 Id, const FMCRichText& Text, int32 X, int32 Y, int32 W, int32 Mx, int32 My, double NowMs); // Stands: the keyboard is on the part that comes next
};
struct FMCLinkPage : FMCSmallPage
{
	bool bPrivacy = false; FString Url; TFunction<void()> OnClose; void Open(const FString& InUrl, bool bInPrivacy) { Fresh(); Url = InUrl; bPrivacy = bInPrivacy; } virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override;
protected:
	enum { Go, Copy, No }; virtual void Press(int32 Id) override; virtual void Escape() override { Press(No); }
};
struct FMCPopupPage : FMCSmallPage
{
	struct FChoice { FMCRichText Text; TFunction<void()> Press; }; bool bOver = false; FMCRichText Title; TArray<FMCRichText> Messages; TArray<FChoice> Choices; TFunction<void()> OnClose; virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; // Over: the page below can still be seen
protected:
	virtual void Press(int32 I) override { const TFunction<void()> F = Choices.IsValidIndex(I) ? Choices[I].Press : OnClose; if (F) F(); } virtual void Escape() override { Press(-1); }
};
struct FMCFriendsConfirmPage : FMCSmallPage
{
	bool bBusy = false; FMCLinkPage Link; TFunction<void(bool)> Callback; void Open(TFunction<void(bool)> Then) { Fresh(); Callback = Then; bBusy = Link.bOpen = false; } virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; virtual bool Click(int32 Mx, int32 My) override; virtual bool Key(int32 Vk, bool bShift) override { return Link.bOpen ? Link.Key(Vk, bShift) : FMCSmallPage::Key(Vk, bShift); } // the callback closes the page
protected:
	enum { Text, Yes, No }; TArray<FMCRichText> Lines; int32 TextX = 0, TextY = 0; virtual void Press(int32 Id) override; virtual void Escape() override { Press(No); }
};
struct FMCFriendOptionsPage : FMCSmallPage // what one can do with a player
{
	bool bFriend = true; FGuid Id; FString Name; void Open(const FGuid& InId, const FString& InName, bool bInFriend = true); bool Reporting() const;                 // bFriend false: opened from the list of this server, whose people are here or not
	virtual void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs) override; virtual bool Click(int32 Mx, int32 My) override; bool Typed(int32 Vk, bool bShift, bool bCtrl);
protected:
	enum { CopyName, Accept, Decline, Friend, Mute, Report, Done, Remove, Keep }; bool bAsks = false; virtual void Press(int32 What) override; virtual void Escape() override; void Ask(bool b) { bAsks = b; Nav.Focused = -1; } void DrawQuestion(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs); // Asks: whether to remove the friend
};
