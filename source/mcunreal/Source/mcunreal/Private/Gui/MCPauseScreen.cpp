// MCPauseScreen.cpp — pause menu layout, draw and clicks. Cites: PauseScreen.java PS, GridLayout.java GL, AbstractLayout.java AL,
// FrameLayout.java FL, LinearLayout.java LL, SpriteIconButton.java SIB, ScaledWidgetSprites.java SWSp, WidgetSprites.java WS,
// StringWidget.java SW, ActiveTextCollector.java ATC, Mth.java, CommonComponents.java CC, DraftIconButton.java DIR.
#include "Gui/MCPauseScreen.h"
#include "Gui/MCGameScreens.h" // GMCGameScreens: Conn (MCGameScreens.h:73) for the isMultiplayerServer test (PS:126) and ShowDialog (MCGameScreens.h:105) for the custom-options button (PS:197)
#include "Gui/MCReportScreens.h" // DraftIconButton
#include "Gui/MCHud.h"         // MCHud_Text (MCHud.h:122): the text converter of FMCDialog::ParseDialog, as MCGameScreens.cpp:35 and MCUnrealPlayerController.cpp:2310 use it
#include "Gui/MCTooltip.h"     // MCLang (MCTooltip.h:28): the translatable components of the hardcoded SERVER_LINKS dialog (Dialogs.java:31-32)
#include "Net/MCFriendsService.h" // GMCSocial: the number on the friends button (FriendsButton.java:39-61)
#include "Net/MCConnection.h"  // UMCConnection::Registries + ServerLinks (MCConnection.h:250, the 0x8D packet list MCConnection.cpp:1177-1221) and FMCMCServerDialog via MCDialog.h (MCConnection.h:9)
#include "Net/MCServerPacks.h" // GMCServerPacks.ServerKey, MCOwnWorldKey: the own world or a server
#include "Net/MCTagStore.h"    // GMCTags.Find: the minecraft:dialog tag lookup behind getCustomAdditions (PS:179), as MCGameScreens.cpp:46 and MCUnrealPlayerController.cpp:2304 use it

// SpriteIconButton ICON_ONLY contents (SIB:38-48): default button sprite, then the icon centred (SWSp:21-25); no label in this state.
static void MCDrawPauseIcon(FMCGuiList& L, const FMCButton& B, int32 Mx, int32 My, const TCHAR* SpriteId, int32 IconW, int32 IconH)
{
	if (!B.bVisible) return; // AW:59 isVisible gate
	// Q384: bFocused is only set while bKeyboardNav (Draw above), so the keyboard-focused icon draws highlighted like mouse-over (AW:223-230 isHighlighted).
	const bool bHovered = B.bFocused || (Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H); // areCoordinatesInRectangle (AW:321-323)
	L.Sprite(MCButtonSprite(B.bActive, bHovered), B.X, B.Y, B.W, B.H, -1); // extractDefaultSprite (AB:43-53); colour ARGB.white(alpha 1.0) = -1 (AW:39)
	// extractCenteredSprite (SWSp:21-25): x + w/2 - iconW/2, y + h/2 - iconH/2; one Identifier for every state (WS:6-8), drawn at its native size (SIB:86-89).
	L.Sprite(SpriteId, B.X + B.W / 2 - IconW / 2, B.Y + B.H / 2 - IconH / 2, IconW, IconH, -1);
}

// The custom-options / server-links pause button (PS:149-150,195-203). File-static: MCPauseScreen.h is not in this card's WRITE set,
// so the button, its parsed dialog and its visibility live here; Layout refills them every frame (MCGameScreens.cpp:358), Draw renders
// the button in add order between the icon row and Options, Click opens the dialog. MCPauseCustomId 100 is unused by any other
// MCWidgetTooltip holder key (MCWidgets.cpp:89; the other callers use 0..3, 7, 9186, 91531) and outside EMCPauseAction (0..10), so
// MCGameScreens.cpp:483-498 matches no branch and `return A != None` (:498) consumes the click.
static FMCButton MCPauseCustomButton;
static FMCMCServerDialog MCPauseCustomDialog; // the getCustomAdditions result (PS:177-193), reparsed by every Layout
static bool MCPauseCustomVisible = false;     // getCustomAdditions present (PS:149-150 ifPresent)
constexpr int32 MCPauseCustomId = 100;

