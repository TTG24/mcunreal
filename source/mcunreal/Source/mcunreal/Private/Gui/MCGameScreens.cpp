#include "Gui/MCGameScreens.h"
#include "Net/MCShadow.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Gui/MCChat.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "MCUnreal.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCGameRulePackets.h"
#include "Net/MCLanShare.h"
#include "Net/MCOwnServer.h"
#include "Net/MCServerPacks.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "Render/MCEnter.h"
#include "Sound/MCSoundManager.h"
#include "World/MCWorldManager.h"

using S = FMCGameScreens; using EKind = S::EKind;
FMCGameScreens GMCGameScreens; bool GMCLevelLoadClientLoaded = false;   // the server knows that this player sees the world
extern bool GMCPauseSilent;                                             // Player/MCUnrealPlayerController.cpp: paused without a page
static FMCGenericMessageScreen SavingPage; static FMCProgressScreen LeavingPage; static bool bLeaveNow = false; static FVector2D LeaveAt = FVector2D::ZeroVector;
enum : int32 { VkEnter = 40, VkEscape = 41, VkSpace = 44, VkCopy = 99, VkPaste = 118, VkCut = 120 }; enum : int32 { AskRespawn = 0, AskStats = 1 };

static FString Said(const FString& Key) { return MCLang(*Key); } static FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
static bool LandIsThere(const UMCConnection* C) { const UWorld* W = C ? C->GetWorld() : nullptr; const UMCWorldManager* M = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; return M && M->GetMeshedChunkCount() > 0; }
template<typename F> static void Faded(FMCGuiList& L, float Much, F Draw) { if (Much <= 0) return; const int32 From = L.Ops.Num(); Draw(); MCEnter_Fade(L, From, Much); }

// ---- the table of pages ----

struct FPicture { FMCGuiList& L; int32 W, H, X, Y; double Mx, My, Ms; };
struct FMCPageTable
{
	struct FRow { void (*Draw)(S&, const FPicture&) = nullptr; bool (*Click)(S&, double X, double Y, bool bShift) = nullptr; void (*Drag)(S&, double X, double Y, double Dy) = nullptr; void (*Wheel)(S&, double By) = nullptr; bool (*Key)(S&, const FKey& K, bool bShift, bool bCtrl) = nullptr; bool (*Char)(S&, TCHAR C) = nullptr; };
	FRow Rows[(int32)EKind::Num]; FRow& Of(EKind K) { return Rows[(int32)K]; } static FMCPageTable& Get() { static FMCPageTable T; return T; }

	static bool Binds(const S& P) { return P.Options.Page == FMCOptionsScreens::EPage::KeyBinds; }
	static bool Sounds(bool bHit) { if (bHit) MCUi_Click(); return bHit; }
	template<typename F> static bool Question(S& P, const FKey& K, bool bShift, bool bOwnSound, F Give) { const int32 V = MCMenuKey::Of(K); if (!V) return false; const EKind Was = P.Kind; Give(V, bShift); if (P.Kind != Was && !bOwnSound && (V == VkEnter || V == VkSpace)) MCSoundManager::PlayUi(); return true; }
	template<typename F> static bool Searched(S& P, const FKey& K, bool bShift, bool bCtrl, F Give) // a page with a box for words: it takes from the clipboard and gives to it
	{
		const int32 V = MCMenuKey::Of(K, bCtrl); if (!V) return false; const bool bTakes = V == VkCopy || V == VkCut; if (V == VkPaste) FPlatformApplicationMisc::ClipboardPaste(P.Clipboard); if (bTakes) P.Clipboard.Reset(); const bool bUsed = Give(V, bShift, bCtrl, P.Clipboard); if (bTakes && P.Clipboard.Len()) FPlatformApplicationMisc::ClipboardCopy(*P.Clipboard); return bUsed;
	}
	static bool AfterDebug(S& P, bool bHit) { if (!GMCDebugOptionsScreen.bOpen) P.Close(); return bHit; } static bool AfterAttributes(S& P, bool bHit) { if (!GMCEnvAttributeScreen.bOpen) P.Return(P.UnderAttributes); return bHit; } static bool AfterWorld(S& P, bool bHit) { if (P.WorldOptions.bClosed) P.Open(EKind::Pause); return bHit; } static bool AfterForm(S& P, bool bHit) { if (P.Form->bDone) P.Close(); return bHit; } static bool AfterOptions(S& P, bool bHit) { if (P.Options.bLeave) P.LeaveOptions(); return bHit; }

