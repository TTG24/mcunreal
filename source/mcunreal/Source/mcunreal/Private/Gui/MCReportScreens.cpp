// MCReportScreens.cpp, see MCReportScreens.h. Java files cited by name are in c264/net/minecraft/client/gui/screens/reporting unless a path is given.
#include "Gui/MCReportScreens.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCChat.h"          // GMCBootState
#include "Gui/MCGameScreens.h"   // GMCGameScreens.Close
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiEntity.h"
#include "Gui/MCHudChat.h"       // MCMC_CanReceivePlayerChat
#include "Gui/MCMainMenu.h"      // GMCMenuFriends
#include "Gui/MCNarrator.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "Gui/MCWidgets.h"
#include "Sound/MCSoundManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"

FMCReportUi GMCReportUi;

namespace
{
	enum : int32 { IdMessages = 1, IdReason, IdBox, IdCheck, IdBack, IdSend, IdSkin, IdPlayerChat = 11, IdPlayerSkin, IdPlayerName, IdCancel, IdReasonList = 21, IdReadInfo, IdReasonDone, IdSelectList = 31, IdSelectBack, IdSelectDone, IdWarnText = 41, IdWarnBack, IdLinkOpen = 51, IdLinkCopy, IdLinkNo, IdChoice = 60 };
	enum : int32 { VkUp = 1073741906, VkDown = 1073741905, VkLeft = 1073741904, VkRight = 1073741903 };
	const TCHAR* const MCRepUrlHelp = TEXT("https://aka.ms/aboutjavareporting"); // CommonLinks.REPORTING_HELP
	constexpr int32 MCRepFaded = -1593835521; // the text of a message that cannot be reported

	FMCRichText MCRepText(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
	FMCRichText MCRepStyled(const FString& S, bool bBold, int32 Color = -1) { FMCRichText R = MCPlainText(S); for (FMCTextRun& N : R) { N.bBold = bBold; if (Color != -1) { N.bHasColor = true; N.Color = Color; } } return R; }
	int32 MCRepMid(int32 Outer, int32 Inner) { return (int32)(0.5F * (Outer - Inner)); } // FrameLayout.alignInDimension
	bool MCRepIn(double Mx, double My, int32 X, int32 Y, int32 W, int32 H) { return Mx >= X && My >= Y && Mx < X + W && My < Y + H; }
	FString MCRepJoin(const FString& A, const FString& B) { return A + TEXT(". ") + B; } // CommonComponents.joinForNarration
	TArray<int32> MCRepReasons(EMCReportType T) { TArray<int32> A; for (int32 i = 0; i < MCReport_ReasonCount(); ++i) if (MCReport_ReasonFits(i, T)) A.Add(i); return A; }
	TArray<FMCRichText> MCRepSplit(const FMCRichText& T, int32 W) { TArray<FMCRichText> L; MCGui_Split(T, W, L); return L; }
	void MCRepOutline(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H, int32 C) { L.Fill(X, Y, X + W, Y + 1, C); L.Fill(X, Y + H - 1, X + W, Y + H, C); L.Fill(X, Y + 1, X + 1, Y + H - 1, C); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, C); }
	bool MCRepDown(const FKey& K) { UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const APlayerController* P = GEngine ? GEngine->GetFirstLocalPlayerController(W) : nullptr; return P && P->IsInputKeyDown(K); }
	const TCHAR* MCRepListTexture(const TCHAR* Name) { static FString S; S = FString(TEXT("textures/gui/")) + (GMCBootState == EMCBootState::Playing ? TEXT("inworld_") : TEXT("")) + Name; return *S; }
	void MCRepSeparators(FMCGuiList& L, int32 W, int32 HeadY, int32 FootY) { L.Texture(MCRepListTexture(TEXT("header_separator.png")), 0, HeadY, 0, 0, W, 2, 32, 2); L.Texture(MCRepListTexture(TEXT("footer_separator.png")), 0, FootY, 0, 0, W, 2, 32, 2); }
	FMCRichText MCRepCheckText() { FMCRichText T = MCRepText(TEXT("gui.abuseReport.attestation")); for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = -2039584 & 0xFFFFFF; } return T; }
	void MCRepTip(FMCGuiList& L, int32 Id, const FString& Text, int32 X, int32 Y, int32 W, int32 H, bool bFocused, bool bKeyboard, int32 Mx, int32 My, int32 GuiW, int32 GuiH) // WidgetTooltipHolder without a delay: under the mouse, or beside the widget that the keyboard has
	{
		const bool bHover = !bKeyboard && MCRepIn(Mx, My, X, Y, W, H); if (Text.IsEmpty() || (!bHover && !(bFocused && bKeyboard))) return;
		const TArray<FMCRichText> Lines = MCRepSplit(MCPlainText(Text), 170); int32 TW = 0; for (const FMCRichText& R : Lines) TW = FMath::Max(TW, L.WidthOf(R)); const int32 TH = Lines.Num() * 10 - 2; int32 PX = 0, PY = 0; const FMCWidgetRect R{ X, Y, W, H };
		if (bHover) MCTooltip_PositionMenu(R, GuiW, GuiH, Mx, My, TW, TH, PX, PY); else MCTooltip_PositionBelowOrAbove(R, GuiW, GuiH, TW, TH, PX, PY);
		L.Sprite(TEXT("tooltip/background"), PX - 12, PY - 12, TW + 24, TH + 24); L.Sprite(TEXT("tooltip/frame"), PX - 12, PY - 12, TW + 24, TH + 24); for (const FMCRichText& T : Lines) { L.String(T, PX, PY, -1); PY += 10; }
	}
}

// ---- gui/components/AbstractSelectionList.java, AbstractScrollArea.java ----
int32 FMCReportList::At(double Mx, double My) const
{
	if (My < Y || My >= Y + H || Mx < Left() || Mx >= Left() + RowW) return -1; const int32 D = (int32)My - Top(0); const int32 Row = D < 0 ? -1 : D / ItemH; return Row < Num ? Row : -1;
}
void FMCReportList::Show(int32 Row)
{
	if (const int32 T = Top(Row) - Y - 2; T < 0) SetScroll(Scroll + T); if (const int32 B = Y + H - Top(Row) - ItemH - 2; B < 0) SetScroll(Scroll - B);
}
void FMCReportList::Back(FMCGuiList& L) const { L.Texture(MCRepListTexture(TEXT("menu_list_background.png")), 0, Y, W, Y + H + (int32)Scroll, W, H, 32, 32); }
void FMCReportList::Front(FMCGuiList& L) const
{
	MCRepSeparators(L, W, Y - 2, Y + H); if (!Max()) return; L.Sprite(TEXT("widget/scroller_background"), BarX(), Y, 6, H); L.Sprite(TEXT("widget/scroller"), BarX(), BarY(), 6, BarH());
}
bool FMCReportList::Grab(double Mx, double My) { return bScrolling = Max() > 0 && Mx >= BarX() && Mx <= BarX() + 6 && My >= Y && My < Y + H; }
double FMCReportList::DragTo(double My, double DY) const
{
	if (My < Y) return 0; if (My > Y + H) return Max(); return Scroll + DY * FMath::Max(1.0, (double)FMath::Max(1, Max()) / FMath::Max(1, H - BarH()));
}

// ---- setScreen ----
void FMCReportUi::Go(EScreen To, bool bSame)
{
	if (Screen == EScreen::Edit) { EditFocus = Focus; if (!bClosedIntentionally) { bClosedIntentionally = true; SaveDraft(); } } // AbstractReportScreen.removed: also when a sub-screen opens
	Screen = To; ++Serial; Widgets.Reset(); Labels.Reset(); Focus = 0; bFirstFocus = !bSame && bKeyboard; BoxDown = 0; bBoxBar = bSkinDrag = List.bScrolling = false; LastFrame = GFrameCounter;
	if (To == EScreen::Edit) { bClosedIntentionally = false; if (bSame) Focus = EditFocus; } // added
}
void FMCReportUi::Leave(const TFunction<void()>& To) { const TFunction<void()> F = To; Go(EScreen::None); if (F) F(); }
void FMCReportUi::Removed() { if (Screen != EScreen::None) { if (Call) MCReport_Cancel(Call); Go(EScreen::None); } }
bool FMCReportUi::Watch() { if (Screen != EScreen::None && GFrameCounter > LastFrame + 3) Removed(); return IsOpen(); }
void MCReportUi_Removed() { GMCReportUi.Removed(); }

