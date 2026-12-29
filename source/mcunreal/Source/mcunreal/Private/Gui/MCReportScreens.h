// MCReportScreens.h: reporting a player. CL/gui/screens/reporting of 26.4: ReportPlayerScreen, AbstractReportScreen with ChatReportScreen, SkinReportScreen and
// NameReportScreen, ReportReasonSelectionScreen, ChatSelectionScreen + ChatSelectionLogFiller, DiscardReportWarningScreen, DraftIconButton, and the
// GenericWaitingScreen and ConfirmLinkScreen they open. One screen at a time, as Gui.setScreen. The host draws GMCReportUi in place of its own screen while
// IsOpen() and hands it the input: FMCSocialScreen for the game, others with the functions at the end.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCConfirmScreens.h" // FMCGenericWaitingScreen
#include "Gui/MCFocusNav.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCMultiLineBox.h"
#include "Net/MCReport.h"

struct FMCReportList // AbstractSelectionList / ObjectSelectionList with rows of one height
{
	int32 Y = 0, W = 0, H = 0, ItemH = 18, RowW = 220, Num = 0, Selected = -1; double Scroll = 0; bool bScrolling = false;
	int32 Left() const { return W / 2 - RowW / 2; }
	int32 Top(int32 Row) const { return Y + 2 - (int32)Scroll + Row * ItemH; }
	int32 Max() const { return FMath::Max(0, Num * ItemH + 4 - H); }
	int32 BarX() const { return Left() + RowW + 6 + 2; }
	int32 BarH() const { return FMath::Clamp((int32)((float)(H * H) / (float)(Num * ItemH + 4)), 32, FMath::Max(H - 8, 32)); }
	int32 BarY() const { return Max() ? FMath::Max(Y, (int32)(Scroll * (H - BarH()) / Max()) + Y) : Y; }
	int32 At(double Mx, double My) const; // getEntryAtPosition, only inside the list; -1 none
	void SetScroll(double V) { Scroll = FMath::Clamp(V, 0.0, (double)Max()); }
	void Show(int32 Row);                 // scrollToEntry
	void Back(FMCGuiList& L) const;       // extractListBackground
	void Front(FMCGuiList& L) const;      // extractListSeparators + extractScrollbar
	bool Grab(double Mx, double My);      // updateScrolling
	double DragTo(double My, double DY) const; // AbstractScrollArea.mouseDragged: the new scroll amount
};

struct FMCReportUi
{
	enum class EScreen : uint8 { None, Player, Edit, Reason, Select, Warning, Waiting, Link };
	struct FAsk // what PlayerOptionsScreen.report (:323-339) knows about the player
	{
		FGuid Id; FString Name; bool bChatDisabledOrBlocked = false, bChatReportable = false, bRecentMessages = false, bSkinReportable = true;
	};

	bool IsOpen() const { return Screen != EScreen::None; }
	void OpenPlayer(const FAsk& Ask, TFunction<void()> OnBack);  // PlayerOptionsScreen.report: a draft for this player asks first. OnBack = setScreen(lastScreen)
	// ReportingContext.draftReportHandled. False: there is no draft that matters (the caller goes on, onDiscard). True: the question is open; OnGoOn runs when the
	// player throws the draft away, OnBack when he goes back.
	bool AskDraft(bool bQuit, bool bOnlyUnreportableLater, TFunction<void()> OnGoOn, TFunction<void()> OnBack);
	void OpenLink(const FString& Url, bool bPrivacy, TFunction<void()> OnBack = nullptr); // ConfirmLinkScreen.confirmLinkNow; OnBack when no report screen is open
	void Removed();                                              // another screen took the place of this one: Screen.removed of the open one, then none

	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs);
	bool Click(double Mx, double My, int32 Button);
	void Release();
	void Wheel(double ScrollY);
	void Drag(double Mx, double My, double DY);
	bool Key(int32 Vk, bool bShift, bool bCtrl);                 // true = used up, the key types nothing
	bool Char(TCHAR C);                                          // false: nothing took it
	void Escape();                                               // Screen.keyPressed :134-138: shouldCloseOnEsc -> onClose
	bool Watch();                                                // false when the open screen was not drawn for a while: its host is gone, Removed was run
	bool bKeyboard = false;                                      // Minecraft.getLastInputType().isKeyboard

