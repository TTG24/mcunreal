// MCDeathScreen.cpp — TASK-COMBAT JOB 4, redone with FMCGuiList (Q193). Layout cites in MCDeathScreen.h.
#include "Gui/MCDeathScreen.h"
#include "Gui/MCReportScreens.h" // the question about a draft report
#include "Sound/MCSoundManager.h"
#include "Gui/MCChat.h" // GMCBootState (Gui/MCChat.h:21-33)
#include "Net/MCConnection.h" // UMCConnection::Disconnect / SendClientCommand
#include "Gui/MCGuiDraw.h"   // MCGui_List / MCGui_Paint / MCGui_Split / MCGui_Head / MCGui_Width (MCGuiDraw.h:14-21)
#include "Gui/MCTooltip.h"   // MCLang (MCTooltip.h:28)
#include "Gui/MCHudChat.h"   // FMCChatRunEv / GMCChatRunEvents (MCHudChat.h:24-45): the cause's click events
#include "Gui/MCGameScreens.h" // GMCGameScreens.OpenLinkConfirm (MCGameScreens.h:90): clickUrlAction
#include "MCUnreal.h"        // LogMCUnreal (MCUnreal.h:5)
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h" // GetMousePosition for hover (MCMainMenu.cpp:1118-1124)

bool GMCDeathOpen = false;
bool GMCShowDeathScreen = true;
int32 GMCDeathDelayTicker = 0;
static bool bGMCDeathRespawned = false; // the respawn button stays inactive once pressed (DeathScreen.java:49), until a new death screen starts at tick 0
int32 GMCRespawnPackets = 0;
int32 GMCAddEntityCount = 0;
UMCConnection* GMCDeathConnection = nullptr;
bool GMCDeathHardcore = false; // login packet bHardcore, set in OnJoinGame (MCConnection.cpp)
FMCRichText GMCDeathCause;     // RXCB 0x46 message component, own player only (MCConnection.cpp)
int32 GMCDeathScore = 0;       // player.getScore() (DeathScreen.java:38): DATA_SCORE_ID 18 of the own player's synched metadata (MCEntityKeys.generated.h:80, m264 Player.java:508-509), captured at death detect
TArray<FMCChatRunEv> GMCDeathCauseEvs; // click/hover events parallel to GMCDeathCause (MCHudChat.h:45), set with the cause (MCConnection.cpp 0x46)

void MCDeath_Reset()
{
	GMCDeathOpen = false;
	GMCDeathDelayTicker = 0;
	GMCDeathCause.Reset(); // the cause is cleared on respawn (Q193)
	GMCDeathScore = 0;
	GMCDeathCauseEvs.Reset();
}

namespace
{
	// exitToTitleScreen (DeathScreen.java:96-103): level.disconnect(DEFAULT_QUIT_MESSAGE) +
	// disconnectWithSavingScreen +
	// disconnect action (Gui/MCGameScreens.cpp:321-327).
	void MCDeathExitToTitle()
	{
		GMCDeathOpen = false;
		if (GMCDeathConnection) GMCDeathConnection->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); // DEFAULT_QUIT_MESSAGE (:98)
		GMCBootState = EMCBootState::Menu; // :102
	}

	// init() respawn button: message hardcore ? deathScreen.spectate : deathScreen.respawn,
	// bounds(width/2-100, height/4+72, 200, 20) (DeathScreen.java:46-50).
	FMCButton MCDeathRespawnButton(int32 GuiW, int32 GuiH, bool bActive)
	{
		FMCButton B;
		B.X = GuiW / 2 - 100; B.Y = GuiH / 4 + 72; B.W = 200; B.H = 20; // bounds (:50)
		B.bActive = bActive; // init setButtonsActive(false) (:64); tick: delayTicker == 20 -> true (:161-163)
		B.Text = MCPlainText(MCLang(GMCDeathHardcore ? TEXT("deathScreen.spectate") : TEXT("deathScreen.respawn"))); // (:46)
		return B;
	}
	// Title-screen button: bounds(width/2-100, height/4+96, 200, 20), label deathScreen.titleScreen
	// (DeathScreen.java:51-62; DraftIconButton extends Button, same sprite path).
	FMCButton MCDeathTitleButton(int32 GuiW, int32 GuiH, bool bActive)
	{
		FMCButton B = MCDeathRespawnButton(GuiW, GuiH, bActive);
		B.Y = GuiH / 4 + 96;                                              // bounds (:53-56)
		B.Text = MCPlainText(MCLang(TEXT("deathScreen.titleScreen")));    // label (:57)
		return B;
	}
}