void FMCReportUi::OpenPlayer(const FAsk& InAsk, TFunction<void()> InBack)
{
	Watch(); Ask = InAsk; const FGuid Id = InAsk.Id; OnBack = InBack;
	if (MCReport_Context().HasDraftFor(Id)) AskDraft(false, false, [this, InBack] { OnBack = InBack; Go(EScreen::Player); }, InBack); else Go(EScreen::Player); // PlayerOptionsScreen.report (:326-338)
}

bool FMCReportUi::AskDraft(bool bQuit, bool bOnlyUnreportableLater, TFunction<void()> OnGoOn, TFunction<void()> InBack) // ReportingContext.draftReportHandled
{
	Watch(); const TOptional<FMCReport>& D = MCReport_Context().Draft; if (!D.IsSet() || (bOnlyUnreportableLater && !D->UnreportableLater())) return false;
	OnBack = InBack; const FMCReport Copy = *D;
	WarnTitle = MCRepText(bQuit ? TEXT("gui.abuseReport.draft.quittotitle.title.new") : TEXT("gui.abuseReport.draft.title.new")); WarnText = MCRepText(bQuit ? TEXT("gui.abuseReport.draft.quittotitle.content.new") : TEXT("gui.abuseReport.draft.content"));
	Choices.Reset(); WarnBack = [this] { Leave(OnBack); };
	Choices.Add({ MCLang(TEXT("gui.abuseReport.draft.edit")), FString(), true, [this, Copy] { Edit(Copy); } });
	Choices.Add({ MCLang(bQuit ? TEXT("gui.abuseReport.draft.quittotitle.discard") : TEXT("gui.abuseReport.draft.restart")), !bQuit ? FString() : MCLang(Copy.Type == EMCReportType::Chat ? TEXT("gui.abuseReport.draft.quittotitle.tooltip.chat") : TEXT("gui.abuseReport.draft.quittotitle.tooltip")), false,
		[this, OnGoOn] { MCReport_Context().Draft.Reset(); const TFunction<void()> F = OnGoOn; Go(EScreen::None); F(); } });
	Go(EScreen::Warning); return true;
}

void FMCReportUi::Edit(const FMCReport& R)
{
	Report = R; Box = FMCMultiLineBox(); Box.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; Box.W = Report.Type == EMCReportType::Skin ? 178 : 280; Box.H = 72; Box.SetValue(R.Comments, false); Box.MaxLength = MCReportLimits::MaxComments; // createCommentBox
	SkinX = -5.0F; SkinY = 30.0F; SkinKey.Reset(); Go(EScreen::Edit);
}

void FMCReportUi::SaveDraft() { if (Report.HasContent()) MCReport_Context().Draft = Report; }

void FMCReportUi::CloseEdit() // AbstractReportScreen.onClose
{
	bClosedIntentionally = true; if (!Report.HasContent()) { Leave(OnBack); return; }
	const bool bOther = MCReport_Context().Draft.IsSet() && !MCReport_Context().HasDraftFor(Report.Player);
	WarnTitle = MCRepText(TEXT("gui.abuseReport.discard.title")); WarnText = MCRepText(TEXT("gui.abuseReport.discard.content")); WarnBack = [this] { Go(EScreen::Edit, true); }; Choices.Reset();
	Choices.Add({ MCLang(TEXT("gui.abuseReport.discard.return")), FString(), false, [this] { Go(EScreen::Edit, true); } });
	Choices.Add({ MCLang(TEXT("gui.abuseReport.discard.draft")), bOther ? MCLang(TEXT("gui.abuseReport.discard.draft.overwrite")) : FString(), true, [this] { SaveDraft(); Leave(OnBack); } });
	Choices.Add({ MCLang(TEXT("gui.abuseReport.discard.discard")), FString(), false, [this, bOther] { if (!bOther) MCReport_Context().Draft.Reset(); Leave(OnBack); } });
	Go(EScreen::Warning);
}

void FMCReportUi::Send() // sendReport
{
	if (const TCHAR* Why = Report.CannotBuild()) { SendError(MCLang(Why)); return; }
	Call = MCReport_Send(Report, [this](const FString& Error)
	{
		Call.Reset(); if (!Error.IsEmpty()) { SendError(Error); return; }
		MCReport_Context().Draft.Reset(); WaitTitle = MCLang(TEXT("gui.abuseReport.sent.title")); // onReportSendSuccess
		Wait = FMCGenericWaitingScreen::CreateCompleted(MCRepStyled(WaitTitle, true), MCRepText(TEXT("gui.abuseReport.report_sent_msg")), MCRepText(TEXT("gui.done")), [this] { Leave([] { GMCMenuFriends.bOpen = false; GMCGameScreens.Close(); }); /* setScreen(null): the world, or the title page */ }); Go(EScreen::Waiting);
	});
	if (!Call) { SendError(MCLang(TEXT("gui.abuseReport.send.generic_error"))); return; }
	WaitTitle = MCLang(TEXT("gui.abuseReport.sending.title")); Wait = FMCGenericWaitingScreen::CreateWaiting(MCRepStyled(WaitTitle, true), MCRepText(TEXT("gui.cancel")), [this] { Go(EScreen::Edit, true); MCReport_Cancel(Call); }); Go(EScreen::Waiting);
}
void FMCReportUi::SendError(const FString& Text) // displayReportSendError
{
	WaitTitle = MCLang(TEXT("gui.abuseReport.error.title")); Wait = FMCGenericWaitingScreen::CreateCompleted(MCRepStyled(WaitTitle, true), MCRepStyled(Text, false, 0xFF5555), MCRepText(TEXT("gui.back")), [this] { Go(EScreen::Edit, true); }); Go(EScreen::Waiting);
}

void FMCReportUi::OpenLink(const FString& Url, bool bPrivacy, TFunction<void()> InBack) { if (InBack) { Watch(); OnBack = InBack; } LinkFrom = Screen; LinkUrl = Url; bPrivacyLink = bPrivacy; Go(EScreen::Link); }