	FMCPageTable()
	{
		Of(EKind::Pause) = { [](S& P, const FPicture& F)
		{
			P.Pause.Layout(F.W, F.H); if (!MCEnter_Leaving()) { P.Pause.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms, Said); if (GMCOptions.Get(TEXT("musicToast")) != 0 && GMCOptions.Get(TEXT("soundCategory_music")) * GMCOptions.Get(TEXT("soundCategory_master")) > 0) GMCHud.Toasts.DrawNowPlaying(F.L, true); return; }
			Faded(F.L, MCEnter_Pause(), [&] { P.Pause.Draw(F.L, F.W, F.H, -1, -1, F.Ms, Said); }); if (!MCEnter_Left()) return; P.Pause.bKeyboardNav = true; bLeaveNow = true; P.Click(LeaveAt.X, LeaveAt.Y, 0, false); bLeaveNow = false; // the way out has played, now the button does its work
		}, [](S& P, double X, double Y, bool) { return MCEnter_Leaving(); } };
		Of(EKind::Stats) = { [](S& P, const FPicture& F) { P.Stats.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { const bool bHit = P.Stats.Click(X, Y); if (P.Stats.bClosed) P.Open(EKind::Pause); return bHit; }, [](S& P, double, double Y, double) { P.Stats.Drag(Y); }, [](S& P, double By) { P.Stats.Scroll(By); } };
		Of(EKind::InBed) = { [](S& P, const FPicture& F) { GMCHud.Chat.DrawScreen(F.L, F.W, F.H, F.Ms); P.InBed.Layout(F.W, F.H); P.InBed.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return P.InBed.Click(X, Y); }, nullptr, nullptr, [](S& P, const FKey& K, bool, bool) { if (K != EKeys::Enter) return false; P.InBed.KeyEnter(); return true; } };
		Of(EKind::Options) = { [](S& P, const FPicture& F) { if (!P.Options.DrawsOwnBackground()) F.L.MenuBackground(F.W, F.H); if (!Binds(P)) { P.Options.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); return; } P.KeyBinds.Layout(F.W, F.H); P.KeyBinds.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return AfterOptions(P, P.Options.Click((int32)X, (int32)Y)); },
			[](S& P, double X, double Y, double Dy) { if (Binds(P)) P.KeyBinds.Drag((int32)X, (int32)Y, Dy); else P.Options.Drag((int32)X, (int32)Y, Dy); }, [](S& P, double By) { if (Binds(P)) P.KeyBinds.Wheel(By); else P.Options.Wheel(By); }, [](S& P, const FKey& K, bool bShift, bool bCtrl) { return Binds(P) || AfterOptions(P, P.Options.KeyPress(K, bShift, bCtrl)); }, [](S& P, TCHAR C) { P.Options.Char(C); return true; } }; // the controller gives a key its new meaning itself
		Of(EKind::Social) = { [](S& P, const FPicture& F) { P.Social.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return P.Social.Click(X, Y, 0); }, [](S& P, double X, double Y, double Dy) { P.Social.Drag(X, Y, Dy); }, [](S& P, double By) { P.Social.Wheel(By); }, nullptr, [](S& P, TCHAR C) { P.Social.Char(C); return true; } };
		Of(EKind::DebugOptions) = { [](S&, const FPicture& F) { GMCDebugOptionsScreen.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return AfterDebug(P, GMCDebugOptionsScreen.Click(X, Y, 0)); }, [](S&, double, double Y, double Dy) { GMCDebugOptionsScreen.Drag(Y, Dy); }, [](S&, double By) { GMCDebugOptionsScreen.Wheel(By); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { return AfterDebug(P, Searched(P, K, bShift, bCtrl, [](int32 V, bool A, bool B, FString& C) { return GMCDebugOptionsScreen.Key(V, A, B, C); })); }, [](S&, TCHAR C) { GMCDebugOptionsScreen.Char(C); return true; } };
		Of(EKind::EnvAttributes) = { [](S&, const FPicture& F) { GMCEnvAttributeScreen.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return AfterAttributes(P, GMCEnvAttributeScreen.Click(X, Y, 0)); }, [](S&, double, double Y, double Dy) { GMCEnvAttributeScreen.Drag(Y, Dy); }, [](S&, double By) { GMCEnvAttributeScreen.Wheel(By); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { return AfterAttributes(P, Searched(P, K, bShift, bCtrl, [](int32 V, bool A, bool B, FString& C) { return GMCEnvAttributeScreen.Key(V, A, B, C); })); }, [](S&, TCHAR C) { GMCEnvAttributeScreen.Char(C); return true; } };
		Of(EKind::WorldOptions) = { [](S& P, const FPicture& F) { P.WorldOptions.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool bShift) { return AfterWorld(P, P.WorldOptions.Click(X, Y, bShift)); }, [](S& P, double, double Y, double Dy) { P.WorldOptions.Drag(Y, Dy); }, [](S& P, double By) { P.WorldOptions.Wheel(P.LastMx, P.LastMy, By); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { const int32 V = MCMenuKey::Of(K, bCtrl); return AfterWorld(P, V && P.WorldOptions.Key(V, bShift, bCtrl)); } };
		Of(EKind::GameRules) = { [](S& P, const FPicture& F) { if (P.Conn && P.Conn->PermLevel < 2) P.Open(EKind::WorldOptions); else P.GameRules.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return P.GameRules.Click(X, Y); }, [](S& P, double, double Y, double Dy) { P.GameRules.Drag(Y, Dy); }, [](S& P, double By) { P.GameRules.Wheel(By); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { return Searched(P, K, bShift, bCtrl, [&P](int32 V, bool A, bool B, FString& C) { return P.GameRules.Key(V, A, B, C); }); }, [](S& P, TCHAR C) { P.GameRules.Char(C); return true; } };
		Of(EKind::GameRulesDiscard) = { [](S& P, const FPicture& F) { P.RulesDiscard.GuiW = F.W; P.RulesDiscard.GuiH = F.H; P.RulesDiscard.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return Sounds(P.RulesDiscard.Click((int32)X, (int32)Y)); }, nullptr, nullptr, [](S& P, const FKey& K, bool bShift, bool) { return Question(P, K, bShift, false, [&P](int32 V, bool b) { P.RulesDiscard.Key(V, b); }); } };
		Of(EKind::ConfirmCommand) = { [](S& P, const FPicture& F) { P.CmdConfirm.GuiW = F.W; P.CmdConfirm.GuiH = F.H; P.CmdConfirm.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return Sounds(P.CmdConfirm.Click((int32)X, (int32)Y)); }, nullptr, nullptr, [](S& P, const FKey& K, bool bShift, bool) { return Question(P, K, bShift, false, [&P](int32 V, bool b) { P.CmdConfirm.Key(V, b); }); } };
		Of(EKind::ConfirmLink) = { [](S& P, const FPicture& F) { if (P.PopupPage.bOpen) P.PopupPage.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); else if (P.LinkPage.bOpen) P.LinkPage.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); else { P.LinkScreen.GuiW = F.W; P.LinkScreen.GuiH = F.H; P.LinkScreen.Draw(F.L, F.X, F.Y, F.Ms); } }, // one of three: the greeting of the demo, a link of the game, a link of somebody else
			[](S& P, double X, double Y, bool) { const int32 A = (int32)X, B = (int32)Y; return P.PopupPage.bOpen ? P.PopupPage.Click(A, B) : P.LinkPage.bOpen ? P.LinkPage.Click(A, B) : Sounds(P.LinkScreen.Click(A, B)); }, nullptr, nullptr, [](S& P, const FKey& K, bool bShift, bool) { return Question(P, K, bShift, P.PopupPage.bOpen || P.LinkPage.bOpen, [&P](int32 V, bool b) { if (P.PopupPage.bOpen) P.PopupPage.Key(V, b); else if (P.LinkPage.bOpen) P.LinkPage.Key(V, b); else P.LinkScreen.Key(V, b); }); } };
		Of(EKind::Restrictions) = { [](S& P, const FPicture& F) { P.Restrictions.GuiW = F.W; P.Restrictions.GuiH = F.H; P.Restrictions.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return P.Restrictions.Click((int32)X, (int32)Y); }, nullptr, [](S& P, double By) { P.Restrictions.Wheel(P.LastMx, P.LastMy, By); }, [](S& P, const FKey& K, bool bShift, bool) { return Question(P, K, bShift, true, [&P](int32 V, bool b) { P.Restrictions.Key(V, b); }); } };
		Of(EKind::Friends) = { [](S& P, const FPicture& F)
		{
			if (P.FriendsClosed()) { if (P.Kind != EKind::None) P.Draw(F.L, F.W, F.H, F.Mx, F.My); return; } if (!GMCMenuFriends.CoversBackground()) { if (P.UnderFriends == EKind::Pause) { P.Pause.Layout(F.W, F.H); P.Pause.Draw(F.L, F.W, F.H, -1, -1, F.Ms, Said); F.L.Blur(F.W, F.H); } else F.L.MenuBackground(F.W, F.H); } GMCMenuFriends.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms);
		}, [](S& P, double X, double Y, bool) { const bool bHit = GMCMenuFriends.Click(X, Y, 0); P.FriendsClosed(); return bHit; }, [](S&, double X, double Y, double Dy) { GMCMenuFriends.Drag(X, Y, Dy); }, [](S&, double By) { GMCMenuFriends.Wheel(By); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { const int32 V = MCMenuKey::Of(K, bCtrl); if (!V || (V == VkSpace && GMCMenuFriends.TypingNow())) return false; const bool bWrites = GMCMenuFriends.Reporting(), bUsed = GMCMenuFriends.Key(V, bShift, bCtrl); P.FriendsClosed(); return bUsed || !bWrites; }, [](S&, TCHAR C) { GMCMenuFriends.Char(C); return true; } }; // what a box does not use comes back as a letter
		Of(EKind::BlockForm) = { [](S& P, const FPicture& F) { P.Form->Draw(F.L, F.W, F.H, F.Mx, F.My, F.Ms); }, [](S& P, double X, double Y, bool bShift) { return AfterForm(P, P.Form->Click(X, Y, bShift)); }, [](S& P, double X, double, double) { P.Form->Drag(X); }, [](S& P, double By) { P.Form->Wheel(P.LastMx, P.LastMy, By, MCOptions_WheelCycles()); },
			[](S& P, const FKey& K, bool bShift, bool bCtrl) { return AfterForm(P, P.Form->Key(K, bShift, bCtrl, P.LastMx, P.LastMy)); }, [](S& P, TCHAR C) { return P.Form->Char(C); } };
		Of(EKind::ModPage) = { [](S&, const FPicture& F) { MCShadow_Draw(F.L); }, [](S&, double, double, bool) { return true; }, nullptr, [](S&, double By) { MCShadow_Wheel(By); }, nullptr, [](S&, TCHAR C) { MCShadow_Type(C); return true; } }; // drawn and moved by the mod itself
		Of(EKind::Dialog) = { [](S& P, const FPicture& F) { P.Dialog.Draw(F.L, F.W, F.H, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool bShift) { return P.Dialog.Click((int32)X, (int32)Y, bShift); }, [](S& P, double X, double, double) { P.Dialog.Drag(X); }, [](S& P, double By) { P.Dialog.Wheel(P.LastMx, P.LastMy, By); }, nullptr, [](S& P, TCHAR C) { P.Dialog.Char(C); return true; } };
		Of(EKind::Waiting) = { [](S& P, const FPicture& F) { P.Waiting.GuiW = F.W; P.Waiting.GuiH = F.H; P.Waiting.Draw(F.L, F.X, F.Y, F.Ms); }, [](S& P, double X, double Y, bool) { return Sounds(P.Waiting.Click((int32)X, (int32)Y)); } };
		Of(EKind::Win).Draw = [](S& P, const FPicture& F) { P.Win.Draw(F.W, F.H, F.L); };
		Of(EKind::Connect).Click = [](S& P, double X, double Y, bool) { if (!MCConnect_CancelButton(P.OptGuiW, P.OptGuiH).Hit(X, Y)) return true; if (P.Conn) P.Conn->Disconnect(MCLang(TEXT("connect.aborted"))); GMCBootState = EMCBootState::Menu; P.bJoinFailed = false; P.Kind = EKind::None; return true; };
		Of(EKind::LevelLoading).Draw = [](S& P, const FPicture& F) { P.TickArrival(F.Ms); const auto Back = [&] { P.LevelLoad.DrawBackground(F.L, F.W, F.H); }; if (MCEnter_Hides()) Faded(F.L, MCEnter_Back(), Back); else Back(); P.LevelLoad.Draw(F.L, F.W, F.H); }; // the menu melts into the way in
	}
};

// ---- mouse and keys ----

bool S::Click(double Mx, double My, int32 Button, bool bShift)
{
	FMCPressSound Sound(Button == 0); if (Kind == EKind::Options && FMCPageTable::Binds(*this)) { const int32 X = OptGuiW / 2 + 4, Y = OptGuiH - 27; const bool bDone = Mx >= X && Mx < X + 150 && My >= Y && My < Y + 20, bHit = KeyBinds.Click(Mx, My, Button); if (bHit && bDone) Options.Open(FMCOptionsScreens::EPage::Controls); return bHit; } // there every button of the mouse can be given a meaning
	if (Button) return false; if (bDisconnected && Kind != EKind::Options) return ClickGone(Mx, My); if (Kind == EKind::Pause && !MCEnter_Leaving()) return PausePressed(Mx, My, Sound); const auto Do = FMCPageTable::Get().Of(Kind).Click; return Do && Do(*this, Mx, My, bShift);
}
void S::Drag(double Mx, double My, double DY) { if (Kind == EKind::None && GMCDeathOpen) GMCReportUi.Drag(Mx, My, DY); if (const auto Do = FMCPageTable::Get().Of(Kind).Drag) Do(*this, Mx, My, DY); }
void S::Wheel(double By) { if (Kind == EKind::None && GMCDeathOpen) GMCReportUi.Wheel(By); if (const auto Do = FMCPageTable::Get().Of(Kind).Wheel) Do(*this, By); }
bool S::Key(FKey K, bool bShift, bool bCtrl) { const auto Do = FMCPageTable::Get().Of(Kind).Key; return Do && Do(*this, K, bShift, bCtrl); }
bool S::Char(TCHAR C) { const auto Do = FMCPageTable::Get().Of(Kind).Char; return Do && Do(*this, C); }
void S::Release() // every page lets go, also one that was closed while the button was down; only the open one may make a sound
{
	Stats.bScrolling = false; WorldOptions.Release(); Social.Release(); GMCDebugOptionsScreen.Release(); GMCEnvAttributeScreen.Release(); GameRules.Release(); KeyBinds.Release(); if (Kind == EKind::Options) Options.Release(); else Options.Letgo(); if (Kind == EKind::Friends) GMCMenuFriends.Release(); else if (Kind == EKind::Dialog) Dialog.Release(); else if (Kind == EKind::BlockForm) Form->Release();
}

// ---- drawing ----

void S::Draw(FMCGuiList& L, int32 W, int32 H, double Mx, double My)
{
	const double Now = FPlatformTime::Seconds() * 1000; OptGuiW = W; OptGuiH = H; LastMx = Mx; LastMy = My; TellLoaded(); if (bDisconnected) { DrawGone(L, W, H, Mx, My, Now); return; }
	if (Kind == EKind::None) { if (GMCPauseSilent) L.Centered(Say(TEXT("menu.paused")), W / 2, 10, -1); if (MCEnter_Hides()) { Faded(L, MCEnter_Back(), [&] { LevelLoad.DrawBackground(L, W, H); }); Faded(L, MCEnter_Text(), [&] { LevelLoad.Draw(L, W, H); }); } return; } // the rest of the loading page melts away over the arrival
	if (const auto Do = FMCPageTable::Get().Of(Kind).Draw) Do(*this, { L, W, H, (int32)Mx, (int32)My, Mx, My, Now });
}

// ---- opening and closing ----

void S::Close() { if (Kind == EKind::Friends) GMCMenuFriends.Leave(); Kind = EKind::None; GMCDebugOptionsScreen.bOpen = GMCEnvAttributeScreen.bOpen = false; }
void S::Escape() // the key Escape on a page that does more than close
{
	switch (Kind)
	{
	case EKind::Friends: GMCMenuFriends.Key(VkEscape, false, false); FriendsClosed(); break; case EKind::Restrictions: Restrictions.Key(VkEscape); break; case EKind::ConfirmCommand: CmdConfirm.Key(VkEscape); break; case EKind::GameRulesDiscard: RulesDiscard.Key(VkEscape); break; case EKind::GameRules: GameRules.Key(VkEscape, false, false, Clipboard); break;
	case EKind::ConfirmLink: if (PopupPage.bOpen) PopupPage.Key(VkEscape, false); else if (LinkPage.bOpen) LinkPage.Key(VkEscape, false); else LinkScreen.Key(VkEscape); break; default: break;
	}
}
void S::Open(EKind K)
{
	if (K == EKind::Pause) { MCMenu_CloseChat(); static const TSet<EKind> Answers = { EKind::Restrictions, EKind::ConfirmLink, EKind::ConfirmCommand, EKind::GameRules, EKind::GameRulesDiscard, EKind::LevelLoading }; if (Answers.Contains(Kind) || (Kind == EKind::Friends && GMCMenuFriends.bOpen)) { Escape(); return; } }
	const EKind Was = Kind; if (Was == EKind::Friends && K != Was) GMCMenuFriends.Leave(); Kind = K; if (K == EKind::EnvAttributes) UnderAttributes = Was == K ? EKind::None : Was;
	switch (K)
	{
	case EKind::Friends: UnderFriends = Was == EKind::Pause ? Was : EKind::None; break; case EKind::Stats: if (Conn) Conn->SendClientCommand(AskStats); Stats.Open(); break; case EKind::Options: Options.Open(FMCOptionsScreens::EPage::Main); break; case EKind::DebugOptions: GMCDebugOptionsScreen.Open(); break; case EKind::EnvAttributes: GMCEnvAttributeScreen.Open(); break;
	case EKind::GameRules: if (Conn && Was != K) OpenRules(); break;
	case EKind::WorldOptions: if (!Conn) break; WorldOptions.OnRules = [this] { Open(EKind::GameRules); }; WorldOptions.OnLimits = [this] { OpenRestrictions(); }; WorldOptions.OnApply = [this](const FMCWorldSettings& Before, const FMCWorldSettings& Now) { if (Conn) MCOwnWorld::Apply(*Conn, Before, Now); }; WorldOptions.Open(MCOwnWorld::Read(*Conn, WorldDifficulty, WorldDifficultyLocked || GMCHud.bHardcore), MCOwnWorld::IsHere(), GMCHud.bHardcore, Conn->PermLevel); break;
	default: break;
	}
}
void S::OpenRules() // the values come from the server; what was changed goes back to it, after a question if one leaves without saving
{
	GameRules.Open(true); FMCWriter Ask; MCGameRules_Request(Ask); Conn->SendPlayPacket(GMC_CLIENT_COMMAND_PACKET, Ask.Data); GameRules.OnDone = [this](const TMap<FString, FString>& Changed) { if (Changed.Num() && Conn) { FMCWriter W; MCGameRules_Write(W, Changed); Conn->SendPlayPacket(GMC_SET_GAME_RULE_PACKET, W.Data); } Open(EKind::WorldOptions); };
	GameRules.OnCancel = [this] { if (!GameRules.HasPendingChanges()) { Open(EKind::WorldOptions); return; } RulesDiscard.Title = Say(TEXT("editGamerule.inGame.discardChanges.title")); RulesDiscard.Message = Say(TEXT("editGamerule.inGame.discardChanges.message")); RulesDiscard.Callback = [this](bool bYes) { if (bYes) Open(EKind::WorldOptions); else Kind = EKind::GameRules; }; RulesDiscard.Open(OptGuiW, OptGuiH); Kind = EKind::GameRulesDiscard; };
}
void S::GameRulesValues(const TMap<FString, FString>& FromServer) { if (Kind == EKind::GameRules) GameRules.Values(FromServer); }
static void KeepOptions() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCApplyMcOptions(); }
void S::LeaveOptions() { Options.bLeave = false; Open(EKind::Pause); KeepOptions(); }
void S::OpenSocialOver(EKind Under) { Social.LocalId = Conn ? Conn->GetProfileId() : FGuid(); Social.OnClose = [this, Under] { if (Under == EKind::None) Close(); else Open(Under); }; Social.Open(); Kind = EKind::Social; } // LocalId: nobody can block themselves
void S::OpenSocial() { if (GMCHud.Toasts.SocialToastLive) GMCHud.Toasts.HideSocialInteractionsToast(); OpenSocialOver(EKind::None); }
bool S::FriendsClosed() { if (Kind != EKind::Friends || GMCMenuFriends.bOpen) return false; if (UnderFriends == EKind::None) Close(); else Kind = UnderFriends; return true; }
void S::OpenForm(const TSharedRef<FMCBlockForm>& F) { Form = F; Kind = EKind::BlockForm; F->Sends = [this](int32 Packet, const TArray<uint8>& Body) { if (Conn) Conn->SendPlayPacket(Packet, Body); }; F->Opened(); }
void S::OpenMinecartCommand(UMCConnection* C, int32 Eid) { const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; if (!E) return; const FMCMetaValue *Does = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_COMMAND_NAME), *Last = E->Metadata.Find(MCKey::MinecartCommandBlock::DATA_ID_LAST_OUTPUT); Conn = C; OpenForm(MCForm_CommandCart(C, Eid, Does ? Does->Str : FString(), Last && Last->Rich ? MCTextString(*Last->Rich) : FString())); }
void S::OpenRestrictions() // why chat does not work, and the ways to change it
{
	FMCRestrictionsScreen& R = Restrictions; R.Open((int32)GMCOptions.Get(TEXT("chatVisibility")), GMCServerPacks.ServerKey != MCOwnWorldKey() && !GMCSocial.Flags.bChatAllowed, GMCSocial.Flags.bChatFriendsOnly); R.Back = [this] { MCUi_Click(); Kind = EKind::WorldOptions; }; R.OpenSettings = [this] { MCUi_Click(); OpenLinkTrusted(MCLinks::PrivacySettings, true); };
	R.Go = [this](FMCRestrictionsScreen::EGo To) { MCUi_Click(); if (To == FMCRestrictionsScreen::EGo::Account) { Kind = EKind::WorldOptions; OpenLinkTrusted(MCLinks::AccountSettings, false); return; } Open(EKind::Options); Options.Open(FMCOptionsScreens::EPage::Chat); Options.LeaveTo = [this] { KeepOptions(); Kind = EKind::WorldOptions; }; }; R.GuiW = OptGuiW; R.GuiH = OptGuiH; Kind = EKind::Restrictions;
}

