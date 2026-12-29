// MCFriendsExtra.cpp, see MCFriendsExtra.h for the abbreviations. CS = ConfirmScreen.java, FTW = FocusableTextWidget.java, MTW = MultiLineTextWidget.java,
// PPW = PlayerProfileWidget.java, PSW = PresenceStatusWidget.java, PUS = PopupScreen.java.
#include "Gui/MCFriendsExtra.h"
#include "Gui/MCChat.h"           // GMCBootState
#include "Gui/MCGameScreens.h"    // the social screen's muted players
#include "Gui/MCGuiDraw.h"        // MCGui_Split, MCGui_Width, MCGui_SetPicture
#include "Gui/MCGuiEntity.h"
#include "Gui/MCHud.h"            // GMCHud.Chat
#include "Gui/MCNarrator.h"
#include "Gui/MCReportScreens.h"  // GMCReportUi: this page is its host while a report is open
#include "Gui/MCTooltip.h"        // MCLang
#include "Net/MCFriendsService.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Sound/MCSoundManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"

bool MCFe_InWorld() { return GMCBootState == EMCBootState::Playing; }

FMCRichText MCFe_WithLink(const TCHAR* Key, const TCHAR* LinkKey, int32 LinkColor, int32 BaseColor)
{
	FMCRichText R; const FString T = MCLang(Key); const int32 At = T.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	const auto Add = [&](const FString& S, int32 C, bool bLink) { if (S.IsEmpty()) return; FMCTextRun N; N.Text = S; N.bUnderlined = bLink; if (C >= 0) { N.bHasColor = true; N.Color = C; } R.Add(N); };
	Add(At < 0 ? T : T.Left(At), BaseColor, false); if (At >= 0) { Add(MCLang(LinkKey), LinkColor, true); Add(T.Mid(At + 2), BaseColor, false); } return R;
}
int32 MCFe_Centered(FMCGuiList& L, const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 ARGB) { for (const FMCRichText& S : Lines) { L.Centered(S, MidX, Y, ARGB); Y += 9; } return Y; }
bool MCFe_LinkAt(const TArray<FMCRichText>& Lines, int32 MidX, int32 Y, int32 Mx, int32 My)
{
	for (const FMCRichText& S : Lines)
	{
		if (My >= Y && My < Y + 9) { double X = MidX - MCGui_Width(S) / 2; for (const FMCTextRun& R : S) { const double W = MCGui_WidthF({ R }); if (R.bUnderlined && Mx >= X && Mx < X + W) return true; X += W; } return false; }
		Y += 9;
	}
	return false;
}
static TArray<FMCRichText> MCFe_Split(const FMCRichText& T, int32 W, int32 MaxRows) { TArray<FMCRichText> L; MCGui_Split(T, W, L); if (L.Num() > MaxRows) L.SetNum(MaxRows); return L; }
static int32 MCFe_Widest(const TArray<FMCRichText>& L) { int32 W = 0; for (const FMCRichText& S : L) W = FMath::Max(W, MCGui_Width(S)); return W; }
static int32 MCFe_Vk(int32 Vk) { return Vk == 27 ? 41 : Vk == 13 || Vk == 88 ? 40 : Vk; } // the two key tables the callers use
static void MCFe_NavKeys(FMCFocusNav& Nav, int32 Vk, bool bShift) { if (Vk == 9) Nav.Tab(!bShift); else if (Vk >= 1073741903 && Vk <= 1073741906) Nav.Arrow(3 - (Vk - 1073741903)); } // Screen.java:144-149

