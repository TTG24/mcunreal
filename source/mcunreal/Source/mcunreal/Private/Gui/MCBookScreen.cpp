#include "Gui/MCBookScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudState.h"
#include "Gui/MCRowList.h"
#include "Gui/MCScreen.h"
#include "Gui/MCTextActs.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Sound/MCSoundManager.h"
#include "World/MCItemModels.h"

namespace
{
constexpr int32 Paper = 192, Top = 2, TextX = 36, TextY = 30, TextW = 114, LineH = 9, MostLines = 14, MostPages = 100, Black = (int32)0xFF000000; constexpr int32 PageUp = 1073741899, PageDown = 1073741902, EnterKey = 13;
int32 LeftOf(int32 GuiW) { return (GuiW - Paper) / 2; } FIntPoint ArrowAt(int32 GuiW, bool bForward) { return FIntPoint(LeftOf(GuiW) + (bForward ? 116 : 43), Top + 157); }
bool On(FIntPoint P, double X, double Y) { return X >= P.X && X < P.X + 23 && Y >= P.Y && Y < P.Y + 13; }
FMCRichText Say(const TCHAR* Key, std::initializer_list<FString> With = {}) { return MCPlainText(MCLang(Key, With)); }
const FMCHudState::FSlot* BookIn(int32 Hand) { const FMCHudState::FSlot& S = GMCHudState.Inventory[Hand ? 45 : 36 + FMath::Clamp(GMCHudState.SelectedSlot, 0, 8)]; return S.Count > 0 && S.ItemId > 0 && MCItemModels::NameOf(S.ItemId).EndsWith(TEXT("_book")) ? &S : nullptr; }
UMCConnection* Server() { return GMCHud.Chat.Conn; }
}

// ---- opening ----
void FMCBookScreen::Read(int32 InHand) { const FMCHudState::FSlot* S = BookIn(InHand); if (!S) return; *this = FMCBookScreen(); Pages = S->Ext.Pages; bOpen = true; }
void FMCBookScreen::Stand(int32 Id) { *this = FMCBookScreen(); Container = Id; bOpen = true; Follow(); }
void FMCBookScreen::Write(int32 InHand)
{
	const FMCHudState::FSlot* S = BookIn(InHand); if (!S || MCItemModels::NameOf(S->ItemId) != TEXT("writable_book")) return; *this = FMCBookScreen(); Hand = InHand; Mode = Writing; for (const FMCRichText& P : S->Ext.Pages) Own.Add(MCTextString(P)); if (!Own.Num()) Own.AddDefaulted();
	PageBox.MaxLength = 1024; PageBox.LineLimit = MostLines; PageBox.TextColor = PageBox.CursorColor = Black; PageBox.bShadow = PageBox.bBackground = false; PageBox.bFocused = true; TitleBox.MaxLength = 15; TitleBox.bBordered = false; PageBox.Width = TitleBox.Width = [](const FString& T) { return MCGui_Width(MCPlainText(T)); }; ShowPage(); bOpen = true;
}
void FMCBookScreen::Close() { if (!bOpen) return; if (OnLectern() && Server()) Server()->SendContainerClose(Container); Drop(); }
void FMCBookScreen::Follow() // the lectern: which book lies there, and which page is open
{
	const TArray<FMCHudState::FSlot>* In = GMCScr.Containers.Find(Container); if (const FMCHudState::FSlot* S = In && In->Num() ? &(*In)[0] : nullptr) { Pages.Reset(); if (S->Count > 0) Pages = S->Ext.Pages; } Page = FMath::Clamp<int32>(GMCScr.ContainerData.FindRef(Container).FindRef(0), 0, Count() - 1);
}

