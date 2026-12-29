// The servers one has written down, and those found in the own network.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCRowList.h"
#include "Gui/MCWidgets.h"

struct FMCServerListScreen
{
	enum EState : uint8 { Fresh, Asking, Silent, OtherVersion, Answered }; enum class EKind : uint8 { Online, Searching, Lan }; enum class EAction : uint8 { None, Join, DirectConnect, Add, Edit, Delete, Refresh, Back, Close, SwapUp, SwapDown, SelectUp, SelectDown }; // Searching: the row that says so, the ones found stand below it
	struct FEntry { FString Name, Address, IconKey; FMCRichText Motd, Version, PlayerCount; TArray<FMCRichText> PlayerNames; int64 Ping = -1; int32 Protocol = 0; uint8 State = Fresh; EKind Kind = EKind::Online; };
	TArray<FEntry> Servers; TArray<FMCRichText> Tooltip; int32 Selected = -1, GuiW = 427, GuiH = 240;
	void Layout(int32 W, int32 H) { GuiW = W; GuiH = H; Fit(); } void ScrollToSelected() { Fit(); List.Show(Selected); } bool Sees(int32 Row) const { return List.Sees(Row); } void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); EAction Click(int32 Mx, int32 My, bool bDouble); EAction Key(int32 Vk, bool bShift, bool bCtrl); void Wheel(double By) { List.Wheel(By); } void Drag(int32 Mx, int32 My, double dY) { List.Drag(My, dY); } void Release() { List.bHeld = false; }
private:
	FMCRowList List; bool bFocus = false; void Fit() { List.Fit(GuiW, 33, GuiH - 60, 305, 36, Servers.Num()); } const FEntry* Now() const { return Servers.IsValidIndex(Selected) ? &Servers[Selected] : nullptr; } bool Movable(int32 I, int32 By) const { return Servers.IsValidIndex(I + By) && Servers[I].Kind == EKind::Online && Servers[I + By].Kind == EKind::Online; } EAction Swap(int32 I, int32 By); TArray<TPair<EAction, FMCButton>> Buttons() const; void Row(FMCGuiList& L, int32 I, FIntPoint M, double NowMs);
};
