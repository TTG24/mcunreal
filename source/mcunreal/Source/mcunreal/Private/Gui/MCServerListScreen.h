// Q161: CL/gui/screens/multiplayer/JoinMultiplayerScreen.java + ServerSelectionList.java over AbstractSelectionList/AbstractScrollArea.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

struct FMCServerListScreen
{
	enum EState : uint8 { INITIAL = 0, PINGING, UNREACHABLE, INCOMPATIBLE, SUCCESSFUL }; // ServerData.State, switch at ServerSelectionList.java:410-440
	enum class EKind : uint8 { Online, LANHeader, Network }; // the entry kinds of refreshEntries (ServerSelectionList.java:85-99)
	enum class EAction : uint8 { None, Join, DirectConnect, Add, Edit, Delete, Refresh, Back, Close, SwapUp, SwapDown, SelectUp, SelectDown };
	struct FEntry
	{
		FString Name, Address;
		FMCRichText Motd, Version, PlayerCount; // PlayerCount = serverData.status (ServerData.java:24)
		TArray<FMCRichText> PlayerNames;        // serverData.playerList (:30)
		int64 Ping = -1;                        // serverData.ping (:27)
		int32 Protocol = 0;                     // serverData.protocol (:28)
		uint8 State = INITIAL;
		FString IconKey;                        // texture path; empty -> textures/misc/unknown_server.png (FaviconTexture.java:13)
		EKind Kind = EKind::Online;
	};
	TArray<FEntry> Servers; // the children list: online servers + LAN header + LAN servers (ServerSelectionList.java:85-99)
	int32 Selected = -1;
	double ScrollAmount = 0;
	bool bScrolling = false;   // scrollbar grabbed (AbstractScrollArea.java:70-77)
	int32 OnlineCount() const { int32 N = 0; for (const FEntry& E : Servers) N += E.Kind == EKind::Online; return N; } // JoinMultiplayerScreen.getServers().size()
	bool bKeyboardFocus = false; // the list is focused, by a click or by a key: selection outline -1 instead of -8355712 (AbstractSelectionList.java:361)
	int32 LastMx = 0, LastMy = 0;
	int32 GuiW = 427, GuiH = 240;
	TArray<FMCRichText> Tooltip; // setTooltipForNextFrame lines (ServerSelectionList.java:362-374), filled by Draw for the caller to render

	// Geometry. Header 33 / footer 60 (JoinMultiplayerScreen.java:31); the list sits at y = headerHeight with the content height (JoinMultiplayerScreen.java:62-63, AbstractSelectionList.java:174-180).
	int32 ListY() const { return 33; }
	int32 ListH() const { return FMath::Max(0, GuiH - 93); }
	int32 ListBottom() const { return ListY() + ListH(); }
	int32 RowLeft() const { return GuiW / 2 - 152; } // getRowLeft = getX + width/2 - getRowWidth/2 with row width 305 (AbstractSelectionList.java:379-381; ServerSelectionList.java:138-141)
	int32 RowRight() const { return RowLeft() + 305; }
	int32 ScrollBarX() const { return RowRight() + 6 + 2; } // getRowRight + scrollbarWidth + 2 (AbstractSelectionList.java:291-294)
	int32 RowTop(int32 Index) const { return ListY() + 2 - (int32)ScrollAmount + 36 * Index; } // repositionEntries from getFirstEntryY = getY + 2, itemHeight 36 (AbstractSelectionList.java:100-102,139-148; JoinMultiplayerScreen.java:63)
	int32 ContentHeight() const { return 36 * Servers.Num() + 4; } // every entry height + 4 (AbstractSelectionList.java:193-202)
	int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); } // (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const { return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32)); } // (AbstractScrollArea.java:99-103,149)
	int32 ScrollBarY() const { return MaxScroll() == 0 ? ListY() : FMath::Max(ListY(), (int32)ScrollAmount * (ListH() - ScrollerHeight()) / MaxScroll() + ListY()); } // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // clamped 0..maxScrollAmount (AbstractScrollArea.java:66-68)
	void Layout(int32 NewGuiW, int32 NewGuiH) { GuiW = NewGuiW; GuiH = NewGuiH; SetScrollAmount(ScrollAmount); } // refreshScrollAmount (AbstractSelectionList.java:190)
	void ScrollToSelected(); // scrollToEntry after a swap or a keyboard move (AbstractSelectionList.java:254-264)
	void Swap(int32 A, int32 B); // Collections.swap of the entries, the selection follows the entry (AbstractSelectionList.java:74-78)
	void FooterButtons(TArray<FMCButton>& Out) const; // the footer rows with their active rules (JoinMultiplayerScreen.java:65-106,242-254)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs);
	EAction Click(int32 Mx, int32 My, bool bDouble);
	void Wheel(double ScrollY);
	void Drag(int32 Mx, int32 My, double dY);
	void Release();
	EAction Key(int32 Vk, bool bShift, bool bCtrl); // Vk = GLFW key or keycode as in MCEditBox (KeyEvent.java:9-18)
};