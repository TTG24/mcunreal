// Q144: WorldOptionsScreen, ported from S/c264/net/minecraft/client/gui/screens/WorldOptionsScreen.java; Q379 adds the singleplayer host
// multiplayer block (:292-347): LAN toggle, port box, guest command access, forced game mode.
#include "Gui/MCWorldOptionsScreen.h"
#include "Player/MCOptions.h" // MCOptions_WheelCycles
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h"
#include "Net/MCOwnServer.h"
#include "Engine/Engine.h"               // Q379: GEngine for the port box key poll (MCMainMenu.cpp:984 pattern)
#include "Engine/GameViewportClient.h"   // Q379: UGameViewportClient definition for ->GetWorld() (Engine.h only forward-declares it; MCCreativeScreen.cpp:16 precedent)
#include "GameFramework/PlayerController.h" // Q379: APlayerController::IsInputKeyDown (MCCreativeScreen.cpp:17 precedent)
#include "InputCoreTypes.h"              // Q379: EKeys / FKey
#include "HAL/PlatformApplicationMisc.h" // Q379: FPlatformApplicationMisc clipboard for the edit box copy/paste (EditBox.java:285-357)
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>                    // Q379: the HttpUtil port helpers bind raw ServerSockets (MCServerPinger.cpp:14-17 pattern)
#include "Windows/HideWindowsPlatformTypes.h"

// Difficulty values in order PEACEFUL, EASY, NORMAL, HARD (Difficulty.java:11-14); display name = translatable("options.difficulty." + name) (Difficulty.java:30-32).
static const TCHAR* MCDifficultyKey(int32 Index)
{
	static const TCHAR* Keys[4] = { TEXT("options.difficulty.peaceful"), TEXT("options.difficulty.easy"), TEXT("options.difficulty.normal"), TEXT("options.difficulty.hard") };
	return Keys[FMath::Clamp(Index, 0, 3)];
}

// CycleButton label: createFullName -> optionNameValue(name, value) = translatable "options.generic_value" ("%s: %s") with "options.difficulty" and the difficulty name
// (WOS:650,664; AbstractCycleButton.java:122-124; Difficulty.java:30-32; same build as MCOptionsScreens.cpp:7-15).
static FString MCDifficultyLabel(int32 Index)
{
	FString Label = MCLang(TEXT("options.generic_value"));
	const int32 First = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (First != INDEX_NONE) Label = Label.Left(First) + MCLang(TEXT("options.difficulty")) + Label.Mid(First + 2);
	const int32 Second = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Second != INDEX_NONE) Label = Label.Left(Second) + MCLang(MCDifficultyKey(Index)) + Label.Mid(Second + 2);
	return Label;
}

// Q379: Component.translatable(key, args): each %s takes the next arg in order (same build as MCCommandParse.cpp:13-23).
static FString MCWO_LangArgs(const TCHAR* Key, const TArray<FString>& Args)
{
	FString S = MCLang(Key);
	for (const FString& A : Args)
	{
		const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (I == INDEX_NONE) break;
		S = S.Left(I) + A + S.RightChop(I + 2);
	}
	return S;
}

// GameType.getName (GameType.java:11-14); the button shows getShortDisplayName = selectWorld.gameMode.<name>
const TCHAR* MCWO_ModeName(int32 Id) { static const TCHAR* N[4] = { TEXT("survival"), TEXT("creative"), TEXT("adventure"), TEXT("spectator") }; return N[FMath::Clamp(Id, 0, 3)]; }
static FString MCWO_ModeLabel(const TCHAR* NameKey, int32 Id) { return MCWO_LangArgs(TEXT("options.generic_value"), { MCLang(NameKey), MCLang(*(FString(TEXT("selectWorld.gameMode.")) + MCWO_ModeName(Id))) }); }

// CycleButton.onOff label: createFullName -> "options.generic_value" ("%s: %s") with the option name and options.on/off
// (AbstractCycleButton.java:122-124; CycleButton.java:88-91; same build as MCDifficultyLabel above).
static FString MCWO_OnOffLabel(const TCHAR* NameKey, bool bOn)
{
	return MCWO_LangArgs(TEXT("options.generic_value"), { MCLang(NameKey), MCLang(bOn ? TEXT("options.on") : TEXT("options.off")) });
}

// HttpUtil.getAvailablePort (m264 util/HttpUtil.java:199-205): bind a ServerSocket on port 0, getLocalPort; IOException -> 25564.
// File scope, not static: declared in MCWorldOptionsScreen.h (LINK RULE).
int32 MCWO_AvailablePort()
{
	SOCKET S = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (S == INVALID_SOCKET) return 25564;
	sockaddr_in Addr = {}; Addr.sin_family = AF_INET; Addr.sin_addr.s_addr = INADDR_ANY; Addr.sin_port = 0;
	int R = bind(S, (const sockaddr*)&Addr, sizeof(Addr));
	int LocalPort = 0;
	if (R == 0)
	{
		int Len = sizeof(Addr); // winsock2 getsockname takes int* on MSVC; socklen_t is not declared here
		R = getsockname(S, (sockaddr*)&Addr, &Len); // ServerSocket(0).getLocalPort() = the port the OS assigned
		if (R == 0) LocalPort = ntohs(Addr.sin_port);
	}
	closesocket(S);
	return R == 0 ? LocalPort : 25564;
}

// HttpUtil.isPortAvailable (HttpUtil.java:207-217): in 0..65535 and a ServerSocket(port) binds with getLocalPort() == port; IOException -> false.
bool MCWO_IsPortAvailable(int32 Port)
{
	if (Port < 0 || Port > 65535) return false;
	SOCKET S = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (S == INVALID_SOCKET) return false;
	sockaddr_in Addr = {}; Addr.sin_family = AF_INET; Addr.sin_addr.s_addr = INADDR_ANY; Addr.sin_port = htons((uint16)Port);
	const int R = bind(S, (const sockaddr*)&Addr, sizeof(Addr));
	bool bOk = R == 0;
	if (bOk)
	{
		int Len = sizeof(Addr); // winsock2 getsockname takes int* on MSVC; socklen_t is not declared here
		bOk = getsockname(S, (sockaddr*)&Addr, &Len) == 0 && ntohs(Addr.sin_port) == Port;
	}
	closesocket(S);
	return bOk;
}

// Integer.parseInt(value) (WOS:621,632-634): optional sign then digits, int32 range, else NumberFormatException -> INVALID_PORT.
// Same build as MCFlatWorldScreens.cpp:45-62 MCFG_ParseInt; FString has no ToInt32.
static bool MCWO_ParseInt(const FString& S, int32& Out)
{
	int32 I = 0;
	bool bNeg = false;
	if (S.Len() && (S[0] == TEXT('-') || S[0] == TEXT('+'))) { bNeg = S[0] == TEXT('-'); I = 1; }
	if (I >= S.Len()) return false;
	int64 V = 0;
	for (; I < S.Len(); ++I)
	{
		if (S[I] < TEXT('0') || S[I] > TEXT('9')) return false;
		V = V * 10 + (S[I] - TEXT('0'));
		if (V > 1000000000000000000LL) return false; // int64 guard against a huge digit run
	}
	const int64 Signed = bNeg ? -V : V; // the int32 range check Integer.parseInt does at the end
	if (Signed < -2147483648LL || Signed > 2147483647LL) return false;
	Out = (int32)Signed;
	return true;
}

void FMCWorldOptionsScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	ScreenW = GuiW;
	ScreenH = GuiH;
	// Q406: repositionElements pins the container's min/max height to layout.getContentHeight (WOS:450-451), so Java's container is contentHeight
	// tall (218 on the host) and maxScrollAmount stays 0 (AbstractScrollArea.java:83-85) — at GuiH 240 the 218px content hangs over the footer.
	// This port clips the container at GuiH - 33 and scrolls inside the GuiH - 66 visible area between header and footer; refreshScrollAmount
	// keeps the scroll amount in range when the window size changes (AbstractScrollArea.java:79-81). ScrollOff shifts every widget:
	// verticalOffset = -(int)scrollAmount with yAlignment 0 (ScrollableLayout.java:263-272), and the (int) cast truncates.
	SetScrollAmount(ScrollAmount);
	const int32 ContH = GuiH - 66;
	const int32 ScrollOff = (int32)ScrollAmount;
	// Q379: keyboard into the focused portEdit. The controller's MCScreenKey only takes Tab for this screen (MCUnrealPlayerController.cpp:2050-2058,
	// Q406), so the edit keys are edge-polled here like the recipe book does (MCScreenWidget.cpp:630-729).
	static bool WoKeyPrev[52] = {};
	static FString WoClip; // the UE system clipboard stands in for the GLFW clipboard the EditBox copy/paste uses (EditBox.java:285-357)
	if (bHost && PortEdit.bFocused)
	{
		UWorld* WoWorld = GEngine ? GEngine->GameViewport->GetWorld() : nullptr; // MCMainMenu.cpp:984 pattern
		APlayerController* WoPC = WoWorld ? WoWorld->GetFirstPlayerController() : nullptr;
		if (WoPC)
		{
			static const FKey WoKeys[52] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine,
				EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine,
				EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M, EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
				EKeys::BackSpace, EKeys::Delete, EKeys::Home, EKeys::End, EKeys::Left, EKeys::Right };
			static const TCHAR WoLetters[27] = TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZ"); // 26 letters + NUL
			const bool bWoShift = WoPC->IsInputKeyDown(EKeys::LeftShift) || WoPC->IsInputKeyDown(EKeys::RightShift);
			const bool bWoCtrl = WoPC->IsInputKeyDown(EKeys::LeftControl) || WoPC->IsInputKeyDown(EKeys::RightControl);
			for (int32 I = 0; I < 52; ++I)
			{
				const bool bDown = WoPC->IsInputKeyDown(WoKeys[I]);
				const bool bEdge = bDown && !WoKeyPrev[I];
				WoKeyPrev[I] = bDown;
				if (!bEdge) continue;
				if (I < 20) { PortEdit.Char(TEXT('0') + (I % 10)); continue; } // charTyped digit (EditBox.java:369-383)
				if (I < 46)
				{
					const TCHAR C = WoLetters[I - 20];
					if (bWoCtrl) // the EditBox ctrl shortcuts (MCEditBox.cpp:258-316; MCUnrealPlayerController.cpp:1538-1539)
					{
						if (C == TEXT('A')) PortEdit.Key(97, bWoShift, true, WoClip);
						else if (C == TEXT('C')) { WoClip.Empty(); PortEdit.Key(99, bWoShift, true, WoClip); FPlatformApplicationMisc::ClipboardCopy(*WoClip); }
						else if (C == TEXT('V')) { WoClip.Empty(); FPlatformApplicationMisc::ClipboardPaste(WoClip); PortEdit.Key(118, bWoShift, true, WoClip); }
						else if (C == TEXT('X')) PortEdit.Key(120, bWoShift, true, WoClip);
						continue;
					}
					PortEdit.Char(bWoShift ? C : FChar::ToLower(C));
					continue;
				}
				// BackSpace 8, Delete 127, Home 1073741898, End 1073741901, Left 1073741904, Right 1073741903 (MCEditBox.cpp:258-316)
				PortEdit.Key(I == 46 ? 8 : I == 47 ? 127 : I == 48 ? 1073741898 : I == 49 ? 1073741901 : I == 50 ? 1073741904 : 1073741903, bWoShift, bWoCtrl, WoClip);
			}
			if (PortEdit.Value != PortLastValue) PortResponder(); // EditBox.setValue fires the responder only on change (EditBox.java:119-124)
		}
	}
	// extractBackground (Screen.java:446-456): not in-game UI and level != null, so no panorama: blur + INWORLD_MENU_BACKGROUND full screen (Screen.java:480-486).
	L.MenuBackground(GuiW, GuiH, true);
	// extractMenuBackground (WOS:457-471): INWORLD_MENU_LIST_BACKGROUND = textures/gui/inworld_menu_list_background.png (Screen.java:70), blitted at
	// (layout x = 0, headerHeight = 33, u = width, v = height - footerHeight + (int)scrollAmount (WOS:465), w = width, h = contentHeight = height - 66, 32, 32).
	L.Texture(TEXT("textures/gui/inworld_menu_list_background.png"), 0, 33, GuiW, GuiH - 33 + ScrollOff, GuiW, GuiH - 66, 32, 32);
	// Title StringWidget (WOS:41,134) centred in the 33px header (HeaderAndFooterLayout.java:33,107-110,130-132), y = (33 - 9) / 2 = 12.
	const FMCRichText Title = MCPlainText(MCLang(TEXT("options.worldOptions.title")));
	L.String(Title, GuiW / 2 - L.WidthOf(Title) / 2, 12, -1);
	// Layout: the scroll container sits at x = width / 2 - containerWidth / 2 (WOS:453 int division), y = headerHeight = 33 (WOS:453; HeaderAndFooterLayout.java:33).
	// Column widths (GridLayout.java:46-51): GENERAL_TITLE spans 2 columns (WOS:184) giving (HW - 8) / 2 each, the 150-wide buttons (Button.java:13,60) give 150.
	FMCRichText Header = MCPlainText(MCLang(TEXT("options.worldOptions.general.title")));
	if (Header.Num()) { Header[0].bBold = true; Header[0].bUnderlined = true; } // UNDERLINE + BOLD style (WOS:42-43)
	const int32 HW = L.WidthOf(Header) + 8; // FocusableTextWidget width = font.width + padding * 2, padding 4 (FocusableTextWidget.java:16,122)
	const int32 ColW = FMath::Max((HW - 8) / 2, 150);
	const int32 GridW = 2 * ColW + 8; // columnSpacing 8 (WOS:182; GridLayout.java:87)
	// Q379: the multiplayer grid (WOS:293-296) is a second GridLayout with the same metrics; its header spans both columns like the general one (:296).
	FMCRichText MpHeader = MCPlainText(MCLang(TEXT("options.worldOptions.multiplayer.title")));
	if (MpHeader.Num()) { MpHeader[0].bBold = true; MpHeader[0].bUnderlined = true; } // MULTIPLAYER_TITLE UNDERLINE + BOLD (WOS:64-65)
	const int32 MHW = bHost ? L.WidthOf(MpHeader) + 8 : 0;
	const int32 MColW = FMath::Max((MHW - 8) / 2, 150);
	const int32 MpGridW = bHost ? 2 * MColW + 8 : 0;
	const int32 ContainerW = FMath::Max(GridW, MpGridW) + 16 + 20; // content cell padding 8 per side (WOS:137) + 2 * (scrollbarSpacing 4 + scrollbarWidth 6) (AbstractScrollArea.java:148-150); the cell wraps whichever grid is wider
	const int32 ContX = GuiW / 2 - ContainerW / 2;
	GridX = ContX + 10 + 8;             // content x = container x + scrollbarReserve (ScrollableLayout.java:258-261), cell padding 8
	GridY = 33 + 8 - ScrollOff;         // content y = container y + verticalOffset (ScrollableLayout.java:269-272) + cell padding 8, alignVerticallyTop (WOS:137)
	ColWidth = ColW;
	// Q379: the multiplayer cell sits 8 below the general one (the content LinearLayout spacing, WOS:136): general cell bottom 33 + 129 = 162,
	// + 8 spacing = 170, + 8 cell padding = 178 = GridY + 137 grid top. The mp grid is centred in the content width like every cell (GridLayout.java:76).
	MpGridX = GridX + (int32)(0.5 * (FMath::Max(GridW, MpGridW) - MpGridW));
	MpColW = MColW;
	// enableScissor around the container (ScrollableLayout.java:184-195), clipped at GuiH - 33 per Q406 instead of the container's own bottom:
	// the visible area is the GuiH - 66 space between header and footer. Host content height = 129 + 8 + 81 = 218 (the mp cell = grid 65 +
	// padding 16, rows 17 + 4 + 20 + 4 + 20), so at GuiH 240 maxScrollAmount = 218 - 174 = 44 (AbstractScrollArea.java:83-85) and the
	// container scrolls with Q406's scrollbar; the server content (81) fits and nothing changes.
	ScrollContX = ContX;
	ScrollContW = ContainerW;
	L.Clip(ContX, 33, ContX + ContainerW, GuiH - 33);
	// GENERAL_TITLE cell (WOS:183-184): spans both columns, alignHorizontallyCenter (GridLayout.java:76; AbstractChildWrapper setX lerp 0.5 truncates).
	// Text centred at widget x + width / 2, y + padding 4 (FocusableTextWidget.java:41,89-96); no focus is tracked, so no border or fill (FocusableTextWidget.java:74-83).
	const int32 HeaderX = GridX + (int32)(0.5 * (GridW - HW));
	L.String(Header, HeaderX + HW / 2 - L.WidthOf(Header) / 2, GridY + 4, -1);
	// Host grid (WOS:185-213): rows 1 and 2 = the default and the personal game mode, 308 wide over both columns; then row 1 = allowCommands button (column 0, :208) + the difficulty cell (column 1, :211),
	// row 2 = gameRulesButton (column 0, :212) + restrictionsButton (column 1, :213). The server layout keeps the previous
	// placement: difficulty+lock column 0, gameRules column 1 (WOS:211-212), restrictions column 0 (:213).
	const int32 CellX = GridX + (int32)(0.5 * (ColW - 150));
	const int32 Cell1X = GridX + ColW + 8 + (int32)(0.5 * (ColW - 150)); // the 150-wide cell centred in column 1 (WOS:183)
	const int32 DiffY = GridY + 21 + ModeRows(); // row 1: the 17px header row (9 + padding 8, FocusableTextWidget.java:126-129) + rowSpacing 4 (GridLayout.java:62-66)
	const int32 Row2Y = GridY + 45 + ModeRows(); // row 2: row 1 y + 20 + rowSpacing 4 (GridLayout.java:62-66)
	const int32 DiffCellX = bHost ? Cell1X : CellX;  // difficultyButtons (WOS:211)
	const int32 RulesCellX = bHost ? CellX : Cell1X; // gameRulesButton (WOS:212)
	const int32 RestrCellX = bHost ? Cell1X : CellX; // restrictionsButton (WOS:213)
	// Q437b: on the host the difficulty cell fills row 1 column 1 next to allowCommands, so gameRulesButton starts row 2 (WOS:211-213);
	// on a server it shares row 1 with difficulty in column 1 (WOS:211-212).
	const int32 RulesY = bHost ? Row2Y : DiffY;
	// Q437b allowCommandsButton (WOS:208,244-266): CycleButton.onOff 150x20 (CycleButton.java:121-123), label
	// selectWorld.allowCommands + options.on/off (AbstractCycleButton.java:122-124). Active + tooltip per :253-263:
	// demo never happens on the bundled server; !isHardcore or COMMANDS_OWNER (level 4, PermissionLevel.java:13) ->
	// active with the normal tooltip (:256-259), hardcore without owner permission -> inactive + the hardcore tooltip (:260-262).
	const bool bQ437AllowActive = !bHardcore || PermLevel >= 4;
	const int32 ModeX = GridX + (int32)(0.5 * (GridW - 308));
	if (bHost) for (int32 M = 0; M < 2; ++M) // createGameModeButton (WOS:226-242)
	{
		FMCButton ModeBtn; ModeBtn.X = ModeX; ModeBtn.Y = GridY + 21 + M * 24; ModeBtn.W = 308; ModeBtn.H = 20; ModeBtn.bActive = ModesActive();
		ModeBtn.Text = MCPlainText(M == 0 ? MCWO_ModeLabel(TEXT("options.worldOptions.game_mode"), WantedDefault) : MCWO_ModeLabel(TEXT("options.worldOptions.personal_game_mode"), WantedPersonal)); ModeBtn.Draw(L, Mx, My, NowMs);
	}
	if (bHost)
	{
		FMCButton AllowBtn;
		AllowBtn.X = CellX;
		AllowBtn.Y = DiffY;
		AllowBtn.W = 150;
		AllowBtn.H = 20;
		AllowBtn.bActive = bQ437AllowActive;
		AllowBtn.Text = MCPlainText(MCWO_OnOffLabel(TEXT("selectWorld.allowCommands"), bAllowCmd));
		AllowBtn.Draw(L, Mx, My, NowMs);
	}
	// Difficulty CycleButton (WOS:664-669,680,683-685): 130x20 at x 0 of the 150-wide EqualSpacingLayout, the cell centred in its column (WOS:183).
	FMCButton DiffBtn;
	DiffBtn.X = DiffCellX;
	DiffBtn.Y = DiffY;
	DiffBtn.W = 130;
	DiffBtn.H = 20;
	DiffBtn.bActive = DiffActive();
	DiffBtn.Text = MCPlainText(MCDifficultyLabel(Diff));
	DiffBtn.Draw(L, Mx, My, NowMs);
	// LockIconButton (WOS:672-679,685; LockIconButton.java:13-14): 20x20 at x + 130, extractContents draws the sprite only, no label (LockIconButton.java:36-47);
	// icon by !active -> disabled, isHighlighted -> hover, else plain, locked or unlocked (:37-55).
	const int32 LockX = DiffCellX + 130;
	const bool bLockHover = Mx >= LockX && My >= DiffY && Mx < LockX + 20 && My < DiffY + 20;
	const FString LockSprite = !DiffActive() ? (bLock ? TEXT("widget/locked_button_disabled") : TEXT("widget/unlocked_button_disabled"))
		: bLockHover ? (bLock ? TEXT("widget/locked_button_highlighted") : TEXT("widget/unlocked_button_highlighted"))
		: (bLock ? TEXT("widget/locked_button") : TEXT("widget/unlocked_button"));
	L.Sprite(LockSprite, LockX, DiffY, 20, 20);
	// gameRulesButton (WOS:212,216-224): 150x20. updateButton (WOS:268-282): active = !hardcore && (wantedAllowCommands
	// == null ? PermLevel >= 2 (COMMANDS_GAMEMASTER, PermissionLevel.java:11-15) : wantedAllowCommands). The allow-commands button does not refresh this one
	// (updatePermissionDependentButtons with affectGameRulesButton false, WOS:250), so on the host the value the screen opened with counts.
	const bool bQ437RulesActive = bHost ? (!bHardcore && bInitialAllowCmd) : PermLevel >= 2;
	FMCButton RulesBtn;
	RulesBtn.X = RulesCellX;
	RulesBtn.Y = RulesY;
	RulesBtn.W = 150;
	RulesBtn.H = 20;
	RulesBtn.bActive = bQ437RulesActive;
	RulesBtn.Text = MCPlainText(MCLang(TEXT("editGamerule.inGame.button"))); // WOS:44
	RulesBtn.Draw(L, Mx, My, NowMs);
	// restrictionsButton (WOS:213,284-290): 150x20, no updateButton call so always active.
	FMCButton RestrBtn;
	RestrBtn.X = RestrCellX;
	RestrBtn.Y = Row2Y;
	RestrBtn.W = 150;
	RestrBtn.H = 20;
	RestrBtn.Text = MCPlainText(MCLang(TEXT("restrictions_screen.button"))); // WOS:63
	RestrBtn.Draw(L, Mx, My, NowMs);
	if (bHost)
	{
		// Q379 multiplayerOptions rows (WOS:292-347), renderable order: header, LAN + port, guest, force.
		const int32 MpGY = GridY + 137;                                // the mp grid top (see the clip comment above)
		const int32 MpCellX = MpGridX + (int32)(0.5 * (MpColW - 150)); // the cell centred in its column (WOS:294,325)
		const int32 MpCol1X = MpGridX + MpColW + 8 + (int32)(0.5 * (MpColW - 150));
		const int32 MpHeaderX = MpGridX + (int32)(0.5 * (MpGridW - MHW));
		// MULTIPLAYER_TITLE (WOS:64-65,296): spans both columns, centred like the general header (GridLayout.java:76).
		L.String(MpHeader, MpHeaderX + MHW / 2 - L.WidthOf(MpHeader) / 2, MpGY + 4, -1);
		// LAN CycleButton.onOff (WOS:299-308): 150x20 default (CycleButton.java:121-123); label = options.generic_value with
		// menu.multiplayerOptions.lan + options.on/off (AbstractCycleButton.java:122-124; CycleButton.java:88-91); tooltip follows the value (WOS:301;
		// the MultiplayerScope tooltip key is "menu.multiplayerOptions.network." + name + ".tooltip", MinecraftServer.java:2220-2221).
		FMCButton LanBtn;
		LanBtn.Id = 1;
		LanBtn.X = MpCellX;
		LanBtn.Y = MpGY + 21; // row 1: the 17px header row + rowSpacing 4 (GridLayout.java:62-66)
		LanBtn.W = 150;
		LanBtn.H = 20;
		LanBtn.TooltipKey = bWantedLan ? TEXT("menu.multiplayerOptions.network.lan.tooltip") : TEXT("menu.multiplayerOptions.network.off.tooltip");
		LanBtn.Text = MCPlainText(MCWO_OnOffLabel(TEXT("menu.multiplayerOptions.lan"), bWantedLan));
		LanBtn.Draw(L, Mx, My, NowMs);
		// portEdit (WOS:314-326): EditBox(font, PORT_INFO_TEXT) = 150x20 (EditBox.java:65-67), column 1; editable/active/hint from updatePortControlsState (WOS:596-612).
		PortEdit.X = MpCol1X;
		PortEdit.Y = MpGY + 21;
		PortEdit.Draw(L, NowMs);
		// guestCommandAccessButton (WOS:329-335): same label pattern with options.worldOptions.guest.command_access; tooltip/active from updateGuestCommandAccessButton (WOS:349-370).
		FMCButton GuestBtn;
		GuestBtn.Id = 3;
		GuestBtn.X = MpCellX;
		GuestBtn.Y = MpGY + 45; // row 2 (GridLayout.java:62-66)
		GuestBtn.W = 150;
		GuestBtn.H = 20;
		GuestBtn.bActive = bGuestActive;
		GuestBtn.TooltipKey = GuestTipKey;
		GuestBtn.Text = MCPlainText(MCWO_OnOffLabel(TEXT("options.worldOptions.guest.command_access"), bWantedGuest));
		GuestBtn.Draw(L, Mx, My, NowMs);
		// forceGameModeButton (WOS:338-345): same label pattern with options.worldOptions.guest.force_game_mode; tooltip/active from updateForceGameModeButton (WOS:372-395).
		FMCButton ForceBtn;
		ForceBtn.Id = 4;
		ForceBtn.X = MpCol1X;
		ForceBtn.Y = MpGY + 45;
		ForceBtn.W = 150;
		ForceBtn.H = 20;
		ForceBtn.bActive = bForceActive;
		ForceBtn.TooltipKey = ForceTipKey;
		ForceBtn.Text = MCPlainText(MCWO_OnOffLabel(TEXT("options.worldOptions.guest.force_game_mode"), bWantedForce));
		ForceBtn.Draw(L, Mx, My, NowMs);
	}
	// Q406: Tab order = visitWidgets order (WOS:172): the two headers, the general row buttons, then the mp rows; the footer buttons come last
	// (handleTabNavigation, ContainerEventHandler.java:148-176). TabRects holds each widget's rect for Container.setFocused's scroll-into-view (:241-255).
	// Host order: header, default game mode, personal game mode, allowCommands, difficulty, lock, gameRules, restrictions, mp header, LAN, port, guest, force, footer.
	TabRects[0][0] = HeaderX; TabRects[0][1] = GridY; TabRects[0][2] = HW; TabRects[0][3] = 17; // the 17px header row (FocusableTextWidget.java:126-129)
	if (bHost)
	{
		for (int32 M = 0; M < 2; ++M) { TabRects[1 + M][0] = ModeX; TabRects[1 + M][1] = GridY + 21 + M * 24; TabRects[1 + M][2] = 308; TabRects[1 + M][3] = 20; }
		TabRects[3][0] = CellX; TabRects[3][1] = DiffY; TabRects[3][2] = 150; TabRects[3][3] = 20;     // Q437b allowCommandsButton (WOS:208)
		TabRects[4][0] = DiffCellX; TabRects[4][1] = DiffY; TabRects[4][2] = 130; TabRects[4][3] = 20;
		TabRects[5][0] = LockX; TabRects[5][1] = DiffY; TabRects[5][2] = 20; TabRects[5][3] = 20;
		TabRects[6][0] = RulesBtn.X; TabRects[6][1] = RulesBtn.Y; TabRects[6][2] = 150; TabRects[6][3] = 20;
		TabRects[7][0] = RestrBtn.X; TabRects[7][1] = RestrBtn.Y; TabRects[7][2] = 150; TabRects[7][3] = 20;
	}
	else
	{
		TabRects[1][0] = CellX; TabRects[1][1] = DiffY; TabRects[1][2] = 130; TabRects[1][3] = 20;
		TabRects[2][0] = LockX; TabRects[2][1] = DiffY; TabRects[2][2] = 20; TabRects[2][3] = 20;
		TabRects[3][0] = RulesBtn.X; TabRects[3][1] = RulesBtn.Y; TabRects[3][2] = 150; TabRects[3][3] = 20;
		TabRects[4][0] = RestrBtn.X; TabRects[4][1] = RestrBtn.Y; TabRects[4][2] = 150; TabRects[4][3] = 20;
	}
	if (bHost)
	{
		const int32 MpGYTab = GridY + 137;                                 // the mp grid top, as in the block above
		const int32 MpCellXT = MpGridX + (int32)(0.5 * (MpColW - 150));
		const int32 MpCol1XT = MpGridX + MpColW + 8 + (int32)(0.5 * (MpColW - 150));
		TabRects[8][0] = MpGridX + (int32)(0.5 * (MpGridW - MHW)); TabRects[8][1] = MpGYTab; TabRects[8][2] = MHW; TabRects[8][3] = 17;
		TabRects[9][0] = MpCellXT; TabRects[9][1] = MpGYTab + 21; TabRects[9][2] = 150; TabRects[9][3] = 20;
		TabRects[10][0] = PortEdit.X; TabRects[10][1] = PortEdit.Y; TabRects[10][2] = 150; TabRects[10][3] = 20;
		TabRects[11][0] = MpCellXT; TabRects[11][1] = MpGYTab + 45; TabRects[11][2] = 150; TabRects[11][3] = 20;
		TabRects[12][0] = MpCol1XT; TabRects[12][1] = MpGYTab + 45; TabRects[12][2] = 150; TabRects[12][3] = 20;
	}
	L.Unclip(); // disableScissor (ScrollableLayout.java:195)
	// Q406 extractScrollbar (AbstractScrollArea.java:115-140) runs after disableScissor (ScrollableLayout.java:194); defaultSettings(10)
	// (ScrollableLayout.java:34,148-150): background widget/scroller_background, scroller widget/scroller, width 6, disabledScrollerSprite null, so
	// nothing is drawn while the content fits (:119-125).
	if (MaxScroll() > 0)
	{
		const int32 BarX = ContX + ContainerW - 6;                                                  // scrollBarX = getRight - scrollbarWidth (AbstractScrollArea.java:105-107)
		const int32 BarH = ScrollerHeight();                                                         // scrollerHeight (AbstractScrollArea.java:99-103)
		const int32 BarY = FMath::Max(33, (int32)ScrollAmount * (ContH - BarH) / MaxScroll() + 33);  // scrollBarY (AbstractScrollArea.java:109-113): the (int) cast truncates scrollAmount, then int division
		L.Sprite(TEXT("widget/scroller_background"), BarX, 33, 6, ContH);
		L.Sprite(TEXT("widget/scroller"), BarX, BarY, 6, BarH);
	}
	// Footer (WOS:169-171): applyChanges + cancel, 150x20 each (Button.java:13,60), LinearLayout.horizontal spacing 8, centred in the 33px footer frame
	// (FrameLayout.java:113-116): x = (width - 308) / 2, y = height - 33 + (33 - 20) / 2 = height - 27.
	const int32 ApplyX = (GuiW - 308) / 2;
	const int32 FootY = GuiH - 27;
	// Q437b footer indices follow the host rect count (15 rects); the non-host Tab() cycles indices 0..6 and reads these two, so they go to 5 and 6.
	const int32 WoApplyTab = bHost ? 13 : 5;
	const int32 WoCancelTab = bHost ? 14 : 6;
	TabRects[WoApplyTab][0] = ApplyX; TabRects[WoApplyTab][1] = FootY; TabRects[WoApplyTab][2] = 150; TabRects[WoApplyTab][3] = 20;
	TabRects[WoCancelTab][0] = ApplyX + 158; TabRects[WoCancelTab][1] = FootY; TabRects[WoCancelTab][2] = 150; TabRects[WoCancelTab][3] = 20;
	FMCButton ApplyBtn;
	ApplyBtn.X = ApplyX;
	ApplyBtn.Y = FootY;
	ApplyBtn.W = 150;
	ApplyBtn.H = 20;
	ApplyBtn.bActive = HasChanges(); // updateApplyChangesActiveState (WOS:441-445); inactive until something changes (WOS:168)
	ApplyBtn.Text = MCPlainText(MCLang(TEXT("menu.multiplayerOptions.applyChanges"))); // WOS:92
	ApplyBtn.Draw(L, Mx, My, NowMs);
	FMCButton CancelBtn;
	CancelBtn.X = ApplyX + 158;
	CancelBtn.Y = FootY;
	CancelBtn.W = 150;
	CancelBtn.H = 20;
	CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // CommonComponents.GUI_CANCEL (CommonComponents.java:11)
	CancelBtn.Draw(L, Mx, My, NowMs);
	// extractListSeparators (WOS:476; Screen.java:506-519): level != null -> in-world separators, height 2, texture 32x2, at y = 33 - 2 and y = height - 33.
	L.Texture(TEXT("textures/gui/inworld_header_separator.png"), 0, 31, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/inworld_footer_separator.png"), 0, GuiH - 33, 0, 0, GuiW, 2, 32, 2);
	if (bPopup)
	{
		// PopupScreen (WOS:144-167; PopupScreen.java:111-123): the parent screen's background is already drawn above (extractBackgroundScreen), then the
		// transparent gradient over the whole screen (Screen.java:502-504), then the popup/background sprite 18px around the layout (PopupScreen.java:21,120-122).
		L.Gradient(0, 0, GuiW, GuiH, -1072689136, -804253680);
		FMCRichText PopTitle = MCPlainText(MCLang(TEXT("difficulty.lock.title"))); // WOS:91,152; bold (PopupScreen.java:67)
		if (PopTitle.Num()) PopTitle[0].bBold = true;
		// Message: translatable "difficulty.lock.question" with the wanted difficulty display name (WOS:148,153).
		FString Question = MCLang(TEXT("difficulty.lock.question"));
		const int32 QMark = Question.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (QMark != INDEX_NONE) Question = Question.Left(QMark) + MCLang(MCDifficultyKey(Diff)) + Question.Mid(QMark + 2);
		const FMCRichText PopMsg = MCPlainText(Question);
		// Layout (PopupScreen.java:66-73,78-89): vertical spacing 12, cells centred; contentWidth = 250 - 36 = 214 (PopupScreen.java:25,49; WOS does not call setWidth),
		// buttonWidth = min((214 - 6 * 1) / 2, 150) = 104; layout height = 9 + 12 + 9 + 12 + 20 = 62; centred via FrameLayout.centerInRectangle (PopupScreen.java:98; FrameLayout.java:113-116).
		const int32 ContentW = 214;
		const int32 BtnW = FMath::Min((ContentW - 6) / 2, 150);
		const int32 RowW = 2 * BtnW + 6;
		// Title and message are MultiLineTextWidgets with maxWidth = contentWidth (PopupScreen.java:67,72): 9 px per line.
		TArray<FMCRichText> TitleLines, MsgLines;
		MCGui_Split(PopTitle, ContentW, TitleLines);
		MCGui_Split(PopMsg, ContentW, MsgLines);
		int32 PopW = RowW;
		for (const FMCRichText& T : TitleLines) PopW = FMath::Max(PopW, L.WidthOf(T));
		for (const FMCRichText& T : MsgLines) PopW = FMath::Max(PopW, L.WidthOf(T));
		const int32 MsgY = TitleLines.Num() * 9 + 12, RowY = MsgY + MsgLines.Num() * 9 + 12, PopH = RowY + 20;
		const int32 PopX = (int32)(0.5 * (GuiW - PopW));
		const int32 PopY = (int32)(0.5 * (GuiH - PopH));
		L.Sprite(TEXT("popup/background"), PopX - 18, PopY - 18, PopW + 36, PopH + 36);
		for (int32 I = 0; I < TitleLines.Num(); ++I) L.Centered(TitleLines[I], PopX + PopW / 2, PopY + I * 9, -1);     // MultiLineTextWidget centred text at widget x + width / 2 (MultiLineTextWidget.java:57-68)
		for (int32 I = 0; I < MsgLines.Num(); ++I) L.Centered(MsgLines[I], PopX + PopW / 2, PopY + MsgY + I * 9, -1);  // y = layout y + 9 (title) + 12 (spacing)
		const int32 RowX = PopX + (PopW - RowW) / 2;         // the button row cell is centred in the layout
		const int32 BtnY = PopY + RowY;                        // y = layout y + 9 + 12 + 9 + 12
		FMCButton YesBtn;
		YesBtn.X = RowX;
		YesBtn.Y = BtnY;
		YesBtn.W = BtnW;
		YesBtn.H = 20;
		YesBtn.Text = MCPlainText(MCLang(TEXT("gui.yes"))); // CommonComponents.GUI_YES (CommonComponents.java:12; WOS:154)
		YesBtn.Draw(L, Mx, My, NowMs);
		FMCButton NoBtn;
		NoBtn.X = RowX + BtnW + 6; // BUTTON_SPACING 6 (PopupScreen.java:22,82)
		NoBtn.Y = BtnY;
		NoBtn.W = BtnW;
		NoBtn.H = 20;
		NoBtn.Text = MCPlainText(MCLang(TEXT("gui.no"))); // CommonComponents.GUI_NO (CommonComponents.java:14; WOS:158)
		NoBtn.Draw(L, Mx, My, NowMs);
		PopYesX = RowX;
		PopNoX = RowX + BtnW + 6;
		PopBtnY = BtnY;
		PopBtnW = BtnW;
	}
	if (bHost)
	{
		// Tooltips in the TOOLTIP stratum (after every widget Draw, MCWidgets.h:53-57): LAN/guest/force carry their lang-key tooltips, the port box
		// carries the resolved hint/error text (WOS:320,640-646) — FMCEditBox has no tooltip API, so an invisible button at the same rect carries it;
		// MCWidgetTooltip runs TooltipKey through MCLang, which returns unknown keys as-is (MCWidgets.cpp:99-100), and PortTooltip already holds the
		// resolved text (the error strings carry the 1024/65535 args, WOS:89-90).
		const int32 MpGY = GridY + 137;
		const int32 MpCellX = MpGridX + (int32)(0.5 * (MpColW - 150));
		FMCButton Tips[8];
		// Q437b allowCommandsButton tooltip (WOS:253-263): normal tooltip while active, the hardcore disabled tooltip otherwise (demo never happens).
		Tips[0].Id = 5; Tips[0].X = CellX; Tips[0].Y = DiffY; Tips[0].W = 150; Tips[0].H = 20;
		Tips[0].TooltipKey = bQ437AllowActive ? TEXT("options.worldOptions.allow_commands.tooltip") : TEXT("options.worldOptions.allow_commands.disabled.tooltip");
		// Q437b gameRulesButton tooltip (WOS:268-282): null while active, otherwise the hardcore tooltip when hardcore, else the disabled tooltip.
		Tips[1].Id = 6; Tips[1].X = RulesCellX; Tips[1].Y = RulesY; Tips[1].W = 150; Tips[1].H = 20;
		Tips[1].TooltipKey = bQ437RulesActive ? FString()
			: (bHardcore ? TEXT("editGamerule.inGame.disabled.hardcore.tooltip") : TEXT("editGamerule.inGame.disabled.tooltip"));
		Tips[2].Id = 1; Tips[2].X = MpCellX; Tips[2].Y = MpGY + 21; Tips[2].W = 150; Tips[2].H = 20;
		Tips[2].TooltipKey = bWantedLan ? TEXT("menu.multiplayerOptions.network.lan.tooltip") : TEXT("menu.multiplayerOptions.network.off.tooltip");
		Tips[3].Id = 2; Tips[3].X = PortEdit.X; Tips[3].Y = PortEdit.Y; Tips[3].W = 150; Tips[3].H = 20; Tips[3].TooltipKey = PortTooltip;
		Tips[4].Id = 3; Tips[4].X = MpCellX; Tips[4].Y = MpGY + 45; Tips[4].W = 150; Tips[4].H = 20; Tips[4].TooltipKey = GuestTipKey;
		Tips[5].Id = 4; Tips[5].X = MpGridX + MpColW + 8 + (int32)(0.5 * (MpColW - 150)); Tips[5].Y = MpGY + 45; Tips[5].W = 150; Tips[5].H = 20; Tips[5].TooltipKey = ForceTipKey;
		for (int32 M = 0; M < 2; ++M) // updateButton (WOS:268-282)
		{
			FMCButton& T = Tips[6 + M]; T.Id = 8 + M; T.X = ModeX; T.Y = GridY + 21 + M * 24; T.W = 308; T.H = 20;
			T.TooltipKey = bHardcore ? TEXT("options.worldOptions.game_mode.disabled.tooltip") : !bAllowCmd ? TEXT("options.worldOptions.game_mode.disabled.operator.tooltip") : M == 0 ? TEXT("options.worldOptions.game_mode.tooltip") : TEXT("options.worldOptions.personal_game_mode.tooltip");
		}
		if (My >= 33 && My < GuiH - 33) for (const FMCButton& Tip : Tips) MCWidgetTooltip(L, Tip, Mx, My, NowMs, GuiW, GuiH);
	}
	else if (!bQ437RulesActive && My >= 33 && My < GuiH - 33) { FMCButton T; /* isHovered asks the scissor too (AbstractWidget.java) */ T.Id = 6; T.X = RulesCellX; T.Y = RulesY; T.W = 150; T.H = 20; T.TooltipKey = TEXT("editGamerule.inGame.disabled.tooltip"); MCWidgetTooltip(L, T, Mx, My, NowMs, GuiW, GuiH); }
	if (!DiffActive()) // the tooltips of updateDifficultyButtonsState (WOS:704-730)
	{
		FMCButton T; T.Id = 7; T.X = DiffCellX; T.Y = DiffY; T.W = 130; T.H = 20; T.TooltipKey = PermLevel < 2 && !bHost ? TEXT("options.worldOptions.difficulty.disabled.operator.tooltip") : bHardcore ? TEXT("options.worldOptions.difficulty.disabled.hardcore.tooltip") : TEXT("options.worldOptions.difficulty.disabled.locked.tooltip");
		MCWidgetTooltip(L, T, Mx, My, NowMs, GuiW, GuiH);
	}
}

