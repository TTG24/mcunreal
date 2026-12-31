#include "Gui/MCMainMenu.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Gui/MCChat.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPanorama.h"
#include "Gui/MCQuickPlay.h"
#include "Gui/MCRealms.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCScreen.h"
#include "Gui/MCStartNotices.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWorldRepair.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCPackAtlas.h"
#include "Net/MCServerPacks.h"
#include "Player/MCDebugKeys.h"
#include "Player/MCKeyNames.h"
#include "Player/MCOptions.h"
#include "Player/MCUnrealPlayerController.h"
#include "Sound/MCSoundManager.h"
#include "Widgets/SLeafWidget.h"

EMCMenuScreen GMCMenuScreen = EMCMenuScreen::Title; UMCConnection* GMCMenuConnection = nullptr; FMCOptionsScreens GMCMenuOptions; FMCKeyBindsScreen GMCMenuKeyBinds; FMCFriendsScreen GMCMenuFriends; FMCDisconnectScreen GMCMenuDisconnect; FMCLoadingOverlay GMCMenuLoading;
bool GMCMenuOptionsOpen = false, GMCMenuWarningOpen = false, GMCMenuCodeOfConductOpen = false, GMCMenuDisconnectOpen = false, GMCChatOpen = false; FString GMCConnectStatusKey = TEXT("connect.connecting"); void MCToggleFriendsKey();
namespace
{
FMCTitleScreen Title; FMCLongNotice Warning, Rules; FMCGenericMessageScreen WaitPage; TFunction<void()> WaitThen; int32 WaitSeen = 0; double WaitSince = 0; bool bQuickPlayWaits = false, bFromTitle = false; int32 LastW = 427, LastH = 240; // bFromTitle: the options were opened at a page, and leaving that one leaves them
using EPage = FMCOptionsScreens::EPage; bool InMenu() { return GMCBootState == EMCBootState::Menu; } bool Joining() { return GMCBootState == EMCBootState::Joining; } bool At(EMCMenuScreen S) { return InMenu() && GMCMenuScreen == S; } bool Dark() { return GMCOptions.Get(TEXT("darkMojangStudiosBackground")) != 0; }
void SaveOptions() { GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); } void OpenOptions(EPage P) { bFromTitle = P != EPage::Main; GMCMenuOptionsOpen = true; GMCMenuOptions.Open(P); } void CloseOptions() { GMCMenuOptions.bLeave = GMCMenuOptionsOpen = bFromTitle = false; SaveOptions(); MCApplyMcOptions(); }

// ---- the pile of pages
struct FView { int32 W, H, Mx, My; double NowMs; }; struct FPress { FKey Key; int32 Vk; bool bShift, bCtrl; };
struct FPage
{
	TFunction<bool()> Open; TFunction<void(FMCGuiList&, const FView&)> Draw; TFunction<void(int32, int32, int32, bool)> Click; TFunction<bool(const FPress&)> Key; TFunction<void(TCHAR)> Char; TFunction<void(double, double, double)> Wheel; TFunction<void(double, double, double, double)> Drag; TFunction<void()> Release; bool bAnyButton = false, bLogo = false, bTitle = false; // Key: false: somebody else may use it; bAnyButton: not only the left one; bLogo: may lie under the logo at the start
};
FString Clip; template <typename F> auto WithClip(int32 Vk, F Do) { enum { Copy = 99, Paste = 118, Cut = 120 }; if (Vk == Paste) FPlatformApplicationMisc::ClipboardPaste(Clip); else if (Vk == Copy || Vk == Cut) Clip.Reset(); Do(); if ((Vk == Copy || Vk == Cut) && Clip.Len()) FPlatformApplicationMisc::ClipboardCopy(*Clip); }
template <typename T> FPage Of(TFunction<bool()> Open, T& S, bool bBack = false) // a page of any kind: it is asked which of the usual functions it has
{
	FPage P; P.Open = MoveTemp(Open);
	P.Draw = [&S, bBack](FMCGuiList& L, const FView& V)
	{
		if (bBack) L.MenuBackground(V.W, V.H, false); if constexpr (requires { S.Draw(L, V.W, V.H, V.Mx, V.My, V.NowMs); }) S.Draw(L, V.W, V.H, V.Mx, V.My, V.NowMs); else { if constexpr (requires { S.Layout(V.W, V.H); }) S.Layout(V.W, V.H); else if constexpr (requires { S.GuiW = V.W; }) { S.GuiW = V.W; S.GuiH = V.H; } if constexpr (requires { S.bInWorld = false; }) S.bInWorld = false; if constexpr (requires { S.Draw(L, V.Mx, V.My, V.NowMs); }) S.Draw(L, V.Mx, V.My, V.NowMs); else S.Draw(L, V.W, V.H); }
		if constexpr (requires { S.Tooltip.Num(); }) if (S.Tooltip.Num()) MCTooltip_Draw(L, V.W, V.H, V.Mx, V.My, S.Tooltip);
	};
	P.Click = [&S](int32 X, int32 Y, int32 Button, bool) { if constexpr (requires { S.Click((double)X, (double)Y, true); } && std::is_base_of_v<FMCFormPage, T>) S.Click(X, Y, FMCBoxInput::Shift()); else if constexpr (requires { S.Click(X, Y); }) S.Click(X, Y); };
	P.Key = [&S](const FPress& K) { if constexpr (requires { S.Key(K.Vk, K.bShift, K.bCtrl, Clip); }) WithClip(K.Vk, [&] { S.Key(K.Vk, K.bShift, K.bCtrl, Clip); }); else if constexpr (requires { S.Key(K.Vk, K.bShift, K.bCtrl); }) S.Key(K.Vk, K.bShift, K.bCtrl); else if constexpr (requires { S.Key(K.Vk, K.bShift); }) S.Key(K.Vk, K.bShift); else if constexpr (requires { S.Key(K.Vk); }) S.Key(K.Vk); return true; };
	if constexpr (requires(TCHAR C) { S.Char(C); }) P.Char = [&S](TCHAR C) { S.Char(C); }; if constexpr (requires { S.Wheel(1.0, 1.0, 1.0); }) P.Wheel = [&S](double X, double Y, double By) { S.Wheel(X, Y, By); }; else if constexpr (requires { S.Wheel(1.0); }) P.Wheel = [&S](double, double, double By) { S.Wheel(By); };
	if constexpr (requires { S.Drag(1.0, 1.0, 1.0); }) P.Drag = [&S](double X, double Y, double, double By) { S.Drag(X, Y, By); }; else if constexpr (requires { S.Drag(1, 1, 1.0); }) P.Drag = [&S](double X, double Y, double, double By) { S.Drag((int32)X, (int32)Y, By); }; else if constexpr (requires { S.Drag(1.0, 1.0); }) P.Drag = [&S](double, double Y, double, double By) { S.Drag(Y, By); }; if constexpr (requires { S.Release(); }) P.Release = [&S] { S.Release(); }; return P;
}
FPage Service(bool (*Open)(), void (*Draw)(FMCGuiList&, int32, int32, int32, int32, double), TFunction<void(int32, int32, int32)> Click, TFunction<void(const FPress&)> Key) { FPage P; P.Open = [Open] { return InMenu() && Open(); }; P.Draw = [Draw](FMCGuiList& L, const FView& V) { Draw(L, V.W, V.H, V.Mx, V.My, V.NowMs); }; P.Click = [Click](int32 X, int32 Y, int32 Button, bool) { Click(X, Y, Button); }; P.Key = [Key](const FPress& K) { Key(K); return true; }; P.bLogo = true; return P; }

