// A list of rows of one height that scrolls: where the rows are, the mark around one, the bar at its side, and the keys of the menus.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"

struct FKey;
namespace MCMenuKey
{
	enum : int32 { Back = 8, Tab = 9, Tab2 = 43, Enter = 40, Esc = 41, Space = 44, PadEnter = 88, Down2 = 81, Up2 = 82, F5 = 1073741886, Right = 1073741903, Left = 1073741904, Down = 1073741905, Up = 1073741906 };
	int32 Of(const FKey& K, bool bCtrl = false); // the number the pages know a key by, 0: none
	inline bool Presses(int32 K) { return K == Enter || K == Space || K == PadEnter; } inline bool Tabs(int32 K) { return K == Tab || K == Tab2; } inline int32 Way(int32 K) { return K == Down || K == Down2 ? 1 : K == Up || K == Up2 ? -1 : 0; }
	inline int32 Next(int32 At, int32 Count, bool bBack) { return Count < 1 ? -1 : At < 0 ? (bBack ? Count - 1 : 0) : (At + (bBack ? Count - 1 : 1)) % Count; } // Tab goes round
}
struct FMCRowList
{
	int32 GuiW = 0, Top = 0, Bottom = 0, RowW = 0, RowH = 1, Rows = 0, Head = 0, Left = -1, PaneW = 0; double At = 0; bool bHeld = false, bPlayed = false; // At: how far it is scrolled; bPlayed: over a world that is played; Head: room for a heading above the rows; Left, PaneW: a list that takes only a part of the screen
	void Fit(int32 InGuiW, int32 InTop, int32 InBottom, int32 InRowW, int32 InRowH, int32 InRows, int32 InHead = 0) { Head = InHead; GuiW = InGuiW; Top = InTop; Bottom = FMath::Max(InTop, InBottom); RowW = InRowW; RowH = InRowH; Rows = InRows; To(At); }
	int32 X() const { return PaneW ? Left : (GuiW - RowW) / 2; } int32 Y(int32 Row) const { return Top + 2 + Head + Row * RowH - (int32)At; } int32 HeadY() const { return Top + 2 - (int32)At; } int32 High() const { return Bottom - Top; } int32 Most() const { return FMath::Max(0, All() - High()); } int32 All() const { return Head + Rows * RowH + 4; } int32 BarX() const { return X() + RowW + 8; }
	bool Sees(int32 Row) const { return Y(Row) + RowH >= Top && Y(Row) <= Bottom; } int32 RowAt(double Mx, double My) const; void To(double Where) { At = FMath::Clamp(Where, 0.0, (double)Most()); } void Show(int32 Row); int32 Step(int32 Row, int32 By) const; // Step: the next row, -1 past the ends
	void Begin(FMCGuiList& L) const; void Mark(FMCGuiList& L, int32 Row, bool bFocus) const; void End(FMCGuiList& L) const; // the rows are drawn between Begin and End
	bool Press(double Mx, double My); void Drag(double My, double By); void Wheel(double By);
private:
	int32 EdgeX() const { return PaneW ? Left : 0; } int32 EdgeW() const { return PaneW ? PaneW : GuiW; }
	int32 BarH() const { return FMath::Clamp(High() * High() / All(), 32, FMath::Max(High() - 8, 32)); }
};
struct FMCScrollPane // a part of the page that scrolls, whatever is in it; BarAt: the bar stands elsewhere than at its right side
{
	int32 X = 0, Y = 0, W = 0, H = 0, All = 0, BarAt = -1; double At = 0; bool bHeld = false; void Fit(int32 InX, int32 InY, int32 InW, int32 InH, int32 InAll) { X = InX; Y = InY; W = InW; H = FMath::Max(0, InH); All = InAll; To(At); } int32 Most() const { return FMath::Max(0, All - H); } int32 First() const { return Y - (int32)At; } int32 BarX() const { return BarAt >= 0 ? BarAt : X + W - 6; } bool Over(double Mx, double My) const { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; } bool Sees(int32 From, int32 High) const { return From + High >= Y && From <= Y + H; }
	void To(double Where) { At = FMath::Clamp(Where, 0.0, (double)Most()); } void Show(int32 From, int32 High, int32 Room) { if (From < Y) To(At + From - Y - Room); else if (From + High > Y + H) To(At + From + High - Y - H + Room); } bool Press(double Mx, double My) { return bHeld = Most() && Mx >= BarX() && Mx <= BarX() + 6 && My >= Y && My < Y + H; } void Drag(double My, double By); void Wheel(double By, int32 Step = 10); void Bar(FMCGuiList& L) const;
private:
	int32 BarH() const { return FMath::Clamp(H * H / FMath::Max(1, All), 32, FMath::Max(H - 8, 32)); }
};
FMCButton MCMenu_Button(int32 Id, const FMCRichText& Text, int32 X, int32 Y, int32 W, bool bFocus = false, bool bActive = true); FMCButton MCMenu_Button(int32 Id, const TCHAR* Key, int32 X, int32 Y, int32 W, bool bFocus = false, bool bActive = true);
