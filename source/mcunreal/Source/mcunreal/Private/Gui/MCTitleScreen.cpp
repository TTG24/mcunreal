#include "Gui/MCTitleScreen.h"
#include "Gui/MCOwnLogo.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCStartNotices.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWidgets.h"
#include "Net/MCFriendsService.h"
#include "Net/MCProtocol.h"
#include "Player/MCOptions.h"
#include "Render/MCPrepareShaders.h"

void FMCTitleScreen::Open(const TArray<FString>& Lines, const FString& UserName, int32 Month, int32 Day, bool bFade)
{
	bFading = bFade; Since = 0; struct FDay { int32 Month, Day; const TCHAR* Text; }; static const FDay Days[] = { { 12, 24, TEXT("Merry X-mas!") }, { 1, 1, TEXT("Happy new year!") }, { 10, 31, TEXT("OOoooOOOoooo! Spooky!") } }; FString Text; for (const FDay& D : Days) if (D.Month == Month && D.Day == Day) Text = D.Text; if (Text.IsEmpty() && Lines.Num()) Text = UserName.Len() && FMath::RandHelper(Lines.Num()) == 42 ? UserName.ToUpper() + TEXT(" IS YOU") : Lines[FMath::RandHelper(Lines.Num())];
	SplashText.Reset(); if (Text.IsEmpty()) return; FMCTextRun R; R.Text = Text; R.bHasColor = true; R.Color = 0xFFFF00; SplashText.Add(R);
}
void FMCTitleScreen::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	constexpr double FadeMs = 2000; if (bFading && !Since) Since = NowMs; const double In = bFading ? (NowMs - Since) / FadeMs : 1; if (In > 1) bFading = false; const double Fade = FMath::Clamp(In * 2 - 1, 0.0, 1.0); const int32 White = MCFadeWhite(Fade);
	using E = EMCTitleAction; struct FItem { E Does; int32 X, Row, W; const TCHAR* Key; const TCHAR* Icon; int32 Size; }; static const FItem Items[] = { { E::Singleplayer, -100, 0, 200, TEXT("menu.singleplayer") }, { E::Multiplayer, -100, 1, 200, TEXT("menu.multiplayer") }, { E::Realms, -100, 2, 200, TEXT("menu.online") }, { E::Friends, -34, 3, 20, nullptr, TEXT("friends/friends"), 16 }, { E::Language, -10, 3, 20, nullptr, TEXT("icon/language"), 15 }, { E::Accessibility, 14, 3, 20, nullptr, TEXT("icon/accessibility"), 15 }, { E::Options, -100, 4, 98, TEXT("menu.options") }, { E::Quit, 2, 4, 98, TEXT("menu.quit") } };
	const bool bOnline = MCStartNotices_MultiplayerDisabledKey().IsEmpty(), bDraft = MCReportUi_DraftMatters(false); Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset(); for (const FItem& I : Items)
	{
		FMCButton B; B.X = W / 2 + I.X; B.Y = H / 4 + 48 + 24 * I.Row; B.W = I.W; B.Alpha = Fade; B.bActive = bOnline || (I.Does != E::Multiplayer && I.Does != E::Realms); const bool bChosen = bKeyboardNav && Nav.Focused == Nav.Items.Num(), bOver = Mx >= B.X && Mx < B.X + B.W && My >= B.Y && My < B.Y + B.H; B.bKeyboard = bChosen || !bOver; B.bFocused = bChosen; if (I.Key) B.Text = MCPlainText(MCLang(I.Key)); Nav.Items.Add({ B.X, B.Y, B.W, B.H, B.bActive, (int32)I.Does });
		if (I.Does == E::Quit && bDraft) MCReportUi_DrawIconButton(L, B, Mx, My, NowMs); else B.Draw(L, Mx, My, NowMs); if (I.Icon) L.Sprite(I.Icon, B.X + (B.W - I.Size) / 2, B.Y + (B.H - I.Size) / 2, I.Size, I.Size, White); if (I.Does == E::Friends) if (const int32 Asked = GMCSocial.IsFriendListEnabled() ? GMCSocial.Data().Incoming.Num() : 0) L.Sprite(Asked > 5 ? FString(TEXT("notification/more")) : FString::Printf(TEXT("notification/%d"), Asked), B.X + B.W - 5, B.Y - 3, 8, 8, White);
	}
	MCOwnLogo_Draw(L, W / 2, 30, 4.0, White); if (SplashText.Num() && GMCOptions.Get(TEXT("hideSplashTexts")) == 0) { SplashX = W / 2.0 + 123; SplashY = 69; SplashAngle = -UE_DOUBLE_PI / 9; SplashAlpha = Fade; SplashScale = (1.8 - 0.1 * FMath::Abs(FMath::Sin(NowMs / 1000 * UE_DOUBLE_TWO_PI))) * 100 / (L.WidthOf(SplashText) + 32); } // it beats twice a second
	FMCRichText Theirs = MCPlainText(TEXT("Textures, sounds, texts: Mojang AB")); const int32 Tw = L.WidthOf(Theirs), Tx = W - Tw - 2, Ty = H - 10; if ((bKeyboardNav && Nav.Focused == Nav.Items.Num()) || (Mx >= Tx && Mx < Tx + Tw && My >= Ty && My < H)) for (FMCTextRun& R : Theirs) R.bUnderlined = true; Nav.Items.Add({ Tx, Ty, Tw, 10, true, (int32)E::Copyright }); L.String(Theirs, Tx, Ty, White);
	L.String(MCPlainText(TEXT("MCUnreal for ") MC_VERSION_NAME), 2, Ty, White); L.Centered(MCPlainText(TEXT("Not an official Minecraft product.")), W / 2, 4, White); L.Centered(MCPlainText(TEXT("Not approved by or associated with Mojang or Microsoft.")), W / 2, 14, White); if (const FString P = MCPrepareShaders_Text(); P.Len()) L.String(MCPlainText(P), 2, H - 20, White);
}
int32 FMCTitleScreen::Click(double Mx, double My) { bKeyboardNav = false; for (int32 I = 0; I < Nav.Items.Num(); ++I) if (const FMCFocusItem& B = Nav.Items[I]; Mx >= B.X && Mx < B.X + B.W && My >= B.Y && My < B.Y + B.H) { Nav.Focused = I; return B.Payload; } return (int32)EMCTitleAction::None; }