void TitleDo(EMCTitleAction A)
{
	using E = EMCTitleAction; if ((A == E::Multiplayer || A == E::Realms) && MCStartNotices_MultiplayerDisabledKey().Len()) return; if (A != E::None) MCUi_Click(); switch (A)
	{
	case E::Singleplayer: GMCMenuWorldScreen.Open(); GMCMenuWorldScreen.Selected = -1; MCMenu_FillWorldList(); if (GMCMenuErrorOpen) break; if (GMCMenuWorldScreen.AllWorlds.Num()) GMCMenuScreen = EMCMenuScreen::WorldList; else MCWorldMenu_New(); break; case E::Realms: MCRealms_Open(); break;
	case E::Multiplayer: if (GMCOptions.Get(TEXT("skipMultiplayerWarning")) != 0) { MCMenu_EnterServerList(); break; } Warning.OpenWarning(); Warning.Answer = [](bool bYes, bool bNever) { GMCMenuWarningOpen = false; if (!bYes) return; if (bNever) { GMCOptions.Set(TEXT("skipMultiplayerWarning"), 1); SaveOptions(); } MCMenu_EnterServerList(); }; GMCMenuWarningOpen = true; break;
	case E::Friends: GMCMenuFriends.OnClose = [] { GMCMenuFriends.bOpen = false; }; GMCMenuFriends.Open(); break; case E::Options: OpenOptions(EPage::Main); break; case E::Language: OpenOptions(EPage::Language); break; case E::Accessibility: OpenOptions(EPage::Accessibility); break; case E::Copyright: OpenOptions(EPage::Credits); break;
	case E::Quit: { auto Stop = [] { MCWorldServer_Kill(); FPlatformMisc::RequestExit(false); }; if (!GMCReportUi.AskDraft(true, false, Stop, [] {})) Stop(); break; } default: break; // a report that was begun is asked about first
	}
}
void TitleDraw(FMCGuiList& L, const FView& V)
{
	Title.Draw(L, V.W, V.H, V.Mx, V.My, V.NowMs); if (Title.SplashText.Num()) MCGui_Splash(L, Title.SplashText, Title.SplashX, Title.SplashY, Title.SplashAngle, Title.SplashScale, FMath::Clamp((int32)(Title.SplashAlpha * 255), 0, 255) << 24); static double First = V.NowMs; if (V.NowMs - First >= 2000 && !GMCMenuLoading.Active()) MCRealms_DrawTitleIcons(L, V.W, V.H, V.NowMs); if (GMCBootStatus.Len()) L.Centered(MCPlainText(GMCBootStatus), V.W / 2, V.H / 4 + 172, -1);
	const FString Off = MCStartNotices_MultiplayerDisabledKey(); for (const FMCFocusItem& I : Title.Nav.Items) { using E = EMCTitleAction; const E A = (E)I.Payload; FMCButton B; B.Id = 1 + I.Payload; B.X = I.X; B.Y = I.Y; B.W = I.W; B.H = I.H; B.TooltipKey = A == E::Friends ? TEXT("gui.friends.open.tooltip") : A == E::Language ? TEXT("options.language.tooltip") : A == E::Accessibility ? TEXT("options.accessibility.tooltip") : A == E::Quit && MCReportUi_DraftMatters(false) ? TEXT("menu.disconnect.draft_report.tooltip") : TEXT(""); if (A == E::Multiplayer || A == E::Realms) B.TooltipKey = Off; if (B.TooltipKey.Len()) MCWidgetTooltip(L, B, V.Mx, V.My, V.NowMs, V.W, V.H); }
}
bool TitleKey(const FPress& K) { using namespace MCMenuKey; FMCFocusNav& N = Title.Nav; Title.bKeyboardNav = true; if (Tabs(K.Vk)) N.Tab(!K.bShift); else if (const int32 By = Way(K.Vk)) N.Arrow(By > 0 ? 1 : 0); else if (K.Vk == Left || K.Vk == Right) N.Arrow(K.Vk == Left ? 2 : 3); else if (Presses(K.Vk)) if (const int32 I = N.PressSelection(); I >= 0) TitleDo((EMCTitleAction)N.Items[I].Payload); return true; }
void KeyBindsClick(int32 X, int32 Y, int32 Button) { const bool bHit = GMCMenuKeyBinds.Click(X, Y, Button), bDone = X >= LastW / 2 + 4 && X < LastW / 2 + 154 && Y >= LastH - 27 && Y < LastH - 7; if (bHit && bDone) GMCMenuOptions.Open(EPage::Controls); }
void DisconnectClick(int32 X, int32 Y)
{
	switch (GMCMenuDisconnect.ClickId(X, Y)) { case FMCDisconnectScreen::Back: GMCMenuDisconnectOpen = false; MCUi_Click(); break; case FMCDisconnectScreen::Report: if (const FString& Url = GMCMenuDisconnect.BugReportLink; GMCOptions.Get(TEXT("chatLinks")) > 0.5 && (Url.StartsWith(TEXT("https://")) || Url.StartsWith(TEXT("http://")))) FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); break; case FMCDisconnectScreen::Folder: if (GMCMenuDisconnect.ReportDir.Len()) FPlatformProcess::ExploreFolder(*GMCMenuDisconnect.ReportDir); break; default: break; }
}
bool InGamePages() { return Joining() && GMCGameScreens.Kind != FMCGameScreens::EKind::None && GMCGameScreens.Kind != FMCGameScreens::EKind::Connect; }
const TArray<FPage>& Pages() // from the top of the pile to its bottom
{
	static const TArray<FPage> All = []
	{
		TArray<FPage> P; auto Add = [&P](FPage&& One) -> FPage& { return P.Add_GetRef(MoveTemp(One)); }; using N = FMCNewWorldPages; auto NewAt = [](N::EPage Of) { return [Of] { return At(EMCMenuScreen::CreateWorld) && GMCNewWorld.Page == Of; }; }; auto OnTitle = [](const bool& bFlag) { return [&bFlag] { return At(EMCMenuScreen::Title) && bFlag; }; };
		Add(Of([] { return GMCMenuOnboardingOpen; }, GMCMenuOnboarding)); Add(Of([] { return GMCMenuSafeModeFailedOpen; }, GMCMenuSafeModeFailed)); Add(Of([] { return GMCMenuErrorOpen; }, GMCMenuError)); Add(Of([] { return GMCMenuDatapackFailureOpen; }, GMCMenuDatapackFailure)); Add(Of([] { return GMCMenuOutOfMemoryOpen; }, GMCMenuOutOfMemory)); Add(Of([] { return GMCMenuCodeOfConductOpen; }, Rules));
		{ FPage& D = Add(Of([] { return InMenu() && GMCMenuDisconnectOpen; }, GMCMenuDisconnect, true)); D.Click = [](int32 X, int32 Y, int32, bool) { DisconnectClick(X, Y); }; D.Key = [](const FPress& K) { if (K.Vk == MCMenuKey::Enter || K.Vk == MCMenuKey::Space) { GMCMenuDisconnectOpen = false; MCUi_Click(); } return true; }; }
		{ FPage& W = Add(Of([] { return InMenu() && WaitThen; }, WaitPage)); auto Draw = W.Draw; W.Draw = [Draw](FMCGuiList& L, const FView& V) { Draw(L, V); ++WaitSeen; }; W.bLogo = true; } Add(Of(NewAt(N::Warning), GMCNewWorld.WarningPage)); Add(Of(NewAt(N::WarningMore), GMCNewWorld.WarningMorePage));
		Add(Service(&MCStartNotices_IsOpen, &MCStartNotices_Draw, [](int32 X, int32 Y, int32) { MCStartNotices_Click(X, Y); }, [](const FPress& K) { MCStartNotices_Key(K.Vk, K.bShift); }));
		{ FPage& R = Add(Of([] { return InMenu() && GMCReportUi.IsOpen(); }, GMCReportUi)); R.bAnyButton = R.bLogo = true; R.Click = [](int32 X, int32 Y, int32 Button, bool) { GMCReportUi.Click(X, Y, Button); }; R.Key = [](const FPress& K) { if (K.Vk != MCMenuKey::Space) GMCReportUi.Key(K.Vk, K.bShift, K.bCtrl); return true; }; } // the space bar comes as a character
		Add(Service(&MCWorldRepair_IsOpen, &MCWorldRepair_Draw, [](int32 X, int32 Y, int32) { MCWorldRepair_Click(X, Y); }, [](const FPress& K) { MCWorldRepair_Key(K.Vk, K.bShift, K.bCtrl); }));
		{ FPage& R = Add(Service(&MCRealms_IsOpen, &MCRealms_Draw, [](int32 X, int32 Y, int32 Button) { MCRealms_Click(X, Y, Button); }, [](const FPress& K) { MCRealms_Key(K.Vk, K.bShift, K.bCtrl); })); R.Open = &MCRealms_IsOpen; R.bAnyButton = true; R.bLogo = false; R.Char = &MCRealms_Char; R.Wheel = &MCRealms_Scroll; R.Drag = &MCRealms_Drag; }
		{ FPage& Q = P.AddDefaulted_GetRef(); Q.Open = [] { return InMenu() && bQuickPlayWaits && !GMCMenuOptionsOpen; }; Q.bLogo = true; } // the game was started for one world: nothing to press until it opens
		{ FPage& G = P.AddDefaulted_GetRef(); G.Open = &InGamePages; G.bAnyButton = true; G.Draw = [](FMCGuiList& L, const FView& V) { GMCGameScreens.Draw(L, V.W, V.H, V.Mx, V.My); }; G.Click = [](int32 X, int32 Y, int32 Button, bool) { GMCGameScreens.Click(X, Y, Button, false); }; G.Wheel = [](double, double, double By) { GMCGameScreens.Wheel(By); }; G.Drag = [](double X, double Y, double, double By) { GMCGameScreens.Drag(X, Y, By); }; }
		{ FPage& C = P.AddDefaulted_GetRef(); C.Open = [] { return Joining() && !GMCBootOwnWorld; }; C.Draw = [](FMCGuiList& L, const FView& V) { L.MenuBackground(V.W, V.H, false); MCConnect_Draw(L, V.W, V.H, GMCConnectStatusKey, V.NowMs); }; C.Click = [](int32 X, int32 Y, int32 Button, bool) { if (GMCGameScreens.Kind != FMCGameScreens::EKind::None) GMCGameScreens.Click(X, Y, Button, false); }; }
		{ FPage& B = P.AddDefaulted_GetRef(); B.Open = [] { return !InMenu(); }; B.Draw = [](FMCGuiList& L, const FView& V) { MCWorldServer_DrawLoading(L, V.W, V.H, V.NowMs); }; }
		{ FPage& F = Add(Of(OnTitle(GMCMenuFriends.bOpen), GMCMenuFriends, true)); F.bAnyButton = true; F.Click = [](int32 X, int32 Y, int32 Button, bool) { GMCMenuFriends.Click(X, Y, Button); }; F.Key = [](const FPress& K) { if (K.Vk != MCMenuKey::Space || !GMCMenuFriends.TypingNow()) GMCMenuFriends.Key(K.Vk, K.bShift, K.bCtrl); return true; }; } Add(Of(OnTitle(GMCMenuWarningOpen), Warning));
		{ FPage& K = Add(Of([] { return At(EMCMenuScreen::Title) && GMCMenuOptionsOpen && GMCMenuOptions.Page == EPage::KeyBinds; }, GMCMenuKeyBinds, true)); K.bAnyButton = true; K.Click = [](int32 X, int32 Y, int32 Button, bool) { KeyBindsClick(X, Y, Button); }; K.Key = [](const FPress& In) { if (GMCMenuKeyBinds.SelectedKey >= 0) GMCMenuKeyBinds.KeyPressed(In.Key); else if (In.Vk == MCMenuKey::Esc) GMCMenuOptions.Back(); return true; }; }
		{
			FPage& O = Add(Of(OnTitle(GMCMenuOptionsOpen), GMCMenuOptions)); auto Draw = O.Draw; O.Draw = [Draw](FMCGuiList& L, const FView& V) { if (!GMCMenuOptions.DrawsOwnBackground()) L.MenuBackground(V.W, V.H, false); Draw(L, V); }; O.Click = [](int32 X, int32 Y, int32, bool) { GMCMenuOptions.Click(X, Y); if (GMCMenuOptions.bLeave) CloseOptions(); };
			O.Key = [](const FPress& K) { if (K.Vk == MCMenuKey::Esc) { if (!GMCMenuOptions.Back()) CloseOptions(); return true; } const bool bUsed = GMCMenuOptions.KeyPress(K.Key, K.bShift, K.bCtrl); if (GMCMenuOptions.bLeave) CloseOptions(); return bUsed; };
		}
		{ FPage& T = P.AddDefaulted_GetRef(); T.Open = [] { return At(EMCMenuScreen::Title); }; T.bLogo = T.bTitle = true; T.Draw = &TitleDraw; T.Key = &TitleKey; T.Click = [](int32 X, int32 Y, int32, bool) { TitleDo((EMCTitleAction)Title.Click(X, Y)); }; }
		{ FPage& W = Add(Of([] { return At(EMCMenuScreen::WorldList); }, GMCMenuWorldScreen, true)); W.Click = [](int32 X, int32 Y, int32, bool bTwice) { MCWorldMenu_Do(GMCMenuWorldScreen.Click(X, Y, bTwice)); }; W.Key = [](const FPress& K) { const auto A = GMCMenuWorldScreen.Key(K.Vk, K.bShift, K.bCtrl); if (A == FMCWorldListScreen::EAction::Join) MCUi_Click(); MCWorldMenu_Do(A); return true; }; }
		Add(Of([] { return At(EMCMenuScreen::EditWorld) && GMCNewWorld.bBackup; }, GMCNewWorld.Backup)); Add(Of([] { return At(EMCMenuScreen::EditWorld); }, GMCNewWorld.Edit)); Add(Of(NewAt(N::Flat), GMCNewWorld.FlatPage)); Add(Of(NewAt(N::Biome), GMCNewWorld.BiomePage)); Add(Of(NewAt(N::Tries), GMCNewWorld.TriesPage)); Add(Of(NewAt(N::Rules), GMCNewWorld.RulesPage));
		{ FPage& K = Add(Of(NewAt(N::Packs), GMCNewWorld.PacksPage, true)); auto Key = K.Key; K.Key = [Key](const FPress& In) { if (In.Vk == MCMenuKey::Esc) GMCNewWorld.LeavePacks(); else Key(In); return true; }; } Add(Of(NewAt(N::Main), GMCNewWorld.Create));
		auto InList = [](const bool& bFlag) { return [&bFlag] { return At(EMCMenuScreen::ServerList) && bFlag; }; }; Add(Of(InList(GMCMenuDirect.bOpen), GMCMenuDirect)); Add(Of(InList(GMCMenuAddScreen.bOpen), GMCMenuAddScreen)); { FPage& S = Add(Of([] { return At(EMCMenuScreen::ServerList); }, GMCMenuServerScreen, true)); S.Click = [](int32 X, int32 Y, int32, bool bTwice) { MCServerMenu_Do(GMCMenuServerScreen.Click(X, Y, bTwice)); }; S.Key = [](const FPress& K) { MCServerMenu_Do(GMCMenuServerScreen.Key(K.Vk, K.bShift, K.bCtrl)); return true; }; } return P;
	}(); return All;
}
const FPage* Top() { return Pages().FindByPredicate([](const FPage& P) { return P.Open(); }); }