// ---- links and commands in texts ----

void S::OpenLinkConfirm(const FString& Url)
{
	if (GMCOptions.Get(TEXT("chatLinks")) <= 0.5 || !(Url.StartsWith(TEXT("http://")) || Url.StartsWith(TEXT("https://")))) return; const auto Go = [Url] { FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); }; if (GMCOptions.Get(TEXT("chatLinksPrompt")) <= 0.5) { Go(); return; }
	UnderLink = Kind; LinkPage.bOpen = false; LinkScreen.Open(OptGuiW, OptGuiH, Url, false); LinkScreen.Title = Say(TEXT("chat.link.confirm")); LinkScreen.Message = MCPlainText(Url); const auto Back = [this] { Return(UnderLink); }; LinkScreen.OnOpen = [Go, Back] { Go(); Back(); }; LinkScreen.OnCopy = LinkScreen.OnNo = Back; Kind = EKind::ConfirmLink;
}
void S::OpenLinkTrusted(const FString& Url, bool bPrivacy) { if (Kind != EKind::ConfirmLink) UnderLink = Kind; LinkPage.OnClose = [this] { Kind = UnderLink; }; LinkPage.Open(Url, bPrivacy); Kind = EKind::ConfirmLink; }
void S::OpenCommandConfirm(const FString& Command, const FString& MessageKey, bool bSignature, bool bCanOpenChatScreen, UMCConnection* Connection)
{
	UnderCommand = Kind; Asked.bBook = GMCHud.Book.bOpen; Asked.bChat = GMCChatOpen; Asked.Text = GMCChatOpen ? GMCHud.Chat.Box.Value : FString(); GMCHud.Book.bOpen = false; if (GMCChatOpen) MCMenu_CloseChat();
	FString Before = MCLang(*MessageKey), After; const bool bNames = Before.Split(TEXT("%s"), &Before, &After, ESearchCase::CaseSensitive); FMCRichText Text = MCPlainText(Before); if (bNames) { FMCTextRun Name; Name.Text = Command; Name.bHasColor = true; Name.Color = (int32)0xFFFFFF55; Text.Add(Name); FMCTextRun Rest; Rest.Text = After; Text.Add(Rest); }
	CmdConfirm.Title = Say(TEXT("multiplayer.confirm_command.title")); CmdConfirm.Message = Text; CmdConfirm.Open(OptGuiW, OptGuiH); const TCHAR* Yes = !bSignature ? TEXT("multiplayer.confirm_command.run_command") : bCanOpenChatScreen ? TEXT("multiplayer.confirm_command.suggest_command") : TEXT("chat.copy"); // one that has to be signed only the player can send
	CmdConfirm.YesText = Say(Yes); CmdConfirm.NoText = Say(UnderCommand != EKind::None || Asked.bBook || Asked.bChat ? TEXT("gui.back") : TEXT("gui.cancel"));
	CmdConfirm.Callback = [this, Command, Connection, bSignature, bCanOpenChatScreen](bool bYes)
	{
		if (bYes) { Asked.bBook = false; const FString Typed = TEXT("/") + Command; if (!bSignature) { if (Connection) Connection->SendChatCommand(Command, true); } else if (bCanOpenChatScreen) MCMenu_OpenChat(Typed); else FPlatformApplicationMisc::ClipboardCopy(*Typed); } Return(UnderCommand); if (Asked.bBook) GMCHud.Book.bOpen = true; if (Asked.bChat) MCMenu_OpenChat(Asked.Text);
	};
	Kind = EKind::ConfirmCommand;
}

