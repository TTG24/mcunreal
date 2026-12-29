// The list of friends, requests to answer, and people who were blocked.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCFriendsExtra.h"

struct FMCFriendsScreen
{
	enum { PAGE_FRIENDS = 0, PAGE_PENDING = 1 }; // the two tabs (FOS:104-105)
	bool bOpen = false;                          // set by Open; the caller's OnClose clears it
	int32 Page = PAGE_FRIENDS;
	TFunction<void()> OnClose;                   // onClose -> setScreen(backgroundScreen) (FOS:212-214)

	void Open();
	bool CoversBackground() const { return Confirm.bOpen || Options.bOpen || Link.bOpen; } // one of the own pages is the open screen: it paints its own background
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button); // mouseClicked (FOS:193-204)
	void Wheel(double ScrollY);
	bool Key(int32 Vk, bool bShift, bool bCtrl); // the codes of KeyEvent, or 41 / 40 for Escape / Enter
	void Char(TCHAR C);
	void Drag(double Mx, double My, double DY);  // only the report screens over the player options are dragged
	void Release();
	bool Reporting() const { return Options.Reporting(); }
	bool TypingNow() { return !CoversBackground() && FocusedBox() != nullptr; } // a text box has the focus
	void Leave() { Options.bOpen = Link.bOpen = Confirm.bOpen = bOpen = false; } // another screen took the place of this one

private:
	enum class EView : uint8 { Loading, Text, Empty, List };                         // what the scroll area holds
	enum class EAdd : uint8 { EmptyInput, Ready, Sending, Disabled };                // AFW.State
	struct FRow { enum EKind : uint8 { Friend, Incoming, Outgoing, Header, Footer } Kind = Friend; FGuid Id; FString Name; int32 Loading = 0, H = 29; TArray<FMCRichText> Lines; bool bDisabled = false; };
	enum { E_TAB0 = 0, E_TAB1, E_NAME, E_PRESENCE, E_SORT, E_EDIT, E_ADD, E_SEARCH, E_PROFILE, E_ACCEPT, E_REJECT, E_CANCEL, E_LINK }; // the widgets
	struct FHit { int32 Code = 0, Row = -1, X = 0, Y = 0, W = 0, H = 0; bool bActive = true; };

	FMCFriendsConfirmPage Confirm; FMCFriendOptionsPage Options; FMCLinkPage Link;
	FMCEditBox AddBox, SearchBox;                // AFW:42, PT:62
	FString Filter[2];                           // one FriendsListFilter a tab
	int32 SortBy = 0;                            // FLO.SortBy: 0 presence, 1 alphabetical
	bool bSearchBar = false;                     // PT.showingSearchBar
	EView View[2] = { EView::Loading, EView::Loading }; FMCRichText Text[2]; TArray<FRow> Rows[2]; EAdd Add = EAdd::EmptyInput; int32 Requests = 0;
	int32 SeenVersion = -1, SeenAction = 0;      // the last ListVersion / ActionCount this screen reacted to
	double Scroll[2] = { 0, 0 };
	int32 GuiW = 0, GuiH = 0;                    // the last Draw
	TArray<FHit> Hits; int32 FocusCode = -1; FGuid FocusId; bool bKeyboard = false; // the widgets of the last Draw; the focused one

	void Init();                                 // new FriendsOverlayScreen + init
	void Refresh();
	void SetFilter(int32 Tab, const FString& Value); // FLF.updateSearchFilter
	void AddChanged();                           // the responder of the edit box (AFW:58-62)
	void SendRequest();
	void Press(const FHit& H);
	void SetPage(int32 P);
	void Focus(int32 Code, const FGuid& Id);
	void ScrollTo(const FHit& H);
	FMCEditBox* FocusedBox() { return Page == PAGE_FRIENDS && AddBox.bFocused ? &AddBox : Page == PAGE_PENDING && bSearchBar && SearchBox.bFocused ? &SearchBox : nullptr; }

	int32 ContentX() const { return GuiW / 2 - 110; }          // OVERLAY_WIDTH 220 centred
	int32 TabY() const { return 47; }                          // header 21, margin -2, tab bar 20, spacing 8
	int32 TabH() const { return GuiH - 65; }                   // getTabContentHeight = height - 21 + 2 - 10 - 20 - 16 (FOS:118-120)
	int32 HeaderH() const { return Page == PAGE_FRIENDS ? 62 : bSearchBar ? 32 : 0; } // FT:57-60; PT:58-66 box 20 + padding 5 + 5, separator 2
	int32 ListTop() const { return TabY() + HeaderH(); }
	int32 ListH() const { return TabH() - HeaderH(); }
	int32 ContentHeight() const;
	int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); }
	void SetScroll(double V) { Scroll[Page] = FMath::Clamp(V, 0.0, (double)MaxScroll()); }
};