// ---- SpriteIconButton ----
void FMCSpriteButton::Set(int32 Id, int32 X, int32 Y, int32 W, const TCHAR* InSprite, const TCHAR* InHighlighted, int32 InSW, int32 InSH, const TCHAR* Tooltip)
{
	B.Id = Id; B.X = X; B.Y = Y; B.W = W; B.H = 20; Sprite = InSprite; SpriteHighlighted = InHighlighted ? InHighlighted : InSprite; SW = InSW; SH = InSH; B.TooltipKey = Tooltip ? Tooltip : TEXT("");
}
void FMCSpriteButton::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const
{
	if (!B.bVisible) return;
	if (bLoading) { L.Sprite(TEXT("widget/button_disabled"), B.X, B.Y, B.W, B.H); L.Sprite(TEXT("widget/loading"), B.X + (B.W - 5) / 2, B.Y + (B.H - 2) / 2, 5, 2); return; } // LB.extractLoadingStateIfLoading (:78-88)
	if (!bIcon) { B.Draw(L, Mx, My, NowMs); return; } // TEXT_ONLY
	const bool bOver = B.bKeyboard ? B.bFocused : Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H;
	FMCButton Bare = B; Bare.Text.Reset(); Bare.Draw(L, Mx, My, NowMs); const FString& S = bOver ? SpriteHighlighted : Sprite;
	if (!bText) { L.Sprite(S, B.X + B.W / 2 - SW / 2, B.Y + B.H / 2 - SH / 2, SW, SH); return; } // ScaledWidgetSprites.extractCenteredSprite
	const int32 Left = B.X + 2, Right = B.X + B.W - SW - 4, Mid = B.X + B.W / 2, TW = L.WidthOf(B.Text); // SIB.extractTextAndIcon (:50-66)
	MCScrollingLabel(L, MCWidgetLabel(B.Text, B.bActive), Mid, Left, Right, B.Y, B.Y + B.H, NowMs);
	L.Sprite(S, TW < Right - Left + 2 ? Mid + TW / 2 + 4 : B.X + B.W - SW - 2, B.Y + B.H / 2 - SH / 2, SW, SH);
}
void FMCSpriteButton::Tooltip(FMCGuiList& L, int32 Mx, int32 My, double NowMs, int32 W, int32 H) const { if (!B.bVisible) return; FMCButton T = B; if (bLoading) T.TooltipKey = TEXT("gui.loading"); MCWidgetTooltip(L, T, Mx, My, NowMs, W, H); }

// ---- ConfirmLinkScreen (trusted) and PrivacyConfirmLinkScreen ----
void FMCLinkPage::Open(const FString& InUrl, bool bInPrivacy) { Url = InUrl; bPrivacy = bInPrivacy; bOpen = true; bKeyboard = false; Nav.Items.Reset(); Nav.Focused = -1; }

void FMCLinkPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	L.MenuBackground(W, H, MCFe_InWorld());
	// PCL.init (:26-37): title in up to 4 rows, message, address; CLS(callback, url, trusted): the question is the title, the address the message
	FMCRichText Title = MCPlainText(MCLang(bPrivacy ? TEXT("gui.privacy_link.title") : TEXT("chat.link.confirmTrusted"))); if (bPrivacy) for (FMCTextRun& R : Title) { R.bHasColor = true; R.Color = 0xFFFF00; R.bUnderlined = true; }
	const TArray<FMCRichText> TL = bPrivacy ? MCFe_Split(Title, W - 50, 4) : TArray<FMCRichText>{ Title }, ML = MCFe_Split(MCPlainText(bPrivacy ? MCLang(TEXT("gui.privacy_link.message")) : Url), W - 50, 15);
	const FMCRichText UrlLine = MCPlainText(Url); const int32 UrlW = bPrivacy ? MCGui_Width(UrlLine) : 0, RowW = 100 * 3 + 4 * 2;
	const int32 ColH = TL.Num() * 9 + 8 + ML.Num() * 9 + 8 + (bPrivacy ? 9 + 8 : 0) + 16 + 20; // spacing 8, the button row has paddingTop 16 (CS:45-56)
	const int32 ColW = FMath::Max(FMath::Max(RowW, UrlW), FMath::Max(MCFe_Widest(TL), MCFe_Widest(ML))), X = (int32)(0.5f * (W - ColW)); int32 Y = (int32)(0.5f * (H - ColH)); const int32 Mid = X + ColW / 2;
	Y = MCFe_Centered(L, TL, Mid, Y, -1) + 8; Y = MCFe_Centered(L, ML, Mid, Y, -1) + 8; if (bPrivacy) { L.Centered(UrlLine, Mid, Y, -1); Y += 9 + 8; }
	Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset(); static const TCHAR* Keys[3] = { TEXT("chat.link.open"), TEXT("chat.copy"), TEXT("gui.cancel") }; // CLS:33, :63, :22
	for (int32 i = 0; i < 3; ++i)
	{
		FMCButton B; B.X = X + (ColW - RowW) / 2 + i * 104; B.Y = Y + 16; B.W = 100; B.Id = 91601 + i; B.Text = MCPlainText(MCLang(Keys[i])); B.bKeyboard = bKeyboard; B.bFocused = bKeyboard && Nav.Focused == i; B.Draw(L, Mx, My, NowMs);
		Nav.Items.Add({ B.X, B.Y, B.W, B.H, true, i });
	}
}
void FMCLinkPage::Press(int32 Button)
{
	if (Button == 0) FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); else if (Button == 1) FPlatformApplicationMisc::ClipboardCopy(*Url); // Blaze3D.openUri; copyToClipboard then accept(false)
	bOpen = false; if (OnClose) { const TFunction<void()> F = OnClose; F(); }
}
bool FMCLinkPage::Click(int32 Mx, int32 My) { bKeyboard = false; for (int32 i = 0; i < Nav.Items.Num(); ++i) { const FMCFocusItem& B = Nav.Items[i]; if (Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { MCSoundManager::PlayUi(); Press(i); return true; } } return false; }
bool FMCLinkPage::Key(int32 Vk, bool bShift)
{
	Vk = MCFe_Vk(Vk); if (Vk == 41) { Press(2); return true; } bKeyboard = true; if (Vk == 40 || Vk == 44) { const int32 i = Nav.PressSelection(); if (i >= 0) { MCSoundManager::PlayUi(); Press(i); } return true; } MCFe_NavKeys(Nav, Vk, bShift); return true;
}

// ---- PopupScreen ----
void FMCPopupPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	L.MenuBackground(W, H, MCFe_InWorld()); constexpr int32 Inner = 250 - 36; const int32 N = FMath::Max(1, Choices.Num()), BW = FMath::Min((Inner - 6 * (N - 1)) / N, 150), RowW = N * BW + 6 * (N - 1);
	FMCRichText Bold = Title; for (FMCTextRun& R : Bold) R.bBold = true; TArray<TArray<FMCRichText>> Texts; Texts.Add(MCFe_Split(Bold, Inner, MAX_int32)); for (const FMCRichText& M : Messages) Texts.Add(MCFe_Split(M, Inner, MAX_int32));
	int32 ColW = RowW, ColH = 20; for (const TArray<FMCRichText>& T : Texts) { ColW = FMath::Max(ColW, MCFe_Widest(T)); ColH += T.Num() * 9 + 12; }
	const int32 X = (int32)(0.5f * (W - ColW)); int32 Y = (int32)(0.5f * (H - ColH)); L.Sprite(TEXT("popup/background"), X - 18, Y - 18, ColW + 36, ColH + 36); // :120-122
	for (const TArray<FMCRichText>& T : Texts) Y = MCFe_Centered(L, T, X + ColW / 2, Y, -1) + 12;
	Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset();
	for (int32 i = 0; i < Choices.Num(); ++i)
	{
		FMCButton B; B.X = X + (ColW - RowW) / 2 + i * (BW + 6); B.Y = Y; B.W = BW; B.Id = 91631 + i; B.Text = Choices[i].Text; B.bKeyboard = bKeyboard; B.bFocused = bKeyboard && Nav.Focused == i; B.Draw(L, Mx, My, NowMs);
		Nav.Items.Add({ B.X, B.Y, B.W, B.H, true, i });
	}
}
void FMCPopupPage::Press(int32 I) { const TFunction<void()> F = Choices.IsValidIndex(I) ? Choices[I].Press : OnClose; if (F) F(); }
bool FMCPopupPage::Click(int32 Mx, int32 My) { bKeyboard = false; for (int32 i = 0; i < Nav.Items.Num(); ++i) { const FMCFocusItem& B = Nav.Items[i]; if (Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { MCSoundManager::PlayUi(); Press(i); return true; } } return false; }
bool FMCPopupPage::Key(int32 Vk, bool bShift)
{
	Vk = MCFe_Vk(Vk); if (Vk == 41) { Press(-1); return true; } bKeyboard = true; if (Vk == 40 || Vk == 44) { const int32 i = Nav.PressSelection(); if (i >= 0) { MCSoundManager::PlayUi(); Press(i); } return true; } MCFe_NavKeys(Nav, Vk, bShift); return true;
}

// ---- FriendsListConfirmScreen ----
void FMCFriendsConfirmPage::Open(TFunction<void(bool)> InCallback) { Callback = InCallback; bOpen = true; bBusy = bKeyboard = false; Link.bOpen = false; Nav.Items.Reset(); Nav.Focused = -1; }

void FMCFriendsConfirmPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	if (Link.bOpen) { Link.Draw(L, W, H, Mx, My, NowMs); return; }
	L.MenuBackground(W, H, MCFe_InWorld());
	FMCRichText Title = MCPlainText(MCLang(TEXT("options.friendsList.confirm.title"))); for (FMCTextRun& R : Title) R.bUnderlined = true;
	const FMCRichText Message = MCFe_WithLink(TEXT("options.friendsList.confirm.message"), TEXT("options.friendsList.confirm.message.link"), 0x5555FF); // BLUE, underlined
	Lines = MCFe_Split(Message, W - 180 - 8, 15); // FTW: maxWidth is the widget, the text loses the padding 4 on both sides
	const int32 BoxW = W - 180, BoxH = MCFe_Split(Message, BoxW, MAX_int32).Num() * 9 + 8; // FTW.updateHeight splits at the widget's own width
	const int32 RowW = 150 * 2 + 4, ColW = FMath::Max(FMath::Max(BoxW + 20, RowW), MCGui_Width(Title)), ColH = 9 + 8 + BoxH + 10 + 8 + 16 + 20; // the cell pads 10, 5, 10, 5 (FLC:29)
	const int32 X = (int32)(0.5f * (W - ColW)), Y = (int32)(0.5f * (H - ColH));
	L.Sprite(TEXT("friends/background_dark"), X - 18, Y - 18, ColW + 37, ColH + 37); // FLC.extractBackground (:62-73)
	L.String(Title, X + (int32)(0.5f * (ColW - MCGui_Width(Title))), Y, -1);
	TextX = X + (ColW - BoxW - 20) / 2 + 10 + BoxW / 2; TextY = Y + 9 + 8 + 5 + 4; MCFe_Centered(L, Lines, TextX, TextY, -1);
	if (bKeyboard && Nav.Focused == 0) { const int32 X0 = TextX - BoxW / 2, Y0 = TextY - 4; L.Fill(X0, Y0, X0 + BoxW, Y0 + 1, -1); L.Fill(X0, Y0 + BoxH - 1, X0 + BoxW, Y0 + BoxH, -1); L.Fill(X0, Y0 + 1, X0 + 1, Y0 + BoxH - 1, -1); L.Fill(X0 + BoxW - 1, Y0 + 1, X0 + BoxW, Y0 + BoxH - 1, -1); }
	Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset(); Nav.Items.Add({ TextX - BoxW / 2, TextY - 4, BoxW, BoxH, true, 0 });
	for (int32 i = 0; i < 2; ++i)
	{
		FMCButton B; B.X = X + (ColW - RowW) / 2 + i * 154; B.Y = Y + ColH - 20; B.W = 150; B.Id = 91611 + i; B.Text = MCPlainText(MCLang(i ? TEXT("options.friendsList.confirm.turnOff") : TEXT("options.friendsList.confirm.turnOn")));
		B.bKeyboard = bKeyboard; B.bFocused = bKeyboard && Nav.Focused == i + 1; B.Draw(L, Mx, My, NowMs); Nav.Items.Add({ B.X, B.Y, B.W, B.H, true, i + 1 });
	}
}
bool FMCFriendsConfirmPage::Click(int32 Mx, int32 My)
{
	if (Link.bOpen) return Link.Click(Mx, My); bKeyboard = false;
	if (MCFe_LinkAt(Lines, TextX, TextY, Mx, My)) { MCSoundManager::PlayUi(); Link.Open(MCLinks::PrivacySettings, true); return true; }
	for (int32 i = 1; i < Nav.Items.Num(); ++i) { const FMCFocusItem& B = Nav.Items[i]; if (Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { MCSoundManager::PlayUi(); const TFunction<void(bool)> F = Callback; if (F) F(i == 1); return true; } }
	return false;
}
bool FMCFriendsConfirmPage::Key(int32 Vk, bool bShift)
{
	if (Link.bOpen) return Link.Key(Vk, bShift); Vk = MCFe_Vk(Vk); const TFunction<void(bool)> F = Callback; if (Vk == 41) { if (F) F(false); return true; } bKeyboard = true;
	if (Vk == 40 || Vk == 44) { const int32 i = Nav.PressSelection(); if (i >= 0) MCSoundManager::PlayUi(); if (i == 0) Link.Open(MCLinks::PrivacySettings, true); else if (i > 0 && F) F(i == 1); return true; } // FTW.keyPressed runs the first link
	MCFe_NavKeys(Nav, Vk, bShift); return true;
}

// ---- FriendOptionsScreen over PlayerOptionsScreen ----
static TUniquePtr<FMCLivingVisual> GMCFeAvatar; // the portrait's body

void FMCFriendOptionsPage::Open(const FGuid& InId, const FString& InName, bool bInFriend)
{
	*this = FMCFriendOptionsPage(); bOpen = true; bFriend = bInFriend; Id = InId; Name = InName; if (const FMCTabList::FEntry* E = GMCHud.Tab.Find(Id)) Name = E->Name; // openPlayerOptions (FriendsOverlayScreen.java:257-303): the server's name first
	GMCFeAvatar = FMCLivingVisual::Create(TEXT("minecraft:player"));
}

void FMCFriendOptionsPage::Buttons() // refreshState (POS:217-259), updateFriendButtons (:268-291), setFriendButtonStates (:293-317)
{
	const bool bList = GMCSocial.State() == EMCFriendListState::Success; const EMCFriendState S = GMCSocial.FriendState(Id); const EMCFriendAction P = bList ? GMCSocial.Pending(Id) : EMCFriendAction::None;
	const bool bIncoming = bList && S == EMCFriendState::RequestReceived, bNone = P == EMCFriendAction::None;
	Friend.Sprite = Friend.SpriteHighlighted = TEXT("friends/cancel"); Friend.SW = Friend.SH = 12; Friend.bText = true; Friend.B.Id = 91621;
	if (bList && !bIncoming) { Friend.B.Text = MCPlainText(MCLang(S == EMCFriendState::Friends ? TEXT("gui.player_options.unfriend") : S == EMCFriendState::RequestSent ? TEXT("gui.player_options.cancel_request") : TEXT("gui.player_options.send_request"))); Friend.bIcon = S == EMCFriendState::RequestSent; }
	else if (!Friend.B.Text.Num()) { Friend.B.Text = MCPlainText(MCLang(TEXT("gui.player_options.send_request"))); Friend.bIcon = false; }
	Friend.B.bActive = bList && bNone; Friend.bLoading = P == EMCFriendAction::AddFriend || P == EMCFriendAction::RemoveFriend || P == EMCFriendAction::RevokeOutgoing; Friend.B.bVisible = !bIncoming;
	Accept.B.bVisible = Decline.B.bVisible = bIncoming; Accept.B.bActive = Decline.B.bActive = bNone; Accept.bText = Decline.bText = true; Accept.bLoading = P == EMCFriendAction::AcceptIncoming; Decline.bLoading = P == EMCFriendAction::DeclineIncoming;
	Accept.B.Text = MCPlainText(MCLang(TEXT("gui.friends.accept"))); Decline.B.Text = MCPlainText(MCLang(TEXT("gui.friends.decline")));
	const bool bMuted = GMCGameScreens.Social.IsHidden(Id); Mute.Text = MCPlainText(MCLang(bMuted ? TEXT("gui.player_options.unmute") : TEXT("gui.player_options.mute"))); Mute.TooltipKey = bMuted ? TEXT("gui.player_options.unmute.tooltip") : TEXT("gui.player_options.mute.tooltip");
	const FMCReportButton RB = MCReportUi_PlayerButton(Id); Report.Text = MCPlainText(RB.Text); Report.bActive = RB.bActive; Report.TooltipKey = RB.TipKey; bDraft = RB.bIcon; // POS:143-146, :233-245
}

void FMCFriendOptionsPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double NowMs)
{
	if (Reporting()) { GMCReportUi.Draw(L, W, H, Mx, My, NowMs); return; }
	const int32 OMx = bPopup ? -1 : Mx, OMy = bPopup ? -1 : My; Buttons(); const bool bIn = MCFe_InWorld();
	L.MenuBackground(W, H, bIn); // extractMenuBackground (POS:329-347) with the 21 high header and the 33 high footer
	L.Texture(bIn ? TEXT("textures/gui/inworld_menu_list_background.png") : TEXT("textures/gui/menu_list_background.png"), 0, 21, W, H - 33, W, H - 54, 32, 32);
	L.Texture(bIn ? TEXT("textures/gui/inworld_header_separator.png") : TEXT("textures/gui/header_separator.png"), 0, 19, 0, 0, W, 2, 32, 2); L.Texture(bIn ? TEXT("textures/gui/inworld_footer_separator.png") : TEXT("textures/gui/footer_separator.png"), 0, H - 33, 0, 0, W, 2, 32, 2);
	L.Centered(MCPlainText(MCLang(TEXT("gui.player_options.title"))), W / 2, 6, -1);
	EMCPresence P = !bFriend && GMCHud.Tab.Find(Id) ? EMCPresence::Online : EMCPresence::Offline; if (bFriend) for (const FMCPresenceDto& D : GMCSocial.Presence()) if (D.Id == Id) { P = D.Status; break; } // FO.applyPresenceUpdate
	const EMCFriendVisibility V = GMCSocial.Visibility(Id); FString Status = MCLang(*(TEXT("gui.friends.presence.status.") + FString(MCPresence_Name(P)).ToLower())); // PSW:52-68
	if (V != EMCFriendVisibility::Normal) Status = MCLang(V == EMCFriendVisibility::Muted ? TEXT("gui.player_options.status.muted") : TEXT("gui.player_options.status.blocked")).Replace(TEXT("%s"), *Status);
	const FMCRichText NameText = MCPlainText(Name), StatusText = MCPlainText(Status); const int32 NameW = L.WidthOf(NameText);
	const int32 ColW = FMath::Max(26 + 5 + FMath::Max(NameW, L.WidthOf(StatusText)), 200), CX = (W - (110 + 10 + ColW)) / 2, CY = 21 + (H - 54 - 160) / 2, WX = CX + 120, WY = CY + (160 - 118) / 2; // as MCPlayerOptionsScreen.cpp lays the same screen out
	const int32 Scale = FMath::Max(1, MCGui_ScaleNow()), PW = 110 * Scale, PH = 160 * Scale, Age = (int32)FMath::Fmod(NowMs / 50.0, 1.0e9);
	if (GMCFeAvatar && (!bAvatar || Age != LastAge || OMx != LastMx || OMy != LastMy || Scale != LastScale))
	{
		if (Age != LastAge) { FMCEntityRecord R; R.TypeName = TEXT("minecraft:player"); R.Uuid = Id; R.bOnGround = true; R.Metadata.FindOrAdd(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION).IntVal = 127; GMCFeAvatar->Tick(R); }
		LastAge = Age; LastMx = OMx; LastMy = OMy; LastScale = Scale; float Rot[3];
		const FMCPose Pose = MCGuiEntity_FollowMouse(CX, CY, CX + 110, CY + 160, 72.0F, 0.0625F, (float)OMx, (float)OMy, 0.0025F, 1.8F, 1.62F, (double)Scale, Rot[0], Rot[1], Rot[2]);
		FMCItemMeshes M; const FVector Save[2] = { GMCModelLight[0], GMCModelLight[1] }; FVector UI[2]; MCGuiEntity_UiLight(UI); GMCModelLight[0] = UI[0]; GMCModelLight[1] = UI[1];
		const bool bBody = GMCFeAvatar->EmitTo(Pose, 1.0f, FVector2D(240, 240), M, Rot); GMCModelLight[0] = Save[0]; GMCModelLight[1] = Save[1];
		TArray<FColor> Px; if (bBody && MCGuiEntity_Raster(M, PW, PH, Px) && Px.Num() == PW * PH) { MCGui_SetPicture(TEXT("friend_options_avatar"), PW, PH, Px); bAvatar = true; }
	}
	if (bAvatar) L.Texture(TEXT("friend_options_avatar"), CX, CY, 0, 0, 110, 160, 110, 160, -1);
	L.Fill(WX, WY, WX + 26, WY + 26, -16777216); L.Texture(TEXT("head:") + Id.ToString(), WX + 1, WY + 1, 8, 8, 24, 24, 64, 64); L.Texture(TEXT("hat:") + Id.ToString(), WX + 1, WY + 1, 40, 8, 24, 24, 64, 64);
	NameBtn.Id = 91622; NameBtn.X = WX + 31; NameBtn.Y = WY + 4; NameBtn.W = NameW; NameBtn.H = 9; NameBtn.TooltipKey = TEXT("chat.copy");
	L.String(NameText, NameBtn.X, NameBtn.Y, -1); L.String(StatusText, NameBtn.X, NameBtn.Y + 11, P == EMCPresence::Offline ? -6250336 : -16711936);
	const int32 FY = WY + 46; Friend.B.X = WX; Friend.B.Y = FY; Friend.B.W = 200;
	Accept.Set(91623, WX, FY, 98, TEXT("friends/accept"), TEXT("friends/accept_highlighted"), 18, 18, TEXT("gui.friends.accept.tooltip")); Decline.Set(91624, WX + 102, FY, 98, TEXT("friends/reject"), TEXT("friends/reject_highlighted"), 18, 18, TEXT("gui.friends.decline.tooltip"));
	Mute.Id = 91625; Mute.X = WX; Mute.Y = FY + 26; Report.Id = 91626; Report.X = WX; Report.Y = FY + 52; Done.Id = 91627; Done.X = (W - 200) / 2; Done.Y = H - 33 + 6; Done.Text = MCPlainText(MCLang(TEXT("gui.done")));
	FMCButton* All[7] = { &NameBtn, &Accept.B, &Decline.B, &Friend.B, &Mute, &Report, &Done }; Nav.ScreenW = W; Nav.ScreenH = H; Nav.Items.Reset(); // visitWidgets order
	for (int32 i = 0; i < 7; ++i) { FMCButton& B = *All[i]; B.bKeyboard = bKeyboard; B.bFocused = bKeyboard && !bPopup && Nav.Focused == i; const bool bBusy = (i == 1 && Accept.bLoading) || (i == 2 && Decline.bLoading) || (i == 3 && Friend.bLoading); if (!bPopup) Nav.Items.Add({ B.X, B.Y, B.W, B.H, B.bVisible && B.bActive && !bBusy, i }); }
	if (NameBtn.bFocused || (OMx >= NameBtn.X && OMy >= NameBtn.Y && OMx < NameBtn.X + NameW && OMy < NameBtn.Y + 9)) L.Fill(NameBtn.X, NameBtn.Y + 9, NameBtn.X + NameW, NameBtn.Y + 10, -1); // PlainTextButton underlines the label while highlighted
	Friend.Draw(L, OMx, OMy, NowMs); Accept.Draw(L, OMx, OMy, NowMs); Decline.Draw(L, OMx, OMy, NowMs); Mute.Draw(L, OMx, OMy, NowMs); if (bDraft) MCReportUi_DrawIconButton(L, Report, OMx, OMy, NowMs); else Report.Draw(L, OMx, OMy, NowMs); Done.Draw(L, OMx, OMy, NowMs);
	if (!bPopup)
	{
		MCWidgetTooltip(L, NameBtn, Mx, My, NowMs, W, H); Accept.Tooltip(L, Mx, My, NowMs, W, H); Decline.Tooltip(L, Mx, My, NowMs, W, H); Friend.Tooltip(L, Mx, My, NowMs, W, H); MCWidgetTooltip(L, Mute, Mx, My, NowMs, W, H); MCWidgetTooltip(L, Report, Mx, My, NowMs, W, H); return;
	}
	// confirmRemoveFriend (POS:361-367): PopupScreen, 250 wide with 18 of border, spacing 12, two buttons of (214 - 6) / 2
	FMCRichText Title = MCPlainText(MCLang(TEXT("gui.player_options.unfriend"))); for (FMCTextRun& R : Title) R.bBold = true;
	const TArray<FMCRichText> TL = MCFe_Split(Title, 214, MAX_int32), ML = MCFe_Split(MCPlainText(MCLang(TEXT("gui.player_options.unfriend.confirm"))), 214, MAX_int32);
	const int32 PopW = FMath::Max(214, FMath::Max(MCFe_Widest(TL), MCFe_Widest(ML))), PopH = TL.Num() * 9 + 12 + ML.Num() * 9 + 12 + 20, PX = (int32)(0.5f * (W - PopW)); int32 PY = (int32)(0.5f * (H - PopH));
	L.InGameBackground(W, H); L.Sprite(TEXT("popup/background"), PX - 18, PY - 18, PopW + 36, PopH + 36);
	PY = MCFe_Centered(L, TL, PX + PopW / 2, PY, -1) + 12; PY = MCFe_Centered(L, ML, PX + PopW / 2, PY, -1) + 12;
	PopYes.Id = 91628; PopYes.X = PX + (PopW - 214) / 2; PopYes.Y = PY; PopYes.W = 104; PopYes.Text = MCPlainText(MCLang(TEXT("gui.remove"))); PopNo.Id = 91629; PopNo.X = PopYes.X + 110; PopNo.Y = PY; PopNo.W = 104; PopNo.Text = MCPlainText(MCLang(TEXT("gui.cancel")));
	Nav.Items.Add({ PopYes.X, PY, 104, 20, true, 7 }); Nav.Items.Add({ PopNo.X, PY, 104, 20, true, 8 });
	PopYes.bKeyboard = PopNo.bKeyboard = bKeyboard; PopYes.bFocused = bKeyboard && Nav.Focused == 0; PopNo.bFocused = bKeyboard && Nav.Focused == 1; PopYes.Draw(L, Mx, My, NowMs); PopNo.Draw(L, Mx, My, NowMs);
}