private:
	enum EW : uint8 { WButton, WCheck, WBox, WList, WText, WSkin };
	struct FW { EW Kind = WButton; int32 Id = 0, X = 0, Y = 0, W = 0, H = 0; FMCRichText Text; FString Tip; bool bActive = true, bIcon = false; };
	struct FLabel { FMCRichText Text; int32 X = 0, Y = 0; };
	struct FChoice { FString Text, Tip; bool bIcon = false; TFunction<void()> Do; };
	struct FRow { uint8 Kind = 0; int32 Chat = -1; FMCRichText Text; FString Narration; TArray<FMCRichText> Hover, TagHover; uint8 Trust = 0; bool bCanReport = false; FGuid Player; }; // 0 message, 1 heading, 2 divider, 3 padding

	EScreen Screen = EScreen::None; uint32 Serial = 0; uint64 LastFrame = 0; int32 GuiW = 0, GuiH = 0; double Mouse[2] = {}, Now = 0;
	TArray<FW> Widgets; TArray<FLabel> Labels; int32 Focus = 0, EditFocus = 0; bool bFirstFocus = false; double DragX = 0; int32 MadeW = 0, MadeH = 0; // Focus = the Id of the focused widget, 0 none
	TFunction<void()> OnBack; FAsk Ask;
	FMCReport Report; bool bClosedIntentionally = false; FMCMultiLineBox Box; int32 BoxDown = 0; double BoxClickMs = 0, BoxClickAt[2] = {}; bool bBoxBar = false;
	float SkinX = -5.0F, SkinY = 30.0F; bool bSkinDrag = false; FString SkinKey;
	FMCReportList List; int32 PickedReason = -1;                  // ReportReasonSelectionScreen
	FMCReport Picked; TArray<FRow> Rows; bool bRowsMade = false; int32 LogId = 0, Missed = 0; TOptional<FMCLoggedMessage> PreviousLink, LastMessage; TOptional<FMCReportCollector> Collector; int32 HeadingRow = -1; FGuid HeadingPlayer; // ChatSelectionScreen, ChatSelectionLogFiller
	FMCRichText WarnTitle, WarnText; TArray<FChoice> Choices; TFunction<void()> WarnBack;
	FMCGenericWaitingScreen Wait; double WaitTickMs = 0; TSharedPtr<FMCReportCall> Call; FString WaitTitle;
	FString LinkUrl; bool bPrivacyLink = false; EScreen LinkFrom = EScreen::None; // ConfirmLinkScreen, PrivacyConfirmLinkScreen

	void Go(EScreen To, bool bSame = false);  // setScreen: removed() of the old one, added() and init() of the new one; bSame = the same screen object comes back
	void Leave(const TFunction<void()>& To);  // setScreen of the host
	void Edit(const FMCReport& R);            // Report.createScreen
	void Build(FMCGuiList& L);                // the widgets of the open screen, in the order they are added
	const FW* At(double Mx, double My) const; const FW* Focused() const; FMCFocusNav Nav() const; void SetFocus(int32 Id);
	void Press(int32 Id); void DrawWidgets(FMCGuiList& L, int32 Mx, int32 My); void DrawTips(FMCGuiList& L, int32 Mx, int32 My); void DrawSkin(FMCGuiList& L, const FW& W); void Speak();
	void CloseEdit(); void SaveDraft(); void Send(); void SendError(const FString& Text);
	void Extend(); void AddTop(FRow&& R); void SelectRow(int32 Row, bool bReason); bool ToggleRow(int32 Row); void ListScroll(double V); int32 NextRow(int32 From, int32 Dir) const;
};
extern FMCReportUi GMCReportUi;

void MCReportUi_Removed(); // the connection is gone
// DraftIconButton: whether a draft that matters exists. bOnlyUnreportableLater = the predicate Report::isUnreportableLater (pause and death screen), else any draft (title screen).
bool MCReportUi_DraftMatters(bool bOnlyUnreportableLater);
// SpriteIconButton TEXT_AND_ICON with icon/draft_report over a button that is already placed; without a draft that matters the plain button. The tooltip is menu.disconnect.draft_report.tooltip then.
void MCReportUi_DrawDraftButton(FMCGuiList& L, FMCButton& B, bool bOnlyUnreportableLater, int32 Mx, int32 My, double NowMs);
void MCReportUi_DrawIconButton(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, double NowMs); // TEXT_AND_ICON

struct FMCReportButton { FString Text, TipKey; bool bActive = false, bIcon = false; }; // the report button of PlayerOptionsScreen (:233-245, :143-146)
FMCReportButton MCReportUi_PlayerButton(const FGuid& Id);
void MCReportUi_ReportPlayer(const FGuid& Id, const FString& Name, bool bBlocked, TFunction<void()> OnBack); // PlayerOptionsScreen.report
bool MCReportUi_HasRecentMessages(const FGuid& Id);