void FMCWorldOptionsScreen::ApplyChanges()
{
	// applyChanges(null) (WOS:401-412): difficulty packet when the difficulty changed, lock packet(true) when the lock changed.
	if (Diff != InitDiff && OnDifficulty) OnDifficulty(Diff); // ServerboundChangeDifficultyPacket(wanted) (WOS:402-404)
	if (bLock != bInitLock)
	{
		if (OnLock) OnLock(true); // ServerboundLockDifficultyPacket(true) (WOS:406-408)
		bLock = true;             // lockButton.setLocked(true) (WOS:408); updateDifficultyButtonsState (WOS:409-411) only refreshes active states, which Draw recomputes
	}
	if (bHost)
	{
		// The singleplayerServer block (WOS:414-438): setWorldAllowCommands (:415-417) first; Q437b wires OnAllowCommands in MCGameScreens.cpp
		// to the sidecar write + the own server's setWorldAllowCommands.
		if (bAllowCmd != bInitialAllowCmd && OnAllowCommands) OnAllowCommands(bAllowCmd); // setWorldAllowCommands(wanted) (WOS:415-417)
		if (bWantedForce != bInitialForce && OnForceGameMode) OnForceGameMode(bWantedForce); // setForceGameMode (WOS:419-421)
		if (WantedDefault != InitDefault && OnDefaultGameMode) OnDefaultGameMode(WantedDefault);       // setWorldGameType (WOS:423-425)
		if (WantedPersonal != InitPersonal && OnPersonalGameMode) OnPersonalGameMode(WantedPersonal);  // setPersonalGameType (WOS:427-429)
		if (OnApplied) OnApplied();
		if (bWantedGuest != bInitialGuest && OnGuestAccess) OnGuestAccess(bWantedGuest);     // setGuestCommandAccess (WOS:431-433)
		if (bWantedLan != bInitialLan || LanPortChanged())                                   // changeMultiplayerScope (WOS:435-437)
		{
			// changeMultiplayerScope (WOS:567-577): unpublishServer -> "menu.multiplayerOptions.publish.stopped" (:569-571), then publish when
			// wanted != OFF (:573-575,579-588: failure -> "commands.publish.failed", LAN success -> "menu.multiplayerOptions.publish.started.lan" with the port).
			if (OnLanScope) OnLanScope(bWantedLan, Port);
		}
	}
}

