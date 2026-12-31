#include "Gui/MCReportPages.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Gui/MCChat.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Gui/MCWidgets.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "Sound/MCSoundManager.h"

bool MCReport_KeyDown(const FKey& K); // Gui/MCReportScreens.cpp

namespace
{
constexpr int32 Line = 9, Gap = 8, White = -1, Pale = 0xE0E0E0, Foot = 33; const TCHAR* const Help = TEXT("https://aka.ms/aboutjavareporting");
FMCRichText T(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FMCRichText Tinted(FMCRichText R, int32 Color, bool bOnlyPlain = false) { for (FMCTextRun& N : R) if (!bOnlyPlain || !N.bHasColor) { N.bHasColor = true; N.Color = Color; } return R; }
TArray<FMCRichText> Lines(const FMCRichText& R, int32 W) { TArray<FMCRichText> L; MCGui_Split(R, W, L); return L; } int32 Mid(int32 Outer, int32 In) { return (Outer - In) / 2; }
void Edge(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H) { L.Fill(X, Y, X + W, Y + 1, White); L.Fill(X, Y + H - 1, X + W, Y + H, White); L.Fill(X, Y + 1, X + 1, Y + H - 1, White); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, White); }
bool InWorld() { return GMCBootState == EMCBootState::Playing; } TArray<int32> ReasonsFor(EMCReportType K) { TArray<int32> A; for (int32 I = 0; I < MCReport_ReasonCount(); ++I) if (MCReport_ReasonFits(I, K)) A.Add(I); return A; }
}

// ---- what all pages do the same way ----

FMCReportPage::FPart& FMCReportPage::Button(int32 Id, int32 X, int32 Y, int32 Wide, const TCHAR* Key) { return Add(Press_, Id, X, Y, Wide, 20, T(Key)); }
void FMCReportPage::Draw(FMCGuiList& L)
{
	Parts.Reset(); Said.Reset(); Lay(L); if (!Find(Focus)) Focus = 0; if (bFirst) { bFirst = false; for (const FPart& P : Parts) if (TakesFocus(P)) { Give(P.Id); break; } } Behind(L);
	for (const FPart& P : TArray<FPart>(Parts)) Paint(L, P, Ui.bKeyboard ? P.Id == Focus : P.In(Mx, My)); for (const FSaid& S : Said) L.String(S.T, S.X, S.Y, White); Over(L);
	for (const FPart& P : Parts) if (!P.Tip.IsEmpty()) { FMCButton B; B.Id = 91700 + P.Id; B.X = P.X; B.Y = P.Y; B.W = P.W; B.H = P.H; B.TooltipKey = P.Tip; B.bKeyboard = Ui.bKeyboard; B.bFocused = P.Id == Focus; B.bActive = P.bWorks; MCWidgetTooltip(L, B, Mx, My, Ms, W, H); }
}
void FMCReportPage::Paint(FMCGuiList& L, const FPart& P, bool bLit)
{
	if (P.Kind == Press_) { FMCButton B; B.X = P.X; B.Y = P.Y; B.W = P.W; B.H = P.H; B.Text = P.Text; B.bActive = P.bWorks; B.bFocused = P.Id == Focus; B.bKeyboard = Ui.bKeyboard; if (P.bIcon) MCReportUi_DrawIconButton(L, B, Mx, My, Ms); else B.Draw(L, Mx, My, Ms); }
	else if (P.Kind == Words) { if (P.Id == Focus) Edge(L, P.X, P.Y, P.W, P.H); int32 Y = P.Y + 4; for (const FMCRichText& R : Lines(P.Text, P.W - 8)) { L.Centered(R, P.X + P.W / 2, Y, White); Y += Line; } }
}
void FMCReportPage::Click(double X, double Y) { const FPart* P = Parts.FindByPredicate([&](const FPart& Q) { return Q.In(X, Y); }); if (!P || !P->bWorks) return; const FPart Is = *P; Give(Is.Id); if (Is.Kind == Press_ || Is.Kind == Tick) { MCSoundManager::PlayUi(); Do(Is.Id); } }
bool FMCReportPage::Key(int32 Vk, bool bShift, bool bCtrl)
{
	using namespace MCMenuKey; if (Presses(Vk)) { const FPart* P = Find(Focus); if (P && P->bWorks && (P->Kind == Press_ || P->Kind == Tick)) { MCSoundManager::PlayUi(); Do(P->Id); } return P != nullptr; } const int32 Way_ = Vk == Up ? 0 : Vk == Down ? 1 : Vk == Left ? 2 : Vk == Right ? 3 : -1; if (!Tabs(Vk) && Way_ < 0) return false;
	FMCFocusNav N; N.ScreenW = W; N.ScreenH = H; for (const FPart& P : Parts) { if (P.Id == Focus) N.Focused = N.Items.Num(); N.Items.Add({ P.X, P.Y, P.W, P.H, TakesFocus(P), P.Id }); } const int32 Was = N.Focused; if (Way_ >= 0) N.Arrow(Way_); else N.Tab(!bShift); if (N.Focused >= 0 && N.Focused != Was) Give(N.Items[N.Focused].Payload); return true;
}
void FMCReportPage::Narrate(TArray<FMCNarratable>& Out)
{
	for (const FPart& P : Parts) if (P.bWorks) { const bool bFocus = P.Id == Focus, bOver = P.In(Mx, My); const FString Text = MCTextString(P.Text); if (P.Kind == Press_) Out.Add(MCNarrate_Button(P.Id, Text, P.Tip, bFocus, bOver)); else if (P.Kind == Words) Out.Add(MCNarrate_Message(P.Id, Text, bFocus, bOver)); else { FMCNarratable A; A.Id = P.Id; A.bFocused = bFocus; A.bHovered = bOver; A.Update = [](const FMCNarrationOutput&) {}; NarrateOne(P, A); Out.Add(A); } }
}

