#include "Gui/MCLoadingScreens.h"
#include "Gui/MCGuiDraw.h"
#include "HAL/PlatformTime.h"
#include "Render/MCPrepareShaders.h"
#include "World/MCBlockFx.h"

static constexpr int32 Grey = 0xFFA0A0A0, Black = 0xFF000000, Green = 0xFF00FF00;
void FMCLevelLoadingScreen::Tick(float Target) { constexpr double Step = 0.05; const double Now = FPlatformTime::Seconds(); if (Now - Last > 0.5) Last = Now - Step; for (; Now - Last >= Step; Last += Step) SmoothedProgress = FMath::Lerp(SmoothedProgress, Target, 0.2f); } // a fifth of the way in each tick
void FMCLevelLoadingScreen::DrawBackground(FMCGuiList& L, int32 W, int32 H) const { if (Reason == MCLoadingNetherPortal) L.Texture(TEXT("textures/block/nether_portal.png"), 0, 0, 0, 0, W, H, 16, 512); else if (Reason == MCLoadingEndPortal) MCBlockFx::MCGui_EndPortal(L, W, H); else L.MenuBackground(W, H, false); }
void FMCLevelLoadingScreen::Draw(FMCGuiList& L, int32 W, int32 H) const { constexpr int32 Bar = 200; const int32 X = (W - Bar) / 2, Y = H / 2 - 50; L.Centered(MCPlainText(MCLang(TEXT("multiplayer.downloadingTerrain"))), W / 2, Y, -1); if (const FString P = MCPrepareShaders_Text(); P.Len()) L.Centered(MCPlainText(P), W / 2, H - 14, Grey); if (bHasProgress) { L.Fill(X, Y + 12, X + Bar, Y + 14, Black); L.Fill(X, Y + 12, X + FMath::RoundToInt32(SmoothedProgress * Bar), Y + 14, Green); } }
void FMCProgressScreen::Draw(FMCGuiList& L, int32 W, int32 H, bool bInWorld) const { L.MenuBackground(W, H, bInWorld); if (bStop) return; L.Centered(Header, W / 2, 70, -1); if (Stage.Num() && Progress) { FMCRichText T = Stage; T.Append(MCPlainText(FString::Printf(TEXT(" %d%%"), Progress))); L.Centered(T, W / 2, 90, -1); } }
void FMCGenericMessageScreen::Draw(FMCGuiList& L, int32 W, int32 H) const { constexpr int32 Room = 12; L.MenuBackground(W, H, false); const int32 Wide = L.WidthOf(Title) + 2 * Room, High = 9 + 2 * Room, X = (W - Wide) / 2, Y = H / 2 - 4; L.Fill(X, Y, X + Wide, Y + High, Grey); L.Fill(X + 1, Y + 1, X + Wide - 1, Y + High - 1, Black); L.Centered(Title, W / 2, Y + Room, -1); }