void FMCWorldOptionsScreen::UpdateGuestAccess()
{
	// updateGuestCommandAccessButton (WOS:349-370): !lanScope -> wanted false + the disabled.scope tooltip; !allowCommands -> false +
	// disabled.commands tooltip; else wanted = server.getGuestCommandAccess() (IntegratedServer.java:361-363, default false :71) + the normal
	// tooltip; active = lanScope && allowCommands (:367). Ends with updateForceGameModeButton (:368).
	const bool bLanScope = bWantedLan;
	if (!bLanScope) { bWantedGuest = false; GuestTipKey = TEXT("options.worldOptions.guest.command_access.disabled.scope.tooltip"); }
	else if (!bAllowCmd) { bWantedGuest = false; GuestTipKey = TEXT("options.worldOptions.guest.command_access.disabled.commands.tooltip"); }
	else { bWantedGuest = bInitialGuest; GuestTipKey = TEXT("options.worldOptions.guest.command_access.tooltip"); }
	bGuestActive = bLanScope && bAllowCmd && !MCOwnServer::IsPaper(); // :367; Paper has no setGuestCommandAccess
	UpdateForceGameMode();
}

void FMCWorldOptionsScreen::UpdateForceGameMode()
{
	// updateForceGameModeButton (WOS:372-395): hardcore -> true + off.hardcore tooltip; !lanScope -> true + off.scope; guest access -> false +
	// off.commands; else wanted = server.forceGameMode() (IntegratedServer.java:472-474, default true :72) + the on/off tooltip by value;
	// active = lanScope && !guestCommandAccess && !hardcore (:393).
	const bool bLanScope = bWantedLan;
	const bool bGuest = bWantedGuest;
	if (bHardcore) { bWantedForce = true; ForceTipKey = TEXT("options.worldOptions.guest.force_game_mode.off.hardcore.tooltip"); }
	else if (!bLanScope) { bWantedForce = true; ForceTipKey = TEXT("options.worldOptions.guest.force_game_mode.off.scope.tooltip"); }
	else if (bGuest) { bWantedForce = false; ForceTipKey = TEXT("options.worldOptions.guest.force_game_mode.off.commands.tooltip"); }
	else if (bInitialForce) { bWantedForce = true; ForceTipKey = TEXT("options.worldOptions.guest.force_game_mode.on.tooltip"); }
	else { bWantedForce = false; ForceTipKey = TEXT("options.worldOptions.guest.force_game_mode.off.tooltip"); }
	bForceActive = bLanScope && !bGuest && !bHardcore;
}