// ---- dialogs of the server ----

void S::ShowDialog(FMCDialogData Dlg)
{
	if (!Dialog.bWarns) { if (Kind != EKind::Dialog && Kind != EKind::Waiting) UnderDialog = Kind; Kind = EKind::Dialog; } bWarnCleared = false; Dialog.Open(MoveTemp(Dlg), Conn ? Conn->ServerLinks : TArray<FMCDialogButton>()); // a warning stays in front of the new one
	Dialog.RunCommand = [this](const FString& Command) { if (Conn && Conn->IsInPlay()) MCCommand_FromLink(Command, Conn); }; Dialog.OpenUrl = [this](const FString& Url) { OpenLinkConfirm(Url); }; Dialog.SendCustom = [this](const FString& Id, const FNbtTag* Tag) { if (!Conn) return; FMCWriter W; FMCAction::WriteCustom(W, Id, Tag); Conn->SendPlayPacket(Conn->IsInPlay() ? 0x44 : MCWire::SetupOut::DialogClick, W.Data); };
	Dialog.OpenDialog = [this](const FNbtTag& Tag) { if (FMCDialogData Sub; FMCDialogData::Read(Tag, Conn ? &Conn->Registries : nullptr, Sub)) ShowDialog(MoveTemp(Sub)); }; Dialog.Leave = [this] { if (UnderDialog == EKind::None) Close(); else Open(UnderDialog); }; Dialog.Wait = [this] { Kind = EKind::Waiting; Waiting.Begin(); Waiting.Leave = Dialog.Leave; };
	Dialog.Disconnect = [this] { Close(); if (Conn) Conn->Disconnect(MCLang(TEXT("menu.custom_screen_info.disconnect"))); GMCBootState = EMCBootState::Menu; }; Dialog.Stays = [this] { if (bWarnCleared) { bWarnCleared = false; Dialog.Leave(); } };
}
void S::ClearDialog() { if (Dialog.bWarns) bWarnCleared = true; else if (Kind == EKind::Dialog) { if (UnderDialog == EKind::None) Close(); else Open(UnderDialog); } }