FVector2D HiddenAt = FVector2D::ZeroVector, MouseAt = FVector2D::ZeroVector; float MouseScale = 1; // the pointer is hidden while the keys are used, until the mouse has really moved
class SMenuKeys : public SLeafWidget // draws nothing: it has the keyboard
{
public:
	SLATE_BEGIN_ARGS(SMenuKeys) {} SLATE_END_ARGS() void Construct(const FArguments&) {} virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 Layer, const FWidgetStyle&, bool) const override { return Layer; } virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(1, 1); } virtual bool SupportsKeyboardFocus() const override { return true; } virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override { return MCGui_CursorReply(); }
	virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override { MouseAt = FVector2D(E.GetScreenSpacePosition()); if (GMCursorHidden && FVector2D::Distance(MouseAt, HiddenAt) > 7 * MouseScale) GMCursorHidden = false; return SLeafWidget::OnMouseMove(G, E); }
	virtual FReply OnKeyDown(const FGeometry& G, const FKeyEvent& E) override
	{
		const FKey K = E.GetKey(); const bool bPlays = GMCBootState == EMCBootState::Playing, bChat = MCChatTakesInput(), bShift = E.IsShiftDown(), bCtrl = E.IsControlDown() && !E.IsAltDown(); const APlayerController* PC = GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWorld() ? GEngine->GameViewport->GetWorld()->GetFirstPlayerController() : nullptr;
		if (bPlays && bChat && !E.IsRepeat() && K == MCBoundKey(TEXT("key.togglePerspective")) && GMCOptions.Get(TEXT("perspectiveWhileTyping")) != 0) if (AMCUnrealPlayerController* Mine = Cast<AMCUnrealPlayerController>(const_cast<APlayerController*>(PC))) { Mine->MCTogglePerspective(); return FReply::Handled(); }
		const bool bTyping = bChat || GMCHud.Sign.bOpen || GMCHud.Book.Typing() || (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Creative.CapturesInput()), bMoves = K == EKeys::Enter || K == EKeys::SpaceBar || K == EKeys::Left || K == EKeys::Right || K == EKeys::Up || K == EKeys::Down; if (MCGui_AnyScreen() && !GMCursorHidden && (K == EKeys::Tab || (bMoves && !bTyping && !E.IsRepeat()))) { GMCursorHidden = true; HiddenAt = MouseAt; }
		if (!bPlays)
		{
			if (!MCMenu_WantsKeys()) return SLeafWidget::OnKeyDown(G, E); const bool bBinds = GMCMenuOptionsOpen && GMCMenuOptions.Page == EPage::KeyBinds && GMCMenuKeyBinds.SelectedKey >= 0, bDebug = PC && PC->IsInputKeyDown(MCDModifierKey()); if (!bBinds && (bDebug || K == MCDModifierKey())) return SLeafWidget::OnKeyDown(G, E);
			if (!bBinds && MCKey_Is(K, TEXT("key.fullscreen"))) { MCToggleFullscreen(); return FReply::Handled(); } if (!bBinds && MCKey_Is(K, TEXT("key.screenshot"))) { MCScreenshotGrab(E.IsControlDown()); return FReply::Handled(); }
		}
		if (bChat) { if (K == EKeys::Escape && !GMCHud.Chat.Help.bOpen) { MCMenu_CloseChat(); return FReply::Handled(); } FString Out; if (GMCHud.Chat.Key(K, bShift, E.IsControlDown(), Out)) MCMenu_ChatSubmit(Out); return FReply::Handled(); }
		const FPage* P = !bPlays || GMCMenuCodeOfConductOpen ? Top() : nullptr; if (!P) return SLeafWidget::OnKeyDown(G, E); if (At(EMCMenuScreen::Title) && (GMCMenuFriends.bOpen || !GMCMenuOptionsOpen) && MCKey_Is(K, TEXT("key.friends"))) { MCToggleFriendsKey(); return FReply::Handled(); } FMCPressSound Sound(false); return !P->Key || P->Key({ K, MCMenuKey::Of(K, bCtrl), bShift, bCtrl }) ? FReply::Handled() : FReply::Unhandled();
	}
	virtual FReply OnKeyChar(const FGeometry&, const FCharacterEvent& E) override
	{
		if (MCPacks_OverlayUp()) return FReply::Handled(); if (GMCBootState == EMCBootState::Playing) { if (!MCChatTakesInput()) return FReply::Unhandled(); GMCHud.Chat.Char(E.GetCharacter()); return FReply::Handled(); } if (const FPage* P = Top(); P && P->Char && (!E.IsControlDown() || E.IsAltDown())) P->Char(E.GetCharacter()); return FReply::Handled(); // Ctrl and Alt together write characters
	}
};
TWeakPtr<SMenuKeys> Keys;

