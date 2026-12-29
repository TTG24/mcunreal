#include "Gui/MCDeathScreen.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCFormPage.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCChat.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCTextActs.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWorldRepair.h"
#include "Net/MCConnection.h"

bool GMCDeathOpen = false, GMCShowDeathScreen = true, GMCDeathHardcore = false; int32 GMCDeathDelayTicker = 0, GMCDeathScore = 0, GMCRespawnPackets = 0, GMCAddEntityCount = 0; UMCConnection* GMCDeathConnection = nullptr; FMCRichText GMCDeathCause;
namespace
{
constexpr int32 Wait = 20, CauseY = 85; // Wait: ticks until the buttons work, so that nobody presses one while still fighting
void Respawn() { if (GMCDeathConnection) GMCDeathConnection->SendClientCommand(0); } void ToTitle() { GMCDeathOpen = false; if (GMCDeathConnection) GMCDeathConnection->Disconnect(MCLang(TEXT("multiplayer.status.quitting"))); GMCBootState = EMCBootState::Menu; }

struct FDeathPage : FMCFormPage
{
	enum { Again = 1, Title }; bool bAsked = false, bSure = false; FMCConfirmScreen Sure; double Rest = 0; // Asked: the server has been told already; Sure: the question whether to leave
	void Reset() { bAsked = bSure = false; Focus = -1; bKeys = false; Sure.Callback = nullptr; }
	void Tick(float Seconds) { for (Rest += Seconds; Rest >= 0.05; Rest -= 0.05) if (bSure) Sure.Tick(); else { if (!GMCDeathDelayTicker) bAsked = false; ++GMCDeathDelayTicker; } }
	void Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Now) override
	{
		GuiW = W; GuiH = H; L.Gradient(0, 0, W, H, 0x60500000, (int32)0xA0803030); if (GMCReportUi.IsOpen()) return GMCReportUi.Draw(L, W, H, Mx, My, Now); if (bSure) { Sure.GuiW = W; Sure.GuiH = H; return Sure.DrawParts(L, Mx, My, Now); }
		L.Scale = 2; L.Centered(MCPlainText(MCLang(GMCDeathHardcore ? TEXT("deathScreen.title.hardcore") : TEXT("deathScreen.title"))), W / 4.0, 30, -1); L.Restore(); if (GMCDeathCause.Num()) L.Centered(GMCDeathCause, W / 2.0, CauseY, -1);
		FMCRichText Points = MCPlainText(FString::FromInt(GMCDeathScore)); Points[0].bHasColor = true; Points[0].Color = 0xFFFF55; L.Centered(MCRichArgs(TEXT("deathScreen.score.value"), { Points }, FMCTextRun()), W / 2.0, 100, -1); DrawParts(L, Mx, My, Now);
	}
	bool Link(double X, double Y) const { if (Y < CauseY || Y >= CauseY + 9) return false; const TSharedPtr<const FMCTextActs> A = MCText_ActsAt(GMCDeathCause, X - (GuiW - MCGui_Width(GMCDeathCause)) / 2.0); if (!A || A->Click != FMCTextActs::OpenUrl) return false; GMCGameScreens.OpenLinkConfirm(A->Target); return true; }
	void Answer(int32 X, int32 Y) { if (GMCReportUi.Watch()) GMCReportUi.Click(X, Y, 0); else if (bSure) Sure.Click(X, Y); else if (!Link(X, Y)) FMCFormPage::Click(X, Y, false); }
	void Answer(int32 Vk, bool bShift, int32) { if (GMCReportUi.Watch()) GMCReportUi.Key(Vk, bShift, false); else if (bSure) Sure.Key(Vk, bShift); else FMCFormPage::Key(Vk, bShift, false); }
protected:
	TArray<FPart> Parts() override { const bool bReady = GMCDeathDelayTicker >= Wait; return { Button(Again, MCLang(GMCDeathHardcore ? TEXT("deathScreen.spectate") : TEXT("deathScreen.respawn")), GuiW / 2 - 100, GuiH / 4 + 72, 200, bReady && !bAsked), Button(Title, MCLang(TEXT("deathScreen.titleScreen")), GuiW / 2 - 100, GuiH / 4 + 96, 200, bReady) }; }
	void Press(int32 Id, int32) override { if (Id == Again) { Respawn(); bAsked = true; return; } auto Go = [this] { if (GMCDeathHardcore) ToTitle(); else Ask(); }; if (!GMCReportUi.AskDraft(true, true, Go, [] {})) Go(); }
	void Leave() override {} // Escape does not help here
	void Ask()
	{
		auto Say = [](const TCHAR* Key) { return MCPlainText(MCLang(Key)); }; Sure.Open(GuiW, GuiH); Sure.Title = Say(TEXT("deathScreen.quit.confirm")); Sure.Message = MCPlainText(FString()); Sure.YesText = Say(TEXT("deathScreen.titleScreen")); Sure.NoText = Say(TEXT("deathScreen.respawn")); Sure.bKeyboardNav = bKeys; Sure.SetInitialFocus(); Sure.SetDelay(Wait);
		Sure.Callback = [](bool bLeave) { if (bLeave) ToTitle(); else { Respawn(); GMCDeathDelayTicker = 0; } }; bSure = true;
	}
} Page;
FVector2D Mouse(-1, -1); float ToGui = 1; // from pixels of the window to those of the menus
}

bool UMCDeathScreenWidget::HandleDeathClick(int32 X, int32 Y) { if (GMCDeathOpen) Page.Answer(X, Y); return GMCDeathOpen; }
void UMCDeathScreenWidget::HandleDeathKey(const FKey& Key, bool bShift) { if (GMCDeathOpen) Page.Answer(MCMenuKey::Of(Key), bShift, 0); }
void UMCDeathScreenWidget::NativeTick(const FGeometry& G, float Seconds) { Super::NativeTick(G, Seconds); MCGui_MousePx(Mouse); if (!GMCDeathOpen) Page.Reset(); else if (GMCBootState == EMCBootState::Playing) Page.Tick(Seconds); }
int32 UMCDeathScreenWidget::NativePaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	if (!GMCDeathOpen || !GMCShowDeathScreen || GMCBootState != EMCBootState::Playing) return Layer; const FVector2D Window = MCGui_WindowSize(Out); const FMCGuiScale S = MCGui_Scale(Window, Window); ToGui = 1.0f / FMath::Max(1, S.S); GMCursorFrame = EMCCursor::Default; FMCGuiList L = MCGui_List();
	Page.Draw(L, S.GuiW, S.GuiH, Mouse.X < 0 ? -99999 : FMath::FloorToInt32(Mouse.X * ToGui), Mouse.X < 0 ? -99999 : FMath::FloorToInt32(Mouse.Y * ToGui), FPlatformTime::Seconds() * 1000); GMCursorApplied = GMCursorFrame; return MCGui_Paint(L, S, Out, Layer);
}