// ---- ChatSelectionScreen + ChatSelectionLogFiller ----
void FMCReportUi::AddTop(FRow&& R) // addEntryToTop: what is on screen stays where it is
{
	const double FromBottom = List.Max() - List.Scroll; Rows.Insert(MoveTemp(R), 0); List.Num = Rows.Num(); if (List.Selected >= 0) ++List.Selected; if (HeadingRow >= 0) ++HeadingRow; List.SetScroll(List.Max() - FromBottom);
}
void FMCReportUi::Extend() // fillNextPage(getMaxVisibleEntries())
{
	const FMCChatLog& Log = MCReport_Context().Log; const int32 Page = (List.H + 15) / 16;
	const auto Divider = [this](const FMCRichText& T) { FRow P; P.Kind = 3; AddTop(FRow(P)); FRow D; D.Kind = 2; D.Text = T; D.Narration = MCTextString(T); AddTop(MoveTemp(D)); AddTop(MoveTemp(P)); HeadingRow = -1; };
	for (int32 Count = 0; Count < Page;)
	{
		const FMCLoggedMessage* M = Log.Lookup(LogId); if (!M) break; const int32 Id = LogId--; if (!M->bPlayer || (LastMessage.IsSet() && M->Same(*LastMessage))) continue;
		bool bTake = Collector->Accept(*M); const bool bReport = M->CanReport(Report.Player); // acceptMessage
		if (bReport)
		{
			Collector->Track(*M); if (PreviousLink.IsSet() && !PreviousLink->IsDescendantOf(*M)) { FMCRichText T = MCNarrate_Rich(TEXT("gui.chatSelection.join"), { MCPlainText(M->Name) }); for (FMCTextRun& R : T) if (!R.bHasColor) { R.bHasColor = true; R.Color = 0xFFFF55; } Divider(T); }
			PreviousLink = *M; bTake = true;
		}
		if (bTake)
		{
			if (Missed > 0) { Divider(MCPlainText(MCNarrate_Text(TEXT("gui.chatSelection.fold"), { LexToString(Missed) }))); Missed = 0; }
			FRow R; R.Chat = Id; R.bCanReport = bReport; R.Trust = M->Trust; R.Narration = M->Narration(); R.Player = M->Sender; const bool bIcon = M->Trust == 1; // MessageEntry
			const FMCRichText Dots = MCRepText(TEXT("...")); const FMCRichText Short = MCGui_Head(M->Content, List.RowW - 11 - 4 - (bIcon ? 9 + 4 : 0) - MCGui_Width(Dots));
			R.Text = M->Content; if (MCTextString(Short) != MCTextString(M->Content)) { R.Text = Short; R.Text.Append(Dots); R.Hover = MCRepSplit(M->Content, List.RowW); }
			if (bIcon) { FMCRichText T = MCPlainText(MCLang(TEXT("chat.tag.modified")) + TEXT("\n")); T.Append(MCRepStyled(M->Signed, false, 0xAAAAAA)); R.TagHover = MCRepSplit(T, List.RowW); }
			AddTop(MoveTemp(R)); FRow H; H.Kind = 1; H.Text = M->Heading(); H.bCanReport = bReport; H.Player = M->Sender; AddTop(MoveTemp(H)); // updateHeading
			if (HeadingRow >= 0 && HeadingPlayer == M->Sender) { const double FromBottom = List.Max() - List.Scroll; Rows.RemoveAt(HeadingRow); List.Num = Rows.Num(); if (List.Selected == HeadingRow) List.Selected = -1; else if (List.Selected > HeadingRow) --List.Selected; List.SetScroll(List.Max() - FromBottom); }
			HeadingRow = 0; HeadingPlayer = M->Sender; ++Count;
		}
		else ++Missed;
		LastMessage = *M;
	}
}
int32 FMCReportUi::NextRow(int32 From, int32 Dir) const // nextEntry; Dir -1 up, 1 down, 0 sideways
{
	if (!Dir) return -1; for (int32 i = From < 0 ? (Dir > 0 ? 0 : List.Num - 1) : From + Dir; i >= 0 && i < List.Num; i += Dir) if (Screen != EScreen::Select || Rows[i].Kind == 0) return i; return -1;
}
void FMCReportUi::SelectRow(int32 Row, bool bReason) // setSelected
{
	List.Selected = Row; if (Row >= 0) List.Show(Row);
	if (bReason) { const TArray<int32> A = MCRepReasons(Report.Type); PickedReason = A.IsValidIndex(Row) ? A[Row] : -1; } else if (NextRow(List.Selected, -1) < 0) Extend();
}
bool FMCReportUi::ToggleRow(int32 Row) { if (!Rows.IsValidIndex(Row) || Rows[Row].Kind || !Rows[Row].bCanReport) return false; Picked.Toggle(Rows[Row].Chat); return true; }
void FMCReportUi::ListScroll(double V) // ChatSelectionList.setScrollAmount: the top asks for older messages
{
	const double Before = List.Scroll; List.SetScroll(V); if (Screen == EScreen::Select && List.Max() > 1.0E-5 && V <= 1.0E-5 && !FMath::IsNearlyEqual(V, Before, 1.0E-5)) Extend();
}