TArray<FString> Splashes() { FString Text; TArray<uint8> Raw; if (MCPackRes_Get(TEXT("minecraft:texts/splashes.txt"), Raw)) Text = FString::ConstructFromPtrSize((const UTF8CHAR*)Raw.GetData(), Raw.Num()); else FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/texts/splashes.txt"))); TArray<FString> Lines; Text.ParseIntoArrayLines(Lines); for (FString& L : Lines) L.TrimStartAndEndInline(); Lines.RemoveAll([](const FString& L) { return L.IsEmpty(); }); return Lines; }
void Logo() // the picture of the makers at the start; not in tests, except when it is asked for
{
	const IConsoleVariable* Auto = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.net.autojoin")); if (!FParse::Param(FCommandLine::Get(), TEXT("mcshowlogo")) && ((Auto && Auto->GetInt()) || FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")))) return; const FString To = FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui/mojangstudios.png");
	if (!FPaths::FileExists(To)) { const IConsoleVariable* Dir = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.data.dir")); IFileManager::Get().Copy(*To, *((Dir ? Dir->GetString() : FString(TEXT("G:/minecraftunreal/mc264-data"))) / TEXT("client-assets/textures/gui/title/mojangstudios.png"))); } GMCMenuLoading.Start(FPlatformTime::Seconds() * 1000, true);
}
void FirstTime() // for players who need the narrator: before anything else
{
	FMCAccessibilityOnboardingScreen& S = GMCMenuOnboarding; auto Go = [](EPage P) { return [P] { GMCMenuOnboardingOpen = false; OpenOptions(P); }; }; S.Open(LastW, LastH); S.OnFinished = [] { GMCOptions.Set(TEXT("onboardAccessibility"), 0); SaveOptions(); }; S.OnClose = [] { GMCMenuOnboardingOpen = false; }; S.OnSound = Go(EPage::Sound); S.OnAccessibility = Go(EPage::Accessibility); S.OnLanguage = Go(EPage::Language);
	S.OnNarrator = [] { if (MCOptionCycle(TEXT("narrator"), FMCBoxInput::Shift() ? -1 : 1)) GMCNarrator.UpdateNarratorStatus((int32)GMCOptions.Get(TEXT("narrator"))); SaveOptions(); if (const FMCOption* O = GMCOptions.Find(TEXT("narrator"))) GMCMenuOnboarding.NarratorText = MCPlainText(MCGenericLabel(MCLang(*O->Caption), MCOptionValueText(*O))); }; GMCMenuOnboardingOpen = true;
}
void JoinFailed()
{
	FMCDisconnectScreen& D = GMCMenuDisconnect; FMCDisconnectScreen& From = GMCGameScreens.Disconnect; D.Title = MCPlainText(MCLang(GMCMenuJoinWasTransfer ? TEXT("connect.failed.transfer") : MCQuickPlay_IsJoining() ? TEXT("quickplay.error.title") : TEXT("connect.failed"))); MCQuickPlay_JoinOver(); D.ReportDir = MoveTemp(From.ReportDir); D.BugReportLink = MoveTemp(From.BugReportLink); From.ReportDir.Reset(); From.BugReportLink.Reset();
	D.Reason = GMCBootStatus.Len() && !GMCBootStatus.StartsWith(TEXT("Connecting to")) ? MCPlainText(GMCBootStatus) : From.Reason.Num() ? From.Reason : MCPlainText(MCLang(TEXT("disconnect.endOfStream"))); GMCBootStatus.Empty(); D.BackKey = GMCMenuScreen == EMCMenuScreen::Title ? TEXT("gui.toTitle") : TEXT("gui.toMenu"); GMCMenuDisconnectOpen = true;
}
}
void MCMenu_Wait(const TCHAR* Key, TFunction<void()> Then) { WaitPage.Title = MCPlainText(MCLang(Key)); WaitThen = MoveTemp(Then); WaitSeen = 0; WaitSince = FPlatformTime::Seconds(); }
void MCMenu_OpenCodeOfConduct(const FString& Text) { Rules.OpenRules(Text); Rules.Answer = [](bool bYes, bool bTicked) { GMCMenuCodeOfConductOpen = false; if (GMCMenuConnection) GMCMenuConnection->ResolveCodeOfConduct(bYes, bTicked); }; GMCMenuCodeOfConductOpen = true; }
bool MCMenu_WantsKeys() { return InMenu() || GMCMenuCodeOfConductOpen || (Joining() && !InGamePages() && MCRealms_IsOpen()); }
bool MCMenu_Wheel(double By) { if (GMCBootState == EMCBootState::Playing) return false; double X = -1, Y = -1; MCGui_MouseNow(X, Y); if (const FPage* P = Top(); P && P->Wheel) P->Wheel(X, Y, By); return true; }
void MCMenu_Dragged(double X, double Y, double Dx, double Dy) { if (GMCBootState != EMCBootState::Playing) if (const FPage* P = Top(); P && P->Drag) P->Drag(X, Y, Dx, Dy); }
void MCMenu_Released(double X, double Y) { if (Joining()) GMCGameScreens.Release(); if (MCRealms_IsOpen()) MCRealms_Release((int32)X, (int32)Y); for (const FPage& P : Pages()) if (P.Release) P.Release(); } // a page that was closed in the meantime lets go too

