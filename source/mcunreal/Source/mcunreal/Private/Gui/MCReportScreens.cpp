#include "Gui/MCReportScreens.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCChat.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCReportPages.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"

FMCReportUi GMCReportUi;
bool MCReport_KeyDown(const FKey& K) { UWorld* W = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr; const APlayerController* P = GEngine ? GEngine->GetFirstLocalPlayerController(W) : nullptr; return P && P->IsInputKeyDown(K); }
static FMCRichText BoldText(const FString& S) { FMCRichText R = MCPlainText(S); for (FMCTextRun& N : R) N.bBold = true; return R; }

// ---- from page to page ----

void FMCReportUi::Go(TSharedPtr<FMCReportPage> To) // whoever leaves the form, however that comes about, finds the report again
{
	if (Page && Page == Editing && To != Editing) KeepDraft(); if (Page) Page->Release(); const bool bAgain = To && To == Editing; Page = To; ++Serial; Seen = GFrameCounter; if (Page) { Page->bFirst = !bAgain && bKeyboard; if (!bAgain) Page->Focus = 0; }
}
void FMCReportUi::Leave() { const FDo F = Back; Go(nullptr); Editing.Reset(); if (F) F(); }
void FMCReportUi::Edit(const FMCReport& R) { Report = R; Editing = MCReportPage_Edit(*this); Go(Editing); }
void FMCReportUi::KeepDraft() { if (Report.HasContent()) MCReport_Context().Draft = Report; }
void FMCReportUi::Removed() { if (!Page) return; if (Call) MCReport_Cancel(Call); Go(nullptr); Editing.Reset(); }
bool FMCReportUi::Watch() { if (Page && GFrameCounter > Seen + 3) Removed(); return IsOpen(); }

void FMCReportUi::OpenPlayer(const FAsk& Ask, FDo OnBack) { Watch(); About = Ask; Back = OnBack; const auto Begin = [this, OnBack] { Back = OnBack; Go(MCReportPage_Player(*this)); }; if (!MCReport_Context().HasDraftFor(Ask.Id) || !AskDraft(false, false, Begin, OnBack)) Begin(); }
bool FMCReportUi::AskDraft(bool bQuit, bool bOnlyUnreportableLater, FDo OnGoOn, FDo OnBack) // go on with it, or throw it away
{
	if (!MCReportUi_DraftMatters(bOnlyUnreportableLater)) return false; Back = OnBack; const FMCReport Kept = *MCReport_Context().Draft; const FString Lost = MCLang(Kept.Type == EMCReportType::Chat ? TEXT("gui.abuseReport.draft.quittotitle.tooltip.chat") : TEXT("gui.abuseReport.draft.quittotitle.tooltip")); TArray<FMCReportChoice> A; A.Add({ MCLang(TEXT("gui.abuseReport.draft.edit")), FString(), true, [this, Kept] { Edit(Kept); } });
	A.Add({ MCLang(bQuit ? TEXT("gui.abuseReport.draft.quittotitle.discard") : TEXT("gui.abuseReport.draft.restart")), bQuit ? Lost : FString(), false, [this, OnGoOn] { MCReport_Context().Draft.Reset(); const FDo F = OnGoOn; Go(nullptr); F(); } }); Go(MCReportPage_Ask(*this, bQuit ? TEXT("gui.abuseReport.draft.quittotitle.title.new") : TEXT("gui.abuseReport.draft.title.new"), bQuit ? TEXT("gui.abuseReport.draft.quittotitle.content.new") : TEXT("gui.abuseReport.draft.content"), A, [this] { Leave(); })); return true;
}

void FMCReportUi::Failed(const FString& Why) { const FString Title = MCLang(TEXT("gui.abuseReport.error.title")); FMCRichText Red = MCPlainText(Why); for (FMCTextRun& R : Red) { R.bHasColor = true; R.Color = 0xFF5555; } Go(MCReportPage_Wait(*this, Title, FMCGenericWaitingScreen::CreateCompleted(BoldText(Title), Red, MCPlainText(MCLang(TEXT("gui.back"))), [this] { ToEdit(); }))); }
void FMCReportUi::Send()
{
	if (const TCHAR* Missing = Report.CannotBuild()) { Failed(MCLang(Missing)); return; } Call = MCReport_Send(Report, [this](const FString& Error)
	{
		Call.Reset(); if (!Error.IsEmpty()) { Failed(Error); return; } const FString Title = MCLang(TEXT("gui.abuseReport.sent.title")); Editing.Reset(); MCReport_Context().Draft.Reset(); // now there is nothing left to go back to
		Go(MCReportPage_Wait(*this, Title, FMCGenericWaitingScreen::CreateCompleted(BoldText(Title), MCPlainText(MCLang(TEXT("gui.abuseReport.report_sent_msg"))), MCPlainText(MCLang(TEXT("gui.done"))), [this] { Go(nullptr); GMCMenuFriends.bOpen = false; GMCGameScreens.Close(); })));
	});
	if (!Call) { Failed(MCLang(TEXT("gui.abuseReport.send.generic_error"))); return; } const FString Title = MCLang(TEXT("gui.abuseReport.sending.title")); Go(MCReportPage_Wait(*this, Title, FMCGenericWaitingScreen::CreateWaiting(BoldText(Title), MCPlainText(MCLang(TEXT("gui.cancel"))), [this] { ToEdit(); MCReport_Cancel(Call); })));
}