// ---- the widgets ----
void FMCReportUi::Build(FMCGuiList& L)
{
	Widgets.Reset(); Labels.Reset(); const int32 W = GuiW, H = GuiH;
	const auto Put = [this](EW K, int32 Id, int32 X, int32 Y, int32 Wide, int32 High, const FMCRichText& T = FMCRichText()) -> FW& { FW& N = Widgets.AddDefaulted_GetRef(); N.Kind = K; N.Id = Id; N.X = X; N.Y = Y; N.W = Wide; N.H = High; N.Text = T; return N; };
	const auto Label = [this](const FMCRichText& T, int32 X, int32 Y) { Labels.Add({ T, X, Y }); };
	const auto Middle = [&](const FMCRichText& T, int32 Y) { Label(T, MCRepMid(W, L.WidthOf(T)), Y); };
	switch (Screen)
	{
	case EScreen::Player: // ReportPlayerScreen
	{
		const TArray<FMCRichText> Msg = MCRepSplit(MCRepText(TEXT("gui.abuseReport.message")), MAX_int32 / 4); int32 MW = 150; for (const FMCRichText& R : Msg) MW = FMath::Max(MW, L.WidthOf(R));
		const int32 X0 = MCRepMid(W, MW); int32 Y = MCRepMid(H, 15 + 6 + 9 * Msg.Num() + 6 + 6 + 3 * 26 + 20 + 6 + 20); const int32 BX = X0 + MCRepMid(MW, 150);
		const FMCRichText T = MCRepText(TEXT("gui.abuseReport.title")); Label(T, X0 + MCRepMid(MW, L.WidthOf(T)), Y); Y += 15 + 6;
		int32 TW = 0; for (const FMCRichText& R : Msg) TW = FMath::Max(TW, L.WidthOf(R)); const int32 Mid = X0 + MCRepMid(MW, TW) + TW / 2; for (const FMCRichText& R : Msg) { Label(R, Mid - L.WidthOf(R) / 2, Y); Y += 9; } Y += 6 + 6;
		FW& C = Put(WButton, IdPlayerChat, BX, Y, 150, 20, MCRepText(TEXT("gui.abuseReport.type.chat"))); Y += 26;
		if (Ask.bChatDisabledOrBlocked) C.Tip = MCLang(TEXT("gui.socialInteractions.tooltip.report.chat_disabled_or_blocked")); else if (!Ask.bChatReportable) C.Tip = MCLang(TEXT("gui.socialInteractions.tooltip.report.not_reportable")); else if (!Ask.bRecentMessages) C.Tip = MCNarrate_Text(TEXT("gui.socialInteractions.tooltip.report.no_messages"), { Ask.Name });
		C.bActive = C.Tip.IsEmpty();
		FW& S = Put(WButton, IdPlayerSkin, BX, Y, 150, 20, MCRepText(TEXT("gui.abuseReport.type.skin"))); Y += 26; if (!Ask.bSkinReportable) { S.bActive = false; S.Tip = MCNarrate_Text(TEXT("gui.socialInteractions.tooltip.report.skin_not_reportable"), { Ask.Name }); }
		Put(WButton, IdPlayerName, BX, Y, 150, 20, MCRepText(TEXT("gui.abuseReport.type.name"))); Y += 26 + 26; Put(WButton, IdCancel, BX, Y, 150, 20, MCRepText(TEXT("gui.cancel"))); break;
	}
	case EScreen::Edit: // AbstractReportScreen: a column, 8 apart, in the middle of the screen
	{
		const EMCReportType T = Report.Type; const FMCRichText CheckText = MCRepCheckText(); const int32 CheckW = FMath::Min(21 + L.WidthOf(CheckText), 280), Lines = MCRepSplit(CheckText, CheckW).Num(), CheckH = FMath::Max(17, FMath::Min(Lines, 2) * 9);
		const int32 Content = T == EMCReportType::Username ? 25 + 8 + 97 : T == EMCReportType::Skin ? 138 : 20 + 8 + 33 + 8 + 97; int32 Y = MCRepMid(H, 9 + 8 + Content + 8 + CheckH + 8 + 20); const int32 X = MCRepMid(W, 280);
		const auto Centre = [&](int32 Wide) { return X + MCRepMid(280, Wide); };
		const FMCRichText Title = MCRepText(T == EMCReportType::Chat ? TEXT("gui.chatReport.title") : T == EMCReportType::Skin ? TEXT("gui.abuseReport.skin.title") : TEXT("gui.abuseReport.name.title")); Label(Title, Centre(L.WidthOf(Title)), Y); Y += 17;
		const FMCRichText Reason = Report.Reason >= 0 ? MCPlainText(MCReport_ReasonTitle(Report.Reason)) : MCRepText(TEXT("gui.abuseReport.select_reason"));
		if (T == EMCReportType::Username)
		{
			const FMCRichText Who = MCNarrate_Rich(TEXT("gui.abuseReport.name.reporting"), { MCRepStyled(Report.Name, false, 0xFFFF55) }); Label(Who, Centre(L.WidthOf(Who)), Y + 8); Y += 33;
			Label(MCRepText(TEXT("gui.abuseReport.name.comment_box_label")), X, Y); Put(WBox, IdBox, X, Y + 13, 280, 72); Y += 97 + 8;
		}
		else if (T == EMCReportType::Skin)
		{
			const int32 RX = Centre(271); Put(WSkin, IdSkin, RX, Y + MCRepMid(138, 120), 85, 120); const int32 FX = RX + 93; Label(MCRepText(TEXT("gui.abuseReport.observed_what")), FX, Y); Put(WButton, IdReason, FX, Y + 13, 178, 20, Reason);
			Label(MCRepText(TEXT("gui.abuseReport.more_comments")), FX, Y + 41); Put(WBox, IdBox, FX, Y + 54, 178, 72); Y += 138 + 8;
		}
		else
		{
			Put(WButton, IdMessages, X, Y, 280, 20, Report.Messages.Num() ? MCPlainText(MCNarrate_Text(TEXT("gui.chatReport.selected_chat"), { LexToString(Report.Messages.Num()) })) : MCRepText(TEXT("gui.chatReport.select_chat"))); Y += 28;
			Label(MCRepText(TEXT("gui.abuseReport.observed_what")), X, Y); Put(WButton, IdReason, X, Y + 13, 280, 20, Reason); Y += 41; Label(MCRepText(TEXT("gui.abuseReport.more_comments")), X, Y); Put(WBox, IdBox, X, Y + 13, 280, 72); Y += 105;
		}
		FW& C = Put(WCheck, IdCheck, Centre(CheckW), Y, CheckW, CheckH, CheckText); if (Lines > 2) C.Tip = MCTextString(CheckText); Y += CheckH + 8;
		Put(WButton, IdBack, Centre(248), Y, 120, 20, MCRepText(TEXT("gui.back"))); FW& S = Put(WButton, IdSend, Centre(248) + 128, Y, 120, 20, MCRepText(TEXT("gui.abuseReport.send"))); const TCHAR* Why = Report.CannotBuild(); S.bActive = !Why; if (Why) S.Tip = MCLang(Why); // onReportChanged
		if (const FW* B = Widgets.FindByPredicate([](const FW& N) { return N.Kind == WBox; })) { Box.X = B->X; Box.Y = B->Y; Box.W = B->W; Box.H = B->H; } break;
	}
	case EScreen::Reason: // ReportReasonSelectionScreen: header and footer 33 high
	{
		const bool bNew = MadeW != W || MadeH != H; List.Y = 33; List.W = W; List.H = H - 66 - 62 - 8; List.ItemH = 18; List.RowW = 320; List.Num = MCRepReasons(Report.Type).Num(); if (bNew) { MadeW = W; MadeH = H; if (List.Selected >= 0) List.Show(List.Selected); } List.SetScroll(List.Scroll);
		Middle(MCRepText(TEXT("gui.abuseReport.reason.title")), 12); Put(WList, IdReasonList, 0, List.Y, W, List.H); const int32 X = MCRepMid(W, 308);
		Put(WButton, IdReadInfo, X, H - 33 + 6, 150, 20, MCRepText(TEXT("gui.abuseReport.read_info"))); Put(WButton, IdReasonDone, X + 158, H - 33 + 6, 150, 20, MCRepText(TEXT("gui.done"))); break;
	}
	case EScreen::Select: // ChatSelectionScreen
	{
		const int32 Lines = MCRepSplit(MCRepText(TEXT("gui.chatSelection.context")), W - 16).Num(); List.Y = 40; List.W = W; List.H = H - (Lines + 1) * 9 - 80; List.ItemH = 16; List.RowW = FMath::Min(350, W - 50);
		if (!bRowsMade || MadeW != W || MadeH != H) // init
		{
			bRowsMade = true; MadeW = W; MadeH = H; Rows.Reset(); List.Num = 0; List.Selected = -1; List.Scroll = 0; LogId = MCReport_Context().Log.End(); Missed = 0; PreviousLink.Reset(); LastMessage.Reset(); HeadingRow = -1; Collector.Emplace(MCReportLimits::Leading);
			Extend(); List.SetScroll(List.Max());
		}
		Put(WList, IdSelectList, 0, List.Y, W, List.H); Put(WButton, IdSelectBack, W / 2 - 155, H - 32, 150, 20, MCRepText(TEXT("gui.back"))); Put(WButton, IdSelectDone, W / 2 + 5, H - 32, 150, 20, MCRepText(TEXT("gui.done"))).bActive = Picked.Messages.Num() > 0; break;
	}
	case EScreen::Warning: // DiscardReportWarningScreen: header 21, footer 33
	{
		Middle(WarnTitle, 6); const int32 TextH = 9 * MCRepSplit(WarnText, 292).Num() + 8; int32 Y = 21 + MCRepMid(H - 54, TextH + Choices.Num() * 28); const int32 X = MCRepMid(W, 300);
		Put(WText, IdWarnText, X, Y, 300, TextH, WarnText); Y += TextH + 8; for (int32 i = 0; i < Choices.Num(); ++i) { FW& B = Put(WButton, IdChoice + i, X + 50, Y, 200, 20, MCPlainText(Choices[i].Text)); B.Tip = Choices[i].Tip; B.bIcon = Choices[i].bIcon; Y += 28; }
		Put(WButton, IdWarnBack, MCRepMid(W, 200), H - 33 + 6, 200, 20, MCRepText(TEXT("gui.back"))); break;
	}
	case EScreen::Link: // ConfirmLinkScreen (trusted) and PrivacyConfirmLinkScreen: a column, 8 apart, the buttons 16 lower
	{
		TArray<FMCRichText> Lines; TArray<int32> Gap; const auto Text = [&](const FMCRichText& T, int32 MaxRows) { TArray<FMCRichText> A = MCRepSplit(T, W - 50); if (A.Num() > MaxRows) A.SetNum(MaxRows); for (int32 i = 0; i < A.Num(); ++i) { Gap.Add(i ? 0 : 8); Lines.Add(A[i]); } };
		if (bPrivacyLink) { FMCRichText T = MCRepStyled(MCLang(TEXT("gui.privacy_link.title")), false, 0xFFFF00); for (FMCTextRun& R : T) R.bUnderlined = true; Text(T, 4); Text(MCRepText(TEXT("gui.privacy_link.message")), 15); Text(MCRepStyled(LinkUrl, false, 0xFFFFFF), 1); }
		else { Lines.Add(FMCRichText()); Gap.Add(8); Text(MCPlainText(MCLang(TEXT("chat.link.confirmTrusted")) + TEXT(" ") + LinkUrl), 15); } // the title is empty (ConfirmLinkScreen.java:29-31)
		int32 Total = -8; for (const int32 G : Gap) Total += G + 9; Total += 8 + 36; int32 Y = MCRepMid(H, Total); for (int32 i = 0; i < Lines.Num(); ++i) { if (i) Y += Gap[i]; if (Lines[i].Num()) Middle(Lines[i], Y); Y += 9; } Y += 8 + 16;
		const int32 X = MCRepMid(W, 308); Put(WButton, IdLinkOpen, X, Y, 100, 20, MCRepText(TEXT("chat.link.open"))); Put(WButton, IdLinkCopy, X + 104, Y, 100, 20, MCRepText(TEXT("chat.copy"))); Put(WButton, IdLinkNo, X + 208, Y, 100, 20, MCRepText(TEXT("gui.cancel"))); break;
	}
	default: break;
	}
	if (Focus && !Focused()) Focus = 0;
	if (bFirstFocus) { bFirstFocus = false; FMCFocusNav N = Nav(); N.Tab(true); if (N.Focused >= 0) { const FW& F = Widgets[N.Focused]; SetFocus(F.Id); if (F.Kind == WList) SelectRow(List.Selected >= 0 ? List.Selected : NextRow(-1, 1), Screen == EScreen::Reason); } } // Screen.setInitialFocus
}