void S::OpenDemoIntro()
{
	const auto Fill = [](const TCHAR* Text, std::initializer_list<const TCHAR*> Keys) { FString T = MCLang(Text); int32 N = 0; for (const TCHAR* Name : Keys) { const FMCKeyMapping* K = GMCOptions.FindKey(Name); T.ReplaceInline(*FString::Printf(TEXT("%%%d$s"), ++N), *(K ? MCKey_Say(K->Key) : FString()), ESearchCase::CaseSensitive); } return T + TEXT("\n"); };
	FMCPopupPage& P = PopupPage; P = FMCPopupPage(); P.Title = Say(TEXT("demo.help.title")); P.Messages = { MCPlainText((Fill(TEXT("demo.help.movementShort"), { TEXT("key.forward"), TEXT("key.left"), TEXT("key.back"), TEXT("key.right") }) + Fill(TEXT("demo.help.movementMouse"), {}) + Fill(TEXT("demo.help.jump"), { TEXT("key.jump") }) + Fill(TEXT("demo.help.inventory"), { TEXT("key.inventory") })).LeftChop(1)), Say(TEXT("demo.help.fullWrapped")) };
	P.OnClose = [this] { PopupPage.bOpen = false; Close(); }; P.Choices.Add({ Say(TEXT("demo.help.buy")), [this] { PopupPage.bOpen = false; Kind = EKind::None; OpenLinkTrusted(MCLinks::BuyJava, false); } }); P.Choices.Add({ Say(TEXT("demo.help.later")), P.OnClose }); P.bOpen = true; LinkPage.bOpen = false; Kind = EKind::ConfirmLink;
}