bool MCChatTakesInput() { return GMCChatOpen && GMCGameScreens.Kind != FMCGameScreens::EKind::ConfirmLink; }
void MCMenu_OpenChat(const FString& Initial) { if (GMCBootState != EMCBootState::Playing || GMCChatOpen) return; GMCChatOpen = true; GMCHud.Chat.Open(Initial); }
void MCMenu_CloseChat() { if (!GMCChatOpen) return; GMCHud.Chat.Close(false); GMCChatOpen = false; }
void MCMenu_ChatSubmit(const FString& Line) { const FString Text = FMCChat::Normalize(Line); MCMenu_CloseChat(); UMCConnection* C = GMCMenuConnection; if (Text.IsEmpty() || !C || !C->IsInPlay()) return; GMCHud.Chat.Remember(Text); UE_LOG(LogMCNoise, Log, TEXT("CHAT: sent '%s'"), *Text); if (Text.StartsWith(TEXT("/"))) C->SendChatCommand(Text.RightChop(1)); else C->SendChat(Text); }

bool MCGui_AnyScreen() { return GMCBootState != EMCBootState::Playing || GMCMenuCodeOfConductOpen || GMCChatOpen || GMCScr.Kind != MC_SCR_CLOSED || GMCDeathOpen || GMCGameScreens.Kind != FMCGameScreens::EKind::None || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen; }
FCursorReply MCGui_CursorReply() { return !MCGui_AnyScreen() ? FCursorReply::Unhandled() : FCursorReply::Cursor(GMCursorHidden ? EMouseCursor::None : GMCOptions.Get(TEXT("allowCursorChanges")) == 0 ? EMouseCursor::Default : MCGui_CursorShape(GMCursorApplied)); }