const FMCReportUi::FW* FMCReportUi::At(double Mx, double My) const { for (const FW& N : Widgets) if (MCRepIn(Mx, My, N.X, N.Y, N.W + (N.Kind == WBox ? 6 : 0), N.H)) return &N; return nullptr; }
const FMCReportUi::FW* FMCReportUi::Focused() const { return Focus ? Widgets.FindByPredicate([this](const FW& N) { return N.Id == Focus; }) : nullptr; }
void FMCReportUi::SetFocus(int32 Id) { if (Id == IdBox && Focus != IdBox) Box.FocusedMs = FPlatformTime::Seconds() * 1000.0; Focus = Id; Box.bFocused = Screen == EScreen::Edit && Focus == IdBox; }
FMCFocusNav FMCReportUi::Nav() const // nextFocusPath: an empty list and the skin take no focus
{
	FMCFocusNav N; N.ScreenW = GuiW; N.ScreenH = GuiH; for (int32 i = 0; i < Widgets.Num(); ++i) { const FW& F = Widgets[i]; N.Items.Add({ F.X, F.Y, F.W, F.H, F.bActive && F.Kind != WSkin && (F.Kind != WList || List.Selected >= 0 || NextRow(-1, 1) >= 0), F.Id }); if (F.Id == Focus) N.Focused = i; } return N;
}

// ---- drawing ----
static void MCRepSpriteButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double NowMs) // gui/components/SpriteIconButton.java TEXT_AND_ICON: the text beside an icon of 15 x 15
{
	FMCButton Body = B; Body.Text.Reset(); Body.Draw(L, Mx, My, NowMs); const FMCRichText T = MCWidgetLabel(B.Text, B.bActive); const int32 Left = B.X + 2, Right = B.X + B.W - 15 - 4, Wide = L.WidthOf(T);
	MCScrollingLabel(L, T, B.X + B.W / 2, Left, Right, B.Y, B.Y + B.H, NowMs); const int32 IconX = Wide < Right - Left + 2 ? B.X + B.W / 2 + Wide / 2 + 4 : B.X + B.W - 15 - 2;
	L.Sprite(TEXT("icon/draft_report"), IconX, B.Y + B.H / 2 - 15 / 2, 15, 15);
}
void MCReportUi_DrawIconButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double NowMs) { MCRepSpriteButton(L, B, Mx, My, NowMs); }

void FMCReportUi::DrawWidgets(FMCGuiList& L, int32 Mx, int32 My)
{
	for (const FW& N : Widgets)
	{
		const bool bFocus = N.Id == Focus, bLit = bKeyboard ? bFocus : MCRepIn(Mx, My, N.X, N.Y, N.W, N.H); // isHighlighted
		switch (N.Kind)
		{
		case WButton: { FMCButton B; B.X = N.X; B.Y = N.Y; B.W = N.W; B.H = N.H; B.Text = N.Text; B.bActive = N.bActive; B.bFocused = bFocus; B.bKeyboard = bKeyboard; if (N.bIcon) MCRepSpriteButton(L, B, Mx, My, Now); else B.Draw(L, Mx, My, Now); break; }
		case WCheck: // gui/components/Checkbox.java
		{
			L.Sprite(FString(Report.bAttested ? TEXT("widget/checkbox_selected") : TEXT("widget/checkbox")) + (bLit ? TEXT("_highlighted") : TEXT("")), N.X, N.Y, 17, 17);
			TArray<FMCRichText> A = MCRepSplit(N.Text, N.W); if (A.Num() > 2) { A.SetNum(2); const FMCRichText Dots = MCRepText(TEXT("...")); A[1] = MCGui_Head(A[1], L.WidthOf(A[1]) - L.WidthOf(Dots)); FMCRichText D = Dots; for (FMCTextRun& R : D) { R.bHasColor = true; R.Color = -2039584 & 0xFFFFFF; } A[1].Append(D); }
			int32 Y = N.Y + 8 - A.Num() * 9 / 2; for (const FMCRichText& T : A) { L.String(T, N.X + 21, Y, -1); Y += 9; } break;
		}
		case WBox:
			Box.bFocused = bFocus; Box.Draw(L, Now); // gui/components/MultiLineEditBox.java; the placeholder of an empty box that is not focused (:131-135)
			if (Box.Value.IsEmpty() && !bFocus) { L.Clip(N.X + 1, N.Y + 1, N.X + N.W - 1, N.Y + N.H - 1); int32 Y = N.Y + 4; for (const FMCRichText& T : MCRepSplit(MCRepText(TEXT("gui.abuseReport.describe")), N.W - 8)) { L.String(T, N.X + 4, Y, (int32)0xCCE0E0E0); Y += 9; } L.Unclip(); }
			break;
		case WText: // gui/components/FocusableTextWidget.java: a border only with the focus, no fill
		{
			if (bFocus) MCRepOutline(L, N.X, N.Y, N.W, N.H, -1); int32 Y = N.Y + 4; for (const FMCRichText& T : MCRepSplit(N.Text, 292)) { L.Centered(T, N.X + N.W / 2, Y, -1); Y += 9; } break;
		}
		case WSkin: DrawSkin(L, N); break;
		case WList:
		{
			List.Back(L); L.Clip(0, List.Y, List.W, List.Y + List.H); const int32 Hover = List.At(Mx, My), X = List.Left(), CX = X + 2, CH = List.ItemH - 4; const TArray<int32> Reasons = MCRepReasons(Report.Type);
			for (int32 i = 0; i < List.Num; ++i)
			{
				const int32 T = List.Top(i); if (T + List.ItemH < List.Y || T > List.Y + List.H) continue; const bool bSel = List.Selected == i; const FRow* R = Screen == EScreen::Select ? &Rows[i] : nullptr;
				const bool bMark = R ? R->Kind == 0 && (bSel || (List.Selected < 0 && Hover == i && R->bCanReport)) : bSel || (Hover == i && !bKeyboard); // shouldHighlightEntry; AbstractSelectionList.extractItem
				if (bMark) { L.Fill(X, T, X + List.RowW, T + List.ItemH, bFocus && bSel ? -1 : -8355712); L.Fill(X + 1, T + 1, X + List.RowW - 1, T + List.ItemH - 1, -16777216); }
				if (!R) { L.String(MCPlainText(MCReport_ReasonTitle(Reasons[i])), CX + 1, T + 2 + (CH - 9) / 2 + 1, -1); continue; }
				const int32 CY = T + 2, TY = CY + 1 + (CH - 9) / 2, Color = R->bCanReport ? -1 : MCRepFaded;
				if (R->Kind == 0) // MessageEntry
				{
					if (R->bCanReport && Picked.Messages.Contains(R->Chat)) L.Sprite(TEXT("icon/checkmark"), CX, CY + (CH - 8) / 2, 9, 8);
					L.String(R->Text, CX + 11, TY, Color); if (R->Trust == 1) L.Sprite(TEXT("icon/chat_modified"), CX + 11 + L.WidthOf(R->Text) + 4, CY + (CH - 9) / 2, 9, 9);
				}
				else if (R->Kind == 1) // MessageHeadingEntry
				{
					const int32 FX = CX - 8, FY = CY + (CH - 12) / 2; const FString Id = R->Player.ToString(); L.Texture(TEXT("head:") + Id, FX, FY, 8, 8, 12, 12, 64, 64, -1); L.Texture(TEXT("hat:") + Id, FX, FY, 40, 8, 12, 12, 64, 64, -1); L.String(R->Text, FX + 16, TY, Color);
				}
				else if (R->Kind == 2) L.String(R->Text, (CX + X + List.RowW - 2 - 8 - L.WidthOf(R->Text)) / 2, CY + CH / 2 - 4, -6250336); // DividerEntry
			}
			L.Unclip(); List.Front(L); break;
		}
		}
	}
}