// ---- pages ----
bool FMCBookScreen::Has(EPart Arrow) const { return Mode != Signing && (Arrow == Back ? Page > 0 : Page + 1 < (Mode == Writing ? MostPages : Count())); }
void FMCBookScreen::Keep() { if (Mode == Writing && Own.IsValidIndex(Page)) Own[Page] = PageBox.Value; }
void FMCBookScreen::ShowPage() { PageBox.SetValue(Own.IsValidIndex(Page) ? Own[Page] : FString(), true); }
void FMCBookScreen::Turn(int32 By)
{
	if (!Has(By < 0 ? Back : Forward)) return; if (OnLectern()) { if (Server()) Server()->SendContainerButtonClick(Container, By < 0 ? 1 : 2); return; } Keep(); Page += By; if (Mode != Writing) return; if (Page == Own.Num()) Own.AddDefaulted(); ShowPage();
}
TArray<FMCRichText> FMCBookScreen::Lines() const { TArray<FMCRichText> Out; if (Pages.IsValidIndex(Page)) MCGui_Split(Pages[Page], TextW, Out); if (Out.Num() > MostLines) Out.SetNum(MostLines); return Out; }
TSharedPtr<const FMCTextActs> FMCBookScreen::WordsAt(int32 GuiW, double X, double Y) const { if (Mode != Reading) return nullptr; const TArray<FMCRichText> All = Lines(); const int32 I = FMath::FloorToInt32((Y - Top - TextY) / LineH); return All.IsValidIndex(I) ? MCText_ActsAt(All[I], X - LeftOf(GuiW) - TextX) : nullptr; }

// ---- drawing ----
TArray<FMCButton> FMCBookScreen::Buttons(int32 GuiW) const
{
	constexpr int32 Y = Top + Paper + 2, W = 98; const int32 Mid = GuiW / 2; auto One = [&](EPart Id, const TCHAR* Key, int32 X, bool bWorks = true) { return MCMenu_Button(Id, Key, X, Y, W, false, bWorks); }; const bool bMayTake = OnLectern() && Server() && Server()->JoinGameGameType != MC264::GT_ADVENTURE && Server()->JoinGameGameType != MC264::GT_SPECTATOR;
	if (Mode == Signing) return { One(Finish, TEXT("book.finalizeButton"), Mid - 100, !TitleBox.Value.TrimStartAndEnd().IsEmpty()), One(Cancel, TEXT("gui.cancel"), Mid + 2) }; if (Mode == Writing) return { One(Sign, TEXT("book.signButton"), Mid - 100), One(Done, TEXT("gui.done"), Mid + 2) };
	if (bMayTake) return { One(Done, TEXT("gui.done"), Mid - 100), One(Take, TEXT("lectern.take_book"), Mid + 2) }; return { MCMenu_Button(Done, TEXT("gui.done"), Mid - 100, Y, 200) };
}
void FMCBookScreen::Lay(int32 GuiW) { const int32 X = (GuiW - TextW) / 2; PageBox.X = X - 8; PageBox.Y = 28; PageBox.W = 122; PageBox.H = 134; TitleBox.X = X - 3; TitleBox.Y = 50; TitleBox.W = TextW; TitleBox.H = 20; }
void FMCBookScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	if (OnLectern()) Follow(); Lay(GuiW); const int32 Left = LeftOf(GuiW), X = Left + TextX; L.InGameBackground(GuiW, GuiH); L.Texture(TEXT("textures/gui/book.png"), Left, Top, 0, 0, Paper, Paper); auto Middle = [&](const FMCRichText& T, int32 Y) { L.String(T, X + (TextW - L.WidthOf(T)) / 2, Y, Black, false); }; auto Over = [&](int32 BX, int32 BY, int32 W, int32 H) { return Mx >= BX && Mx < BX + W && My >= BY && My < BY + H; };
	for (const FMCButton& B : Buttons(GuiW)) B.Draw(L, Mx, My, NowMs);
	if (Mode == Signing)
	{
		FMCRichText By = Say(TEXT("book.byAuthor"), { Server() ? Server()->GetUsername() : FString() }); for (FMCTextRun& R : By) { R.bHasColor = true; R.Color = 0x555555; } Middle(Say(TEXT("book.editTitle")), 34); Middle(By, 60); TArray<FMCRichText> Warning; MCGui_Split(Say(TEXT("book.finalizeWarning")), TextW, Warning); for (int32 I = 0; I < Warning.Num(); ++I) L.String(Warning[I], X, 82 + I * LineH, Black, false);
		TitleBox.Draw(L, NowMs); if (Over(TitleBox.X, TitleBox.Y, TitleBox.W, TitleBox.H)) MCGui_RequestCursor(EMCCursor::IBeam); return;
	}
	for (const bool bForward : { false, true }) if (Has(bForward ? Forward : Back)) { const FIntPoint P = ArrowAt(GuiW, bForward); const bool bOn = On(P, Mx, My); if (bOn) MCGui_RequestCursor(EMCCursor::PointingHand); L.Sprite(FString(bForward ? TEXT("widget/page_forward") : TEXT("widget/page_backward")) + (bOn ? TEXT("_highlighted") : TEXT("")), P.X, P.Y, 23, 13); }
	const FMCRichText Where = Say(TEXT("book.pageIndicator"), { LexToString(Page + 1), LexToString(Count()) }); L.String(Where, Left + 148 - L.WidthOf(Where), Top + 16, Black, false); if (Mode == Writing) { PageBox.Draw(L, NowMs); return; }
	const TArray<FMCRichText> All = Lines(); for (int32 I = 0; I < All.Num(); ++I) L.String(All[I], X, Top + TextY + I * LineH, Black, false); if (const TSharedPtr<const FMCTextActs> A = WordsAt(GuiW, Mx, My)) MCText_Explain(L, *A, GuiW, GuiH, Mx, My);
}