// ---- the end of the story ----

void S::OpenWin() { const FString Texts = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/texts"); Win.Open(true, Texts / TEXT("end.txt"), Texts / TEXT("credits.json"), Texts / TEXT("postcredits.txt"), Conn ? Conn->GetUsername() : FString()); bWinOpen = true; Kind = EKind::Win; }
void S::FinishWin() { if (Conn) Conn->SendClientCommand(AskRespawn); bWinOpen = false; Close(); }

// ---- arriving ----

void S::OpenLevelLoad(EMCLoadingReason Reason) // an own world that was starting goes on with its bar
{
	const bool bGoesOn = GMCBootState == EMCBootState::Joining && GMCBootOwnWorld; LevelLoad.Reason = Reason; LevelLoad.bHasProgress = bGoesOn && GMCBootLoadingScreen.bHasProgress; LevelLoad.SmoothedProgress = bGoesOn ? GMCBootLoadingScreen.SmoothedProgress : 0; Arrival = {}; Arrival.Until = FPlatformTime::Seconds() * 1000 + 30000; Kind = EKind::LevelLoading;
}
void S::LevelLoadPacketsReceived() { if (Kind == EKind::LevelLoading) Arrival.bComes = true; }
void S::TickArrival(double Now) // the page stays until there is land to stand on, at most half a minute, and half a second more
{
	if (LevelLoad.bHasProgress) LevelLoad.Tick(1); Arrival.bLand |= LandIsThere(Conn); if (Arrival.ReadyAt < 0) { const double Y = GMCPlayer.Pos.Y; const bool bNeedsLand = Y >= -64 && Y < 320 && !GMCPlayer.bSpectator && !GMCPlayer.bDead; if (Now > Arrival.Until || (Arrival.bComes && (Arrival.bLand || !bNeedsLand))) Arrival.ReadyAt = Now; }
	if (Arrival.ReadyAt < 0 || Now < Arrival.ReadyAt + 500) return; if (!GMCLevelLoadClientLoaded && Conn && !MCEnter_Waits()) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; } Kind = EKind::None; if (Conn) MCEnter_Arrive(*Conn, GMCPlayer.Pos, GMCPlayer.Pos.Y + 1.62); GMCNarrator.SaySystemNow(MCLang(TEXT("narrator.ready_to_play")));
}
void S::TellLoaded() { if (!GMCLevelLoadClientLoaded && Conn && Kind != EKind::LevelLoading && !bDisconnected && GMCPlayer.bValid && !MCEnter_Waits() && LandIsThere(Conn)) { Conn->SendPlayerLoaded(); GMCLevelLoadClientLoaded = true; } } // a portal shows no page: the server hears of it as soon as the first land is there; until then it lets nothing hurt the player