void FMCReportUi::DrawSkin(FMCGuiList& L, const FW& N) // gui/components/PlayerSkinWidget.java + gui/render/pip/GuiSkinRenderer.java
{
	const int32 S = FMath::Max(1, MCGui_ScaleNow()), PW = N.W * S, PH = N.H * S; const FString Key = FString::Printf(TEXT("%s %.2f %.2f %d"), *MCSkin_OfPlayer(Report.Player).Body, SkinX, SkinY, S); static bool bPicture = false;
	if (Key != SkinKey)
	{
		SkinKey = Key; bPicture = false;
		if (const TUniquePtr<FMCLivingVisual> V = FMCLivingVisual::Create(TEXT("minecraft:player")))
		{
			FMCEntityRecord R; R.TypeName = TEXT("minecraft:player"); R.Uuid = Report.Player; R.bOnGround = true; R.Metadata.FindOrAdd(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION).IntVal = 126; V->Tick(R); // every part of the skin, no cape: the widget draws the player model alone
			const double Scale = 0.97 * N.H / 2.125 * S; FMCPose P; P.Translate(0, Scale * 1.0625, 0); P.Deg(XP, SkinX); P.Translate(0, -Scale * 1.0625, 0); // rotateAround(XP, 0, scale * -pivotY, 0) on the model view
			P.Translate(PW / 2.0, PH, 0); P.Scale(Scale, Scale, -Scale); P.Deg(YP, -SkinY); P.Translate(0, -1.6010001, 0);
			P.Translate(0, 1.501, 0); P.Scale(1 / 0.9375, 1 / 0.9375, 1 / 0.9375); P.Scale(-1, -1, 1); // takes back what the entity's own pose adds (LivingEntityRenderer: scale(-1, -1, 1), the player's 0.9375, translate(0, -1.501, 0))
			const float Rot[3] = { 180.0F, 0.0F, 0.0F }; FMCItemMeshes M; const FVector Save[2] = { GMCModelLight[0], GMCModelLight[1] }; FVector Light[2]; MCGuiEntity_UiLight(Light); GMCModelLight[0] = Light[0]; GMCModelLight[1] = Light[1]; // Lighting.PLAYER_SKIN = the same two lights
			const bool bBody = V->EmitTo(P, 1.0F, FVector2D(240, 240), M, Rot); GMCModelLight[0] = Save[0]; GMCModelLight[1] = Save[1];
			TArray<FColor> Px; if (bBody && MCGuiEntity_Raster(M, PW, PH, Px) && Px.Num() == PW * PH) { MCGui_SetPicture(TEXT("report_skin"), PW, PH, Px); bPicture = true; }
		}
	}
	if (bPicture) L.Texture(TEXT("report_skin"), N.X, N.Y, 0, 0, N.W, N.H, N.W, N.H, -1);
}

void FMCReportUi::DrawTips(FMCGuiList& L, int32 Mx, int32 My)
{
	for (const FW& N : Widgets) MCRepTip(L, N.Id, N.Tip, N.X, N.Y, N.W, N.H, N.Id == Focus, bKeyboard, Mx, My, GuiW, GuiH);
	const int32 Row = Screen == EScreen::Select ? List.At(Mx, My) : -1; if (!Rows.IsValidIndex(Row) || Rows[Row].Kind) return; const FRow& R = Rows[Row]; // a later setTooltipForNextFrame replaces the first
	const int32 IX = List.Left() + 2 + 11 + L.WidthOf(R.Text) + 4, IY = List.Top(Row) + 2 + (12 - 9) / 2;
	if (R.TagHover.Num() && Mx >= IX && Mx <= IX + 9 && My >= IY && My <= IY + 9) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, R.TagHover); else if (R.Hover.Num()) MCTooltip_Draw(L, GuiW, GuiH, Mx, My, R.Hover);
}

void FMCReportUi::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	GuiW = W; GuiH = H; LastFrame = GFrameCounter; Now = NowMs; if (Mx != Mouse[0] || My != Mouse[1]) { if (bKeyboard && (Mouse[0] || Mouse[1])) bKeyboard = false; Mouse[0] = Mx; Mouse[1] = My; }
	if ((List.bScrolling || BoxDown || bBoxBar || bSkinDrag) && !MCRepDown(EKeys::LeftMouseButton)) Release();
	const bool bWorld = GMCBootState == EMCBootState::Playing; if (!bWorld) MCPanorama_Draw(L, W, H);
	if (Screen == EScreen::Waiting) // gui/screens/GenericWaitingScreen.java
	{
		if (Wait.GuiW != W || Wait.GuiH != H) { Wait.Open(W, H); Wait.bKeyboardNav = bKeyboard; if (bFirstFocus) Wait.SetInitialFocus(); bFirstFocus = false; WaitTickMs = NowMs; }
		for (; NowMs - WaitTickMs >= 50.0; WaitTickMs += 50.0) Wait.Tick(); Wait.Draw(L, Mx, My, NowMs); Speak(); return;
	}
	L.MenuBackground(W, H, bWorld); Build(L);
	if (Screen == EScreen::Warning) L.Texture(MCRepListTexture(TEXT("menu_list_background.png")), 0, 21, W, H - 33, W, H - 54, 32, 32); // extractMenuBackground
	DrawWidgets(L, Mx, My); for (const FLabel& T : Labels) L.String(T.Text, T.X, T.Y, -1);
	if (Screen == EScreen::Warning) MCRepSeparators(L, W, 19, H - 33);
	if (Screen == EScreen::Reason) // extractRenderState
	{
		const int32 X = (W - 320) / 2, B = H - 33 - 4, T = B - 62; L.Fill(X, T, X + 320, B, -16777216); MCRepOutline(L, X, T, 320, 62, -1); L.String(MCRepText(TEXT("gui.abuseReport.reason.description")), X + 4, T + 4, -1);
		if (PickedReason >= 0) { const TArray<FMCRichText> A = MCRepSplit(MCPlainText(MCReport_ReasonDescription(PickedReason)), 320 - 4 - 20); int32 Y = T + 15 + ((62 - 4 - 15) - A.Num() * 9) / 2; for (const FMCRichText& R : A) { L.String(R, X + 20, Y, -1); Y += 9; } }
	}
	if (Screen == EScreen::Select)
	{
		L.Centered(MCRepText(TEXT("gui.chatSelection.title")), W / 2, 10, -1); L.Centered(MCPlainText(MCNarrate_Text(TEXT("gui.chatSelection.selected"), { LexToString(Picked.Messages.Num()), LexToString(MCReportLimits::MaxReported) })), W / 2, 26, -1);
		int32 Y = List.Y + List.H + 9; for (const FMCRichText& R : MCRepSplit(MCRepText(TEXT("gui.chatSelection.context")), W - 16)) { L.Centered(R, W / 2, Y, -1); Y += 9; }
	}
	DrawTips(L, Mx, My); Speak();
}