TSharedPtr<SWidget> MCMenu_KeyLeaf() { return Keys.Pin(); }
bool MCMenu_TestKey(const FKey& K) { const TSharedPtr<SMenuKeys> S = Keys.Pin(); if (!S || GMCBootState == EMCBootState::Playing) return false; S->OnKeyDown(FGeometry(), FKeyEvent(K, FModifierKeysState(), 0, false, 0, 0)); return true; }
bool MCMenu_TestChars(const FString& Text) { const TSharedPtr<SMenuKeys> S = Keys.Pin(); if (!S || GMCBootState == EMCBootState::Playing) return false; for (const TCHAR C : Text) S->OnKeyChar(FGeometry(), FCharacterEvent(C, FModifierKeysState(), 0, false)); return true; }

void UMCMainMenuWidget::SetConnection(UMCConnection* In) { Connection = GMCMenuConnection = In; }
void UMCMainMenuWidget::WinToGui(float X, float Y, int32& GuiX, int32& GuiY) const { GuiX = FMath::FloorToInt32(X / PerGui); GuiY = FMath::FloorToInt32(Y / PerGui); }
TSharedRef<SWidget> UMCMainMenuWidget::RebuildWidget() { const TSharedRef<SMenuKeys> S = SNew(SMenuKeys); Keys = S; return S; }
void UMCMainMenuWidget::NativeTick(const FGeometry& G, float Dt)
{
	Super::NativeTick(G, Dt); static bool bFirst = true; if (bFirst) { bFirst = false; const FDateTime Now = FDateTime::Now(); Title.Open(Splashes(), TEXT("Player"), Now.GetMonth(), Now.GetDay(), true); Logo(); GMCSocial.Start(); MCStartNotices_Begin(); bQuickPlayWaits = MCQuickPlay_IsEnabled(); FCoreDelegates::OnExit.AddStatic(&MCWorldRepair_Shutdown); if (GMCOptions.Get(TEXT("onboardAccessibility")) != 0 && FParse::Param(FCommandLine::Get(), TEXT("mconboarding"))) FirstTime(); }
	if (GMCMenuOnboardingOpen) GMCMenuOnboarding.Tick(FPlatformTime::Seconds() * 1000); else if (InMenu()) { MCStartNotices_Tick(); if (bQuickPlayWaits && !MCStartNotices_Pending()) if (const FPage* P = Top(); P && !P->Draw) { bQuickPlayWaits = false; MCQuickPlay_Connect(); } } else if (GMCBootState == EMCBootState::Playing) { bQuickPlayWaits = false; MCQuickPlay_JoinOver(); }
	MCWorldRepair_Tick(); MCRealms_Tick(); MCWorldMenu_Tick(); if (WaitThen && (WaitSeen || FPlatformTime::Seconds() - WaitSince > 0.5)) { const TFunction<void()> Then = MoveTemp(WaitThen); WaitThen = nullptr; Then(); } if (FVector2D M; GEngine && GEngine->GameViewport && MCGui_MousePx(M)) Mouse = M; MCWorldServer_Tick(); MCWorldServer_TickLoading();
	if (!Joining() && GMCGameScreens.Kind == FMCGameScreens::EKind::Connect) GMCGameScreens.Kind = FMCGameScreens::EKind::None; if (GMCGameScreens.bJoinFailed && InMenu() && !GMCMenuDisconnectOpen && !(Connection.IsValid() && Connection->IsInPlay())) JoinFailed(); if (GMCBootState != EMCBootState::ServerStarting) GMCGameScreens.bJoinFailed = false; MCServerMenu_Tick(At(EMCMenuScreen::ServerList) && !GMCMenuDisconnectOpen); if (GMCMenuOptionsOpen && bFromTitle && GMCMenuOptions.Page == EPage::Main) CloseOptions();
}
bool UMCMainMenuWidget::HandleMenuClick(int32 X, int32 Y, int32 Button)
{
	if (GMCBootState == EMCBootState::Playing) return false; FMCPressSound Sound(Button == 0); static double LastMs = 0; static int32 LastButton = -1; static const FPage* LastPage = nullptr; const FPage* P = Top(); const double Now = FPlatformTime::Seconds() * 1000; const bool bTwice = Button == LastButton && P == LastPage && Now - LastMs < 250; LastMs = Now; LastButton = Button; LastPage = P; UE_LOG(LogMCUnreal, Verbose, TEXT("MENUCLICK %d,%d button %d page %d"), X, Y, Button, P ? (int32)(P - Pages().GetData()) : -1); if (P && P->Click && (!Button || P->bAnyButton)) P->Click(X, Y, Button, bTwice); return true;
}
int32 UMCMainMenuWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	if (GMCBootState == EMCBootState::Playing && !GMCMenuCodeOfConductOpen) return LayerId; const FVector2D Window(MCGui_WindowSize(Out)); const FMCGuiScale Fit = MCGui_Scale(Window, Window); PerGui = MouseScale = (float)FMath::Max(1, Fit.S); LastW = Fit.GuiW; LastH = Fit.GuiH; FView V = { Fit.GuiW, Fit.GuiH, -99999, -99999, FPlatformTime::Seconds() * 1000 }; if (Mouse.X >= 0) WinToGui(Mouse.X, Mouse.Y, V.Mx, V.My);
	static const IConsoleVariable* Tx = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursorx")); static const IConsoleVariable* Ty = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursory")); if (Tx && Ty && Tx->GetFloat() >= 0 && Ty->GetFloat() >= 0) { V.Mx = (int32)Tx->GetFloat(); V.My = (int32)Ty->GetFloat(); } // tests have no mouse
	FMCGuiList L = MCGui_List(); GMCursorFrame = EMCCursor::Default; MCPanorama_Draw(L, V.W, V.H); if (Joining()) { GMCGameScreens.OptGuiW = V.W; GMCGameScreens.OptGuiH = V.H; } static const FPage* Was = nullptr; if (const FPage* P = Top()) { if (P != Was && P->bTitle) Title.Nav.Focused = -1; Was = P; /* back on the title nothing is chosen, or Tab and Enter would press the neighbour of the last button */ if (P->Draw) P->Draw(L, V); if (P->bLogo && GMCMenuLoading.Active()) GMCMenuLoading.Draw(L, V.W, V.H, V.NowMs, MCStartNotices_Pending() ? 0.95f : 1.0f, Dark()); }
	if (GMCBootState != EMCBootState::Playing) { TArray<FString> Heard; GMCHud.Toasts.Tick(V.NowMs, Heard); for (const FString& S : Heard) MCSoundManager::PlayUi(S, 1, 1); L.bClip = false; L.Edges.Reset(); GMCHud.Toasts.Draw(L, V.W, V.NowMs); } LayerId = MCGui_Paint(L, FMCGuiScale{ Fit.S, V.W, V.H, (int32)FMath::RoundToInt32(Window.X), (int32)FMath::RoundToInt32(Window.Y), (float)Fit.S }, Out, LayerId); GMCursorApplied = GMCursorFrame; return LayerId;
}