// Q384: the focusable children in add order — the same order the widgets were added (PS:103-153,174) and Draw/Click walk.
// The custom-options button is only a child when present (PS:149-150 ifPresent), so it holds index 7 when visible and the
// three buttons after it shift by one. Used by Layout (Nav.Items), Draw (highlight) and Click (focus on click, CEH:47-52).
static void MCPauseKidButtons(FMCPauseScreen& S, TArray<FMCButton*>& Out)
{
	Out = { &S.ReturnToGame, &S.Advancements, &S.Stats, &S.Friends, &S.PlayerReporting, &S.ReportBugs, &S.Feedback };
	if (MCPauseCustomVisible) Out.Add(&MCPauseCustomButton);
	Out.Add(&S.Options);
	Out.Add(&S.WorldOptions);
	Out.Add(&S.Disconnect);
}

// getCustomAdditions (PS:177-193). P's tag store is GMCTags (Net/MCTagStore.h), the same registry-id -> tag-id lookup as
// MCQuickActionsShowDialog (MCUnrealPlayerController.cpp:2302-2315): the PAUSE_SCREEN_ADDITIONS tag (DialogTags.java:8) —
// 0 ids -> fall through to the server-links branch (:182 size > 0 fails), 1 id -> that holder itself (:183-184), more ids ->
// the builtin minecraft:custom_options entry (:187; Dialogs.java:16,44-61). Else: Conn->ServerLinks (the 0x8D packet list,
// MCConnection.cpp:1177-1221) empty -> no button (:191-192), else the builtin minecraft:server_links entry (:192;
// Dialogs.java:15,27-43); when the registry carries no builtin entry, the Dialogs.java:27-43 bootstrap data is used verbatim.
static bool MCPauseCustomAdditions(FMCMCServerDialog& Out)
{
	UMCConnection* Conn = GMCGameScreens.Conn;
	if (!Conn) return false;
	const TArray<TPair<FString, FNbtTag>>* Reg = Conn->Registries.Find(TEXT("minecraft:dialog")); // :178 lookupOrThrow(Registries.DIALOG)
	if (!Reg) return false;
	if (const TArray<int32>* Ids = GMCTags.Find(TEXT("minecraft:dialog"), TEXT("minecraft:pause_screen_additions"))) // :179 DialogTags.PAUSE_SCREEN_ADDITIONS (DialogTags.java:8)
	{
		if (Ids->Num() > 0) // :182
		{
			if (Ids->Num() == 1) // :183-184: the single holder itself; ids in tags start at 0
			{
				const int32 Id = (*Ids)[0];
				if (!Reg->IsValidIndex(Id)) return false;
				return FMCDialog::ParseDialog((*Reg)[Id].Value, Out, &Conn->Registries, MCHud_Text);
			}
			for (const TPair<FString, FNbtTag>& KV : *Reg) // :187 Dialogs.CUSTOM_OPTIONS (Dialogs.java:44-61)
				if (KV.Key == TEXT("minecraft:custom_options")) return FMCDialog::ParseDialog(KV.Value, Out, &Conn->Registries, MCHud_Text);
			return false;
		}
	}
	if (Conn->ServerLinks.Num() == 0) return false; // :191-192 serverLinks.isEmpty() -> Optional.empty()
	for (const TPair<FString, FNbtTag>& KV : *Reg) // :192 Dialogs.SERVER_LINKS (Dialogs.java:27-43)
		if (KV.Key == TEXT("minecraft:server_links")) return FMCDialog::ParseDialog(KV.Value, Out, &Conn->Registries, MCHud_Text);
	Out = FMCMCServerDialog(); // the registry has no builtin entry: the Dialogs.java:27-43 bootstrap data
	Out.Type = TEXT("server_links"); // Dialogs.java:15 create("server_links")
	Out.Common.Title = MCPlainText(MCLang(TEXT("menu.server_links.title"))); // Dialogs.java:31
	Out.Common.bHasExternalTitle = true; // Dialogs.java:32 Optional.of(Component.translatable("menu.server_links"))
	Out.Common.ExternalTitle = MCPlainText(MCLang(TEXT("menu.server_links")));
	// bCanCloseWithEscape / bPause / AfterAction::Close are the struct defaults (MCDialog.h:104-106) = Dialogs.java:33-35 true, true, CLOSE
	Out.bHasExitAction = true; // Dialogs.java:39 Optional.of(DEFAULT_BACK_BUTTON)
	Out.ExitAction.Label = MCPlainText(MCLang(TEXT("gui.back"))); // Dialogs.java:19 CommonComponents.GUI_BACK; bHasAction stays false = Optional.empty()
	Out.ExitAction.Width = 200; // Dialogs.java Dialogs.java:19
	Out.Columns = 1; // Dialogs.java:40 columns(1)
	Out.ButtonWidth = 310; // Dialogs.java:41 buttonWidth(310) = BIG_BUTTON_WIDTH (:18)
	return true;
}

