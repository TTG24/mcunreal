#include "Gui/MCGameScreens.h"
#include "Render/MCEnter.h"
#include "Misc/ScopeExit.h"
#include "Gui/MCChat.h"       // GMCBootState (MCChat.h:21-33)
#include "Gui/MCPanorama.h"
#include "Gui/MCTooltip.h"    // MCLang (MCTooltip.h:27)
#include "Entity/MCEntityKeys.generated.h" // MCKey::MinecartCommandBlock
#include "Gui/MCDeathScreen.h" // GMCDeathOpen
#include "Gui/MCReportScreens.h" // draftReportHandled
#include "Gui/MCHud.h"        // GMCHud.OpenAdvancements / bAdvOpen (MCHud.h:79,63), GMCHud.Chat.Add (MCHud.h:40), MCHud_Text (MCHud.h:122)
#include "Net/MCFriendsService.h" // GMCSocial.Flags: the account's chat permissions on the restrictions screen
#include "Net/MCConnection.h" // UMCConnection::SendClientCommand / Disconnect (MCConnection.h:171,57)
#include "Net/MCServerPacks.h"
#include "Net/MCOwnServer.h"
#include "Net/MCLanShare.h"
#include "Async/Async.h"
#include "Net/MCGameRulePackets.h"
#include "Gui/MCMainMenu.h"
#include "Player/MCPhysics.h"
#include "World/MCWorldManager.h"
#include "Net/MCTagStore.h"
#include "Player/MCOptions.h" // GMCOptions save on options close (MCOptions.h)
#include "Player/MCUnrealPlayerController.h"
#include "Gui/MCWorldListScreen.h" // MCWorldList_ReadLevelDat: the default game mode of the own world
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"       // FPaths::ProjectSavedDir / ProjectContentDir (the Win text files, MCEnvironment.cpp:55)
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Sound/MCSoundManager.h"
#include "Gui/MCNarrator.h"

#ifdef MessageBox
#undef MessageBox
#endif

FMCGameScreens GMCGameScreens;

FMCGenericMessageScreen GMCLeaveSavingScreen;
FMCProgressScreen GMCLeaveProgressScreen;

void MCDScreenOpenSocial(FMCGameScreens& S, FMCGameScreens::EKind Background)
{
	S.Social.LocalId = S.Conn ? S.Conn->GetProfileId() : FGuid(); // isLocalPlayer is removed from every list (SIPL:61,164)
	S.Social.OnClose = [&S, Background]() { if (Background == FMCGameScreens::EKind::None) S.Close(); else S.Open(Background); };
	S.Social.Open(); // init (SIS:82-90)
	S.Kind = FMCGameScreens::EKind::Social;
}

void FMCGameScreens::Open(EKind K)
{
	if (K == EKind::Pause) MCMenu_CloseChat();
	if (K == EKind::Pause && Kind == EKind::Friends && GMCMenuFriends.bOpen) { GMCMenuFriends.Key(41, false, false); FriendsClosed(); return; }
	if (K == EKind::Pause && Kind == EKind::Restrictions) { Restrictions.Key(41); return; } // onClose -> setScreen(worldOptionsScreen) (RS:112-114)
	if (K == EKind::Pause && Kind == EKind::ConfirmLink && PopupPage.bOpen) { PopupPage.Key(41, false); return; }
	if (K == EKind::Pause && Kind == EKind::ConfirmLink && LinkPage.bOpen) { LinkPage.Key(41, false); return; }
	if (K == EKind::Pause && (Kind == EKind::GameRules || Kind == EKind::GameRulesDiscard || Kind == EKind::ConfirmLink || Kind == EKind::ConfirmCommand))
	{
		if (Kind == EKind::ConfirmLink) { LinkScreen.Key(41); return; }
		if (Kind == EKind::GameRulesDiscard) { RulesDiscard.Key(41); return; }
		if (Kind == EKind::ConfirmCommand) { CmdConfirm.Key(41); return; }
		FString EscClip = CmdClipboard;
		GameRules.Key(41, false, false, EscClip); // Vk 41 = Escape -> OnCancel (MCGameRulesScreen.cpp:558-562)
		CmdClipboard = EscClip;
		return;
	}
	if (K == EKind::Pause && Kind == EKind::LevelLoading) return;
	const EKind PrevKind = Kind;
	if (PrevKind == EKind::Friends && K != EKind::Friends) GMCMenuFriends.Leave();
	Kind = K;
	if (K == EKind::Friends) FriendsPrevKind = PrevKind == EKind::Pause ? EKind::Pause : EKind::None;
	if (K == EKind::Stats)
	{
		if (Conn) Conn->SendClientCommand(1);
		Stats.Open();
	}
	if (K == EKind::Options) Options.Open(FMCOptionsScreens::EPage::Main);
	if (K == EKind::DebugOptions) GMCDebugOptionsScreen.Open();
	if (K == EKind::EnvAttributes) GMCEnvAttributeScreen.Open();
	if (K == EKind::WorldOptions && Conn)
	{
		WorldOptions.OnRules = [this] { Open(EKind::GameRules); }; WorldOptions.OnLimits = [this] { OpenRestrictions(); }; WorldOptions.OnApply = [this](const FMCWorldSettings& Was, const FMCWorldSettings& Now) { if (Conn) MCOwnWorld::Apply(*Conn, Was, Now); };
		WorldOptions.Open(MCOwnWorld::Read(*Conn, WorldDifficulty, WorldDifficultyLocked || GMCHud.bHardcore), MCOwnWorld::IsHere(), GMCHud.bHardcore, Conn->PermLevel);
	}
	if (K == EKind::GameRules && Conn && PrevKind != EKind::GameRules)
	{
		// WOS:219
		GameRules.Open(true);
		FMCWriter GRq;
		MCGameRules_Request(GRq);
		Conn->SendPlayPacket(GMC_CLIENT_COMMAND_PACKET, GRq.Data);
		// onDone (IWGS:48-56): ServerboundSetGameRulePacket with the changed entries, only when any changed; then
		// closeAndApplyChanges (AGRS:121-123) -> exitCallback.accept(gameRules) = setScreen(worldOptionsScreen) (WOS:219).
		GameRules.OnDone = [this](const TMap<FString, FString>& Changed)
		{
			if (Changed.Num() && Conn)
			{
				FMCWriter GW;
				MCGameRules_Write(GW, Changed);
				Conn->SendPlayPacket(GMC_SET_GAME_RULE_PACKET, GW.Data);
			}
			Open(EKind::WorldOptions);
		};
		// onClose (IWGS:66-78): with pending changes a ConfirmScreen asks first (title/message IWGS:74) — confirmed ->
		// closeAndDiscardChanges (AGRS:117-119) -> exitCallback.accept(empty) = setScreen(worldOptionsScreen), else
		// setScreen(this) (IWGS:72) keeps the screen instance and its state.
		GameRules.OnCancel = [this]()
		{
			if (GameRules.HasPendingChanges())
			{
				RulesDiscard.Title = MCPlainText(MCLang(TEXT("editGamerule.inGame.discardChanges.title")));    // IWGS:74
				RulesDiscard.Message = MCPlainText(MCLang(TEXT("editGamerule.inGame.discardChanges.message"))); // IWGS:74
				RulesDiscard.Callback = [this](bool bYes)
				{
					if (bYes) Open(EKind::WorldOptions);          // confirmed: closeAndDiscardChanges -> exitCallback (IWGS:69-70)
					else Kind = EKind::GameRules;                 // setScreen(this): the same instance keeps its edits (IWGS:72)
				};
				RulesDiscard.Open(OptGuiW, OptGuiH);
				Kind = EKind::GameRulesDiscard;                   // setScreen(confirmScreen) (IWGS:68,74)
			}
			else Open(EKind::WorldOptions);                       // no changes: closeAndDiscardChanges directly (IWGS:75-77)
		};
	}
}