static FAutoConsoleCommand GoCmd(TEXT("MCMenuGo"), TEXT("MCMenuGo <title|serverlist|worldlist|direct|single> - goes to a page of the menu."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A)
{
	const FString To = A.Num() ? A[0] : FString(); if (To == TEXT("title")) { MCServerMenu_Leave(); if (MCRealms_IsOpen()) MCRealms_Close(); } else if (To == TEXT("serverlist")) MCMenu_EnterServerList(); else if (To == TEXT("worldlist")) MCMenu_EnterWorldList(); else if (To == TEXT("direct")) { MCMenu_EnterServerList(); MCServerMenu_AskDirect(); } else if (To == TEXT("single")) MCWorldServer_Start(FMCWorldStart());
}));
static FAutoConsoleCommand CursorCmd(TEXT("mc.test.cursor"), TEXT("Logs the shape of the pointer in the last picture."), FConsoleCommandDelegate::CreateStatic([] { UE_LOG(LogMCUnreal, Log, TEXT("CURSOR shape %d hidden %d screen %d"), (int32)GMCursorApplied, GMCursorHidden, MCGui_AnyScreen()); }));
static FAutoConsoleCommand ChatSendCmd(TEXT("MCChatSend"), TEXT("MCChatSend <text> - sends a line of chat."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { GMCChatOpen = true; MCMenu_ChatSubmit(FString::Join(A, TEXT(" "))); }));
static FAutoConsoleCommand ChatTypeCmd(TEXT("MCChatType"), TEXT("MCChatType <text> - opens the chat and types, without Enter."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { MCMenu_OpenChat(FString()); for (const TCHAR C : FString::Join(A, TEXT(" "))) GMCHud.Chat.Char(C); }));
static FAutoConsoleCommand ChatKeyCmd(TEXT("MCChatKey"), TEXT("MCChatKey <key> - presses a key in the open chat."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { if (!GMCChatOpen || !A.Num()) return; const FKey K(*A[0]); FString Out; if (K == EKeys::Escape && !GMCHud.Chat.Help.bOpen) MCMenu_CloseChat(); else if (GMCHud.Chat.Key(K, false, false, Out)) MCMenu_ChatSubmit(Out); }));