void FMCPauseScreen::Layout(int32 GuiW, int32 GuiH)
{
	// getCustomAdditions (PS:149-150,177-193): the parsed dialog feeds the button label (computeExternalTitle, PS:197) and the click (ShowDialog).
	MCPauseCustomDialog = FMCMCServerDialog();
	MCPauseCustomVisible = MCPauseCustomAdditions(MCPauseCustomDialog);
	// PS:126-129: !isMultiplayerServer (Minecraft.java:2008-2010 = !isLocalServer || published singleplayer) -> active = false, the sprite
	// greys through MCButtonSprite (MCDrawPauseIcon above), and the tooltip is swapped to NO_OTHER_PLAYERS_TOOLTIP. P is never an integrated
	// server (MCGameScreens.cpp:421) and Conn is wired every tick (MCHud.cpp:1086-1087), so Conn != nullptr is P's isMultiplayerServer.
	// The withTootip base tooltip is the builder message OTHER_PLAYERS = menu.other_players (PS:61,119,123).
	const bool bMultiplayer = GMCGameScreens.Conn != nullptr;
	PlayerReporting.bActive = bMultiplayer;
	PlayerReporting.TooltipKey = bMultiplayer ? TEXT("menu.other_players") : TEXT("menu.other_players.no_players"); // PS:61,65,128
	// The other tooltip-bearing buttons. withTootip sets tooltip = Tooltip.create(builder message) (SpriteIconButton.java:96-98): ReportBugs
	// menu.reportBugs (PS:58,131-135), Feedback menu.sendFeedback (PS:57,138-146). The disconnect button is a DraftIconButton carrying
	// DRAFT_REPORT_TOOLTIP = menu.disconnect.draft_report.tooltip (PS:66,156-171 :167); DIR:43-49 clears it while no draft report exists,
	// and P keeps no draft reports, so there is never a tooltip.
	Friends.TooltipKey = TEXT("gui.friends.open.tooltip"); // FriendsButton.java:10; neither a demo nor the offline developer mode exists here, so it is always active (PS:110-116)
	ReportBugs.TooltipKey = TEXT("menu.reportBugs"); // active: the data version of 26.4 is no side series (PS:136)
	Feedback.TooltipKey = TEXT("menu.sendFeedback");
	Disconnect.TooltipKey.Reset();
	// FrameLayout.alignInRectangle(grid, 0, 0, width, height, 0.5, 0.25) (PS:173; FL:106-116): offset = (int)Mth.lerp(align, 0, length - gridLength),
	// float lerp p0 + alpha*(p1-p0) (Mth.java:540-542), (int) truncates toward zero. Grid is 212 wide (106+106, GL:46-51,87) and 166 high
	// (70+24*4, GL:62-66,88), or 190 (70+24*5) when the custom-options row is present (PS:149-150 add a row spanning 2, GL:64-66).
	const int32 GridH = MCPauseCustomVisible ? 190 : 166;
	const int32 OffX = (int32)(0.5f * (float)(GuiW - 212));
	const int32 OffY = (int32)(0.25f * (float)(GuiH - GridH));
	// Row 0: ReturnToGame 204x20 (PS:103-106); x = paddingLeft 4 (PS:101; AL:73-78 least=most=4), y = paddingTop 50 (PS:106; AL:80-85).
	ReturnToGame.X = 4 + OffX; ReturnToGame.Y = 50 + OffY; ReturnToGame.W = 204; ReturnToGame.H = 20; ReturnToGame.Id = (int32)EMCPauseAction::ReturnToGame;
	// Row 1 (y = rowYOffsets[1] 70 + top padding 4, GL:64-65): Advancements column 0 (PS:107), Stats column 1 at columnXOffsets[1] 106 + 4 (GL:58-59; PS:108).
	Advancements.X = 4 + OffX; Advancements.Y = 74 + OffY; Advancements.W = 98; Advancements.H = 20; Advancements.Id = (int32)EMCPauseAction::Advancements;
	Stats.X = 110 + OffX; Stats.Y = 74 + OffY; Stats.W = 98; Stats.H = 20; Stats.Id = (int32)EMCPauseAction::Stats;
	// Row 2 (y = rowYOffsets[2] 94 + 4): icon row 92 wide centred in 212: x = (int)lerp(0.5, 4, 212-92-4) = 60 (PS:148 alignHorizontallyCenter; AL:73-78);
	// buttons at row-relative x 0/24/48/72 from columnSpacing 4 (PS:109; LL:103-110; GL:58-59), each 20x20 (PS:121,132,143).
	Friends.X = 60 + OffX; Friends.Y = 98 + OffY; Friends.W = 20; Friends.H = 20; Friends.Id = (int32)EMCPauseAction::Friends;
	PlayerReporting.X = 84 + OffX; PlayerReporting.Y = 98 + OffY; PlayerReporting.W = 20; PlayerReporting.H = 20; PlayerReporting.Id = (int32)EMCPauseAction::PlayerReporting;
	ReportBugs.X = 108 + OffX; ReportBugs.Y = 98 + OffY; ReportBugs.W = 20; ReportBugs.H = 20; ReportBugs.Id = (int32)EMCPauseAction::ReportBugs;
	Feedback.X = 132 + OffX; Feedback.Y = 98 + OffY; Feedback.W = 20; Feedback.H = 20; Feedback.Id = (int32)EMCPauseAction::SendFeedback;
	// Custom-options row (PS:149-150): added after the icon row (PS:148) and before Options (PS:152-153) — row 3 when present
	// (y = rowYOffsets[3] 118 + 4, GL:64-66), 204x20 (PS:198 width(204)) spanning 2 columns (PS:201), x = paddingLeft 4 (PS:101).
	if (MCPauseCustomVisible)
	{
		MCPauseCustomButton.X = 4 + OffX; MCPauseCustomButton.Y = 122 + OffY; MCPauseCustomButton.W = 204; MCPauseCustomButton.H = 20; MCPauseCustomButton.Id = MCPauseCustomId;
		MCPauseCustomButton.TooltipKey = TEXT("menu.custom_options.tooltip"); // PS:64,199 tooltip(CUSTOM_OPTIONS_TOOLTIP)
	}
	// Options row: row 4 (y = rowYOffsets[4] 142 + 4 = 146) when the custom-options row is present, else row 3 (118 + 4 = 122); column 0 (PS:152).
	const int32 OptionsY = (MCPauseCustomVisible ? 146 : 122) + OffY;
	Options.X = 4 + OffX; Options.Y = OptionsY; Options.W = 98; Options.H = 20; Options.Id = (int32)EMCPauseAction::Options;
	WorldOptions.X = 110 + OffX; WorldOptions.Y = OptionsY; WorldOptions.W = 98; WorldOptions.H = 20; WorldOptions.Id = (int32)EMCPauseAction::WorldOptions; // PS:153
	// Disconnect row: row 5 (166 + 4 = 170) when present, else row 4 (142 + 4 = 146); 204x20 spanning both columns (PS:156-171).
	Disconnect.X = 4 + OffX; Disconnect.Y = (MCPauseCustomVisible ? 170 : 146) + OffY; Disconnect.W = 204; Disconnect.H = 20; Disconnect.Id = (int32)EMCPauseAction::Disconnect;
	// Q384: the focus-nav rectangles in add order (ContainerEventHandler.java:132-146 walks the children in visitWidgets
	// order; the screen rectangle is (0,0,width,height), Screen.java:711-713). bActive carries the FMCButton state —
	// PlayerReporting greys out on a singleplayer server (PS:126-129) and an inactive child is skipped when picking
	// (AbstractWidget.java:163-170 nextFocusPath). Payload = the button Id = (int32)EMCPauseAction.
	Nav.ScreenW = GuiW; Nav.ScreenH = GuiH; Nav.Items.Reset();
	{
		TArray<FMCButton*> Kids; MCPauseKidButtons(*this, Kids);
		for (const FMCButton* B : Kids) Nav.Items.Add({ B->X, B->Y, B->W, B->H, B->bActive, B->Id });
	}
}

void FMCPauseScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs, TFunctionRef<FString(const FString&)> Lang)
{
	// Q384: the keyboard-focused button draws highlighted like mouse-over (AW:223-230 isHighlighted: keyboard input ->
	// isFocused; FMCButton::Draw MCWidgets.cpp:36 picks bFocused when bKeyboard). Cleared on mouse input in Click.
	TArray<FMCButton*> Kids; MCPauseKidButtons(*this, Kids);
	for (int32 KidIdx = 0; KidIdx < Kids.Num(); ++KidIdx)
	{
		Kids[KidIdx]->bKeyboard = bKeyboardNav;
		Kids[KidIdx]->bFocused = bKeyboardNav && Nav.Focused == KidIdx;
	}
	L.MenuBackground(GuiW, GuiH); // extractBackground (PS:221-230)
	// Draw order = addRenderableWidget order: grid children first (PS:174), title StringWidget added last (PS:96).
	ReturnToGame.Text = MCPlainText(Lang(TEXT("menu.returnToGame"))); // PS:54,103
	ReturnToGame.Draw(L, Mx, My, NowMs); // Button.Plain contents: sprite + scrolling label (Button.java:133-138)
	Advancements.Text = MCPlainText(Lang(TEXT("gui.advancements"))); // PS:55,107
	Advancements.Draw(L, Mx, My, NowMs);
	Stats.Text = MCPlainText(Lang(TEXT("gui.stats"))); // PS:56,108
	Stats.Draw(L, Mx, My, NowMs);
	// Icon row (PS:109-147); the PlayerReporting tooltip draws at the end of this function (tooltip stratum, MCWidgets.cpp:85-86).
	MCDrawPauseIcon(L, Friends, Mx, My, TEXT("friends/friends"), 16, 16); // FriendsButton.java:23
	if (const int32 Asked = GMCSocial.IsFriendListEnabled() ? GMCSocial.Data().Incoming.Num() : 0; Asked > 0) // FriendsButton.java:39-61
	{
		static const TCHAR* Notes[6] = { TEXT("notification/1"), TEXT("notification/2"), TEXT("notification/3"), TEXT("notification/4"), TEXT("notification/5"), TEXT("notification/more") };
		L.Sprite(Notes[FMath::Min(Asked, 6) - 1], Friends.X + Friends.W - 5, Friends.Y - 3, 8, 8, -1);
	}
	MCDrawPauseIcon(L, PlayerReporting, Mx, My, TEXT("pause_menu/other_players"), 16, 16); // PS:46,118-125; active = isMultiplayerServer, set in Layout (PS:126-129)
	MCDrawPauseIcon(L, ReportBugs, Mx, My, TEXT("pause_menu/bug"), 13, 13); // PS:48,131-137
	MCDrawPauseIcon(L, Feedback, Mx, My, TEXT("pause_menu/feedback"), 20, 20); // PS:47,138-147
	// Custom-options button (PS:149-150,195-203), drawn in add order between the icon row (PS:148) and Options (PS:152).
	if (MCPauseCustomVisible)
	{
		// The label is computeExternalTitle (CommonDialogData.java:40-42): externalTitle.orElse(title) — PS:197 Button.builder(((Dialog)dialog.value()).common().computeExternalTitle(), ...)
		MCPauseCustomButton.Text = MCPauseCustomDialog.Common.bHasExternalTitle ? MCPauseCustomDialog.Common.ExternalTitle : MCPauseCustomDialog.Common.Title;
		MCPauseCustomButton.Draw(L, Mx, My, NowMs); // Button.Plain: default sprite + scrolling label (Button.java:133-138)
	}
	Options.Text = MCPlainText(Lang(TEXT("menu.options"))); // PS:59,152
	Options.Draw(L, Mx, My, NowMs);
	WorldOptions.Text = MCPlainText(Lang(TEXT("options.worldOptions.button")));
	WorldOptions.Draw(L, Mx, My, NowMs);
	// Disconnect: DraftIconButton is TEXT_ONLY without a draft report (DIR:30,42-50), i.e. a plain Button.
	Disconnect.Text = MCPlainText(Lang(GMCServerPacks.ServerKey == MCOwnWorldKey() ? TEXT("menu.returnToMenu") : TEXT("menu.disconnect"))); // CommonComponents.disconnectButtonLabel(isLocalServer) (:54-56)
	MCReportUi_DrawDraftButton(L, Disconnect, true, Mx, My, NowMs); // sets the tooltip as well
	// Title StringWidget (PS:96): x = width/2 - textWidth/2 (int division), y = 40 + (9-9)/2 = 40 (SW:64); plain white with shadow (ATC:150-156).
	const FMCRichText Title = MCPlainText(Lang(TEXT("menu.game"))); // PS:62
	L.String(Title, GuiW / 2 - L.WidthOf(Title) / 2, 40, -1);
	// Tooltips draw over every widget after all Draw calls (MCWidgets.cpp:85-86; Screen renders the deferred tooltip last).
	// PlayerReporting: the withTootip message OTHER_PLAYERS (PS:61,119,123), or NO_OTHER_PLAYERS_TOOLTIP when greyed (PS:65,128);
	// the key itself is set in Layout. Id 7 keys the holder state (MCWidgets.cpp:89).
	MCWidgetTooltip(L, PlayerReporting, Mx, My, NowMs, GuiW, GuiH);
	if (MCPauseCustomVisible) MCWidgetTooltip(L, MCPauseCustomButton, Mx, My, NowMs, GuiW, GuiH); // PS:199 CUSTOM_OPTIONS_TOOLTIP
	// The same stratum for the buttons whose keys Layout set: ReportBugs (PS:134 withTootip), Feedback (PS:145 withTootip),
	// Disconnect (PS:167 DRAFT_REPORT_TOOLTIP). Their Ids 5/4/8 key the holder state (MCWidgets.cpp:89); delay 0 keeps it inert.
	MCWidgetTooltip(L, Friends, Mx, My, NowMs, GuiW, GuiH);
	MCWidgetTooltip(L, ReportBugs, Mx, My, NowMs, GuiW, GuiH);
	MCWidgetTooltip(L, Feedback, Mx, My, NowMs, GuiW, GuiH);
	MCWidgetTooltip(L, Disconnect, Mx, My, NowMs, GuiW, GuiH);
}