void FMCGameScreens::Close() { if (Kind == EKind::Friends) GMCMenuFriends.Leave(); Kind = EKind::None; GMCDebugOptionsScreen.bOpen = false; GMCEnvAttributeScreen.bOpen = false; }

bool GMCLevelLoadClientLoaded = false;

void FMCGameScreens::OpenLevelLoad(const EMCLoadingReason Reason)
{
	LevelLoad.Reason = Reason;
	LevelLoad.bHasProgress = false;    // hasProgress = serverStage != null (LLT:89-91); P has no server progress
	LevelLoad.SmoothedProgress = 0;    // a new screen starts at 0 (LLS:32)
	if (GMCBootState == EMCBootState::Joining && GMCBootOwnWorld)
	{
		LevelLoad.bHasProgress = GMCBootLoadingScreen.bHasProgress;
		LevelLoad.SmoothedProgress = GMCBootLoadingScreen.SmoothedProgress;
	}
	bLevelLoadWaitingServer = true;    // WaitingForServer (LLT:42-44)
	bLevelLoadWaitingChunks = false;
	bLevelLoadSectionReady = false;
	bLevelLoadReady = false;
	LevelLoadTimeoutMs = (int64)(FPlatformTime::Seconds() * 1000.0) + 30000; // timeoutAfter = now + CLIENT_WAIT_TIMEOUT_MS (LLT:22,43)
	Kind = EKind::LevelLoading;        // CPL:1554
}

void FMCGameScreens::LevelLoadPacketsReceived()
{
	if (bLevelLoadWaitingServer && Kind == EKind::LevelLoading)
	{
		bLevelLoadWaitingServer = false;
		bLevelLoadWaitingChunks = true; // WaitingForPlayerChunk (LLT:130-135)
	}
}

void FMCGameScreens::TickLevelLoad(const double NowMs)
{
	if (Kind != EKind::LevelLoading) return;
	if (LevelLoad.bHasProgress) LevelLoad.Tick(1.0F);
	if (!bLevelLoadSectionReady && Conn && Conn->GetWorld())
	{
		if (const UMCWorldManager* WM = Conn->GetWorld()->GetSubsystem<UMCWorldManager>(); WM && WM->GetMeshedChunkCount() > 0)
			bLevelLoadSectionReady = true; // playerSectionReady.set(true) (LLT:96)
	}
	if (!bLevelLoadReady)
	{
		if (bLevelLoadWaitingServer)
		{
			if (NowMs > (double)LevelLoadTimeoutMs) bLevelLoadReady = true; // card: the screen closes on its own after 30 s, never stays
		}
		else if (bLevelLoadWaitingChunks)
		{
			if (NowMs > (double)LevelLoadTimeoutMs) bLevelLoadReady = true;                       // now > timeoutAfter -> ready (LLT:120-122)
			else
			{
				const bool bOutside = GMCPlayer.Pos.Y < -64.0 || GMCPlayer.Pos.Y >= 320.0;        // level.isOutsideBuildHeight(cameraPos.getY()) (LLT:124)
				const bool bChecked = !bOutside && !GMCPlayer.bSpectator && !GMCPlayer.bDead;     // !player.isSpectator() && player.isAlive() (LLT:124-125)
				if (!bChecked || bLevelLoadSectionReady) bLevelLoadReady = true;                  // the ternary's true branch: ready without the section (LLT:124-125)
			}
		}
		if (bLevelLoadReady) LevelLoadReadyAtMs = (int64)NowMs;
	}
	// isLevelReady (LLT:52-54) with LEVEL_LOAD_CLOSE_DELAY_MS = 500 (LLT:23): the screen closes (CPL:2588-2592 nulls the tracker).
	if (bLevelLoadReady && (int64)NowMs >= LevelLoadReadyAtMs + 500)
	{
		if (!GMCLevelLoadClientLoaded && Conn && !MCEnter_Waits()) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; }
		Kind = EKind::None; if (Conn) MCEnter_Arrive(*Conn, GMCPlayer.Pos, GMCPlayer.Pos.Y + 1.62);
		GMCNarrator.SaySystemNow(MCLang(TEXT("narrator.ready_to_play")));
	}
}

// onGameRuleValuesUpdated (IWGS:88-107): the clientbound values feed the screen only while it is the open one;
// Values itself applies the first packet only (MCGameRulesScreen.cpp:196-220 bWaitingServer guard, IWGS:89-90).
void FMCGameScreens::GameRulesValues(const TMap<FString, FString>& FromServer)
{
	if (Kind == EKind::GameRules) GameRules.Values(FromServer);
}

