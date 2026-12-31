// MCReportScreens.h: reports a player: what for, which messages, and the pages on the way. A page that wants them asks IsOpen() and hands them its input.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCReport.h"

struct FMCButton;
struct FMCReportPage;

struct FMCReportUi
{
	struct FAsk { FGuid Id; FString Name; bool bChatDisabledOrBlocked = false, bChatReportable = false, bRecentMessages = false, bSkinReportable = true; };
	using FDo = TFunction<void()>;

	bool IsOpen() const { return Page.IsValid(); } void OpenPlayer(const FAsk& Ask, FDo OnBack);
	bool AskDraft(bool bQuit, bool bOnlyUnreportableLater, FDo OnGoOn, FDo OnBack);                                         // false: no report was begun, or none that matters
	void Removed(); bool Watch();                                                                                          // Watch: false when the page was not drawn for a while, because the one below it is gone

	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); bool Click(double Mx, double My, int32 Button); void Release(); void Wheel(double By); void Drag(double Mx, double My, double DY); bool Key(int32 Vk, bool bShift, bool bCtrl); bool Char(TCHAR C); void Escape(); // Key and Char: true when it was used
	bool bKeyboard = false;

	// ---- for the pages ----
	FMCReport Report; FAsk About; FDo Back; void Go(TSharedPtr<FMCReportPage> To); void Leave(); void Edit(const FMCReport& R); void ToEdit() { Go(Editing); } void KeepDraft(); void Send(); void Failed(const FString& Why);
private:
	TSharedPtr<FMCReportPage> Page, Editing; uint32 Serial = 0; uint64 Seen = 0; double Mouse[2] = {}, DragX = 0; TSharedPtr<FMCReportCall> Call; void Speak(double NowMs); // Editing: the form, while another page lies over it
};
extern FMCReportUi GMCReportUi;

void MCReportUi_Removed();                                                                                                  // the connection is gone
bool MCReportUi_DraftMatters(bool bOnlyUnreportableLater); bool MCReportUi_HasRecentMessages(const FGuid& Id);                 // only one that cannot be sent any more after leaving
void MCReportUi_DrawDraftButton(FMCGuiList& L, FMCButton& B, bool bOnlyUnreportableLater, int32 Mx, int32 My, double NowMs);  // with the picture of a begun report, if there is one
void MCReportUi_DrawIconButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double NowMs);

struct FMCReportButton { FString Text, TipKey; bool bActive = false, bIcon = false; }; FMCReportButton MCReportUi_PlayerButton(const FGuid& Id);
void MCReportUi_ReportPlayer(const FGuid& Id, const FString& Name, bool bBlocked, TFunction<void()> OnBack);
