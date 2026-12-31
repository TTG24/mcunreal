// MCReportPages.h: the pages of a report. Each says which parts it has and what they do; drawing, mouse, keys and the narrator are the same for all.
#pragma once

#include "Gui/MCConfirmScreens.h"
#include "Gui/MCMultiLineBox.h"
#include "Gui/MCPortrait.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCRowList.h"

struct FMCReportPage : TSharedFromThis<FMCReportPage>
{
	enum EKind : uint8 { Press_, Tick, Box, List, Words, Figure }; struct FPart { EKind Kind = Press_; int32 Id = 0, X = 0, Y = 0, W = 0, H = 20; FMCRichText Text; FString Tip; bool bWorks = true, bIcon = false; bool In(double Mx, double My) const { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; } };
	FMCReportUi& Ui; explicit FMCReportPage(FMCReportUi& U) : Ui(U) {} virtual ~FMCReportPage() {}
	TArray<FPart> Parts; int32 Focus = 0, W = 0, H = 0, Mx = 0, My = 0; bool bFirst = false; double Ms = 0;                                    // Focus: the Id of a part, 0 none; First: the keyboard opened it, so the first part gets the focus

	virtual void Draw(FMCGuiList& L); virtual void Click(double X, double Y); virtual bool Key(int32 Vk, bool bShift, bool bCtrl); virtual bool Char(TCHAR C) { return C == ' ' && Key(MCMenuKey::Space, false, false); } virtual void Wheel(double By) {} virtual void Drag(double X, double Y, double Dx, double Dy) {} virtual void Release() {}
	virtual void Lay(FMCGuiList& L) = 0; virtual void Do(int32 Id) = 0; virtual void Escape() = 0; virtual FString Title() const = 0; virtual void Behind(FMCGuiList& L) {} virtual void Paint(FMCGuiList& L, const FPart& P, bool bLit); virtual void Over(FMCGuiList& L) {} virtual void Closed() {} // Behind, Over: before and after the parts
	virtual void Narrate(TArray<struct FMCNarratable>& Out); virtual void NarrateOne(const FPart& P, struct FMCNarratable& A) {}
	void Give(int32 Id) { Focus = Id; Focused(Id); } virtual void Focused(int32 Id) {} const FPart* Find(int32 Id) const { return Parts.FindByPredicate([Id](const FPart& P) { return P.Id == Id; }); }
protected:
	FPart& Add(EKind K, int32 Id, int32 X, int32 Y, int32 Wide, int32 High, const FMCRichText& T = FMCRichText()) { FPart& P = Parts.AddDefaulted_GetRef(); P.Kind = K; P.Id = Id; P.X = X; P.Y = Y; P.W = Wide; P.H = High; P.Text = T; return P; }
	FPart& Button(int32 Id, int32 X, int32 Y, int32 Wide, const TCHAR* Key); void Say(const FMCRichText& T, int32 X, int32 Y) { Said.Add({ T, X, Y }); } void SayMid(FMCGuiList& L, const FMCRichText& T, int32 Mid, int32 Y) { Say(T, Mid - L.WidthOf(T) / 2, Y); } struct FSaid { FMCRichText T; int32 X, Y; }; TArray<FSaid> Said;
	virtual bool TakesFocus(const FPart& P) const { return P.bWorks && P.Kind != Figure; }
};

struct FMCReportListPage : FMCReportPage // with a list in the middle
{
	using FMCReportPage::FMCReportPage; FMCRowList Rows; int32 On = -1; enum { TheList = 90 };                              // On: the row that is marked
	virtual void Click(double X, double Y) override; virtual bool Key(int32 Vk, bool bShift, bool bCtrl) override; virtual void Wheel(double By) override { if (const FPart* P = Find(TheList); P && P->In(Mx, My)) ScrollTo(Rows.At - By * Rows.RowH / 2.0); } virtual void Drag(double X, double Y, double Dx, double Dy) override { if (Rows.bHeld) { const double Was = Rows.At; Rows.Drag(Y, Dy); const double Now = Rows.At; Rows.At = Was; ScrollTo(Now); } } virtual void Release() override { Rows.bHeld = false; }
	virtual void Paint(FMCGuiList& L, const FPart& P, bool bLit) override; virtual void PaintRow(FMCGuiList& L, int32 Row, int32 X, int32 Y) = 0; virtual bool Choosable(int32 Row) const { return true; } virtual bool Marks(int32 Row, bool bOver) const { return On == Row || bOver; } virtual void Chosen(int32 Row) { On = Row; if (Row >= 0) Rows.Show(Row); } virtual void Pressed(int32 Row) { Chosen(Row); Give(TheList); } virtual bool Enter() { return true; } virtual void ScrollTo(double To) { Rows.To(To); }
	int32 Next(int32 From, int32 Way) const { for (int32 I = From < 0 ? (Way > 0 ? 0 : Rows.Rows - 1) : From + Way; I >= 0 && I < Rows.Rows; I += Way) if (Choosable(I)) return I; return -1; }
	virtual FString RowSays(int32 Row) const = 0; virtual void NarrateOne(const FPart& P, struct FMCNarratable& A) override; virtual void Focused(int32 Id) override { if (Id == TheList && On < 0) Chosen(Next(-1, 1)); }
protected:
	virtual bool TakesFocus(const FPart& P) const override { return FMCReportPage::TakesFocus(P) && (P.Kind != List || Next(-1, 1) >= 0); }
};

TSharedRef<FMCReportPage> MCReportPage_Player(FMCReportUi& Ui); TSharedRef<FMCReportPage> MCReportPage_Edit(FMCReportUi& Ui); TSharedRef<FMCReportPage> MCReportPage_Reason(FMCReportUi& Ui); TSharedRef<FMCReportPage> MCReportPage_Messages(FMCReportUi& Ui);
struct FMCReportChoice { FString Text, Tip; bool bIcon = false; TFunction<void()> Do; }; TSharedRef<FMCReportPage> MCReportPage_Ask(FMCReportUi& Ui, const TCHAR* Title, const TCHAR* Text, TArray<FMCReportChoice> Choices, TFunction<void()> Back); // a question with several answers
TSharedRef<FMCReportPage> MCReportPage_Wait(FMCReportUi& Ui, const FString& Title, const FMCGenericWaitingScreen& What);