void FMCGameScreens::OpenSocial()
{
	if (GMCHud.Toasts.SocialToastLive) GMCHud.Toasts.HideSocialInteractionsToast();
	MCDScreenOpenSocial(*this, EKind::None);
}

void FMCGameScreens::OpenForm(const TSharedRef<FMCBlockForm>& F) { Form = F; Kind = EKind::BlockForm; F->Sends = [this](int32 Packet, const TArray<uint8>& Body) { if (Conn) Conn->SendPlayPacket(Packet, Body); }; F->Opened(); }
void FMCGameScreens::OpenMinecartCommand(UMCConnection* C, int32 Eid)
{
	const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; if (!E) return;
	const FMCMetaValue* Cmd = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_COMMAND_NAME); const FMCMetaValue* Last = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_LAST_OUTPUT);
	Conn = C; OpenForm(MCForm_CommandCart(C, Eid, Cmd ? Cmd->Str : FString(), Last && Last->Rich ? MCTextString(*Last->Rich) : FString()));
}

static bool GMCLeaveNow = false; static FVector2D GMCLeaveAt = FVector2D::ZeroVector;
extern bool GMCPauseSilent; // MCUnrealPlayerController.cpp: F3 + Escape
void FMCGameScreens::Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My)
{
	const double NowMs = FPlatformTime::Seconds() * 1000.0;
	if (Conn && !GMCLevelLoadClientLoaded && !MCEnter_Waits() /* until then the server lets nothing hurt the player */ && Kind != EKind::LevelLoading && GMCPlayer.bValid && !bDisconnected) if (const UWorld* Lw = Conn->GetWorld()) if (const UMCWorldManager* Lm = Lw->GetSubsystem<UMCWorldManager>(); Lm && Lm->GetMeshedChunkCount() > 0) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; } // a portal shows no loading screen: the server hears of it as soon as the first land is there
	OptGuiW = W; OptGuiH = H; LastMx = Mx; LastMy = My;
	MCOwnWorld::Tick(Conn);
	if (GMCPauseSilent && Kind == EKind::None && !bDisconnected) L.Centered(MCPlainText(MCLang(TEXT("menu.paused"))), W / 2, 10, -1);
	if (bDisconnected)
	{
		if (Kind == EKind::Friends) Close(); // the overlay must not stay behind for the title screen
		const int32 OutFrom = L.Ops.Num(); const float Out = MCEnter_Out(); ON_SCOPE_EXIT { MCEnter_Fade(L, OutFrom, Out); }; // the way out goes on under the leave screen, which comes over it slowly
		MCPanorama_Draw(L, W, H); L.MenuBackground(W, H, false);
		if (Disconnect.bLeaving)
		{
			++Disconnect.LeaveFrames;
			const bool bLocal = Disconnect.bLeavingLocal;
			if (Disconnect.LeaveFrames >= 2 && Out >= 1.0f && (!bLocal || !MCMenu_OwnServerRunning())) // the port frees once the server has saved and ended (MCMainMenu.cpp:2116 pattern)
			{
				Disconnect.bLeaving = false; bDisconnected = false;
				GMCBootState = EMCBootState::Menu;
				GMCMenuScreen = Disconnect.bBackToServerList ? EMCMenuScreen::ServerList : EMCMenuScreen::Title;
			}
			else if (bLocal) GMCLeaveSavingScreen.Draw(L, W, H);
			else GMCLeaveProgressScreen.Draw(L, W, H, false);
			return;
		}
		Disconnect.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); return;
	}
	if (Kind == EKind::None && MCEnter_Hides()) // the rest of the loading screen melts away over the arrival
	{
		if (const float Bk = MCEnter_Back(); Bk > 0.0f) { const int32 N0 = L.Ops.Num(); LevelLoad.DrawBackground(L, W, H); MCEnter_Fade(L, N0, Bk); }
		if (const float Tx = MCEnter_Text(); Tx > 0.0f) { const int32 N0 = L.Ops.Num(); LevelLoad.Draw(L, W, H); MCEnter_Fade(L, N0, Tx); }
	}
	switch (Kind)
	{
	case EKind::Pause:
		if (MCEnter_Leaving()) { if (const float Pa = MCEnter_Pause(); Pa > 0.0f) { const int32 N0 = L.Ops.Num(); Pause.Layout(W, H); Pause.Draw(L, W, H, -1, -1, NowMs, [](const FString& Key2) { return MCLang(*Key2); }); MCEnter_Fade(L, N0, Pa); } if (MCEnter_Left()) { Pause.bKeyboardNav = true; GMCLeaveNow = true; Click(GMCLeaveAt.X, GMCLeaveAt.Y, 0, false); GMCLeaveNow = false; } break; } // the way out plays, then the button does its work
		Pause.Layout(W, H);
		Pause.Draw(L, W, H, (int32)Mx, (int32)My, NowMs, [](const FString& Key2) { return MCLang(*Key2); });
		if (GMCOptions.Get(TEXT("musicToast")) != 0.0 && GMCOptions.Get(TEXT("soundCategory_music")) * GMCOptions.Get(TEXT("soundCategory_master")) > 0.0) GMCHud.Toasts.DrawNowPlaying(L, true);
		break;
	case EKind::Stats:
		Stats.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::InBed:
		GMCHud.Chat.DrawScreen(L, W, H, NowMs);
		InBed.Layout(W, H);
		InBed.Draw(L, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::Options:
		if (!Options.DrawsOwnBackground()) L.MenuBackground(W, H);
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds)
		{
			KeyBinds.Layout(W, H);
			KeyBinds.Draw(L, (int32)Mx, (int32)My, NowMs);
		}
		else Options.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::Social:
		Social.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::DebugOptions:
		GMCDebugOptionsScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // the screen's render (MCDebugOptionsScreen.cpp:373-500): extractBlurredBackground (DOSC:81-84) — the debug overlay keeps drawing behind, then blur + menu background
		break;
	case EKind::EnvAttributes:
		GMCEnvAttributeScreen.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); // the screen's render: extractBlurredBackground (DEAOSS:78-81) — the debug overlay keeps drawing behind, then blur + menu background
		break;
	case EKind::WorldOptions:
		WorldOptions.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::GameRules:
		if (Conn && Conn->PermLevel < 2) { Open(EKind::WorldOptions); break; }
		GameRules.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::GameRulesDiscard:
		RulesDiscard.GuiW = W; RulesDiscard.GuiH = H; RulesDiscard.Draw(L, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::ConfirmLink:
		if (PopupPage.bOpen) { PopupPage.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); break; }
		if (LinkPage.bOpen) { LinkPage.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); break; }
		LinkScreen.GuiW = W; LinkScreen.GuiH = H; LinkScreen.Draw(L, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::ConfirmCommand:
		CmdConfirm.GuiW = W; CmdConfirm.GuiH = H; CmdConfirm.Draw(L, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::Restrictions:
		Restrictions.GuiW = W; Restrictions.GuiH = H; Restrictions.Draw(L, (int32)Mx, (int32)My, NowMs); // RestrictionsScreen, its own background included
		break;
	case EKind::Friends:
		if (FriendsClosed()) { if (Kind != EKind::None) Draw(L, W, H, Mx, My); return; }
		if (!GMCMenuFriends.CoversBackground())
		{
			if (FriendsPrevKind == EKind::Pause) { Pause.Layout(W, H); Pause.Draw(L, W, H, -1, -1, NowMs, [](const FString& Key2) { return MCLang(*Key2); }); L.Blur(W, H); }
			else L.MenuBackground(W, H);
		}
		GMCMenuFriends.Draw(L, W, H, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::BlockForm: Form->Draw(L, W, H, Mx, My, NowMs); break;
	case EKind::Dialog:
		Dialog.Draw(L, W, H, (int32)Mx, (int32)My, NowMs); break;
	case EKind::Waiting:
		Waiting.GuiW = W; Waiting.GuiH = H; Waiting.Draw(L, (int32)Mx, (int32)My, NowMs);
		break;
	case EKind::Win:
		Win.Draw((double)W, (double)H, L);
		break;
	case EKind::LevelLoading:
		TickLevelLoad(NowMs);
		if (const float Bk = MCEnter_Back(); Bk > 0.0f || !MCEnter_Hides()) { const int32 N0 = L.Ops.Num(); LevelLoad.DrawBackground(L, W, H); if (MCEnter_Hides()) MCEnter_Fade(L, N0, Bk); } // the menu melts into the way in
		LevelLoad.Draw(L, W, H);
		break;
	default: break;
	}
}

bool FMCGameScreens::Click(double Mx, double My, int32 Button, bool bShift)
{
	FMCPressSound PressSound(Button == 0);
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds)
		{
			const int32 RowX = OptGuiW / 2 - (150 + 8 + 150) / 2, FooterY = OptGuiH - 33 + (33 - 20) / 2;
			const bool bDone = Mx >= RowX + 158 && Mx < RowX + 308 && My >= FooterY && My < FooterY + 20;
			const bool bHit = KeyBinds.Click(Mx, My, Button);
			if (bHit && bDone) Options.Open(FMCOptionsScreens::EPage::Controls);
			return bHit;
		}
		if (Button != 0) return false;
		const bool bHit = Options.Click((int32)Mx, (int32)My);
		if (Options.bLeave) { Options.bLeave = false; Open(EKind::Pause); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); }
		return bHit;
	}
	if (Button != 0) return false;
	if (bDisconnected)
	{
		if (Disconnect.bLeaving) return false;
		if (const int32 Id = Disconnect.ReconfigSince < 0 ? Disconnect.ClickId(Mx, My) : -1; Id == 1) { OpenLinkConfirm(Disconnect.BugReportLink); return true; } else if (Id == 2) { FPlatformProcess::ExploreFolder(*Disconnect.ReportDir); return true; }
		const bool bHit = Disconnect.Click(Mx, My);
		if (bHit) { GMCLanShare.Stop(); if (Disconnect.ReconfigSince >= 0 && Conn) Conn->Disconnect(TEXT("left while reconfiguring")); Disconnect.ReconfigSince = -1; bDisconnected = false; GMCBootState = EMCBootState::Menu; if (Disconnect.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; }
		return bHit;
	}
	switch (Kind)
	{
	case EKind::Pause:
	{
		if (MCEnter_Leaving()) return true;
		const bool bByKey = Pause.bKeyboardNav; // the key path has played the sound (MCUnrealPlayerController.cpp)
		const int32 A = Pause.Click(Mx, My); if (bByKey) PressSound.bDone = true; else if (A != (int32)EMCPauseAction::None) MCUi_Click();
		if (A == (int32)EMCPauseAction::ReturnToGame) Close();                                                          // PS:103-106 setScreen(null) + grabMouse
		else if (A == (int32)EMCPauseAction::Advancements) { Close(); GMCHud.OpenAdvancements(); bAdvFromPause = true; } // PS:107,247-249 openScreenButton ->
		else if (A == (int32)EMCPauseAction::Stats) { Close(); Open(EKind::Stats); }                                     // PS:108 PS:108
		else if (A == (int32)EMCPauseAction::Disconnect)
		{
			if (GMCReportUi.AskDraft(true, true, [this, Mx, My] { Open(EKind::Pause); Pause.bKeyboardNav = true; Click(Mx, My, 0, false); }, [this] { Open(EKind::Pause); })) { MCDScreenOpenSocial(*this, EKind::Pause); return true; } // the draft is gone when the click comes again
			if (!GMCLeaveNow && Conn && MCEnter_Leave(*Conn, Conn->JoinGameSpawnDimension)) { GMCLeaveAt = FVector2D(Mx, My); return true; }
			Close();
			MCOwnWorld::Left();
			GMCLanShare.Stop();
			Disconnect.bLeaving = true; Disconnect.LeaveFrames = 0;
			Disconnect.bLeavingLocal = GMCServerPacks.ServerKey == MCOwnWorldKey() && MCMenu_OwnServerRunning();
			Disconnect.Title = MCPlainText(MCLang(TEXT("menu.savingLevel")));
			Disconnect.bBackToServerList = GMCServerPacks.ServerKey != MCOwnWorldKey();
			Disconnect.BackKey = Disconnect.bBackToServerList ? TEXT("gui.toMenu") : TEXT("gui.toTitle"); // DS:14,32 TO_SERVER_LIST / DS:15,60 TO_TITLE
			bDisconnected = true; // the leave screen replaces the screen; also keeps the controller's disconnect.lost drop (MCUnrealPlayerController.cpp:1240) away
			if (Conn) Conn->Disconnect(MCLang(TEXT("multiplayer.status.quitting")));
			if (Disconnect.bLeavingLocal) MCMenu_StopOwnServer();
			// GMCBootState stays Playing while the leave screen draws; Draw finishes the drop to the title / server list.
		}
		else if (A == (int32)EMCPauseAction::Options) { Close(); Open(EKind::Options); } // PS:152 openScreenButton(OPTIONS, ()
		else if (A == (int32)EMCPauseAction::PlayerReporting) { Close(); MCDScreenOpenSocial(*this, EKind::Pause); }  // PS:118-124 PS:118-124
		else if (A == (int32)EMCPauseAction::WorldOptions) { Close(); Open(EKind::WorldOptions); }                    // PS:153 openScreenButton(WORLD_OPTIONS, ()
		else if (A == (int32)EMCPauseAction::Friends) { GMCMenuFriends.OnClose = []() { GMCMenuFriends.bOpen = false; GMCGameScreens.FriendsClosed(); }; GMCMenuFriends.Open(); } // PS:110-116 confirmFriendsListEnabled -> FriendsOverlayScreen over this screen
		else if (A == (int32)EMCPauseAction::ReportBugs) OpenLinkTrusted(MCLinks::SnapshotBugs, false);
		else if (A == (int32)EMCPauseAction::SendFeedback) OpenLinkTrusted(MCLinks::ReleaseFeedback, false); // PS:138-146, a stable version
		return A != (int32)EMCPauseAction::None;
	}
	case EKind::Stats:
	{
		const bool bHit = Stats.Click(Mx, My);
		if (Stats.bClosed) Open(EKind::Pause);
		return bHit;
	}
	case EKind::InBed:
		return InBed.Click(Mx, My);
	case EKind::Social:
		return Social.Click(Mx, My, Button);
	case EKind::DebugOptions:
	{
		const bool bHit = GMCDebugOptionsScreen.Click(Mx, My, Button);
		if (!GMCDebugOptionsScreen.bOpen) Close();
		return bHit;
	}
	case EKind::EnvAttributes:
	{
		const bool bHit = GMCEnvAttributeScreen.Click(Mx, My, Button);
		if (!GMCEnvAttributeScreen.bOpen)
		{
			const EKind Parent = EnvAttrPrevKind;
			Close();
			if (Parent != EKind::None) Open(Parent);
		}
		return bHit;
	}
	case EKind::WorldOptions:
	{
		const bool bHit = WorldOptions.Click(Mx, My, bShift);
		if (WorldOptions.bClosed) Open(EKind::Pause); // onClose -> setScreen(lastScreen) = the pause screen (WOS:172-174, PS:153 passes this)
		return bHit;
	}
	case EKind::GameRules:
		return GameRules.Click(Mx, My); // mouseClicked (MCGameRulesScreen.cpp:501-551): Done/Cancel/rows/scrollbar; Done and Cancel run the OnDone/OnCancel lambdas set in Open
	case EKind::GameRulesDiscard:
		if (!RulesDiscard.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true;
	case EKind::Friends: { const bool bHit = GMCMenuFriends.Click(Mx, My, Button); FriendsClosed(); return bHit; }
	case EKind::Restrictions: return Restrictions.Click((int32)Mx, (int32)My);
	case EKind::ConfirmLink:
		if (PopupPage.bOpen) return PopupPage.Click((int32)Mx, (int32)My);
		if (LinkPage.bOpen) return LinkPage.Click((int32)Mx, (int32)My);
		if (!LinkScreen.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true;
	case EKind::ConfirmCommand:
		if (!CmdConfirm.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true;
	case EKind::BlockForm: { const bool bHit = Form->Click(Mx, My, bShift); if (Form->bDone) Close(); return bHit; }
	case EKind::Dialog:
		return Dialog.Click((int32)Mx, (int32)My, bShift);
	case EKind::Waiting:
		if (!Waiting.Click((int32)Mx, (int32)My)) return false; MCUi_Click(); return true;
	case EKind::Connect:
	{
		if (MCConnect_CancelButton(OptGuiW, OptGuiH).Hit(Mx, My))
		{
			if (Conn) Conn->Disconnect(MCLang(TEXT("connect.aborted")));
			GMCBootState = EMCBootState::Menu; bJoinFailed = false; // setScreen(parent): the menu is the parent screen, no reason page
			Kind = EKind::None;
		}
		return true;
	}
	default: return false;
	}
}

void FMCGameScreens::Drag(double Mx, double My, double DY)
{
	if (Kind == EKind::None && GMCDeathOpen) GMCReportUi.Drag(Mx, My, DY); // the question about a report that was begun lies over the death screen
	switch (Kind)
	{
	case EKind::Stats: Stats.Drag(My); break; case EKind::Social: Social.Drag(Mx, My, DY); break; case EKind::DebugOptions: GMCDebugOptionsScreen.Drag(My, DY); break; case EKind::EnvAttributes: GMCEnvAttributeScreen.Drag(My, DY); break; case EKind::GameRules: GameRules.Drag(My, DY); break; case EKind::WorldOptions: WorldOptions.Drag(My, DY); break;
	case EKind::BlockForm: Form->Drag(Mx); break; case EKind::Friends: GMCMenuFriends.Drag(Mx, My, DY); break; case EKind::Dialog: Dialog.Drag(Mx); break; case EKind::Options: if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) KeyBinds.Drag((int32)Mx, (int32)My, DY); else Options.Drag((int32)Mx, (int32)My, DY); break; default: break;
	}
}

void FMCGameScreens::Release() // every page lets go, also one that was closed while the button was down; only the open one may make a sound
{
	Stats.bScrolling = false; WorldOptions.Release(); Social.Release(); GMCDebugOptionsScreen.Release(); GMCEnvAttributeScreen.Release(); GameRules.Release(); KeyBinds.Release(); if (Kind == EKind::Options) Options.Release(); else Options.Letgo();
	if (Kind == EKind::Friends) GMCMenuFriends.Release(); else if (Kind == EKind::Dialog) Dialog.Release(); else if (Kind == EKind::BlockForm) Form->Release();
}

void FMCGameScreens::Wheel(double Delta)
{
	if (GMCDeathOpen && Kind == EKind::None) { GMCReportUi.Wheel(Delta); return; }
	if (Kind == EKind::Stats) Stats.Scroll(Delta);
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) KeyBinds.Wheel(Delta);
		else Options.Wheel(Delta);
	}
	if (Kind == EKind::Social) Social.Wheel(Delta);
	if (Kind == EKind::DebugOptions) GMCDebugOptionsScreen.Wheel(Delta);
	if (Kind == EKind::EnvAttributes) GMCEnvAttributeScreen.Wheel(Delta);
	if (Kind == EKind::WorldOptions) WorldOptions.Wheel(LastMx, LastMy, Delta);
	if (Kind == EKind::Friends) GMCMenuFriends.Wheel(Delta);
	if (Kind == EKind::Restrictions) Restrictions.Wheel(LastMx, LastMy, Delta); // the scrollable layout (RS:82)
	if (Kind == EKind::GameRules) GameRules.Wheel(Delta); // mouseScrolled on the rules list (ASA:28-35; MCGameRulesScreen.cpp:633-636)
	if (Kind == EKind::Dialog) Dialog.Wheel(LastMx, LastMy, Delta); // the scroll container under the mouse only (MCDialogInput.cpp:144-153)
	const int32 Step = Delta > 0 ? -1 : 1;
	if (Kind == EKind::BlockForm) Form->Wheel(LastMx, LastMy, Delta, MCOptions_WheelCycles());
}