// ---- mouse and keys ----
void FMCBookScreen::Send(bool bSigned) { Keep(); while (Own.Num() && Own.Last().IsEmpty()) Own.Pop(); if (Server()) Server()->SendEditBook(Hand ? 40 : GMCHudState.SelectedSlot, Own, bSigned, TitleBox.Value.TrimStartAndEnd()); Drop(); }
void FMCBookScreen::Press(EPart What)
{
	switch (What)
	{
	case Back: case Forward: if (!OnLectern()) MCSoundManager::PlayUi(TEXT("item.book.page_turn")); Turn(What == Back ? -1 : 1); return;
	case Sign: Keep(); Mode = Signing; PageBox.bFocused = false; TitleBox.bFocused = true; break;
	case Cancel: Mode = Writing; TitleBox.bFocused = false; PageBox.bFocused = true; ShowPage(); break;
	case Finish: Mode = Writing; Send(true); return;
	case Take: if (Server()) Server()->SendContainerButtonClick(Container, 3); break;
	case Done: if (Mode == Writing) Send(false); else Close(); return;
	}
}
void FMCBookScreen::Click(int32 GuiW, int32 GuiH, double X, double Y, bool bShift)
{
	Lay(GuiW); if (Mode == Signing && X >= TitleBox.X && X < TitleBox.X + TitleBox.W && Y >= TitleBox.Y && Y < TitleBox.Y + TitleBox.H) { TitleBox.bFocused = true; TitleBox.Click(X, bShift); return; } if (Mode == Writing && X >= PageBox.X && X < PageBox.X + PageBox.W && Y >= PageBox.Y && Y < PageBox.Y + PageBox.H) { PageBox.bFocused = true; PageBox.Click(X, Y, bShift); return; }
	if (const TSharedPtr<const FMCTextActs> A = WordsAt(GuiW, X, Y); A && A->Click)
	{
		if (A->Click != FMCTextActs::ToPage) { if (A->Click == FMCTextActs::Run && OnLectern()) Close(); MCText_Follow(*A, Server(), nullptr); return; } const int32 To = FMath::Clamp(A->Page - 1, 0, Count() - 1); if (To == Page) return; if (!OnLectern()) Page = To; else if (Server()) Server()->SendContainerButtonClick(Container, 100 + To); return; // a lectern takes pages from 100 on
	}
	for (const bool bForward : { false, true }) if (Has(bForward ? Forward : Back) && On(ArrowAt(GuiW, bForward), X, Y)) { Press(bForward ? Forward : Back); return; } for (const FMCButton& B : Buttons(GuiW)) if (B.Hit(X, Y)) { if (B.bActive) Press((EPart)B.Id); return; }
}
void FMCBookScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Mode == Signing) { if (Vk == EnterKey && !TitleBox.Value.TrimStartAndEnd().IsEmpty()) Press(Finish); else TitleBox.KeyClip(Vk, bShift, bCtrl); return; } if (Vk == PageUp || Vk == PageDown) { Turn(Vk == PageUp ? -1 : 1); return; } if (Mode != Writing) return;
	constexpr int32 Copy = 99, Paste = 118, Cut = 120; FString Clip; if (Vk == Paste) FPlatformApplicationMisc::ClipboardPaste(Clip); PageBox.Key(Vk, bShift, bCtrl, Clip); if ((Vk == Copy || Vk == Cut) && Clip.Len()) FPlatformApplicationMisc::ClipboardCopy(*Clip); Keep();
}
void FMCBookScreen::Char(TCHAR C) { if (Mode == Signing) TitleBox.Char(C); else if (Mode == Writing) { PageBox.Char(C); Keep(); } }