void FMCReportListPage::Paint(FMCGuiList& L, const FPart& P, bool bLit)
{
	if (P.Kind != List) { FMCReportPage::Paint(L, P, bLit); return; } Rows.bPlayed = InWorld(); Rows.Begin(L); const int32 Over_ = Rows.RowAt(Mx, My); for (int32 I = 0; I < Rows.Rows; ++I) if (Rows.Sees(I)) { if (Marks(I, Over_ == I)) Rows.Mark(L, I, P.Id == Focus && On == I); PaintRow(L, I, Rows.X() + 2, Rows.Y(I) + 2); } Rows.End(L);
}
void FMCReportListPage::Click(double X, double Y) { const FPart* P = Find(TheList); if (!P || !P->In(X, Y)) { FMCReportPage::Click(X, Y); return; } if (Rows.Press(X, Y)) return; if (const int32 I = Rows.RowAt(X, Y); I >= 0 && Choosable(I)) Pressed(I); }
bool FMCReportListPage::Key(int32 Vk, bool bShift, bool bCtrl)
{
	using namespace MCMenuKey; if (Focus == TheList) { if (Presses(Vk)) return Enter(); if (const int32 By = Way(Vk)) { if (const int32 To = Next(On, By); To >= 0) { Chosen(To); return true; } Chosen(-1); } } return FMCReportPage::Key(Vk, bShift, bCtrl);
}
void FMCReportListPage::NarrateOne(const FPart& P, FMCNarratable& A)
{
	const int32 Over_ = Rows.RowAt(Mx, My); A.bHovered = Over_ >= 0; A.Update = [this, Over_, bFocus = A.bFocused](const FMCNarrationOutput& O) { const int32 I = O.Trigger != EMCNarrationTrigger::Keyboard && Over_ >= 0 ? Over_ : On; if (I >= 0 && I < Rows.Rows) { O.Nest().ListPosition(I, Rows.Rows); O.Add(EMCNarrated::Title, RowSays(I)); } if (bFocus) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.selection.usage"))); };
}

namespace
{
// ---- what for: the first page ----
struct FPlayerPage : FMCReportPage
{
	using FMCReportPage::FMCReportPage; enum { Chat = 1, Look, Name, Cancel };
	virtual void Lay(FMCGuiList& L) override
	{
		const FMCReportUi::FAsk& A = Ui.About; const TArray<FMCRichText> Text = Lines(T(TEXT("gui.abuseReport.message")), MAX_int32 / 4); int32 Y = Mid(H, 157 + Line * Text.Num()); const int32 C = W / 2, X = C - 75; SayMid(L, T(TEXT("gui.abuseReport.title")), C, Y); Y += 21; for (const FMCRichText& R : Text) { SayMid(L, R, C, Y); Y += Line; } Y += 12;
		const auto Named = [&A](const TCHAR* Key) { return MCNarrate_Text(Key, { A.Name }); }; const auto Kind = [&](int32 Id, const TCHAR* Key, const FString& Why) { FPart& P = Button(Id, X, Y, 150, Key); P.Tip = Why; P.bWorks = Why.IsEmpty(); Y += 26; };
		Kind(Chat, TEXT("gui.abuseReport.type.chat"), A.bChatDisabledOrBlocked ? MCLang(TEXT("gui.socialInteractions.tooltip.report.chat_disabled_or_blocked")) : !A.bChatReportable ? MCLang(TEXT("gui.socialInteractions.tooltip.report.not_reportable")) : A.bRecentMessages ? FString() : Named(TEXT("gui.socialInteractions.tooltip.report.no_messages")));
		Kind(Look, TEXT("gui.abuseReport.type.skin"), A.bSkinReportable ? FString() : Named(TEXT("gui.socialInteractions.tooltip.report.skin_not_reportable"))); Kind(Name, TEXT("gui.abuseReport.type.name"), FString()); Button(Cancel, X, Y + 26, 150, TEXT("gui.cancel"));
	}
	virtual void Do(int32 Id) override { if (Id == Cancel) Ui.Leave(); else Ui.Edit(FMCReport::Make(Id == Chat ? EMCReportType::Chat : Id == Look ? EMCReportType::Skin : EMCReportType::Username, Ui.About.Id, Ui.About.Name)); }
	virtual void Escape() override { Ui.Leave(); } virtual FString Title() const override { return MCLang(TEXT("gui.abuseReport.title")) + TEXT(". ") + MCLang(TEXT("gui.abuseReport.message")); }
};

// ---- the form ----
struct FEditPage : FMCReportPage
{
	enum { Messages = 1, Reason, Comment, Promise, GoBack, SendIt, Doll }; FMCMultiLineBox Text; bool bWrites = false, bTurns = false; double LastClick = 0; float Tilt = -5, Turn = 30; FMCPortrait Portrait{ TEXT("report_skin") }; static constexpr int32 Wide = 280, BoxH = 72;
	explicit FEditPage(FMCReportUi& U) : FMCReportPage(U) { Text.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; Text.W = U.Report.Type == EMCReportType::Skin ? 178 : Wide; Text.H = BoxH; Text.SetValue(U.Report.Comments, false); Text.MaxLength = MCReportLimits::MaxComments; }
	static FMCRichText Word() { return Tinted(T(TEXT("gui.abuseReport.attestation")), Pale); }
	virtual FString Title() const override { const EMCReportType K = Ui.Report.Type; return MCLang(K == EMCReportType::Chat ? TEXT("gui.chatReport.title") : K == EMCReportType::Skin ? TEXT("gui.abuseReport.skin.title") : TEXT("gui.abuseReport.name.title")); }

	virtual void Lay(FMCGuiList& L) override // a column in the middle of the page
	{
		const FMCReport& R = Ui.Report; const EMCReportType K = R.Type; const FMCRichText Oath = Word(), Why = R.Reason >= 0 ? MCPlainText(MCReport_ReasonTitle(R.Reason)) : T(TEXT("gui.abuseReport.select_reason")); const int32 OathW = FMath::Min(21 + L.WidthOf(Oath), Wide), Rows = Lines(Oath, OathW).Num(), OathH = FMath::Max(17, FMath::Min(Rows, 2) * Line), Inner = K == EMCReportType::Username ? 130 : K == EMCReportType::Skin ? 138 : 166, X = Mid(W, Wide), C = X + Wide / 2;
		int32 Y = Mid(H, Inner + OathH + 53); SayMid(L, MCPlainText(Title()), C, Y); Y += 17; const auto Writes = [&](const TCHAR* Key, int32 Bx, int32 By, int32 Bw) { Say(T(Key), Bx, By); Add(Box, Comment, Bx, By + 13, Bw, BoxH); Text.X = Bx; Text.Y = By + 13; Text.W = Bw; Text.H = BoxH; };
		if (K == EMCReportType::Username) { SayMid(L, MCNarrate_Rich(TEXT("gui.abuseReport.name.reporting"), { Tinted(MCPlainText(R.Name), 0xFFFF55) }), C, Y + 8); Writes(TEXT("gui.abuseReport.name.comment_box_label"), X, Y + 33, Wide); }
		else if (K == EMCReportType::Skin) { const int32 Lx = X + Mid(Wide, 271), Rx = Lx + 93; Add(Figure, Doll, Lx, Y + 9, 85, 120); Say(T(TEXT("gui.abuseReport.observed_what")), Rx, Y); Add(Press_, Reason, Rx, Y + 13, 178, 20, Why); Writes(TEXT("gui.abuseReport.more_comments"), Rx, Y + 41, 178); }
		else { const int32 N = R.Messages.Num(); Add(Press_, Messages, X, Y, Wide, 20, N ? MCPlainText(MCNarrate_Text(TEXT("gui.chatReport.selected_chat"), { LexToString(N) })) : T(TEXT("gui.chatReport.select_chat"))); Say(T(TEXT("gui.abuseReport.observed_what")), X, Y + 28); Add(Press_, Reason, X, Y + 41, Wide, 20, Why); Writes(TEXT("gui.abuseReport.more_comments"), X, Y + 69, Wide); }
		Y += Inner + Gap; FPart& O = Add(Tick, Promise, X + Mid(Wide, OathW), Y, OathW, OathH, Oath); if (Rows > 2) O.Tip = MCTextString(Oath); Y += OathH + Gap; Button(GoBack, X + 16, Y, 120, TEXT("gui.back")); FPart& S = Button(SendIt, X + 144, Y, 120, TEXT("gui.abuseReport.send")); if (const TCHAR* Missing = R.CannotBuild()) { S.bWorks = false; S.Tip = MCLang(Missing); } // what is still missing
	}
	virtual void Paint(FMCGuiList& L, const FPart& P, bool bLit) override
	{
		if (P.Kind == Figure) { DrawDoll(L, P); return; } if (P.Kind != Tick && P.Kind != Box) { FMCReportPage::Paint(L, P, bLit); return; } int32 Y;
		if (P.Kind == Tick)
		{
			L.Sprite(FString(Ui.Report.bAttested ? TEXT("widget/checkbox_selected") : TEXT("widget/checkbox")) + (bLit ? TEXT("_highlighted") : TEXT("")), P.X, P.Y, 17, 17); TArray<FMCRichText> A = Lines(P.Text, P.W); if (A.Num() > 2) { const FMCRichText Dots = Tinted(T(TEXT("...")), Pale); A.SetNum(2); A[1] = MCGui_Head(A[1], L.WidthOf(A[1]) - L.WidthOf(Dots)); A[1].Append(Dots); } Y = P.Y + 8 - A.Num() * Line / 2; for (const FMCRichText& R : A) { L.String(R, P.X + 21, Y, White); Y += Line; } return;
		}
		Text.bFocused = P.Id == Focus; Text.Draw(L, Ms); if (Text.bFocused || !Text.Value.IsEmpty()) return; L.Clip(P.X + 1, P.Y + 1, P.X + P.W - 1, P.Y + P.H - 1); Y = P.Y + 4; for (const FMCRichText& R : Lines(T(TEXT("gui.abuseReport.describe")), P.W - 8)) { L.String(R, P.X + 4, Y, (int32)0xCCE0E0E0); Y += Line; } L.Unclip();
	}
	void DrawDoll(FMCGuiList& L, const FPart& P) // the player with every part of the skin and no cape; the mouse turns them
	{
		const int32 S = FMath::Max(1, MCGui_ScaleNow()); const FGuid Who = Ui.Report.Player; const double Size = 0.97 * P.H / 2.125 * S; FMCPose Pose; Pose.About(XP, Tilt, 0, Size * 1.0625, 0); Pose.Translate(P.W * S / 2.0, P.H * S, 0); Pose.Scale(Size, Size, -Size); Pose.Deg(YP, -Turn); Pose.Translate(0, -0.1000001, 0); Pose.Scale(-1 / 0.9375, -1 / 0.9375, 1 / 0.9375); // back to the size of the model: a player is drawn a little smaller
		const uint32 Stamp = HashCombineFast(HashCombineFast(GetTypeHash(MCSkin_OfPlayer(Who).Body), GetTypeHash(Tilt)), HashCombineFast(GetTypeHash(Turn), S)); Portrait.Show(L, FIntRect(P.X, P.Y, P.X + P.W, P.Y + P.H), S, Stamp, Pose, FVector3f(180, 0, 0), [&Who](const FMCPose& Outer, const float* Turns, FMCItemMeshes& Out)
		{
			const TUniquePtr<FMCLivingVisual> V = FMCLivingVisual::Create(TEXT("minecraft:player")); if (!V) return false; constexpr int32 AllButCape = 126; FMCEntityRecord R; R.TypeName = TEXT("minecraft:player"); R.Uuid = Who; R.bOnGround = true; R.Metadata.FindOrAdd(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION).IntVal = AllButCape; V->Tick(R); return V->EmitTo(Outer, 1, FVector2D(240, 240), Out, Turns);
		});
	}
	virtual void Focused(int32 Id) override { if (Id == Comment && !Text.bFocused) Text.FocusedMs = FPlatformTime::Seconds() * 1000; Text.bFocused = Id == Comment; }
	virtual void Click(double X, double Y) override
	{
		const FPart* P = Find(Comment); if (P && X >= P->X && X < P->X + P->W + 6 && Y >= P->Y && Y < P->Y + P->H) { Give(Comment); if (X >= P->X + P->W) return; const double Now = FPlatformTime::Seconds(); const bool bTwice = Now - LastClick < 0.25; LastClick = Now; Text.Click(X, Y, MCReport_KeyDown(EKeys::LeftShift) || MCReport_KeyDown(EKeys::RightShift), bTwice); bWrites = !bTwice; return; } // its bar moves by itself
		if (P = Find(Doll); P && P->In(X, Y)) { Give(Doll); bTurns = true; return; } FMCReportPage::Click(X, Y);
	}
	virtual void Drag(double X, double Y, double Dx, double Dy) override { if (bTurns) { Tilt = FMath::Clamp(Tilt - (float)Dy * 2.5f, -50.0f, 50.0f); Turn += (float)Dx * 2.5f; } else if (bWrites) Text.Drag(X, Y); } virtual void Release() override { bTurns = bWrites = false; }
	virtual void Wheel(double By) override { if (const FPart* P = Find(Comment); P && P->In(Mx, My)) Text.ScrollAmount = FMath::Clamp(Text.ScrollAmount - By * Line / 2, 0.0, (double)FMath::Max(Line * Text.Lines.Num() + 8 - BoxH, 0)); }
	virtual bool Key(int32 Vk, bool bShift, bool bCtrl) override
	{
		if (Focus != Comment || MCMenuKey::Tabs(Vk)) return FMCReportPage::Key(Vk, bShift, bCtrl); enum { SelectAll = 97, Copy = 99, Paste = 118, Cut = 120, Delete = 127, Home = 1073741898, PageUp, End = 1073741901, PageDown }; const bool bClip = bCtrl && !bShift && (Vk == SelectAll || Vk == Copy || Vk == Paste || Vk == Cut); static const TSet<int32> Moves = { MCMenuKey::Back, MCMenuKey::Enter, MCMenuKey::PadEnter, Delete, Home, PageUp, End, PageDown, MCMenuKey::Up, MCMenuKey::Down, MCMenuKey::Left, MCMenuKey::Right }; if (!bClip && !Moves.Contains(Vk)) return false; // the rest comes as letters
		FString Clip; if (Vk == Paste) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Had = Clip; Text.Key(Vk == MCMenuKey::Enter || Vk == MCMenuKey::PadEnter ? 13 : Vk, bShift, bCtrl, Clip); if (bClip && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip); Ui.Report.Comments = Text.Value; return true;
	}
	virtual bool Char(TCHAR C) override { if (Focus != Comment) return FMCReportPage::Char(C); Text.Char(C); Ui.Report.Comments = Text.Value; return true; }
	virtual void Do(int32 Id) override { switch (Id) { case Messages: Ui.Go(MCReportPage_Messages(Ui)); break; case Reason: Ui.Go(MCReportPage_Reason(Ui)); break; case Promise: Ui.Report.bAttested = !Ui.Report.bAttested; break; case GoBack: Escape(); break; case SendIt: Ui.Send(); break; default: break; } }
	virtual void Escape() override // what becomes of it
	{
		if (!Ui.Report.HasContent()) { Ui.Leave(); return; } FMCReportUi& U = Ui; const TOptional<FMCReport>& Kept = MCReport_Context().Draft; const bool bOther = Kept.IsSet() && !MCReport_Context().HasDraftFor(U.Report.Player); const auto Stay = [&U] { U.ToEdit(); }; TArray<FMCReportChoice> A; A.Add({ MCLang(TEXT("gui.abuseReport.discard.return")), FString(), false, Stay });
		A.Add({ MCLang(TEXT("gui.abuseReport.discard.draft")), bOther ? MCLang(TEXT("gui.abuseReport.discard.draft.overwrite")) : FString(), true, [&U] { U.KeepDraft(); U.Leave(); } }); A.Add({ MCLang(TEXT("gui.abuseReport.discard.discard")), FString(), false, [&U, bOther] { if (!bOther) MCReport_Context().Draft.Reset(); U.Leave(); } }); U.Go(MCReportPage_Ask(U, TEXT("gui.abuseReport.discard.title"), TEXT("gui.abuseReport.discard.content"), A, Stay));
	}
	virtual void NarrateOne(const FPart& P, FMCNarratable& A) override { if (P.Kind == Tick) A = MCNarrate_Checkbox(P.Id, MCTextString(P.Text), P.Tip, Ui.Report.bAttested, A.bFocused, A.bHovered); else if (P.Kind == Box) A = MCNarrate_Box(P.Id, MCLang(TEXT("gui.abuseReport.comments")), Text.Value, A.bFocused, A.bHovered); }
};

// ---- the reason ----
struct FReasonPage : FMCReportListPage
{
	enum { Read = 1, Done }; const TArray<int32> All; int32 Chosen_; int32 LastW = 0, LastH = 0; static constexpr int32 Wide = 320, NoteH = 62; FMCLinkPage Link;
	explicit FReasonPage(FMCReportUi& U) : FMCReportListPage(U), All(ReasonsFor(U.Report.Type)), Chosen_(U.Report.Reason) { On = All.Find(Chosen_); }
	virtual void Lay(FMCGuiList& L) override
	{
		Rows.Fit(W, Foot, H - Foot - NoteH - Gap, Wide, 18, All.Num()); if (LastW != W || LastH != H) { LastW = W; LastH = H; Rows.Show(On); } SayMid(L, T(TEXT("gui.abuseReport.reason.title")), W / 2, 12); Add(List, TheList, 0, Rows.Top, W, Rows.High()); const int32 X = Mid(W, 308), Y = H - Foot + 6; Button(Read, X, Y, 150, TEXT("gui.abuseReport.read_info")); Button(Done, X + 158, Y, 150, TEXT("gui.done"));
	}
	virtual void Draw(FMCGuiList& L) override { if (Link.bOpen) Link.Draw(L, W, H, Mx, My, Ms); else FMCReportListPage::Draw(L); } virtual void Click(double X, double Y) override { if (Link.bOpen) Link.Click((int32)X, (int32)Y); else FMCReportListPage::Click(X, Y); } virtual bool Key(int32 Vk, bool bShift, bool bCtrl) override { return Link.bOpen ? Link.Key(Vk, bShift) : FMCReportListPage::Key(Vk, bShift, bCtrl); }
	virtual void PaintRow(FMCGuiList& L, int32 I, int32 X, int32 Y) override { L.String(MCPlainText(MCReport_ReasonTitle(All[I])), X + 1, Y + 3, White); } virtual bool Marks(int32 I, bool bOver) const override { return On == I || (bOver && !Ui.bKeyboard); } virtual void Chosen(int32 I) override { FMCReportListPage::Chosen(I); Chosen_ = All.IsValidIndex(I) ? All[I] : -1; }
	virtual void Over(FMCGuiList& L) override // what the reason means
	{
		const int32 X = Mid(W, Wide), Y = H - Foot - 4 - NoteH; L.Fill(X, Y, X + Wide, Y + NoteH, (int32)0xFF000000); Edge(L, X, Y, Wide, NoteH); L.String(T(TEXT("gui.abuseReport.reason.description")), X + 4, Y + 4, White); if (Chosen_ < 0) return; const TArray<FMCRichText> A = Lines(MCPlainText(MCReport_ReasonDescription(Chosen_)), Wide - 24); int32 At = Y + 15 + (NoteH - 19 - A.Num() * Line) / 2; for (const FMCRichText& R : A) { L.String(R, X + 20, At, White); At += Line; }
	}
	virtual void Do(int32 Id) override { if (Id == Read) { Link.Open(Help, false); return; } if (Chosen_ >= 0) Ui.Report.Reason = Chosen_; Ui.ToEdit(); } virtual void Escape() override { if (Link.bOpen) Link.bOpen = false; else Ui.ToEdit(); }
	virtual FString Title() const override { return MCLang(TEXT("gui.abuseReport.reason.title")); } virtual FString RowSays(int32 I) const override { return MCNarrate_Text(TEXT("gui.abuseReport.reason.narration"), { MCReport_ReasonTitle(All[I]), MCReport_ReasonDescription(All[I]) }); }
};

// ---- the messages ----
struct FMessagesPage : FMCReportListPage // what was said, the newest at the bottom; older ones come in when one scrolls up to them
{
	enum { GoBack = 1, Done }; enum EKind_ : uint8 { Message, Speaker, Between, Space }; struct FRow { EKind_ Kind = Space; int32 Nr = -1; FMCRichText Text; FString Says; TArray<FMCRichText> Whole, Original; bool bChanged = false, bMay = false; FGuid Who; }; // Whole: when it was cut off; Original: what was signed; bMay: this one can be reported
	TArray<FRow> All; FMCReport Picked; int32 LogAt = 0, Skipped = 0, LastW = 0, LastH = 0; TOptional<FMCLoggedMessage> Theirs, Last; TOptional<FMCReportCollector> Around; int32 TopSpeaker = -1;
	explicit FMessagesPage(FMCReportUi& U) : FMCReportListPage(U), Picked(U.Report) {}

	void Counted() { Rows.Rows = All.Num(); }
	void OnTop(FRow&& R) { const double Below = Rows.Most() - Rows.At; All.Insert(MoveTemp(R), 0); Counted(); if (On >= 0) ++On; if (TopSpeaker >= 0) ++TopSpeaker; Rows.To(Rows.Most() - Below); } // what is on the screen stays where it is
	void Divide(const FMCRichText& Text) { OnTop(FRow()); FRow R; R.Kind = Between; R.Text = Text; R.Says = MCTextString(Text); OnTop(MoveTemp(R)); OnTop(FRow()); TopSpeaker = -1; }
	void Put(const FMCLoggedMessage& M, int32 Nr, bool bMay)
	{
		FRow R; R.Kind = Message; R.Nr = Nr; R.bMay = bMay; R.Who = M.Sender; R.Says = M.Narration(); R.bChanged = M.Trust == 1; const FMCRichText Dots = T(TEXT("...")), Head = MCGui_Head(M.Content, Rows.RowW - 15 - (R.bChanged ? 13 : 0) - MCGui_Width(Dots)); if (MCTextString(Head) == MCTextString(M.Content)) R.Text = M.Content; else { R.Text = Head; R.Text.Append(Dots); R.Whole = Lines(M.Content, Rows.RowW); }
		if (R.bChanged) { FMCRichText Tag = MCPlainText(MCLang(TEXT("chat.tag.modified")) + TEXT("\n")); Tag.Append(Tinted(MCPlainText(M.Signed), 0xAAAAAA)); R.Original = Lines(Tag, Rows.RowW); } OnTop(MoveTemp(R)); FRow S; S.Kind = Speaker; S.Text = M.Heading(); S.bMay = bMay; S.Who = M.Sender; OnTop(MoveTemp(S));
		if (TopSpeaker >= 0 && All[TopSpeaker].Who == M.Sender) { const double Below = Rows.Most() - Rows.At; All.RemoveAt(TopSpeaker); Counted(); if (On == TopSpeaker) On = -1; else if (On > TopSpeaker) --On; Rows.To(Rows.Most() - Below); } TopSpeaker = 0; // one heading for all that somebody said in a row
	}
	void Older() // one screenful more
	{
		const FMCChatLog& Log = MCReport_Context().Log; for (int32 Left = (Rows.High() + 15) / 16; Left > 0; --LogAt)
		{
			const FMCLoggedMessage* M = Log.Lookup(LogAt); if (!M) return; if (!M->bPlayer || (Last.IsSet() && M->Same(*Last))) continue; const bool bMay = M->CanReport(Picked.Player), bBelongs = Around->Accept(*M);
			if (bMay) { Around->Track(*M); if (Theirs.IsSet() && !Theirs->IsDescendantOf(*M)) Divide(Tinted(MCNarrate_Rich(TEXT("gui.chatSelection.join"), { MCPlainText(M->Name) }), 0xFFFF55, true)); Theirs = *M; } // they left and came back in between
			if (bMay || bBelongs) { if (Skipped) { Divide(MCPlainText(MCNarrate_Text(TEXT("gui.chatSelection.fold"), { LexToString(Skipped) }))); Skipped = 0; } Put(*M, LogAt, bMay); --Left; } else ++Skipped; Last = *M;
		}
	}
	virtual void Lay(FMCGuiList& L) override
	{
		const TArray<FMCRichText> Note = Lines(T(TEXT("gui.chatSelection.context")), W - 16); const bool bNew = LastW != W || LastH != H; Rows.Fit(W, 40, H - 40 - (Note.Num() + 1) * Line, FMath::Min(350, W - 50), 16, All.Num());
		if (bNew) { LastW = W; LastH = H; All.Reset(); On = TopSpeaker = -1; Skipped = 0; Rows.At = 0; LogAt = MCReport_Context().Log.End(); Theirs.Reset(); Last.Reset(); Around.Emplace(MCReportLimits::Leading); Counted(); Older(); Rows.To(Rows.Most()); }
		SayMid(L, T(TEXT("gui.chatSelection.title")), W / 2, 10); SayMid(L, MCPlainText(MCNarrate_Text(TEXT("gui.chatSelection.selected"), { LexToString(Picked.Messages.Num()), LexToString(MCReportLimits::MaxReported) })), W / 2, 26); int32 Y = Rows.Bottom + Line; for (const FMCRichText& R : Note) { SayMid(L, R, W / 2, Y); Y += Line; }
		Add(List, TheList, 0, Rows.Top, W, Rows.High()); Button(GoBack, W / 2 - 155, H - 32, 150, TEXT("gui.back")); Button(Done, W / 2 + 5, H - 32, 150, TEXT("gui.done")).bWorks = Picked.Messages.Num() > 0;
	}
	virtual void PaintRow(FMCGuiList& L, int32 I, int32 X, int32 Y) override
	{
		const FRow& R = All[I]; const int32 Color = R.bMay ? White : (int32)0xA0FFFFFF, Ty = Y + 2; switch (R.Kind)
		{
		case Message: if (R.bMay && Picked.Messages.Contains(R.Nr)) L.Sprite(TEXT("icon/checkmark"), X, Y + 2, 9, 8); L.String(R.Text, X + 11, Ty, Color); if (R.bChanged) L.Sprite(TEXT("icon/chat_modified"), X + 15 + L.WidthOf(R.Text), Y + 1, 9, 9); break;
		case Speaker: for (const TCHAR* Part : { TEXT("head:"), TEXT("hat:") }) L.Texture(Part + R.Who.ToString(), X - 8, Y, Part[1] == 'e' ? 8 : 40, 8, 12, 12, 64, 64, -1); L.String(R.Text, X + 8, Ty, Color); break; case Between: L.String(R.Text, (2 * X + Rows.RowW - 12 - L.WidthOf(R.Text)) / 2, Y + 2, (int32)0xFFA0A0A0); break; default: break;
		}
	}
	virtual bool Choosable(int32 I) const override { return All[I].Kind == Message; } virtual bool Marks(int32 I, bool bOver) const override { return Choosable(I) && (On == I || (On < 0 && bOver && All[I].bMay)); }
	bool Toggle(int32 I) { if (!All.IsValidIndex(I) || !All[I].bMay || All[I].Kind != Message) return false; Picked.Toggle(All[I].Nr); return true; } virtual bool Enter() override { return Toggle(On); }
	virtual void Chosen(int32 I) override { FMCReportListPage::Chosen(I); if (Next(On, -1) < 0) Older(); } virtual void Pressed(int32 I) override { const int32 Nr = All[I].Nr; if (!Toggle(I)) { Chosen(-1); return; } if (On != I) Chosen(All.IndexOfByPredicate([Nr](const FRow& R) { return R.Kind == Message && R.Nr == Nr; })); Focus = TheList; }
	virtual void Focused(int32 Id) override { if (Id == TheList && On < 0) Chosen(Next(-1, -1)); } virtual void ScrollTo(double To) override { const double Was = Rows.At; Rows.To(To); if (Rows.Most() && To <= 0 && Was != To) Older(); }
	virtual void Over(FMCGuiList& L) override { const int32 I = Rows.RowAt(Mx, My); if (I < 0 || All[I].Kind != Message) return; const FRow& R = All[I]; const int32 X = Rows.X() + 17 + L.WidthOf(R.Text), Y = Rows.Y(I) + 3; const bool bOnMark = Mx >= X && Mx <= X + 9 && My >= Y && My <= Y + 9; if (R.Original.Num() && bOnMark) MCTooltip_Draw(L, W, H, Mx, My, R.Original); else if (R.Whole.Num()) MCTooltip_Draw(L, W, H, Mx, My, R.Whole); }
	virtual void Do(int32 Id) override { if (Id == Done) Ui.Report = Picked; Ui.ToEdit(); } virtual void Escape() override { Ui.ToEdit(); } virtual FString Title() const override { return MCLang(TEXT("gui.chatSelection.title")) + TEXT(". ") + MCLang(TEXT("gui.chatSelection.context")); }
	virtual FString RowSays(int32 I) const override { const FRow& R = All[I]; return R.Kind == Message && Picked.Messages.Contains(R.Nr) ? MCNarrate_Text(TEXT("narrator.select"), { R.Says }) : R.Says; }
};

// ---- a question, and waiting ----
struct FAskPage : FMCReportPage
{
	const FMCRichText Name, Text; const TArray<FMCReportChoice> Choices; const TFunction<void()> Back; enum { TheText = 1, GoBack, First }; FAskPage(FMCReportUi& U, const TCHAR* InName, const TCHAR* InText, const TArray<FMCReportChoice>& C, const TFunction<void()>& B) : FMCReportPage(U), Name(T(InName)), Text(T(InText)), Choices(C), Back(B) {}
	virtual void Lay(FMCGuiList& L) override
	{
		SayMid(L, Name, W / 2, 6); const int32 TextH = Line * Lines(Text, 292).Num() + 8, X = Mid(W, 300); int32 Y = 21 + Mid(H - 54, TextH + Choices.Num() * 28); Add(Words, TheText, X, Y, 300, TextH, Text); Y += TextH + Gap; for (int32 I = 0; I < Choices.Num(); ++I) { FPart& P = Add(Press_, First + I, X + 50, Y, 200, 20, MCPlainText(Choices[I].Text)); P.Tip = Choices[I].Tip; P.bIcon = Choices[I].bIcon; Y += 28; } Button(GoBack, Mid(W, 200), H - 27, 200, TEXT("gui.back"));
	}
	virtual void Behind(FMCGuiList& L) override { const FString In = InWorld() ? TEXT("textures/gui/inworld_") : TEXT("textures/gui/"); L.Texture(In + TEXT("menu_list_background.png"), 0, 21, W, H - Foot, W, H - 54, 32, 32); L.Texture(In + TEXT("header_separator.png"), 0, 19, 0, 0, W, 2, 32, 2); L.Texture(In + TEXT("footer_separator.png"), 0, H - Foot, 0, 0, W, 2, 32, 2); }
	virtual void Do(int32 Id) override { const TFunction<void()> F = Id == GoBack ? Back : Choices[Id - First].Do; F(); } virtual void Escape() override {} virtual FString Title() const override { return MCTextString(Name); }
};
struct FWaitPage : FMCReportPage
{
	FMCGenericWaitingScreen What; const FString Name; double Last = 0; FWaitPage(FMCReportUi& U, const FString& N, const FMCGenericWaitingScreen& S) : FMCReportPage(U), What(S), Name(N) {} template<typename F> void With(F Do_) { const TSharedRef<FMCReportPage> Stay = AsShared(); FMCGenericWaitingScreen Copy = What; Do_(Copy); What.Nav = Copy.Nav; } // its button replaces this page while it runs
	virtual void Draw(FMCGuiList& L) override { if (What.GuiW != W || What.GuiH != H) { What.Open(W, H); What.bKeyboardNav = Ui.bKeyboard; if (bFirst) What.SetInitialFocus(); bFirst = false; Last = Ms; } for (; Ms - Last >= 50; Last += 50) What.Tick(); What.Draw(L, Mx, My, Ms); }
	virtual void Click(double X, double Y) override { What.bKeyboardNav = false; With([&](auto& C) { C.Click((int32)X, (int32)Y); }); } virtual bool Key(int32 Vk, bool bShift, bool) override { What.bKeyboardNav = true; With([&](auto& C) { C.Key(Vk, bShift); }); return true; } virtual void Escape() override { With([](auto& C) { C.Key(MCMenuKey::Esc); }); } virtual void Lay(FMCGuiList&) override {} virtual void Do(int32) override {}
	virtual FString Title() const override { return Name + TEXT(". ") + MCTextString(What.Message); } virtual void Narrate(TArray<FMCNarratable>& Out) override { if (!What.bButtonActive) return; const int32 X = Mid(W, 150), Y = FMath::Min(120 + FMath::Max(Lines(What.Message, 360).Num() + 1, 5) * Line, H - 40); Out.Add(MCNarrate_Button(1, MCTextString(What.ButtonLabel), FString(), What.Nav.Focused == 0, Mx >= X && Mx < X + 150 && My >= Y && My < Y + 20)); }
};
}

TSharedRef<FMCReportPage> MCReportPage_Player(FMCReportUi& Ui) { return MakeShared<FPlayerPage>(Ui); } TSharedRef<FMCReportPage> MCReportPage_Edit(FMCReportUi& Ui) { return MakeShared<FEditPage>(Ui); } TSharedRef<FMCReportPage> MCReportPage_Reason(FMCReportUi& Ui) { return MakeShared<FReasonPage>(Ui); } TSharedRef<FMCReportPage> MCReportPage_Messages(FMCReportUi& Ui) { return MakeShared<FMessagesPage>(Ui); }
TSharedRef<FMCReportPage> MCReportPage_Ask(FMCReportUi& Ui, const TCHAR* Title, const TCHAR* Text, TArray<FMCReportChoice> Choices, TFunction<void()> Back) { return MakeShared<FAskPage>(Ui, Title, Text, Choices, Back); } TSharedRef<FMCReportPage> MCReportPage_Wait(FMCReportUi& Ui, const FString& Title, const FMCGenericWaitingScreen& What) { return MakeShared<FWaitPage>(Ui, Title, What); }