bool FMCGameScreens::Char(TCHAR C)
{
	switch (Kind)
	{
	case EKind::Dialog: Dialog.Char(C); return true; // the focused dialog edit box (MCDialogInput.cpp:268-280)
	case EKind::Social: Social.Char(C); return true; // the search box while focused (SIS:247-252 area; FMCSocialScreen::Char)
	case EKind::DebugOptions: GMCDebugOptionsScreen.Char(C); return true;
	case EKind::EnvAttributes: GMCEnvAttributeScreen.Char(C); return true;
	case EKind::Friends: GMCMenuFriends.Char(C); return true;
	case EKind::GameRules: GameRules.Char(C); return true; // charTyped goes to the focused search / rule box (MCGameRulesScreen.cpp:616-629)
	case EKind::BlockForm: return Form->Char(C);
	case EKind::Options: Options.Char(C); return true;
	default: return false;
	}
}

bool FMCGameScreens::Key(FKey Key, bool bShift, bool bCtrl)
{
	if (Kind == EKind::InBed && Key == EKeys::Enter) { InBed.KeyEnter(); return true; }
	if (Kind == EKind::Friends)
	{
		const int32 V = MCMenuKey::Of(Key, bCtrl);
		if (!V || (V == 44 && GMCMenuFriends.TypingNow())) return false; // a space typed into a box arrives as a character
		const bool bReport = GMCMenuFriends.Reporting(), bUsed = GMCMenuFriends.Key(V, bShift, bCtrl); FriendsClosed(); return bUsed || !bReport; // the comment box of a report wants the characters
	}
	if (Kind == EKind::ConfirmLink || Kind == EKind::Restrictions || Kind == EKind::GameRulesDiscard || Kind == EKind::ConfirmCommand)
	{
		const int32 V = MCMenuKey::Of(Key);
		if (!V) return false; const EKind Was = Kind; const bool bOwnSound = Kind == EKind::Restrictions || (Kind == EKind::ConfirmLink && (LinkPage.bOpen || PopupPage.bOpen));
		if (Kind == EKind::ConfirmLink && PopupPage.bOpen) PopupPage.Key(V, bShift); else if (Kind == EKind::ConfirmLink && LinkPage.bOpen) LinkPage.Key(V, bShift); else if (Kind == EKind::Restrictions) Restrictions.Key(V, bShift); else if (Kind == EKind::ConfirmLink) LinkScreen.Key(V, bShift); else if (Kind == EKind::ConfirmCommand) CmdConfirm.Key(V, bShift); else RulesDiscard.Key(V, bShift);
		if (Kind != Was && !bOwnSound && (V == 40 || V == 44)) MCSoundManager::PlayUi();
		return true;
	}
	if (Kind == EKind::WorldOptions) { const int32 Vk = MCMenuKey::Of(Key, bCtrl); const bool bUsed = Vk && WorldOptions.Key(Vk, bShift, bCtrl); if (WorldOptions.bClosed) Open(EKind::Pause); return bUsed; }
	if (Kind == EKind::GameRules || Kind == EKind::DebugOptions || Kind == EKind::EnvAttributes) // the pages with a search box
	{
		const int32 Vk = MCMenuKey::Of(Key, bCtrl); if (!Vk) return false; enum { Copy = 99, Paste = 118, Cut = 120 }; if (Vk == Paste) FPlatformApplicationMisc::ClipboardPaste(CmdClipboard); if (Vk == Copy || Vk == Cut) CmdClipboard.Reset();
		const bool bUsed = Kind == EKind::GameRules ? GameRules.Key(Vk, bShift, bCtrl, CmdClipboard) : Kind == EKind::DebugOptions ? GMCDebugOptionsScreen.Key(Vk, bShift, bCtrl, CmdClipboard) : GMCEnvAttributeScreen.Key(Vk, bShift, bCtrl, CmdClipboard); if ((Vk == Copy || Vk == Cut) && CmdClipboard.Len()) FPlatformApplicationMisc::ClipboardCopy(*CmdClipboard);
		if (Kind == EKind::DebugOptions && !GMCDebugOptionsScreen.bOpen) Close(); else if (Kind == EKind::EnvAttributes && !GMCEnvAttributeScreen.bOpen) { const EKind Under = EnvAttrPrevKind; Close(); if (Under != EKind::None) Open(Under); } return bUsed;
	}
	if (Kind == EKind::Options)
	{
		if (Options.Page == FMCOptionsScreens::EPage::KeyBinds) return true; // the controller rebinds keys itself
		const bool bUsed = Options.KeyPress(Key, bShift, bCtrl);
		if (Options.bLeave) { Options.bLeave = false; Open(EKind::Pause); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); } // Done of the main page, as in Click
		return bUsed;
	}
	if (Kind == EKind::BlockForm) { const bool bUsed = Form->Key(Key, bShift, bCtrl, LastMx, LastMy); if (Form->bDone) Close(); return bUsed; }
	return false;
}