// updatePermissionDependentButtons (WOS:501-528): without commands both buttons fall back to the default the screen opened with
void FMCWorldOptionsScreen::UpdateModes() { if (!bAllowCmd) WantedPersonal = WantedDefault = InitDefault; }
void FMCWorldOptionsScreen::CycleMode(int32 Which, int32 Step) { int32& V = Which == 0 ? WantedDefault : WantedPersonal; V = (V + Step + 4) % 4; }
int32 FMCWorldOptionsScreen::ModeAt(int32 Mx, int32 My) const
{
	const int32 X = GridX + (int32)(0.5 * (2 * ColWidth + 8 - 308)); if (!bHost || Mx < X || Mx >= X + 308) return -1;
	for (int32 M = 0; M < 2; ++M) if (const int32 Y = GridY + 21 + M * 24; My >= Y && My < Y + 20) return M; return -1;
}

void FMCWorldOptionsScreen::UpdatePortControls()
{
	// updatePortControlsState (WOS:596-612): desired = lanWanted ? (initial scope LAN ? String(initialPort) : "") : ""; setValue only on a
	// difference (which fires the responder, EditBox.java:119-124); setEditable/active = lanWanted; hint = String(port) when lanWanted else
	// PORT_INFO_TEXT; !lanWanted -> setFocused(false) + setPortError(null).
	const bool bLanWanted = bWantedLan;
	const FString Desired = bLanWanted ? (bInitialLan ? FString::FromInt(InitialPort) : FString()) : FString();
	if (PortEdit.Value != Desired) { PortEdit.Value = Desired; PortResponder(); }
	PortEdit.bEditable = bLanWanted;
	if (!bLanWanted)
	{
		PortEdit.bFocused = false;
		SetPortError(FString());
	}
	PortEdit.Hint = bLanWanted ? FString::FromInt(Port) : MCLang(TEXT("lanServer.port"));
}