void UMCDeathScreenWidget::SetConnection(UMCConnection* InConnection)
{
	Connection = InConnection;
	GMCDeathConnection = InConnection;
}

void UMCDeathScreenWidget::WinToGui(float WinX, float WinY, int32& GuiX, int32& GuiY) const
{
	// Same conversion the menu widget caches from its last paint (MCMainMenu.cpp:642-649):
	// window px -> physical fb px (*DPF) -> gui px (/S).
	const float S = LastScale > 0 ? LastScale : 1.0f;
	GuiX = FMath::FloorToInt(WinX * LastDPF / S);
	GuiY = FMath::FloorToInt(WinY * LastDPF / S);
}

void UMCDeathScreenWidget::OpenTitleConfirm()
{
	const int32 GuiW = LastGuiW > 0 ? LastGuiW : 427; // last painted size; 427x240 = the old defaults
	const int32 GuiH = LastGuiH > 0 ? LastGuiH : 240;
	Confirm.Open(GuiW, GuiH);                                                     // the screen fills width/height
	Confirm.Title = MCPlainText(MCLang(TEXT("deathScreen.quit.confirm")));         // title arg (DeathScreen.java:86)
	Confirm.Message = MCPlainText(FString());                                      // CommonComponents.EMPTY (:87)
	Confirm.YesText = MCPlainText(MCLang(TEXT("deathScreen.titleScreen")));        // yesButtonComponent (:88)
	Confirm.NoText = MCPlainText(MCLang(TEXT("deathScreen.respawn")));             // noButtonComponent (:89)
	Confirm.YesButton.Text = Confirm.YesText; Confirm.NoButton.Text = Confirm.NoText;
	Confirm.bKeyboardNav = bKeyboardNav;                                           // Q401: the last input type carries over to the confirm screen (AW:223-230)
	Confirm.SetInitialFocus();                                                     // Q401: opened by the keyboard -> the first active button is marked at once (Screen.java:175-183), before setDelay like init() (:92)
	Confirm.SetDelay(20);                                                          // confirm.setDelay(20) (:92)
	Confirm.Callback = [](bool bResult)                                            // :78-85
	{
		if (bResult) MCDeathExitToTitle();                                         // exitToTitleScreen (:80)
		else if (GMCDeathConnection)                                               // :82-83
		{
			GMCDeathConnection->SendClientCommand(0);
			GMCDeathDelayTicker = 0; // setScreen(null) while still dead opens a new death screen (Gui.java:290-295)
		}
	};
	bConfirmOpen = true;                                                           // gui.setScreen(confirm) (:91)
}