void FMCGameScreens::ShowDialog(FMCDialogData Dlg)
{
	const bool bWarns = Dialog.bWarns; if (!bWarns) { if (Kind != EKind::Dialog && Kind != EKind::Waiting) DialogPrevKind = Kind; Kind = EKind::Dialog; } bWarnCleared = false; Dialog.Open(MoveTemp(Dlg), Conn ? Conn->ServerLinks : TArray<FMCDialogButton>()); // the warning stays in front of the new one
	Dialog.RunCommand = [this](const FString& Command) { if (Conn && Conn->IsInPlay()) MCCommand_FromLink(Command, Conn); }; Dialog.OpenUrl = [this](const FString& Url) { OpenLinkConfirm(Url); }; Dialog.SendCustom = [this](const FString& Id, const FNbtTag* Tag) { if (!Conn) return; FMCWriter W; FMCAction::WriteCustom(W, Id, Tag); Conn->SendPlayPacket(Conn->IsInPlay() ? 0x44 : MC264::CFG_SB_CUSTOM_CLICK_ACTION, W.Data); };
	Dialog.OpenDialog = [this](const FNbtTag& Tag) { if (FMCDialogData Sub; FMCDialogData::Read(Tag, Conn ? &Conn->Registries : nullptr, Sub)) ShowDialog(MoveTemp(Sub)); }; Dialog.Leave = [this] { if (DialogPrevKind == EKind::None) Close(); else Open(DialogPrevKind); }; Dialog.Wait = [this] { Kind = EKind::Waiting; Waiting.Begin(); Waiting.Leave = Dialog.Leave; };
	Dialog.Disconnect = [this] { Close(); if (Conn) Conn->Disconnect(MCLang(TEXT("menu.custom_screen_info.disconnect"))); GMCBootState = EMCBootState::Menu; }; Dialog.Stays = [this] { if (bWarnCleared) { bWarnCleared = false; Dialog.Leave(); } }; // the server closed it while the warning was in front
}