// ---- input ----
void FMCReportUi::Press(int32 Id) // the onPress of every button
{
	MCSoundManager::PlayUi();
	const auto Start = [this](EMCReportType T) { Edit(FMCReport::Make(T, Ask.Id, Ask.Name)); };
	switch (Id)
	{
	case IdPlayerChat: Start(EMCReportType::Chat); break;
	case IdPlayerSkin: Start(EMCReportType::Skin); break;
	case IdPlayerName: Start(EMCReportType::Username); break;
	case IdCancel: Leave(OnBack); break;
	case IdMessages: Go(EScreen::Select); Picked = Report; bRowsMade = false; List = FMCReportList(); break;
	case IdReason: Go(EScreen::Reason); PickedReason = Report.Reason; List = FMCReportList(); List.Selected = MCRepReasons(Report.Type).Find(PickedReason); MadeW = 0; break;
	case IdCheck: Report.bAttested = !Report.bAttested; break;
	case IdBack: CloseEdit(); break;
	case IdSend: Send(); break;
	case IdReadInfo: OpenLink(MCRepUrlHelp, false); break;
	case IdReasonDone: if (PickedReason >= 0) Report.Reason = PickedReason; Go(EScreen::Edit, true); break;
	case IdSelectBack: Go(EScreen::Edit, true); break;
	case IdSelectDone: Report = Picked; Go(EScreen::Edit, true); break;
	case IdWarnBack: { const TFunction<void()> F = WarnBack; F(); break; }
	case IdLinkOpen: case IdLinkCopy: case IdLinkNo:
		if (Id == IdLinkOpen) FPlatformProcess::LaunchURL(*LinkUrl, nullptr, nullptr); if (Id == IdLinkCopy) FPlatformApplicationMisc::ClipboardCopy(*LinkUrl);
		if (LinkFrom == EScreen::None) Leave(OnBack); else Go(LinkFrom, true); break;
	default: if (Choices.IsValidIndex(Id - IdChoice)) { const TFunction<void()> F = Choices[Id - IdChoice].Do; F(); } break;
	}
}

bool FMCReportUi::Click(double Mx, double My, int32 Button)
{
	bKeyboard = false; MCNarrate_Input(EMCNarrationTrigger::Mouse); if (Button != 0) return true;
	if (Screen == EScreen::Waiting) { Wait.bKeyboardNav = false; FMCGenericWaitingScreen Copy = Wait; Copy.Click((int32)Mx, (int32)My); return true; } // a copy: the button replaces the screen while it runs
	const FW* N = At(Mx, My); DragX = Mx; if (!N || !N->bActive) return true;
	switch (N->Kind)
	{
	case WButton: case WCheck: SetFocus(N->Id); Press(N->Id); break;
	case WText: SetFocus(N->Id); break;
	case WSkin: SetFocus(N->Id); bSkinDrag = true; break;
	case WBox:
	{
		SetFocus(IdBox); const int32 Max = 9 * Box.Lines.Num() + 8 - Box.H; bBoxBar = Max > 0 && Mx >= N->X + N->W; if (bBoxBar) break; if (Mx >= N->X + N->W) break;
		const double T = FPlatformTime::Seconds() * 1000.0; const bool bDouble = T - BoxClickMs < 250.0; BoxClickMs = T; Box.Click(Mx, My, MCRepDown(EKeys::LeftShift) || MCRepDown(EKeys::RightShift), bDouble); BoxDown = bDouble ? 0 : 1; break;
	}
	case WList:
	{
		List.Grab(Mx, My); int32 Row = List.At(Mx, My); if (Row < 0) break;
		if (Screen == EScreen::Reason) { SelectRow(Row, true); SetFocus(N->Id); break; }
		if (Rows[Row].Kind) break; const int32 Before = Rows.Num(), Id = N->Id; SelectRow(-1, false); Row += Rows.Num() - Before; if (ToggleRow(Row)) { SelectRow(Row, false); SetFocus(Id); } break; // MessageEntry.mouseClicked, then the container gives the entry the focus
	}
	}
	return true;
}
void FMCReportUi::Release() { List.bScrolling = bBoxBar = bSkinDrag = false; BoxDown = 0; }
void FMCReportUi::Wheel(double ScrollY)
{
	const FW* N = At(Mouse[0], Mouse[1]); if (!N) return;
	if (N->Kind == WList) ListScroll(List.Scroll - ScrollY * (List.ItemH / 2.0)); else if (N->Kind == WBox) Box.ScrollAmount = FMath::Clamp(Box.ScrollAmount - ScrollY * 4.5, 0.0, (double)FMath::Max(0, 9 * Box.Lines.Num() + 8 - Box.H));
}
void FMCReportUi::Drag(double Mx, double My, double DY)
{
	const double DX = Mx - DragX; DragX = Mx;
	if (bSkinDrag) { SkinX = FMath::Clamp(SkinX - (float)DY * 2.5F, -50.0F, 50.0F); SkinY += (float)DX * 2.5F; } // PlayerSkinWidget.onDrag
	else if (List.bScrolling) ListScroll(List.DragTo(My, DY));
	else if (bBoxBar) {} // the box moves its bar itself (FMCMultiLineBox::Draw)
	else if (BoxDown) Box.Drag(Mx, My); // MultiLineEditBox.onDrag: the selection follows
}

void FMCReportUi::Escape()
{
	bKeyboard = true; switch (Screen)
	{
	case EScreen::Player: Leave(OnBack); break;
	case EScreen::Edit: CloseEdit(); break;
	case EScreen::Reason: case EScreen::Select: Go(EScreen::Edit, true); break;
	case EScreen::Link: if (LinkFrom == EScreen::None) Leave(OnBack); else Go(LinkFrom, true); break; // ConfirmLinkScreen: callback.accept(false)
	case EScreen::Waiting: { FMCGenericWaitingScreen Copy = Wait; Copy.Key(41); break; }
	default: break; // DiscardReportWarningScreen.shouldCloseOnEsc is false
	}
}

bool FMCReportUi::Key(int32 Vk, bool bShift, bool bCtrl) // Screen.keyPressed (:134-165)
{
	if (Vk == 41) { Escape(); return true; } if (Vk == 13 || Vk == 88) Vk = 40; bKeyboard = true; MCNarrate_Input(EMCNarrationTrigger::Keyboard);
	if (Screen == EScreen::Waiting) { Wait.bKeyboardNav = true; FMCGenericWaitingScreen Copy = Wait; const uint32 Mine = Serial; Copy.Key(Vk, bShift); if (Mine == Serial && Screen == EScreen::Waiting) Wait.Nav = Copy.Nav; return true; }
	const FW* F = Focused(); const bool bSelection = Vk == 40 || Vk == 44;
	if (F && F->Kind == WBox && Vk != 9)
	{
		static const int32 Known[] = { 8, 40, 127, 1073741898, 1073741899, 1073741901, 1073741902, VkUp, VkDown, VkLeft, VkRight }; const bool bLetter = bCtrl && !bShift && (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120); bool bMine = bLetter; for (const int32 K : Known) bMine |= Vk == K; if (!bMine) return false;
		FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Old = Clip; Box.Key(Vk == 40 ? 13 : Vk, bShift, bCtrl, Clip); if (bLetter && Clip != Old) FPlatformApplicationMisc::ClipboardCopy(*Clip); Report.Comments = Box.Value; return true;
	}
	if (F && bSelection) { if (F->Kind == WButton || F->Kind == WCheck) { if (F->bActive) Press(F->Id); return true; } if (F->Kind == WList && Screen == EScreen::Select) return ToggleRow(List.Selected); return true; }
	const int32 Dir = Vk == VkUp ? 0 : Vk == VkDown ? 1 : Vk == VkLeft ? 2 : Vk == VkRight ? 3 : -1; if (Vk != 9 && Dir < 0) return false; const bool bReason = Screen == EScreen::Reason;
	if (F && F->Kind == WList && Dir >= 0) { if (const int32 Next = NextRow(List.Selected, Dir == 0 ? -1 : Dir == 1 ? 1 : 0); Next >= 0) { SelectRow(Next, bReason); return true; } SelectRow(-1, bReason); } // ObjectSelectionList.nextFocusPath
	FMCFocusNav N = Nav(); const int32 Old = N.Focused; if (Dir >= 0) N.Arrow(Dir); else N.Tab(!bShift);
	if (N.Focused >= 0 && N.Focused != Old) { const FW& To = Widgets[N.Focused]; SetFocus(To.Id); if (To.Kind == WList) SelectRow(List.Selected >= 0 ? List.Selected : NextRow(-1, Dir == 0 || (Dir < 0 && bShift) ? -1 : 1), bReason); }
	return true;
}
bool FMCReportUi::Char(TCHAR C)
{
	if (const FW* F = Focused(); F && F->Kind == WBox) { bKeyboard = true; Box.Char(C); Report.Comments = Box.Value; MCNarrate_Input(EMCNarrationTrigger::Keyboard); return true; }
	return C == ' ' && Key(44, false, false); // the host gives the space bar only as a character
}