FString FMCWorldOptionsScreen::TryParsePort(const FString& Value)
{
	// tryParsePort (WOS:614-636): blank -> port = getAvailablePort(), no error; parseInt (PORT_LOWER_BOUND 1024 / PORT_HIGHER_BOUND 65535, :86-87);
	// out of range -> INVALID_PORT; != initialPort and not available -> PORT_UNAVAILABLE; else port = parsed, no error; NumberFormatException ->
	// port = getAvailablePort(), INVALID_PORT. The errors carry the 1024/65535 args (WOS:89-90).
	if (Value.TrimStartAndEnd().IsEmpty()) { Port = MCWO_AvailablePort(); return FString(); } // value.isBlank() (:615-617)
	int32 Parsed;
	if (!MCWO_ParseInt(Value, Parsed)) { Port = MCWO_AvailablePort(); return TEXT("lanServer.port.invalid"); } // Integer.parseInt throws (:621,632-634)
	if (Parsed < 1024 || Parsed > 65535) return TEXT("lanServer.port.invalid");
	if (Parsed != InitialPort && !MCWO_IsPortAvailable(Parsed)) return TEXT("lanServer.port.unavailable");
	Port = Parsed;
	return FString();
}

void FMCWorldOptionsScreen::SetPortError(const FString& ErrorKey)
{
	// setPortError (WOS:638-647): portValid = error == null; the tooltip becomes PORT_INFO_TEXT when valid, the error component otherwise; the
	// colour (-2142128 invalid / -2039584 valid) goes through the formatter added in Open. FMCEditBox has no tooltip API: the resolved text goes
	// into PortTooltip, which Draw hands to MCWidgetTooltip (MCLang returns unknown keys as-is, MCWidgets.cpp:99-100).
	bPortValid = ErrorKey.IsEmpty();
	PortTooltip = bPortValid ? MCLang(TEXT("lanServer.port")) : MCWO_LangArgs(*ErrorKey, { TEXT("1024"), TEXT("65535") });
}