void FMCGameScreens::ClearDialog()
{
	if (Dialog.bWarns) { bWarnCleared = true; return; }
	if (Kind == EKind::Dialog)
	{
		if (DialogPrevKind == EKind::None) Close();
		else Open(DialogPrevKind);
	}
}

void FMCGameScreens::OpenLinkConfirm(const FString& Url)
{
	if (GMCOptions.Get(TEXT("chatLinks")) <= 0.5) return;
	if (!Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase) && !Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)) return; // only http and https
	const EKind Prev = Kind;
	if (GMCOptions.Get(TEXT("chatLinksPrompt")) <= 0.5)
	{
		FPlatformProcess::LaunchURL(*Url, nullptr, nullptr);
		return;
	}
	LinkPrevKind = Prev;
	LinkPage.bOpen = false; LinkScreen.Title = LinkScreen.Message = FMCRichText();
	LinkScreen.Open(OptGuiW, OptGuiH, Url, false); LinkScreen.Title = MCPlainText(MCLang(TEXT("chat.link.confirm"))); LinkScreen.Message = MCPlainText(Url);
	auto Back = [this]() { if (LinkPrevKind == EKind::None) Close(); else Open(LinkPrevKind); };
	LinkScreen.OnOpen = [this, Url, Back]() { FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); Back(); };
	LinkScreen.OnCopy = Back;
	LinkScreen.OnNo = Back;
	Kind = EKind::ConfirmLink;
}