// ---- leaving ----

bool S::PausePressed(double Mx, double My, FMCPressSound& Sound)
{
	using A = EMCPauseAction; const bool bByKey = Pause.bKeyboardNav; const A Did = (A)Pause.Click(Mx, My); const bool bPressed = Did != A::None; if (bByKey) Sound.bDone = true; else if (bPressed) MCUi_Click(); // with the keyboard the sound has been played already
	switch (Did)
	{
	case A::ReturnToGame: Close(); break; case A::Mods: Close(); MCShadow_OpenList(); break; case A::Advancements: Close(); GMCHud.OpenAdvancements(); bAdvFromPause = true; break; case A::Stats: Close(); Open(EKind::Stats); break; case A::Options: Close(); Open(EKind::Options); break; case A::WorldOptions: Close(); Open(EKind::WorldOptions); break; case A::PlayerReporting: Close(); OpenSocialOver(EKind::Pause); break;
	case A::Friends: GMCMenuFriends.OnClose = [] { GMCMenuFriends.bOpen = false; GMCGameScreens.FriendsClosed(); }; GMCMenuFriends.Open(); break; case A::ReportBugs: OpenLinkTrusted(MCLinks::SnapshotBugs, false); break; case A::SendFeedback: OpenLinkTrusted(MCLinks::ReleaseFeedback, false); break; case A::Disconnect: LeaveWorld(Mx, My); break; default: break;
	}
	return bPressed;
}
void S::LeaveWorld(double Mx, double My)
{
	if (GMCReportUi.AskDraft(true, true, [this, Mx, My] { Open(EKind::Pause); Pause.bKeyboardNav = true; Click(Mx, My, 0, false); }, [this] { Open(EKind::Pause); })) { OpenSocialOver(EKind::Pause); return; } // a report that was begun: first what becomes of it; when the click comes again it is gone
	if (!bLeaveNow && Conn && MCEnter_Leave(*Conn, Conn->JoinGameSpawnDimension)) { LeaveAt = FVector2D(Mx, My); return; } const bool bOwn = GMCServerPacks.ServerKey == MCOwnWorldKey(); Close(); GMCLanShare.Stop();
	FMCDisconnectScreen& D = Disconnect; D.bLeaving = true; D.LeaveFrames = 0; D.bLeavingLocal = bOwn && MCMenu_OwnServerRunning(); D.Title = Say(TEXT("menu.savingLevel")); D.bBackToServerList = !bOwn; D.BackKey = bOwn ? TEXT("gui.toTitle") : TEXT("gui.toMenu"); bDisconnected = true; if (Conn) Conn->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); if (D.bLeavingLocal) MCMenu_StopOwnServer(); // DrawGone does the rest
}
void S::DrawGone(FMCGuiList& L, int32 W, int32 H, double Mx, double My, double Now)
{
	if (Kind == EKind::Friends) Close(); const int32 From = L.Ops.Num(); const float Out = MCEnter_Out(); ON_SCOPE_EXIT { MCEnter_Fade(L, From, Out); }; MCPanorama_Draw(L, W, H); L.MenuBackground(W, H, false); FMCDisconnectScreen& D = Disconnect; if (!D.bLeaving) { D.Draw(L, W, H, (int32)Mx, (int32)My, Now); return; } // the way out goes on under this page, which comes over it slowly
	if (++D.LeaveFrames >= 2 && Out >= 1 && !(D.bLeavingLocal && MCMenu_OwnServerRunning())) { D.bLeaving = bDisconnected = false; GMCBootState = EMCBootState::Menu; GMCMenuScreen = D.bBackToServerList ? EMCMenuScreen::ServerList : EMCMenuScreen::Title; } else if (D.bLeavingLocal) SavingPage.Draw(L, W, H); else LeavingPage.Draw(L, W, H, false); // an own world is saved first
}
bool S::ClickGone(double Mx, double My)
{
	FMCDisconnectScreen& D = Disconnect; if (D.bLeaving) return false; enum { ReportBug = 1, ShowFolder = 2 }; const int32 Id = D.ReconfigSince < 0 ? D.ClickId(Mx, My) : -1; if (Id == ReportBug) { OpenLinkConfirm(D.BugReportLink); return true; } if (Id == ShowFolder) { FPlatformProcess::ExploreFolder(*D.ReportDir); return true; } if (!D.Click(Mx, My)) return false;
	GMCLanShare.Stop(); if (D.ReconfigSince >= 0 && Conn) Conn->Disconnect(TEXT("left while reconfiguring")); D.ReconfigSince = -1; bDisconnected = false; GMCBootState = EMCBootState::Menu; if (D.bBackToServerList) GMCMenuScreen = EMCMenuScreen::ServerList; return true;
}

static FAutoConsoleCommand MCTestWinCmd(TEXT("mc.test.win"), TEXT("mc.test.win - opens the end poem"), FConsoleCommandDelegate::CreateLambda([] { GMCGameScreens.OpenWin(); }));
