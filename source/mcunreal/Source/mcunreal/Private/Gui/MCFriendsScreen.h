// MCFriendsScreen.h: the page with the list of friends, and the one with the requests to answer.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCGuiOps.h"

struct FMCFriendsScreen
{
	bool bOpen = false; TFunction<void()> OnClose;                                                                         // without OnClose it just closes
	void Open(); void Leave() { Options.bOpen = Link.bOpen = Confirm.bOpen = bOpen = false; }                              // Leave: another page takes its place
	void Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); void Wheel(double By); void Drag(double Mx, double My, double DY); void Release(); bool Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C);
	bool CoversBackground() const { return Confirm.bOpen || Options.bOpen || Link.bOpen; } bool Reporting() const { return Options.Reporting(); } bool TypingNow() { return !CoversBackground() && Typed() != nullptr; } // one of its own pages lies over it; a report is being written; a box takes the letters

private:
	enum ETab { Friends, Requests }; enum class EShows : uint8 { Dots, Words, Nobody, List }; enum class EAsk : uint8 { Empty, Ready, Sending, Off };  // Ask: the box for a name and the button beside it
	enum EPart : uint8 { NoPart, TabFriends, TabRequests, OwnName, Share, Sort, NameBox, Ask, SearchBox, Profile, Accept, Reject, Cancel, WebLink };
	struct FRow { enum EKind : uint8 { Friend, Incoming, Outgoing, Title, Foot } Kind = Friend; FGuid Id; FString Name; TArray<FMCRichText> Words; int32 High = 29; EPart Waits = NoPart; bool bOff = false; };                  // Waits: the button that was pressed and has no answer yet
	struct FPart { EPart Id = NoPart; int32 Row = -1, X = 0, Y = 0, W = 0, H = 0; bool bWorks = true, bLoads = false; const TCHAR *Icon = nullptr, *Lit = nullptr; int32 IconSize = 16; FString Tip; bool In(int32 Mx, int32 My) const { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; } };
	struct FTab { EShows Shows = EShows::Dots; FMCRichText Words; TArray<FRow> Rows; FString Filter; double Down = 0; } Tabs[2]; int32 Now = Friends;  // Down: how far it is scrolled

	FMCFriendsConfirmPage Confirm; FMCFriendOptionsPage Options; FMCLinkPage Link; FMCEditBox Name, Search; EAsk Asks = EAsk::Empty; bool bByName = false, bSearches = false; int32 Asked = 0, SeenList = -1, SeenDone = 0, GuiW = 0, GuiH = 0; // Asked: how many wait for an answer
	TArray<FPart> Parts; EPart On = NoPart; FGuid OnWho; bool bKeys = false;                                                 // the parts of the last picture; the one that the keyboard stands on

	void Begin(); void Fill(); void Say(ETab T, const FMCRichText& Words); void SetFilter(int32 T, const FString& Text); void NameChanged(); void SendRequest(); void Press(FPart P); void Stand(EPart Id, const FGuid& Who = FGuid()); void Show(const FPart& P); void Quit() { if (OnClose) OnClose(); else bOpen = false; } void Answer(int32 Row, EPart With);
	void Lay(); void LayRow(int32 I, int32 Y); FPart& Add(EPart Id, int32 X, int32 Y, int32 W, int32 H, int32 Row = -1); FGuid WhoOf(const FPart& P) const { return Tabs[Now].Rows.IsValidIndex(P.Row) ? Tabs[Now].Rows[P.Row].Id : FGuid(); }
	FMCEditBox* Typed() { return Now == Friends && Name.bFocused ? &Name : Now == Requests && bSearches && Search.bFocused ? &Search : nullptr; }
	int32 Left() const { return GuiW / 2 - 110; } int32 Top() const { return 47; } int32 High() const { return GuiH - 65; } int32 Head() const { return Now == Friends ? 62 : bSearches ? 32 : 0; } int32 ListTop() const { return Top() + Head(); } int32 ListHigh() const { return High() - Head(); }
	int32 Content() const; int32 Most() const { return FMath::Max(Content() - ListHigh(), 0); } void Scroll(double To) { Tabs[Now].Down = FMath::Clamp(To, 0.0, (double)Most()); }
};