void FMCGameScreens::OpenLinkTrusted(const FString& Url, bool bPrivacy)
{
	if (Kind != EKind::ConfirmLink) LinkPrevKind = Kind;
	LinkPage.OnClose = [this]() { Kind = LinkPrevKind; }; // setScreen(parentScreen): the same screen instance keeps its state
	LinkPage.Open(Url, bPrivacy); Kind = EKind::ConfirmLink;
}

void FMCGameScreens::OpenDemoIntro()
{
	const auto Key = [](const TCHAR* Name) { const FMCKeyMapping* K = GMCOptions.FindKey(Name); return K ? MCKey_Say(K->Key) : FString(); };
	const auto Fill = [](const TCHAR* Text, const TArray<FString>& Args) { FString S = MCLang(Text); for (int32 I = 0; I < Args.Num(); ++I) S.ReplaceInline(*FString::Printf(TEXT("%%%d$s"), I + 1), *Args[I], ESearchCase::CaseSensitive); return S; };
	FMCPopupPage& P = PopupPage; P = FMCPopupPage(); P.Title = MCPlainText(MCLang(TEXT("demo.help.title")));
	P.Messages.Add(MCPlainText(Fill(TEXT("demo.help.movementShort"), { Key(TEXT("key.forward")), Key(TEXT("key.left")), Key(TEXT("key.back")), Key(TEXT("key.right")) }) + TEXT("\n") + MCLang(TEXT("demo.help.movementMouse"))
		+ TEXT("\n") + Fill(TEXT("demo.help.jump"), { Key(TEXT("key.jump")) }) + TEXT("\n") + Fill(TEXT("demo.help.inventory"), { Key(TEXT("key.inventory")) })));
	P.Messages.Add(MCPlainText(MCLang(TEXT("demo.help.fullWrapped"))));
	P.OnClose = [this] { PopupPage.bOpen = false; Close(); };
	P.Choices.Add({ MCPlainText(MCLang(TEXT("demo.help.buy"))), [this] { PopupPage.bOpen = false; Kind = EKind::None; OpenLinkTrusted(MCLinks::BuyJava, false); } }); // confirmLinkNow(null, ...): the game follows it
	P.Choices.Add({ MCPlainText(MCLang(TEXT("demo.help.later"))), P.OnClose });
	P.bOpen = true; LinkPage.bOpen = false; Kind = EKind::ConfirmLink;
}

bool FMCGameScreens::FriendsClosed()
{
	if (Kind != EKind::Friends || GMCMenuFriends.bOpen) return false;
	if (FriendsPrevKind == EKind::None) Close(); else Kind = FriendsPrevKind; return true;
}