bool UMCDeathScreenWidget::HandleDeathClick(int32 GuiX, int32 GuiY)
{
	if (!GMCDeathOpen) return false;
	bKeyboardNav = false; // Q384: the last input type becomes mouse (AW:223-230; the FMCMultiplayerWarning pattern, MCServerNotices.cpp:216)
	const int32 GuiW = LastGuiW > 0 ? LastGuiW : 427;
	const int32 GuiH = LastGuiH > 0 ? LastGuiH : 240;
	if (GMCReportUi.Watch()) { GMCReportUi.Click(GuiX, GuiY, 0); return true; } // the question about a draft report replaces the screen
	if (bConfirmOpen) // TitleConfirmScreen has replaced DeathScreen (DeathScreen.java:91)
	{
		Confirm.Click(GuiX, GuiY); // yes -> callback(true), no -> callback(false) (ConfirmScreen.java:72-73)
		return true;               // the screen swallows all other clicks
	}
	// mouseClicked left click (:134-145): ClickableStyleFinder over visitText before the buttons (super at :144);
	// a clicked style whose click event is OpenUrl goes to clickUrlAction (:139-140). The cause line is the only
	// visitText entry that carries click events: centred at GuiW/2, y 85 (:117-118), one 9-high line.
	if (GMCDeathCause.Num() && GMCDeathCauseEvs.Num() == GMCDeathCause.Num())
	{
		const int32 CauseW = MCGui_Width(GMCDeathCause);                                   // the centred line's width (MCGuiOps.h:68)
		double RunX = (double)GuiW / 2.0 - (double)CauseW / 2.0;                           // Centered x start = CX - WidthOf / 2
		for (int32 I = 0; I < GMCDeathCause.Num(); ++I)
		{
			FMCRichText One; One.Add(GMCDeathCause[I]);
			const int32 RunW = MCGui_Width(One);                                           // the run's own width
			if (GuiY >= 85 && GuiY < 94 && GuiX >= RunX && GuiX < RunX + RunW)             // the run's rect on the line
			{
				const FMCChatRunEv& Ev = GMCDeathCauseEvs[I];
				if (Ev.Click == 3) { GMCGameScreens.OpenLinkConfirm(Ev.Url); return true; } // OpenUrl (:139-140); other click types fall through to the buttons
				break;
			}
			RunX += (double)RunW;
		}
	}
	// Buttons inactive until delayTicker reaches 20 (DeathScreen.java:64,158-164): click swallowed.
	if (GMCDeathDelayTicker < 20) return true;
	// Q384: the clicked widget takes the focus (CEH.java:47-52 mouseClicked -> focused = widget).
	if (!bGMCDeathRespawned && MCDeathRespawnButton(GuiW, GuiH, true).Hit(GuiX, GuiY))
	{
		Nav.Focused = 0;
		// player.respawn() -> ServerboundClientCommandPacket action 0 PERFORM_RESPAWN
		// (m264 ServerboundClientCommandPacket.Action :39-40; server handleClientCommand
		// ServerGamePacketListenerImpl :1929). button.active = false after the click (:48-49).
		MCSoundManager::PlayUi();
		if (Connection.IsValid())
		{
			Connection->SendClientCommand(0);
			UE_LOG(LogMCUnreal, Log, TEXT("COMBAT DEATH: Respawn clicked -> SB 0x0C action 0 PERFORM_RESPAWN"));
		}
		bGMCDeathRespawned = true;
		return true;
	}
	if (MCDeathTitleButton(GuiW, GuiH, true).Hit(GuiX, GuiY))
	{
		Nav.Focused = 1;
		MCSoundManager::PlayUi();
		const auto Exit = [this] { if (GMCDeathHardcore) MCDeathExitToTitle(); /* hardcore leaves at once (DeathScreen.java:73-74) */ else OpenTitleConfirm(); /* new TitleConfirmScreen + setScreen + setDelay(20) (:76-93) */ };
		if (!GMCReportUi.AskDraft(true, true, Exit, [] {})) Exit();
		return true;
	}
	return true; // screen swallows all other clicks (no ESC-close either, :68-70)
}