// ---- narration ----
void FMCReportUi::Speak()
{
	const auto L = [](const TCHAR* K) { return MCLang(K); }; FString Title; switch (Screen)
	{
	case EScreen::Player: Title = MCRepJoin(L(TEXT("gui.abuseReport.title")), L(TEXT("gui.abuseReport.message"))); break;
	case EScreen::Edit: Title = L(Report.Type == EMCReportType::Chat ? TEXT("gui.chatReport.title") : Report.Type == EMCReportType::Skin ? TEXT("gui.abuseReport.skin.title") : TEXT("gui.abuseReport.name.title")); break;
	case EScreen::Reason: Title = L(TEXT("gui.abuseReport.reason.title")); break;
	case EScreen::Select: Title = MCRepJoin(L(TEXT("gui.chatSelection.title")), L(TEXT("gui.chatSelection.context"))); break;
	case EScreen::Warning: Title = MCTextString(WarnTitle); break;
	case EScreen::Waiting: Title = MCRepJoin(WaitTitle, MCTextString(Wait.MessageText)); break;
	case EScreen::Link: Title = bPrivacyLink ? MCRepJoin(L(TEXT("gui.privacy_link.title")), L(TEXT("gui.privacy_link.message"))) : MCRepJoin(FString(), L(TEXT("chat.link.confirmTrusted")) + TEXT(" ") + LinkUrl); break;
	default: return;
	}
	MCNarrate_Screen(FString::Printf(TEXT("report %u"), Serial), Title, Now, [this](TArray<FMCNarratable>& Out)
	{
		if (Screen == EScreen::Waiting) { if (Wait.bButtonActive) Out.Add(MCNarrate_Button(1, MCTextString(Wait.ButtonLabel), FString(), Wait.Nav.Focused == 0, MCRepIn(Mouse[0], Mouse[1], (GuiW - 150) / 2, FMath::Min(120 + FMath::Max(MCRepSplit(Wait.MessageText, 360).Num() + 1, 5) * 9, GuiH - 40), 150, 20))); return; }
		for (const FW& N : Widgets)
		{
			if (!N.bActive) continue; const bool bFocus = N.Id == Focus, bHover = MCRepIn(Mouse[0], Mouse[1], N.X, N.Y, N.W, N.H); const FString Text = MCTextString(N.Text);
			switch (N.Kind)
			{
			case WButton: Out.Add(MCNarrate_Button(N.Id, Text, N.Tip, bFocus, bHover)); break;
			case WCheck: Out.Add(MCNarrate_Checkbox(N.Id, Text, N.Tip, Report.bAttested, bFocus, bHover)); break;
			case WBox: Out.Add(MCNarrate_Box(N.Id, MCLang(TEXT("gui.abuseReport.comments")), Box.Value, bFocus, bHover)); break;
			case WText: Out.Add(MCNarrate_Message(N.Id, Text, bFocus, bHover)); break;
			case WSkin: { FMCNarratable A; A.Id = N.Id; A.bFocused = bFocus; A.bHovered = bHover; A.Update = [](const FMCNarrationOutput&) {}; Out.Add(A); break; }
			case WList: // ObjectSelectionList.updateWidgetNarration
			{
				const int32 Hover = List.At(Mouse[0], Mouse[1]); FMCNarratable A; A.Id = N.Id; A.bFocused = bFocus; A.bHovered = Hover >= 0;
				A.Update = [this, Hover, bFocus](const FMCNarrationOutput& O)
				{
					const int32 Row = O.Trigger != EMCNarrationTrigger::Keyboard && Hover >= 0 ? Hover : List.Selected;
					if (Row >= 0 && Row < List.Num)
					{
						O.Nest().ListPosition(Row, List.Num); FString T;
						if (Screen == EScreen::Reason) { const int32 R = MCRepReasons(Report.Type)[Row]; T = MCNarrate_Text(TEXT("gui.abuseReport.reason.narration"), { MCReport_ReasonTitle(R), MCReport_ReasonDescription(R) }); }
						else { T = Rows[Row].Narration; if (Rows[Row].Kind == 0 && Picked.Messages.Contains(Rows[Row].Chat)) T = MCNarrate_Text(TEXT("narrator.select"), { T }); }
						O.Add(EMCNarrated::Title, T);
					}
					if (bFocus) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.selection.usage")));
				};
				Out.Add(A); break;
			}
			}
		}
	});
}

// ---- for the other screens ----
bool MCReportUi_DraftMatters(bool bOnlyUnreportableLater) { GMCReportUi.Watch(); const TOptional<FMCReport>& D = MCReport_Context().Draft; return D.IsSet() && (!bOnlyUnreportableLater || D->UnreportableLater()); }
void MCReportUi_DrawDraftButton(FMCGuiList& L, FMCButton& B, bool bOnlyUnreportableLater, int32 Mx, int32 My, double NowMs)
{
	const bool bDraft = MCReportUi_DraftMatters(bOnlyUnreportableLater); B.TooltipKey = bDraft ? TEXT("menu.disconnect.draft_report.tooltip") : TEXT(""); if (bDraft) MCRepSpriteButton(L, B, Mx, My, NowMs); else B.Draw(L, Mx, My, NowMs);
}
bool MCReportUi_HasRecentMessages(const FGuid& Id) // SocialInteractionsPlayerList.collectProfilesFromChatLog
{
	const FMCChatLog& Log = MCReport_Context().Log; for (int32 i = Log.End(); i >= Log.Start(); --i) if (const FMCLoggedMessage* M = Log.Lookup(i); M && M->bPlayer && M->Sig.Num() && M->Sender == Id) return true; return false;
}
FMCReportButton MCReportUi_PlayerButton(const FGuid& Id)
{
	GMCReportUi.Watch(); FMCReportButton B; B.bActive = MCReport_Enabled(); B.bIcon = B.bActive && MCReport_Context().HasDraftFor(Id); B.Text = MCLang(B.bIcon ? TEXT("gui.player_options.edit_report") : TEXT("gui.player_options.report"));
	B.TipKey = !B.bActive ? TEXT("gui.player_options.report.tooltip.disabled") : B.bIcon ? TEXT("gui.player_options.edit_report.tooltip") : TEXT("gui.player_options.report.tooltip"); return B;
}
void MCReportUi_ReportPlayer(const FGuid& Id, const FString& Name, bool bBlocked, TFunction<void()> OnBack)
{
	if (!MCReport_Enabled()) return; FMCReportUi::FAsk A; A.Id = Id; A.Name = Name; A.bChatDisabledOrBlocked = !MCMC_CanReceivePlayerChat() || bBlocked; A.bRecentMessages = MCReportUi_HasRecentMessages(Id);
	const FMCTabList::FEntry* E = GMCHud.Tab.Find(Id); if (!E) E = GMCHud.Tab.Seen.Find(Id); A.bChatReportable = E ? E->Chat.Has() : true; // PlayerInfo.hasVerifiableChat; a player known from the chat log only counts as reportable
	GMCReportUi.OpenPlayer(A, OnBack);
}