void FMCWorldOptionsScreen::PortResponder()
{
	// The portEdit responder (WOS:315-319): setPortError(tryParsePort(value)); setHint(String.valueOf(port)); updateApplyChangesActiveState —
	// the last one is implicit: Draw recomputes HasChanges every frame.
	SetPortError(TryParsePort(PortEdit.Value));
	PortEdit.Hint = FString::FromInt(Port);
	PortLastValue = PortEdit.Value;
}

void FMCWorldOptionsScreen::PortSync()
{
	// EditBox.setValue fires the responder only when the value changes (EditBox.java:119-124); Key/Char mutate the value directly, so the
	// comparison against the last seen value stands in for it.
	if (PortEdit.Value != PortLastValue) PortResponder();
}

bool FMCWorldOptionsScreen::Click(int32 Mx, int32 My, bool bShift)
{
	if (bPopup)
	{
		// Popup buttons (WOS:154-158): YES applies and closes to the last screen, NO reopens this screen (setScreen(this) closes the popup).
		if (Mx >= PopYesX && My >= PopBtnY && Mx < PopYesX + PopBtnW && My < PopBtnY + 20) { ApplyChanges(); bClosed = true; return true; }
		if (Mx >= PopNoX && My >= PopBtnY && Mx < PopNoX + PopBtnW && My < PopBtnY + 20) { bPopup = false; return true; }
		return false;
	}
	// Q437b cell geometry, as in Draw: host difficulty column 1, gameRules column 0, restrictions column 1 (WOS:208,211-213); the server keeps
	// difficulty+lock column 0, gameRules column 1, restrictions column 0 (WOS:211-213).
	const int32 CellX = GridX + (int32)(0.5 * (ColWidth - 150));
	const int32 Cell1X = GridX + ColWidth + 8 + (int32)(0.5 * (ColWidth - 150));
	const int32 DiffY = GridY + 21 + ModeRows();
	const int32 Row2Y = GridY + 45 + ModeRows();
	const int32 DiffCellX = bHost ? Cell1X : CellX;
	const int32 RulesCellX = bHost ? CellX : Cell1X;
	const int32 RestrCellX = bHost ? Cell1X : CellX;
	const int32 RulesY = bHost ? Row2Y : DiffY; // as in Draw: gameRulesButton sits in row 2 on the host (WOS:211-212)
	// Q406: the scroll bar grab runs before the child dispatch (AbstractContainerWidget.java:73-76 mouseClicked -> updateScrolling, then
	// scrolling || child result). isOverScrollbar (AbstractScrollArea.java:75-77): x in [scrollBarX, scrollBarX + width], y in [getY, getBottom).
	bScrolling = MaxScroll() > 0 && Mx >= ScrollContX + ScrollContW - 6 && Mx <= ScrollContX + ScrollContW && My >= 33 && My < 33 + ScreenH - 66;
	// No click on a widget outside the visible part: the container spans y 33 .. ScreenH - 33 and the scissor clips the children to it
	// (ScrollableLayout.java:184-195), so a scrolled-out widget is not clickable.
	const bool bInContent = My >= 33 && My < ScreenH - 33;
	if (bHost && !bInContent) PortEdit.bFocused = false; // a click outside the content drops the edit focus just like one inside it does (Screen.java:127-131)
	// Q437b allowCommandsButton (WOS:244-252): onPress sets wantedAllowCommands, then updateGuestCommandAccessButton (:249, which ends with
	// updateForceGameModeButton :368); updatePermissionDependentButtons(false) and updateApplyChangesActiveState (:250-251) recompute every frame.
	// The click needs isActive (:253-263); the onOff 2-value cycle toggles in either direction (CycleButton.java:17).
	const bool bQ437ClickAllowActive = !bHardcore || PermLevel >= 4;
	if (bHost && bInContent && bQ437ClickAllowActive && Mx >= CellX && My >= DiffY && Mx < CellX + 150 && My < DiffY + 20)
	{
		bAllowCmd = !bAllowCmd;
		UpdateGuestAccess(); UpdateModes();
		return true;
	}
	if (const int32 M = ModeAt(Mx, My); M >= 0 && bInContent && ModesActive()) { CycleMode(M, bShift ? -1 : 1); return true; }
	// Difficulty CycleButton (WOS:666-669): onPress cycles forward, shift-click back (AbstractCycleButton.java:60-66);
	// positiveModulo over the 4 difficulties (:68-74; Difficulty.java:11-14); the click needs isActive (AbstractWidget.java:122-125).
	if (bInContent && DiffActive() && Mx >= DiffCellX && My >= DiffY && Mx < DiffCellX + 130 && My < DiffY + 20)
	{
		Diff = ((Diff + (bShift ? -1 : 1)) % 4 + 4) % 4;
		return true;
	}
	// LockIconButton (WOS:672-679): toggles the wanted lock (setLocked(!wanted); wantedDifficultyLocked = !wantedDifficultyLocked).
	if (bInContent && DiffActive() && Mx >= DiffCellX + 130 && My >= DiffY && Mx < DiffCellX + 150 && My < DiffY + 20)
	{
		bLock = !bLock;
		return true;
	}
	// gameRulesButton (WOS:217-221): opens InWorldGameRulesScreen, whose edits go out as ServerboundSetGameRulePacket (InWorldGameRulesScreen.java:16).
	// updateButton gate (WOS:276-279) as in Draw.
	const bool bQ437ClickRulesActive = bHost ? (!bHardcore && bInitialAllowCmd) : PermLevel >= 2;
	if (bInContent && bQ437ClickRulesActive && Mx >= RulesCellX && My >= RulesY && Mx < RulesCellX + 150 && My < RulesY + 20)
	{
		if (OnCommand) OnCommand(TEXT("gamerule"));
		return true;
	}
	// restrictionsButton (WOS:285-289): opens RestrictionsScreen, whose commands go out as chat commands.
	if (bInContent && Mx >= RestrCellX && My >= Row2Y && Mx < RestrCellX + 150 && My < Row2Y + 20)
	{
		if (OnCommand) OnCommand(TEXT("restrictions"));
		return true;
	}
	if (bHost && bInContent)
	{
		// Q379 rows, in renderable order (WOS:299-345): the port box first (it sits in row 1 column 1), then LAN, guest, force.
		const int32 MpGY = GridY + 137;
		const int32 MpCellX = MpGridX + (int32)(0.5 * (MpColW - 150));
		const int32 MpCol1X = MpGridX + MpColW + 8 + (int32)(0.5 * (MpColW - 150));
		// portEdit (WOS:314-326): onClick places the cursor (EditBox.java:406-413); the click needs isActive = lanWanted (:605). Any other click
		// drops the focus (Screen.java:127-131; the DebugOptions precedent MCDebugOptionsScreen.cpp:512-522).
		const bool bPortHit = bWantedLan && Mx >= PortEdit.X && My >= PortEdit.Y && Mx < PortEdit.X + 150 && My < PortEdit.Y + 20;
		PortEdit.bFocused = bPortHit;
		if (bPortHit)
		{
			PortEdit.bCanChangeValue = true;
			PortEdit.Click(Mx, bShift);
			PortSync();
			return true;
		}
		// LAN CycleButton (WOS:299-308): the onOff 2-value cycle toggles in either direction (CycleButton.java:17; AbstractCycleButton.java:60-74);
		// the listener sets the wanted scope, then updateGuestCommandAccessButton + updatePortControlsState (:303-306).
		if (Mx >= MpCellX && My >= MpGY + 21 && Mx < MpCellX + 150 && My < MpGY + 41)
		{
			bWantedLan = !bWantedLan;
			UpdateGuestAccess(); // (:304, includes updateForceGameModeButton :368)
			UpdatePortControls(); // (:305)
			return true;
		}
		// guestCommandAccessButton (WOS:329-335): toggle + updateForceGameModeButton (:331-333); the click needs active (:367).
		if (bGuestActive && Mx >= MpCellX && My >= MpGY + 45 && Mx < MpCellX + 150 && My < MpGY + 65)
		{
			bWantedGuest = !bWantedGuest;
			UpdateForceGameMode();
			return true;
		}
		// forceGameModeButton (WOS:338-345): toggle + updateApplyChangesActiveState (:341-343); the click needs active (:393).
		if (bForceActive && Mx >= MpCol1X && My >= MpGY + 45 && Mx < MpCol1X + 150 && My < MpGY + 65)
		{
			bWantedForce = !bWantedForce;
			return true;
		}
	}
	// Footer (WOS:144-171): apply first, then cancel, in renderable order.
	const int32 ApplyX = (ScreenW - 308) / 2;
	const int32 FootY = ScreenH - 27;
	if (HasChanges() && Mx >= ApplyX && My >= FootY && Mx < ApplyX + 150 && My < FootY + 20)
	{
		if (bLock != bInitLock) bPopup = true;   // lock changed: confirmation popup first (WOS:147-160)
		else { ApplyChanges(); bClosed = true; } // WOS:161-164
		return true;
	}
	if (Mx >= ApplyX + 158 && My >= FootY && Mx < ApplyX + 308 && My < FootY + 20)
	{
		bClosed = true; // cancel -> onClose -> setScreen(lastScreen) (WOS:171,480-482)
		return true;
	}
	return false;
}