// Q384: keyboard nav for the death screen (DeathScreen.java; Screen.keyPressed :135-165). shouldCloseOnEsc
// false (:68-70): escape does nothing. The screen swallows every key (keyPressed consumes it, :135).
void UMCDeathScreenWidget::HandleDeathKey(const FKey& Key, bool bShift)
{
	if (!GMCDeathOpen) return;
	bKeyboardNav = true; // the last input was the keyboard: the focused button draws highlighted (AW:223-230)
	const int32 GuiW = LastGuiW > 0 ? LastGuiW : 427; // same fallback as HandleDeathClick (:108-109)
	const int32 GuiH = LastGuiH > 0 ? LastGuiH : 240;

	if (GMCReportUi.Watch())
	{
		GMCReportUi.Key(Key == EKeys::Escape ? 41 : Key == EKeys::Enter ? 40 : Key == EKeys::SpaceBar ? 44 : Key == EKeys::Tab ? 9 : Key == EKeys::Up ? 1073741906 : Key == EKeys::Down ? 1073741905 : Key == EKeys::Left ? 1073741904 : Key == EKeys::Right ? 1073741903 : 0, bShift, false);
		return;
	}
	if (bConfirmOpen) // TitleConfirmScreen has replaced DeathScreen (DeathScreen.java:91)
	{
		// TCS.keyPressed (:192-200): escape closes the confirm back to DeathScreen (Confirm.Key does that),
		// everything else falls to Screen.keyPressed (Screen.java:134-165). Q401: FMCConfirmScreen::Key now
		// runs the FMCFocusNav walk itself (Tab/arrows move the focus, enter/space press the marked button),
		// with the shift state for the tab direction (Screen.java:144-145).
		int32 Dvk = 0;
		if (Key == EKeys::Escape) Dvk = 41;
		else if (Key == EKeys::Enter) Dvk = 40;
		else if (Key == EKeys::SpaceBar) Dvk = 44;
		else if (Key == EKeys::Tab) Dvk = 9;
		else if (Key == EKeys::Up) Dvk = 1073741906;
		else if (Key == EKeys::Down) Dvk = 1073741905;
		else if (Key == EKeys::Left) Dvk = 1073741904;
		else if (Key == EKeys::Right) Dvk = 1073741903;
		Confirm.Key(Dvk, bShift);
		return;
	}

	// Buttons inactive until delayTicker reaches 20 (DeathScreen.java:64,158-164): FMCFocusNav skips the
	// inactive items (AbstractWidget.java:163-170 nextFocusPath returns null), so keys do nothing before that.
	const bool bActive = GMCDeathDelayTicker >= 20;                              // (:161-163)
	const FMCButton RBtn = MCDeathRespawnButton(GuiW, GuiH, bActive && !bGMCDeathRespawned); // (:47-50)
	const FMCButton TBtn = MCDeathTitleButton(GuiW, GuiH, bActive);               // (:51-61)
	Nav.ScreenW = GuiW; Nav.ScreenH = GuiH;                                       // Screen.getRectangle (Screen.java:711-713)
	Nav.Items.Reset();
	Nav.Items.Add({ RBtn.X, RBtn.Y, RBtn.W, RBtn.H, RBtn.bActive, 0 });
	Nav.Items.Add({ TBtn.X, TBtn.Y, TBtn.W, TBtn.H, TBtn.bActive, 1 });

	if (Key == EKeys::Tab) Nav.Tab(!bShift);                                       // shortcutKey 9 = key.keyboard.tab, forward = !shift (Screen.java:144-145)
	else if (Key == EKeys::Right) Nav.Arrow(3);                                   // the arrows (Screen.java:146-149); 0 UP 1 DOWN 2 LEFT 3 RIGHT
	else if (Key == EKeys::Left) Nav.Arrow(2);
	else if (Key == EKeys::Down) Nav.Arrow(1);
	else if (Key == EKeys::Up) Nav.Arrow(0);
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar)    // isSelection: enter / space / kp enter (InputWithModifiers.java:18-20; AbstractButton.java:61-71)
	{
		const int32 TIdx = Nav.PressSelection();
		if (TIdx >= 0)
		{
			MCSoundManager::PlayUi();                                              // playDownSound(UI_BUTTON_CLICK) + onPress (AB:64-67)
			if (TIdx == 0)                                                         // respawn button onPress (:48-49), same as the click (:139-152)
			{
				if (Connection.IsValid())
				{
					Connection->SendClientCommand(0);
					UE_LOG(LogMCUnreal, Log, TEXT("COMBAT DEATH: Respawn key -> SB 0x0C action 0 PERFORM_RESPAWN"));
				}
				bGMCDeathRespawned = true;
			}
			else                                                                    // title button onPress (:51-63), same as the click (:153-159)
			{
				const auto Exit = [this] { if (GMCDeathHardcore) MCDeathExitToTitle(); else OpenTitleConfirm(); };
				if (!GMCReportUi.AskDraft(true, true, Exit, [] {})) Exit();
			}
		}
	}
}

void UMCDeathScreenWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// Hover tracking (window-relative px, the space WinToGui converts from; MCMainMenu.cpp:1118-1124).
	if (GEngine && GEngine->GameViewport)
	{
		FVector2D M;
		if (MCGui_MousePx(M)) { MouseWinX = M.X; MouseWinY = M.Y; }
	}
	if (!GMCDeathOpen) { Nav.Focused = -1; bKeyboardNav = false; if (bConfirmOpen) { bConfirmOpen = false; Confirm.Callback = nullptr; } return; } // a new death starts without the confirm screen
	if (GMCBootState != EMCBootState::Playing) return;
	// 20 Hz: delayTicker++ per game tick (DeathScreen.java:158-164); while the TitleConfirmScreen is
	// open it has its own delayTicker counting down to 0 (ConfirmScreen.java:82-89).
	TickAccumSeconds += (double)InDeltaTime;
	while (TickAccumSeconds >= 0.05)
	{
		TickAccumSeconds -= 0.05; if (GMCDeathDelayTicker == 0) bGMCDeathRespawned = false;
		if (bConfirmOpen) Confirm.Tick();
		else ++GMCDeathDelayTicker;
	}
}

int32 UMCDeathScreenWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!GMCDeathOpen || !GMCShowDeathScreen || GMCBootState != EMCBootState::Playing) return LayerId;
	GMCursorFrame = EMCCursor::Default; // GuiGraphicsExtractor.java:105: this screen lies above the HUD, its requests count

	// Same scale math as the HUD (MCHudWidget.cpp:243-266): FB px -> S (Window.java:628-646
	// calculateScale) -> GuiW/H = ceil(fb/S) (Window.java:720-723) -> SS = S/DPF.
	const FVector2D FB = FVector2D(MCGui_WindowSize(OutDrawElements)); // real window pixels as in MCHudWidget; the allotted size carries the UMG DPI curve (1280x720 -> 1920x1080 -> scale 4 instead of 3)
	const int32 FbW = FMath::RoundToInt32(FB.X);
	const int32 FbH = FMath::RoundToInt32(FB.Y);
	const FMCGuiScale Fit = MCGui_Scale(FB, FB); const int32 S = Fit.S, GuiW = Fit.GuiW, GuiH = Fit.GuiH; // with the GUI scale option, as every screen
	LastScale = (float)S;
	LastGuiW = GuiW;
	LastGuiH = GuiH;
	const FVector2D WinPx = MCGui_WindowSize(OutDrawElements);
	const float DPF = (WinPx.X > 0.f) ? (FB.X / (float)WinPx.X) : 1.f;
	LastDPF = DPF;
	const float SS = (float)S / DPF;

	FMCGuiList L = MCGui_List(); // same as MCMainMenu.cpp:1487

	// --- Background: fillGradient(0,0,width,height, 1615855616, -1602211792) (DeathScreen.java:
	// 129-131). TitleConfirmScreen keeps the same death background (extractDeathBackground
	// override, :187-190), so the gradient is drawn for both states.
	L.Gradient(0, 0, GuiW, GuiH, 1615855616, -1602211792);

	// Hover in gui space (NativeTick polls the window-px mouse position, MCMainMenu.cpp:1492-1495).
	int32 HoverX = -99999, HoverY = -99999;
	if (MouseWinX >= 0.0f) WinToGui(MouseWinX, MouseWinY, HoverX, HoverY);
	const double NowMs = FPlatformTime::Seconds() * 1000.0; // Util.getMillis() (Screen.java render)

	if (GMCReportUi.IsOpen()) GMCReportUi.Draw(L, GuiW, GuiH, HoverX, HoverY, NowMs);
	else if (bConfirmOpen)
	{
		const_cast<FMCConfirmScreen&>(Confirm).GuiW = GuiW; const_cast<FMCConfirmScreen&>(Confirm).GuiH = GuiH; // its buttons are pressed where they are drawn
		// TitleConfirmScreen content = ConfirmScreen layout (ConfirmScreen.java:45-62) with the same
		// numbers as FMCConfirmScreen::Draw (MCConfirmScreens.cpp:78-87) but without MenuBackground
		// (:80) — the death gradient above replaces it (DeathScreen.java:187-190).
		TArray<FMCRichText> Lines;
		MCGui_Split(Confirm.Message, GuiW - 50, Lines); // setMaxWidth(width - 50) (ConfirmScreen.java:68)
		if (Lines.Num() > 15)                           // setMaxRows(15) (:68)
		{
			FMCRichText Last = MCGui_Head(Lines[14], MCGui_Width(Lines[14]) - MCGui_Width(MCPlainText(TEXT("...")))); // truncated last line clipped by the width of "..." (MultiLineLabel.java:85-86)
			FMCTextRun Ell; Ell.Text = TEXT("..."); Last.Add(Ell); // ELLIPSIS appended (MultiLineLabel.java:87-90)
			Lines[14] = MoveTemp(Last);
			Lines.SetNum(15);
		}
		int32 Widest = 0;
		for (const FMCRichText& Ln : Lines) Widest = FMath::Max(Widest, MCGui_Width(Ln));
		const int32 MsgWid = FMath::Min(GuiW - 50, Widest);                // getWidth = min(maxWidth, widest line) (MultiLineLabel.java:104-107)
		const int32 MsgH = Lines.Num() * 9;                                // getHeight = lineCount * 9 (MultiLineTextWidget.java:52-54)
		const int32 TitleW = MCGui_Width(Confirm.Title);                   // title StringWidget width (StringWidget.java:14-16)
		const int32 RowW = 150 + 4 + 150;                                  // yes/no width 150 (Button.java:60-61), horizontal spacing 4 (ConfirmScreen.java:51)
		const int32 ColW = FMath::Max(TitleW, FMath::Max(MsgWid, RowW));   // single-column grid width (GridLayout.java:87)
		const int32 LayoutH = MsgH + 9 + 8 + 8 + 16 + 20;                  // row heights 9 + msgH + (16 + 20), spacings of 8 (ConfirmScreen.java:17,48-52)
		const int32 LX = (int32)(0.5f * (float)(GuiW - ColW));             // FrameLayout.centerInRectangle (ConfirmScreen.java:60-61)
		const int32 LY = (int32)(0.5f * (float)(GuiH - LayoutH));
		const int32 MidX = LX + (int32)(0.5f * (float)(ColW - MsgWid)) + MsgWid / 2; // setCentered midX (MultiLineTextWidget.java:62-64)
		L.String(Confirm.Title, LX + (int32)(0.5f * (float)(ColW - TitleW)), LY, -1); // title StringWidget (ConfirmScreen.java:48)
		int32 LineY = LY + 9 + 8;                                          // second row after title height 9 + spacing 8 (GridLayout.java:64-66)
		for (const FMCRichText& Ln : Lines) { L.Centered(Ln, MidX, LineY, -1); LineY += 9; } // visitLines CENTER, lineHeight 9 (MultiLineTextWidget.java:57-67)
		const int32 YesX = LX + (int32)(0.5f * (float)(ColW - RowW));
		const int32 YesY = LY + 9 + 8 + MsgH + 8 + 16;                     // button row after the cell's paddingTop 16 (ConfirmScreen.java:52)
		// Q401: the keyboard-focused button draws highlighted like mouse-over (AW:223-230), same as the death buttons (:360-361).
		FMCButton Yes = Confirm.YesButton; Yes.X = YesX; Yes.Y = YesY; Yes.bKeyboard = Confirm.bKeyboardNav; Yes.bFocused = Confirm.bKeyboardNav && Confirm.Nav.Focused == 0; Yes.Draw(L, HoverX, HoverY, NowMs);   // yesButton first (ConfirmScreen.java:72)
		FMCButton No = Confirm.NoButton; No.X = YesX + 154; No.Y = YesY; No.bKeyboard = Confirm.bKeyboardNav; No.bFocused = Confirm.bKeyboardNav && Confirm.Nav.Focused == 1; No.Draw(L, HoverX, HoverY, NowMs);  // noButton, spacing 4 (:51,73)
	}
	else
	{
		// --- visitText (DeathScreen.java:111-122). Title with withScale(2.0F) (:114; TITLE_SCALE 2
		// :24): pose scale 2 on the list, CENTER anchor middleLine/2 = GuiW/4, y 30 (:113-115) — the
		// pose doubles both, so the glyphs land at y = 60 centred at GuiW/2.
		const FMCRichText Title = MCPlainText(MCLang(GMCDeathHardcore ? TEXT("deathScreen.title.hardcore") : TEXT("deathScreen.title"))); // (:34)
		L.Scale = 2.0;
		L.Centered(Title, GuiW / 4.0, 30, -1);
		L.Restore();                                                        // defaultParameters(normalParameters) (:116)
		if (GMCDeathCause.Num())                                            // if (this.causeOfDeath != null) (:117)
			L.Centered(GMCDeathCause, GuiW / 2.0, 85, -1);                  // accept(CENTER, middleLine, 85, causeOfDeath) (:118)
		// deathScore = translatable("deathScreen.score.value", YELLOW literal score) (:38-39,121): the value is
		// player.getScore() (:38) = the entity's DATA_SCORE_ID metadata (m264 Player.java:232,508-509;
		// MCEntityKeys.generated.h:80), synched in the own player's metadata (MCConnection.cpp:3636-3652) and
		// captured into GMCDeathScore at death detect (MCUnrealPlayerController.cpp MCTickCombat).
		const FString ScoreKey = MCLang(TEXT("deathScreen.score.value"));   // "Score: %s" (MCLang.generated.h:3593)
		FMCRichText ScoreLine;
		const int32 Pct = ScoreKey.Find(TEXT("%s"), ESearchCase::IgnoreCase, ESearchDir::FromStart);
		FMCTextRun Pre; Pre.Text = Pct != INDEX_NONE ? ScoreKey.Left(Pct) : ScoreKey; // translatable puts the value where %s is
		ScoreLine.Add(Pre);
		FMCTextRun Val; Val.Text = FString::FromInt(GMCDeathScore); Val.bHasColor = true; Val.Color = 0xFFFF55; // ChatFormatting.YELLOW (:38)
		ScoreLine.Add(Val);
		L.Centered(ScoreLine, GuiW / 2.0, 100, -1);                         // accept(CENTER, middleLine, 100, deathScore) (:121)

		// --- Buttons: widget/button sprites via FMCButton (MCWidgets.h:33-46), inactive until 20
		// ticks (DeathScreen.java:64,158-164), highlighted on hover (isHighlighted,
		// AbstractWidget.java:223-230; FMCButton::Draw picks the sprite).
		const bool bActive = GMCDeathDelayTicker >= 20;                     // tick: delayTicker == 20 -> setButtonsActive(true) (:161-163)
		// Q384: the keyboard-focused button draws highlighted like mouse-over (AW:223-230 isHighlighted;
		// FMCButton::Draw picks the focused-vs-hover sprite, MCWidgets.cpp:36).
		FMCButton RBtn = MCDeathRespawnButton(GuiW, GuiH, bActive && !bGMCDeathRespawned);
		FMCButton TBtn = MCDeathTitleButton(GuiW, GuiH, bActive);
		RBtn.bKeyboard = bKeyboardNav; RBtn.bFocused = bKeyboardNav && Nav.Focused == 0;
		TBtn.bKeyboard = bKeyboardNav; TBtn.bFocused = bKeyboardNav && Nav.Focused == 1;
		RBtn.Draw(L, HoverX, HoverY, NowMs);
		TBtn.Draw(L, HoverX, HoverY, NowMs);
	}

	const FMCGuiScale GS{ S, GuiW, GuiH, FbW, FbH, SS };
	GMCursorApplied = GMCursorFrame;
	return MCGui_Paint(L, GS, OutDrawElements, LayerId);                    // same tail as MCMainMenu.cpp:1600-1601
}