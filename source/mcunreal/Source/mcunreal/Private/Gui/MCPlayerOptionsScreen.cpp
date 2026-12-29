// MCPlayerOptionsScreen.cpp, see the header. PlayerOptionsScreen.java and FriendOptionsScreen.java are one class and its child, so the page of the friends list
// (FMCFriendOptionsPage) is this screen too: the friend buttons, muting, reporting, the avatar.
#include "Gui/MCPlayerOptionsScreen.h"
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCReportScreens.h"

static FMCFriendOptionsPage GMCPoPage;

void FMCPlayerOptionsScreen::Open(const FGuid& Id, const FString& Name) { bOpen = true; PlayerId = Id; PlayerName = Name; GMCPoPage.Open(Id, Name, false); }
void FMCPlayerOptionsScreen::Draw(FMCGuiList& L, int32 ScreenW, int32 ScreenH, int32 Mx, int32 My, double NowMs) { GMCPoPage.Draw(L, ScreenW, ScreenH, Mx, My, NowMs); }
bool FMCPlayerOptionsScreen::Click(double Mx, double My, int32 Button) { if (Button != 0) return false; const bool bHit = GMCPoPage.Click((int32)Mx, (int32)My); bOpen = GMCPoPage.bOpen; return bHit; }
bool FMCPlayerOptionsScreen::Key(int32 Vk, bool bShift, bool bCtrl) { const bool bUsed = GMCPoPage.Key(Vk, bShift, bCtrl); bOpen = GMCPoPage.bOpen; return bUsed; }
void FMCPlayerOptionsScreen::Char(TCHAR C) { if (GMCPoPage.Reporting()) GMCReportUi.Char(C); }
void FMCPlayerOptionsScreen::MuteOrUnmute() {} // FMCFriendOptionsPage::Press