// ---- drawing and input ----

void FMCReportUi::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	Seen = GFrameCounter; if (!Page) return; if (Mx != Mouse[0] || My != Mouse[1]) { if (Mouse[0] || Mouse[1]) bKeyboard = false; Mouse[0] = Mx; Mouse[1] = My; } if (!MCReport_KeyDown(EKeys::LeftMouseButton)) Page->Release(); // the button came up somewhere else
	const TSharedPtr<FMCReportPage> P = Page; const bool bWorld = MCFe_InWorld(); P->W = W; P->H = H; P->Mx = Mx; P->My = My; P->Ms = Ms; if (!bWorld) MCPanorama_Draw(L, W, H); L.MenuBackground(W, H, bWorld); P->Draw(L); Speak(Ms);
}
void FMCReportUi::Speak(double Ms) { if (const TSharedPtr<FMCReportPage> P = Page) MCNarrate_Screen(FString::Printf(TEXT("report %u"), Serial), P->Title(), Ms, [&P](TArray<FMCNarratable>& Out) { P->Narrate(Out); }); }
bool FMCReportUi::Click(double Mx, double My, int32 Button) { bKeyboard = false; MCNarrate_Input(EMCNarrationTrigger::Mouse); DragX = Mx; if (const TSharedPtr<FMCReportPage> P = Page; P && !Button) P->Click(Mx, My); return true; }
void FMCReportUi::Release() { if (Page) Page->Release(); }
void FMCReportUi::Wheel(double By) { if (const TSharedPtr<FMCReportPage> P = Page) P->Wheel(By); }
void FMCReportUi::Drag(double Mx, double My, double DY) { const double DX = Mx - DragX; DragX = Mx; if (const TSharedPtr<FMCReportPage> P = Page) P->Drag(Mx, My, DX, DY); }
void FMCReportUi::Escape() { bKeyboard = true; if (const TSharedPtr<FMCReportPage> P = Page) P->Escape(); }
bool FMCReportUi::Key(int32 Vk, bool bShift, bool bCtrl) { if (Vk == MCMenuKey::Esc) { Escape(); return true; } bKeyboard = true; MCNarrate_Input(EMCNarrationTrigger::Keyboard); const TSharedPtr<FMCReportPage> P = Page; return P && P->Key(Vk == 13 ? MCMenuKey::Enter : Vk, bShift, bCtrl); }
bool FMCReportUi::Char(TCHAR C) { const TSharedPtr<FMCReportPage> P = Page; if (!P || !P->Char(C)) return false; bKeyboard = true; MCNarrate_Input(EMCNarrationTrigger::Keyboard); return true; }

// ---- for the other pages ----

void MCReportUi_Removed() { GMCReportUi.Removed(); }
bool MCReportUi_DraftMatters(bool bOnlyUnreportableLater) { GMCReportUi.Watch(); const TOptional<FMCReport>& D = MCReport_Context().Draft; return D.IsSet() && (!bOnlyUnreportableLater || D->UnreportableLater()); }
bool MCReportUi_HasRecentMessages(const FGuid& Id) { const FMCChatLog& Log = MCReport_Context().Log; for (int32 I = Log.End(); I >= Log.Start(); --I) if (const FMCLoggedMessage* M = Log.Lookup(I); M && M->CanReport(Id)) return true; return false; }
void MCReportUi_DrawIconButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double Ms) { FMCSpriteButton S; S.B = B; S.Sprite = S.SpriteHighlighted = TEXT("icon/draft_report"); S.SW = S.SH = 15; S.bText = true; S.Draw(L, Mx, My, Ms); }
void MCReportUi_DrawDraftButton(FMCGuiList& L, FMCButton& B, bool bOnlyUnreportableLater, int32 Mx, int32 My, double Ms) { const bool bKept = MCReportUi_DraftMatters(bOnlyUnreportableLater); B.TooltipKey = bKept ? TEXT("menu.disconnect.draft_report.tooltip") : TEXT(""); if (bKept) MCReportUi_DrawIconButton(L, B, Mx, My, Ms); else B.Draw(L, Mx, My, Ms); }
FMCReportButton MCReportUi_PlayerButton(const FGuid& Id)
{
	GMCReportUi.Watch(); FMCReportButton B; B.bActive = MCReport_Enabled(); B.bIcon = B.bActive && MCReport_Context().HasDraftFor(Id); const TCHAR* const Key = B.bIcon ? TEXT("gui.player_options.edit_report") : TEXT("gui.player_options.report"); B.Text = MCLang(Key); B.TipKey = FString(Key) + (B.bActive ? TEXT(".tooltip") : TEXT(".tooltip.disabled")); return B;
}
void MCReportUi_ReportPlayer(const FGuid& Id, const FString& Name, bool bBlocked, TFunction<void()> OnBack)
{
	if (!MCReport_Enabled()) return; const FMCTabList::FEntry* E = GMCHud.Tab.Find(Id); if (!E) E = GMCHud.Tab.Seen.Find(Id); FMCReportUi::FAsk A; A.Id = Id; A.Name = Name; A.bChatDisabledOrBlocked = bBlocked || !MCChat_Allows(false); A.bRecentMessages = MCReportUi_HasRecentMessages(Id); A.bChatReportable = !E || E->Chat.Has(); GMCReportUi.OpenPlayer(A, OnBack); // Seen: who has left meanwhile
}