void FMCWorldOptionsScreen::Wheel(int32 Mx, int32 My, double ScrollY)
{
	if (ScrollY == 0) return;
	// Q406: the container is the child under the mouse (ContainerEventHandler.java:79-81 delegates to getChildAt), so AbstractScrollArea.mouseScrolled
	// (:28-35) consumes the wheel while it is scrollable: scrollAmount -= scrollY * scrollRate, scrollRate 10 (ScrollableLayout.java:34 defaultSettings(10)).
	if (MaxScroll() > 0 && Mx >= ScrollContX && Mx < ScrollContX + ScrollContW && My >= 33 && My < 33 + ScreenH - 66)
	{
		SetScrollAmount(ScrollAmount - ScrollY * 10.0);
		return;
	}
	if (!MCOptions_WheelCycles()) return;
	// Not scrollable (or the wheel is outside the container): AbstractCycleButton.mouseScrolled (AbstractCycleButton.java:82-90): scroll up
	// (scrollY > 0) cycles back, down cycles forward; cycleValue runs the same listener chain as a click (:68-74).
	if (bHost)
	{
		// Q437b allowCommandsButton (WOS:244-252): the onOff cycle runs the same listener chain as a click (AbstractCycleButton.java:82-90,
		// :68-74) and mouseScrolled has no active check, so the wheel toggles even in the hardcore-inactive state.
		const int32 WoWheelCellX = GridX + (int32)(0.5 * (ColWidth - 150));
		if (const int32 M = ModeAt(Mx, My); M >= 0) { CycleMode(M, ScrollY > 0 ? -1 : 1); return; }
		const int32 WoWheelDiffY = GridY + 21 + ModeRows();
		if (Mx >= WoWheelCellX && My >= WoWheelDiffY && Mx < WoWheelCellX + 150 && My < WoWheelDiffY + 20)
		{
			bAllowCmd = !bAllowCmd;
			UpdateGuestAccess(); UpdateModes();
			return;
		}
		// Q379: the onOff buttons are 2-value cycles, so either scroll direction toggles; mouseScrolled has no active check (AbstractCycleButton.java:82-90).
		const int32 MpGY = GridY + 137;
		const int32 MpCellX = MpGridX + (int32)(0.5 * (MpColW - 150));
		const int32 MpCol1X = MpGridX + MpColW + 8 + (int32)(0.5 * (MpColW - 150));
		if (Mx >= MpCellX && My >= MpGY + 21 && Mx < MpCellX + 150 && My < MpGY + 41) // LAN (WOS:299-308)
		{
			bWantedLan = !bWantedLan;
			UpdateGuestAccess();  // the listener chain (:303-306)
			UpdatePortControls();
			return;
		}
		if (Mx >= MpCellX && My >= MpGY + 45 && Mx < MpCellX + 150 && My < MpGY + 65) // guest (WOS:329-335)
		{
			bWantedGuest = !bWantedGuest;
			UpdateForceGameMode();
			return;
		}
		if (Mx >= MpCol1X && My >= MpGY + 45 && Mx < MpCol1X + 150 && My < MpGY + 65) // force (WOS:338-345)
		{
			bWantedForce = !bWantedForce;
			return;
		}
	}
	const int32 CellX = GridX + (int32)(0.5 * (ColWidth - 150));
	const int32 DiffY = GridY + 21 + ModeRows();
	// Q437b: on the host the difficulty cell sits in column 1 (WOS:211); the allow-commands cell in column 0 was handled above.
	const int32 DiffCellX = bHost ? GridX + ColWidth + 8 + (int32)(0.5 * (ColWidth - 150)) : CellX;
	if (Mx < DiffCellX || My < DiffY || Mx >= DiffCellX + 130 || My >= DiffY + 20) return;
	Diff = ((Diff + (ScrollY > 0 ? -1 : 1)) % 4 + 4) % 4;
}

void FMCWorldOptionsScreen::Drag(int32 Mx, int32 My, double dY)
{
	// AbstractScrollArea.mouseDragged (:38-55): only while the scroll bar is grabbed (scrolling, set by updateScrolling :70-73 and cleared by
	// mouseReleased :57-59). Above the container -> scrollAmount 0 (:40-41), below its bottom -> maxScrollAmount (:42-43), else
	// scrollAmount += dy * maxScrollAmount / max(1, height - scrollerHeight) (:45-48).
	if (!bScrolling) return;
	if (My < 33) SetScrollAmount(0.0);
	else if (My > 33 + ScreenH - 66) SetScrollAmount((double)MaxScroll());
	else
	{
		const int32 WoDragMax = FMath::Max(1, MaxScroll());
		const int32 WoTrack = FMath::Max(1, ScreenH - 66 - ScrollerHeight());
		SetScrollAmount(ScrollAmount + dY * ((double)WoDragMax / (double)WoTrack));
	}
}

void FMCWorldOptionsScreen::Tab(bool bForward)
{
	// handleTabNavigation (ContainerEventHandler.java:148-176): the first child with a focus path, forward from the focus index + 1 or backward
	// from the end. This port cycles the widgets in visitWidgets order (WOS:172) and wraps; the host has 13 content widgets + 2 footer ones; the server has 5 content + 2 footer ones (TabRects 5 and 6).
	const int32 WoCount = bHost ? 15 : 7;
	TabFocus = TabFocus < 0 ? (bForward ? 0 : WoCount - 1) : (TabFocus + (bForward ? 1 : WoCount - 1)) % WoCount;
	PortEdit.bFocused = bHost && TabFocus == 10; // the portEdit takes the keyboard focus like a click on it does (EditBox setFocused; WOS:315-319)
	// Container.setFocused (ScrollableLayout.java:241-255): scroll the focused widget into view - topDelta = focusedRect.top - area.top < 0 ->
	// scrollAmount += topDelta - scrollRate, bottomDelta = focusedRect.bottom - area.bottom > 0 -> scrollAmount += bottomDelta + scrollRate;
	// scrollRate 10 (ScrollableLayout.java:34 defaultSettings(10)), the area is the container rect y 33 .. 33 + ScreenH - 66.
	const int32 WoTop = TabRects[TabFocus][1];
	const int32 WoTopDelta = WoTop - 33;
	const int32 WoBottomDelta = WoTop + TabRects[TabFocus][3] - (33 + ScreenH - 66);
	if (WoTopDelta < 0) SetScrollAmount(ScrollAmount + (double)(WoTopDelta - 10));
	else if (WoBottomDelta > 0) SetScrollAmount(ScrollAmount + (double)(WoBottomDelta + 10));
}