#include "Gui/MCRowList.h"
#include "InputCoreTypes.h"
#include "Gui/MCGuiDraw.h"

int32 FMCRowList::RowAt(double Mx, double My) const { const int32 I = FMath::FloorToInt32((My - Y(0)) / RowH); return My >= Top && My < Bottom && Mx >= X() && Mx < X() + RowW && I >= 0 && I < Rows ? I : -1; }
void FMCRowList::Show(int32 Row) { if (Row < 0 || Row >= Rows) return; const int32 First = Y(Row) - Top - 2, Last = Y(Row) + RowH + 2 - Bottom; if (First < 0) To(At + First); else if (Last > 0) To(At + Last); }
int32 FMCRowList::Step(int32 Row, int32 By) const { if (Row < 0) return !Rows ? -1 : By > 0 ? 0 : Rows - 1; Row += By; return Row < Rows ? Row : -1; }
void FMCRowList::Begin(FMCGuiList& L) const { if (!PaneW) L.Texture(bPlayed ? TEXT("textures/gui/inworld_menu_list_background.png") : TEXT("textures/gui/menu_list_background.png"), 0, Top, 0, At, GuiW, High(), 32, 32); L.Clip(EdgeX(), Top, EdgeX() + EdgeW(), Bottom); }
void FMCRowList::Mark(FMCGuiList& L, int32 Row, bool bFocus) const { const int32 Bx = X(), By = Y(Row); L.Fill(Bx, By, Bx + RowW, By + RowH, bFocus ? 0xFFFFFFFF : 0xFF808080); L.Fill(Bx + 1, By + 1, Bx + RowW - 1, By + RowH - 1, 0xFF000000); }
void FMCRowList::End(FMCGuiList& L) const
{
	L.Unclip(); L.Texture(bPlayed ? TEXT("textures/gui/inworld_header_separator.png") : TEXT("textures/gui/header_separator.png"), EdgeX(), Top - 2, 0, 0, EdgeW(), 2, 32, 2); L.Texture(bPlayed ? TEXT("textures/gui/inworld_footer_separator.png") : TEXT("textures/gui/footer_separator.png"), EdgeX(), Bottom, 0, 0, EdgeW(), 2, 32, 2); if (!Most()) return; L.Sprite(TEXT("widget/scroller_background"), BarX(), Top, 6, High()); L.Sprite(TEXT("widget/scroller"), BarX(), Top + (int32)At * (High() - BarH()) / Most(), 6, BarH());
}
bool FMCRowList::Press(double Mx, double My) { return bHeld = Most() && Mx >= BarX() && Mx <= BarX() + 6 && My >= Top && My < Bottom; }
void FMCRowList::Drag(double My, double By) { if (bHeld) To(My < Top ? 0 : My > Bottom ? Most() : At + By * FMath::Max(1, Most()) / FMath::Max(1, High() - BarH())); }
void FMCRowList::Wheel(double By) { if (MCGui_MouseIn(EdgeX(), Top, EdgeX() + EdgeW(), Bottom)) To(At - By * RowH / 2); }

void FMCScrollPane::Drag(double My, double By) { if (bHeld) To(My < Y ? 0 : My > Y + H ? Most() : At + By * FMath::Max(1, Most()) / FMath::Max(1, H - BarH())); }
void FMCScrollPane::Wheel(double By, int32 Step) { if (MCGui_MouseIn(X, Y, X + W, Y + H)) To(At - By * Step); }
void FMCScrollPane::Bar(FMCGuiList& L) const { if (!Most()) return; L.Sprite(TEXT("widget/scroller_background"), BarX(), Y, 6, H); L.Sprite(TEXT("widget/scroller"), BarX(), Y + (int32)At * (H - BarH()) / Most(), 6, BarH()); }
FMCButton MCMenu_Button(int32 Id, const FMCRichText& Text, int32 X, int32 Y, int32 W, bool bFocus, bool bActive) { FMCButton B; B.Id = Id; B.Text = Text; B.X = X; B.Y = Y; B.W = W; B.bActive = bActive; B.bFocused = B.bKeyboard = bFocus; return B; }
FMCButton MCMenu_Button(int32 Id, const TCHAR* Key, int32 X, int32 Y, int32 W, bool bFocus, bool bActive) { return MCMenu_Button(Id, MCPlainText(MCLang(Key)), X, Y, W, bFocus, bActive); }

int32 MCMenuKey::Of(const FKey& K, bool bCtrl) // the number the pages know a key by, 0: none
{
	static const TMap<FKey, int32> All = { { EKeys::Escape, MCMenuKey::Esc }, { EKeys::Enter, MCMenuKey::Enter }, { EKeys::SpaceBar, MCMenuKey::Space }, { EKeys::Tab, MCMenuKey::Tab }, { EKeys::Up, MCMenuKey::Up }, { EKeys::Down, MCMenuKey::Down }, { EKeys::Left, MCMenuKey::Left }, { EKeys::Right, MCMenuKey::Right }, { EKeys::BackSpace, MCMenuKey::Back }, { EKeys::F5, MCMenuKey::F5 }, { EKeys::Delete, 127 }, { EKeys::Home, 1073741898 }, { EKeys::End, 1073741901 }, { EKeys::PageUp, 1073741899 }, { EKeys::PageDown, 1073741902 } };
	static const TMap<FKey, int32> WithCtrl = { { EKeys::A, 97 }, { EKeys::C, 99 }, { EKeys::V, 118 }, { EKeys::X, 120 }, { EKeys::Zero, '0' }, { EKeys::One, '1' }, { EKeys::Two, '2' }, { EKeys::Three, '3' }, { EKeys::Four, '4' }, { EKeys::Five, '5' }, { EKeys::Six, '6' }, { EKeys::Seven, '7' }, { EKeys::Eight, '8' }, { EKeys::Nine, '9' } }; if (const int32* C = All.Find(K)) return *C; const int32* C = bCtrl ? WithCtrl.Find(K) : nullptr; return C ? *C : 0;
}