void FMCGameScreens::OpenRestrictions()
{
	FMCRestrictionsScreen& R = Restrictions; R.Open((int32)GMCOptions.Get(TEXT("chatVisibility")), GMCServerPacks.ServerKey != MCOwnWorldKey() && !GMCSocial.Flags.bChatAllowed, GMCSocial.Flags.bChatFriendsOnly);
	R.Back = [this]() { MCUi_Click(); Kind = EKind::WorldOptions; };                       // setScreen(previousScreen) (RS:112-114): the same world options with their pending values
	R.OpenSettings = [this]() { MCUi_Click(); OpenLinkTrusted(MCLinks::PrivacySettings, true); }; // RS:86
	R.Go = [this](FMCRestrictionsScreen::EGo To)
	{
		MCUi_Click(); if (To == FMCRestrictionsScreen::EGo::Account) { Kind = EKind::WorldOptions; OpenLinkTrusted(MCLinks::AccountSettings, false); return; } // GO_TO_ACCOUNT, its parent is the previous screen
		Open(EKind::Options); Options.Open(FMCOptionsScreens::EPage::Chat);
		Options.LeaveTo = [this]() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); Kind = EKind::WorldOptions; };
	};
	R.GuiW = OptGuiW; R.GuiH = OptGuiH; Kind = EKind::Restrictions;
}

void FMCGameScreens::OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection)
{
	const EKind Prev = Kind; // currentScreen = gui.screen() (CPL:2520)
	CmdConfirmPrevKind = Prev;
	CmdConfirmBookWasOpen = GMCHud.Book.bOpen; GMCHud.Book.bOpen = false;
	CmdConfirmChatWasOpen = GMCChatOpen;
	CmdConfirmChatText = GMCChatOpen ? GMCHud.Chat.Box.Value : FString();
	if (GMCChatOpen) MCMenu_CloseChat(); // the chat edit line hides (MCMainMenu.cpp:2497)
	CmdConfirm.Title = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.title"))); // COMMAND_SEND_CONFIRM_TITLE (CPL:356)
	FMCRichText Msg;
	const FString Text = MCLang(*MessageKey);
	const int32 Percent = Text.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Percent == INDEX_NONE) Msg = MCPlainText(Text);
	else
	{
		FMCTextRun Pre; Pre.Text = Text.Left(Percent); Msg.Add(Pre);
		FMCTextRun CmdRun; CmdRun.Text = Command; CmdRun.bHasColor = true; CmdRun.Color = -171; Msg.Add(CmdRun); // 0xFFFFFF55 ChatFormatting.YELLOW (same ARGB convention as MCHC_Red, MCHudChat.cpp:92)
		FMCTextRun Post; Post.Text = Text.RightChop(Percent + 2); Msg.Add(Post);
	}
	CmdConfirm.Message = MoveTemp(Msg);
	auto Back = [this]()
	{
		Close();
		if (CmdConfirmPrevKind != EKind::None) Open(CmdConfirmPrevKind);
		if (CmdConfirmBookWasOpen) GMCHud.Book.bOpen = true;
		if (CmdConfirmChatWasOpen) MCMenu_OpenChat(CmdConfirmChatText); // the chat screen is the open one again (MCMainMenu.cpp:2492-2496)
	};
	auto Send = [this, Command, Connection, Back](bool bYes) // yes -> onAccept.run() (CPL:2525-2527), no -> setScreen(currentScreen) (CPL:2528-2530)
	{
		if (bYes) CmdConfirmBookWasOpen = false; // screenAfterCommand null
		if (bYes && Connection) Connection->SendChatCommand(Command, true); // CPL:2542
		Back();                                           // setScreen(screenAfterCommand) (CPL:2543): the clicked screen stays the open one
	};
	CmdConfirm.Open(OptGuiW, OptGuiH); // size + default labels first: Open overwrites YesText/NoText (MCConfirmScreens.cpp:77-78)
	if (bSignature && bCanOpenChatScreen)
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.suggest_command"))); // BUTTON_SUGGEST_COMMAND (CPL:358)
		CmdConfirm.Callback = [this, Command, Back](bool bYes)
		{
			if (bYes) { CmdConfirmBookWasOpen = false; MCMenu_OpenChat(TEXT("/") + Command); }
			Back();
		};
	}
	else if (bSignature)
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("chat.copy")));
		CmdConfirm.Callback = [this, Command, Back](bool bYes)
		{
			if (bYes) { CmdConfirmBookWasOpen = false; FPlatformApplicationMisc::ClipboardCopy(*(TEXT("/") + Command)); } // yes -> keyboardHandler.setClipboard("/" + command) (CPL:2555)
			Back(); // setScreen(screenAfterCommand) (CPL:2556); no -> setScreen(currentScreen) (CPL:2528-2530)
		};
	}
	else
	{
		CmdConfirm.YesText = MCPlainText(MCLang(TEXT("multiplayer.confirm_command.run_command"))); // BUTTON_RUN_COMMAND (CPL:357)
		CmdConfirm.Callback = Send; // yes -> send + setScreen(screenAfterCommand) (CPL:2541-2544), no -> setScreen(currentScreen)
	}
	CmdConfirm.NoText = MCPlainText(MCLang(Prev != EKind::None || CmdConfirmBookWasOpen || CmdConfirmChatWasOpen ? TEXT("gui.back") : TEXT("gui.cancel")));
	Kind = EKind::ConfirmCommand; // gui.setScreen(confirmScreen) (CPL:2521-2523)
}

void FMCGameScreens::OpenWin()
{
	const FString DataDir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data");
	Win.Open(true, DataDir / TEXT("texts/end.txt"), DataDir / TEXT("texts/credits.json"), DataDir / TEXT("texts/postcredits.txt"),
		Conn ? Conn->GetUsername() : FString());
	bWinOpen = true;
	Kind = EKind::Win;
}

void FMCGameScreens::FinishWin()
{
	if (Conn) Conn->SendClientCommand(0);
	bWinOpen = false;
	Close();
}

static FAutoConsoleCommand MCTestWinCmd(TEXT("mc.test.win"), TEXT("mc.test.win - opens the end poem"), FConsoleCommandDelegate::CreateLambda([] { GMCGameScreens.OpenWin(); }));