int32 FMCPauseScreen::Click(double Mx, double My)
{
	bKeyboardNav = false; // Q384: the last input type becomes mouse (AW:223-230; the FMCMultiplayerWarning pattern, MCServerNotices.cpp:216)
	// mouseClicked walks the widgets in add order, first hit consumes (AW:122-125); the title is active=false (SW:24) so never clicked.
	// Q384: the clicked widget takes the focus (CEH:47-52 mouseClicked -> shouldTakeFocusAfterInteraction -> setFocused).
	if (ReturnToGame.Hit(Mx, My)) { Nav.Focused = 0; return (int32)EMCPauseAction::ReturnToGame; }
	if (Advancements.Hit(Mx, My)) { Nav.Focused = 1; return (int32)EMCPauseAction::Advancements; }
	if (Stats.Hit(Mx, My)) { Nav.Focused = 2; return (int32)EMCPauseAction::Stats; }
	if (Friends.Hit(Mx, My)) { Nav.Focused = 3; return (int32)EMCPauseAction::Friends; }
	if (PlayerReporting.Hit(Mx, My)) { Nav.Focused = 4; return (int32)EMCPauseAction::PlayerReporting; }
	if (ReportBugs.Hit(Mx, My)) { Nav.Focused = 5; return (int32)EMCPauseAction::ReportBugs; }
	if (Feedback.Hit(Mx, My)) { Nav.Focused = 6; return (int32)EMCPauseAction::SendFeedback; }
	// The custom-options button was added after the icon row (PS:148-150), so it is hit before Options (AW:122-125 add order).
	if (MCPauseCustomVisible && MCPauseCustomButton.Hit(Mx, My))
	{
		// onClick (PS:197): minecraft.player.connection.showDialog(dialog, this) — the dialog screen opens over the pause menu;
		// ShowDialog sets DialogPrevKind = Pause (MCGameScreens.cpp:765) and fills Dialog.ServerLinks from Conn (:775).
		// A copy, not MoveTemp: Java re-shows the same holder on every click (PS:197), and Layout reparses it next frame (MCGameScreens.cpp:358).
		GMCGameScreens.ShowDialog(MCPauseCustomDialog);
		Nav.Focused = 7; // the custom button is child index 7 whenever it is visible (MCPauseKidButtons)
		return MCPauseCustomId; // sentinel: no EMCPauseAction branch matches, MCGameScreens.cpp:498 `return A != None` consumes it
	}
	const int32 TailIdx = MCPauseCustomVisible ? 8 : 7; // Options / WorldOptions / Disconnect shift by one when the custom row is present
	if (Options.Hit(Mx, My)) { Nav.Focused = TailIdx; return (int32)EMCPauseAction::Options; }
	if (WorldOptions.Hit(Mx, My)) { Nav.Focused = TailIdx + 1; return (int32)EMCPauseAction::WorldOptions; }
	if (Disconnect.Hit(Mx, My)) { Nav.Focused = TailIdx + 2; return (int32)EMCPauseAction::Disconnect; }
	return (int32)EMCPauseAction::None;
}