void FMCFriendOptionsPage::Press(int32 Button) // the payloads of Nav.Items
{
	const EMCFriendState S = GMCSocial.FriendState(Id);
	if (Button == 0) FPlatformApplicationMisc::ClipboardCopy(*Name);
	else if (Button == 1) GMCSocial.Perform(Id, EMCFriendAction::AcceptIncoming);
	else if (Button == 2) GMCSocial.Perform(Id, EMCFriendAction::DeclineIncoming);
	else if (Button == 3) { if (S == EMCFriendState::Friends) { bPopup = true; Nav.Focused = -1; } else if (S == EMCFriendState::NotFriends) GMCSocial.Perform(Id, EMCFriendAction::AddFriend); else if (S == EMCFriendState::RequestSent) GMCSocial.Perform(Id, EMCFriendAction::RevokeOutgoing); } // POS:99-111
	else if (Button == 4) // muteOrUnmute (POS:379-394)
	{
		TSet<FGuid>& Hidden = GMCGameScreens.Social.Hidden; const bool bMuted = Hidden.Contains(Id); if (bMuted) Hidden.Remove(Id); else Hidden.Add(Id);
		const FString Msg = MCLang(bMuted ? TEXT("gui.player_options.unmute.feedback") : TEXT("gui.player_options.mute.feedback")).Replace(TEXT("%s"), *Name); GMCHud.Chat.Add(MCPlainText(Msg), FMCChat::System); GMCNarrator.SaySystemNow(Msg);
	}
	else if (Button == 5) MCReportUi_ReportPlayer(Id, Name, GMCSocial.IsBlocked(Id), [] {}); // report (POS:381-398); the way back is this page
	else if (Button == 6) bOpen = false; // onClose -> setScreen(lastScreen)
	else if (Button == 7) { bPopup = false; Nav.Focused = -1; GMCSocial.Perform(Id, EMCFriendAction::RemoveFriend); }
	else if (Button == 8) { bPopup = false; Nav.Focused = -1; }
}
bool FMCFriendOptionsPage::Reporting() const { return bOpen && GMCReportUi.IsOpen(); }
bool FMCFriendOptionsPage::Click(int32 Mx, int32 My)
{
	if (Reporting()) return GMCReportUi.Click(Mx, My, 0);
	bKeyboard = false; for (const FMCFocusItem& B : TArray<FMCFocusItem>(Nav.Items)) if (B.bActive && Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H) { MCSoundManager::PlayUi(); Press(B.Payload); return true; } return false;
}
bool FMCFriendOptionsPage::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Reporting()) return GMCReportUi.Key(Vk == 27 ? 41 : Vk, bShift, bCtrl);
	Vk = MCFe_Vk(Vk); if (Vk == 41) { if (bPopup) { bPopup = false; Nav.Focused = -1; } else bOpen = false; return true; } bKeyboard = true;
	if (Vk == 40 || Vk == 44) { const int32 i = Nav.PressSelection(); if (i >= 0) { MCSoundManager::PlayUi(); Press(Nav.Items[i].Payload); } return true; } MCFe_NavKeys(Nav, Vk, bShift); return true;
}
