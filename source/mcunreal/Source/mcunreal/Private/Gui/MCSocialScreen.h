// MCSocialScreen.h — Q143: social interactions screen ("Other Players"). Port of
// CL/gui/screens/social/SocialInteractionsScreen.java (SIS), SocialInteractionsPlayerList.java (SIPL),
// PlayerEntry.java (PE) with the friends tab layout: AbstractFriendsTab.java (AFT), FriendEntry.java (FE),
// AbstractFriendsEntryContainerWidget.java (AFECW), FriendsOverlayTabButton.java (FOTB),
// FriendsListFilter.java (FLF), FriendsListOrder.java (FLO), PlayerOptionsScreen.java (POS),
// PlayerInteractionsTab.java (PIT), PlayerFaceWidget/PlayerFaceExtractor (PFW/PFE).
// Players come from the tab list store GMCHud.Tab (Gui/MCTabList.h): who is online, and who was seen in this connection (SIPL:71-81, the
// removed rows with the skin shade, PE:58-66); the chat log (Net/MCReport.h) adds who wrote a signed message (SIPL:90-125).
// This screen is also the host of the report screens (Gui/MCReportScreens.h): while one is open it is drawn and gets the input instead.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCPlayerOptionsScreen.h" // Q302: the player options screen opened from a row (POS)

struct FMCSocialScreen
{
	enum { PAGE_ALL = 0, PAGE_MUTED = 1, PAGE_BLOCKED = 2 }; // Page enum (SIS:312-316); MUTED is the hidden tab
	bool bOpen = false;                                       // set by Open; the caller clears it on close
	int32 Page = PAGE_ALL;                                     // page (SIS:56), ALL at init (SIS:115)
	FMCEditBox Search;                                         // searchBox (SIS:55): W 185 = getListContentWidth 208 - 20 - 3 (SIS:133,146-148), H 20 (SIS:133)
	FString Filter;                                            // FriendsListFilter.filter: trimmed (SIS:134 responder) then lowercased (FLF:20)
	TSet<FGuid> Hidden;                                        // PlayerSocialManager.getHiddenPlayers = the MUTED page rows (SIS:257-259)
	TSet<FGuid> Blocked;                                       // online ids filtered by socialManager.isBlocked (SIS:262-263)
	int32 SortBy = 0;                                          // FriendsListOrder.SortBy: 0 PRESENCE default (FLO:9), 1 ALPHABETICAL (FLO:29-30); cycle button SIS:127-132
	FString ServerName;                                       // title.full arg: local server motd or ServerData.name (SIS:280-291); empty = plain title (SIS:289)
	FGuid LocalId;                                             // the local player, removed from every list (SIPL:61 isLocalPlayer, :164)
	TMap<FGuid, FString> Shown;                                // the online players since the page was opened: who leaves stays in the list as removed (SIS:307-310)
	FGuid FocusedId;                                           // the row whose profile button holds the focus (FE:81 setFocused(profileButton)): white outline (FE:123-124) instead of the grey hover one
	TFunction<void(const FGuid&)> OnOptions;                   // row click -> PlayerOptionsScreen (PE:36-41, FE:40-42,77-86)
	TFunction<void()> OnClose;                                 // onClose -> setScreen(backgroundScreen) (SIS:240-242); Open wraps it so ESC while the player options screen is open goes back to it first (POS:311-313)
	FMCPlayerOptionsScreen Options;                            // the player options screen opened from a row (FE:77-86, PE:36-41); it replaces the list while open (POS:311-313 lastScreen = this screen); Open wraps OnClose so ESC goes back to it first

	void Open();                                               // added(): refreshLists on a fresh screen (SIS:82-90) + init state (SIS:56,115,133-135)
	bool IsHidden(const FGuid& Id) const { return Hidden.Contains(Id); } // PlayerSocialManager.isHidden (POS:227,368)
	bool MatchesFilter(const FString& Name) const { return Name.ToLower().Contains(Filter); } // FLF:25-27; empty filter matches all (FLF:29-33)
	void UpdateFilter();                                       // the search responder (SIS:134): filter = value.trim() lowercased (FLF:18-23)
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button);            // mouseClicked (SIS:216-227) then the widgets
	void Wheel(double ScrollY);                                // mouseScrolled (AbstractScrollArea.java:28-35), rate 10 (ScrollableLayout.java:34 defaultSettings(10))
	void Drag(int32 Mx, int32 My, double dY);                  // scroll-bar drag (AbstractScrollArea.java:38-55)
	bool Key(int32 Vk, bool bShift, bool bCtrl);               // keyPressed (SIS:230-237): the other-players key (P) closes, Ctrl+digits/Tab switch tabs (TabNavigationBar.java:228-251), the focused search box takes the rest
	void Char(TCHAR C);                                        // charTyped -> the focused search box (EditBox.java:369-383)

	int32 GuiW = 0, GuiH = 0;    // last Draw's screen size; Click/Wheel/Drag use it
	int32 RowCount = 0;          // rows drawn last, for the scroll math
	double ScrollAmount = 0.0;   // ScrollableLayout scroll amount (AbstractScrollArea.java:17)
	bool bScrolling = false;     // the scroll bar was grabbed (AbstractScrollArea.java:18,70-77)

	int32 ContentX() const { return GuiW / 2 - 110; } // OVERLAY_WIDTH 220 centred (SIS:47,119)
	int32 NavY() const { return 19; }                 // header 21 + contentMarginTop -2 (SIS:43,99; HeaderAndFooterLayout.java:117)
	int32 TabY() const { return 47; }                 // nav y 19 + nav height 20 + spacing 8 (SIS:50,116-118)
	int32 TabH() const { return GuiH - 65; }          // getTabContentHeight = height - 21 - -2 - 10 - 20 - 16 (SIS:142-144)
	int32 ListTop() const { return TabY() + 32; }     // tab header: padding 5 + widget 20 + padding 5 + separator 2 (PIT:47-50, AFT:30)
	int32 ListH() const { return TabH() - 32; }       // scrollable height = tab height - headerFrame height (AFT:56-60)
	int32 RowTop(int32 Index) const { return ListTop() + 3 + Index * 29 - (int32)ScrollAmount; } // spacer 3 (PIT:63), row height 29 (AFECW:33)
	int32 ContentRows() const { return RowCount * 29 + 3; } // sum of entry heights + the spacer (PIT:63); the manage-account footer (AFT:106-108) is not counted (no wrap engine in P for its height)
	int32 MaxScroll() const { return FMath::Max(0, ContentRows() - ListH()); } // maxScrollAmount (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const;                     // resizing scrollbar (AbstractScrollArea.java:99-103)
	int32 ScrollBarY() const;                         // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount);           // clamp 0..MaxScroll (AbstractScrollArea.java:66-68)
};