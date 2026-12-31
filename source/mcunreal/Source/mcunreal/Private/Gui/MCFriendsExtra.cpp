#include "Gui/MCFriendsExtra.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityRender.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCSkins.h"
#include "Gui/MCChat.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCPortrait.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCRowList.h"
#include "Gui/MCTooltip.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "Net/MCFriendsService.h"
#include "Sound/MCSoundManager.h"

namespace
{
constexpr int32 Line = 9, Gap = 8, White = -1; FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); } FMCRichText Bold(FMCRichText T) { for (FMCTextRun& R : T) R.bBold = true; return T; } FMCRichText Under(FMCRichText T) { for (FMCTextRun& R : T) R.bUnderlined = true; return T; }
TArray<FMCRichText> Lines(const FMCRichText& T, int32 W, int32 Most = MAX_int32) { TArray<FMCRichText> L; MCGui_Split(T, W, L); if (L.Num() > Most) L.SetNum(Most); return L; } int32 WidestOf(const TArray<FMCRichText>& L) { int32 W = 0; for (const FMCRichText& T : L) W = FMath::Max(W, MCGui_Width(T)); return W; }
void Edge(FMCGuiList& L, int32 X, int32 Y, int32 W, int32 H) { L.Fill(X, Y, X + W, Y + 1, White); L.Fill(X, Y + H - 1, X + W, Y + H, White); L.Fill(X, Y + 1, X + 1, Y + H - 1, White); L.Fill(X + W - 1, Y + 1, X + W, Y + H - 1, White); }
}

// ---- texts with a link ----

bool MCFe_InWorld() { return GMCBootState == EMCBootState::Playing; }
FMCRichText MCFe_WithLink(const TCHAR* Key, const TCHAR* LinkKey, int32 LinkColor, int32 BaseColor)
{
	FMCRichText R; const auto Add = [&R](const FString& Text, int32 Color, bool bLink) { if (Text.IsEmpty()) return; FMCTextRun& N = R.AddDefaulted_GetRef(); N.Text = Text; N.bUnderlined = bLink; N.bHasColor = Color >= 0; if (Color >= 0) N.Color = Color; }; FString Before = MCLang(Key), After; const bool bHas = Before.Split(TEXT("%s"), &Before, &After, ESearchCase::CaseSensitive); Add(Before, BaseColor, false); if (bHas) { Add(MCLang(LinkKey), LinkColor, true); Add(After, BaseColor, false); } return R;
}
int32 MCFe_Centered(FMCGuiList& L, const TArray<FMCRichText>& All, int32 Mid, int32 Y, int32 Color) { for (const FMCRichText& T : All) { L.Centered(T, Mid, Y, Color); Y += Line; } return Y; }
bool MCFe_LinkAt(const TArray<FMCRichText>& All, int32 Mid, int32 Y, int32 Mx, int32 My) { const int32 I = My < Y ? -1 : (My - Y) / Line; if (!All.IsValidIndex(I)) return false; double X = Mid - MCGui_Width(All[I]) / 2; for (const FMCTextRun& R : All[I]) { const double W = MCGui_WidthF({ R }); if (R.bUnderlined && Mx >= X && Mx < X + W) return true; X += W; } return false; }

// ---- a button with a picture ----

void FMCSpriteButton::Set(int32 Id, int32 X, int32 Y, int32 W, const TCHAR* InSprite, const TCHAR* InHighlighted, int32 InSW, int32 InSH, const TCHAR* Tooltip) { B.Id = Id; B.X = X; B.Y = Y; B.W = W; B.H = 20; Sprite = InSprite; SpriteHighlighted = InHighlighted ? InHighlighted : InSprite; SW = InSW; SH = InSH; B.TooltipKey = Tooltip ? Tooltip : TEXT(""); }
void FMCSpriteButton::Draw(FMCGuiList& L, int32 Mx, int32 My, double Ms) const
{
	if (!B.bVisible) return; if (bLoading) { L.Sprite(TEXT("widget/button_disabled"), B.X, B.Y, B.W, B.H); L.Sprite(TEXT("widget/loading"), B.X + (B.W - 5) / 2, B.Y + (B.H - 2) / 2, 5, 2); return; } if (!bIcon) { B.Draw(L, Mx, My, Ms); return; }
	FMCButton Bare = B; Bare.Text.Reset(); Bare.Draw(L, Mx, My, Ms); const bool bLit = B.bKeyboard ? B.bFocused : Mx >= B.X && My >= B.Y && Mx < B.X + B.W && My < B.Y + B.H; int32 X = B.X + B.W / 2 - SW / 2;
	if (bText) { const int32 From = B.X + 2, To = B.X + B.W - SW - 4, Mid = B.X + B.W / 2, Wide = L.WidthOf(B.Text); MCScrollingLabel(L, MCWidgetLabel(B.Text, B.bActive), Mid, From, To, B.Y, B.Y + B.H, Ms); X = Wide < To - From + 2 ? Mid + Wide / 2 + 4 : B.X + B.W - SW - 2; } L.Sprite(bLit ? SpriteHighlighted : Sprite, X, B.Y + B.H / 2 - SH / 2, SW, SH); // behind the words
}
void FMCSpriteButton::Tooltip(FMCGuiList& L, int32 Mx, int32 My, double Ms, int32 W, int32 H) const { if (!B.bVisible) return; FMCButton T = B; if (bLoading) T.TooltipKey = TEXT("gui.loading"); MCWidgetTooltip(L, T, Mx, My, Ms, W, H); }

// ---- what the small pages have in common ----

void FMCSmallPage::Button(FMCGuiList& L, int32 Id, const FMCRichText& Text, int32 X, int32 Y, int32 W, int32 Mx, int32 My, double Ms) { FMCButton B; B.Id = 91600 + Nav.Items.Num(); B.X = X; B.Y = Y; B.W = W; B.Text = Text; B.bKeyboard = bKeyboard; B.bFocused = Stands(); B.Draw(L, Mx, My, Ms); Part(Id, B); }
bool FMCSmallPage::Click(int32 Mx, int32 My) { bKeyboard = false; const FMCFocusItem* P = Nav.Items.FindByPredicate([=](const FMCFocusItem& I) { return I.bActive && Mx >= I.X && My >= I.Y && Mx < I.X + I.W && My < I.Y + I.H; }); if (!P) return false; const int32 Id = P->Payload; MCSoundManager::PlayUi(); Press(Id); return true; }
bool FMCSmallPage::Key(int32 Vk, bool bShift)
{
	using namespace MCMenuKey; if (Vk == Esc || Vk == 27) { Escape(); return true; } bKeyboard = true; if (Presses(Vk) || Vk == 13) { if (const int32 I = Nav.PressSelection(); I >= 0) { MCSoundManager::PlayUi(); Press(Nav.Items[I].Payload); } } else if (Tabs(Vk)) Nav.Tab(!bShift); else if (Vk >= Right && Vk <= Up) Nav.Arrow(Vk == Up ? 0 : Vk == Down ? 1 : Vk == Left ? 2 : 3); return true;
}

// ---- a link ----

void FMCLinkPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	constexpr int32 Each = 100, Row = 3 * Each + 8; L.MenuBackground(W, H, MCFe_InWorld()); TArray<TArray<FMCRichText>> Texts; if (!bPrivacy) Texts = { { Say(TEXT("chat.link.confirmTrusted")) }, Lines(MCPlainText(Url), W - 50, 15) };
	else { FMCRichText Head = Under(Say(TEXT("gui.privacy_link.title"))); for (FMCTextRun& R : Head) { R.bHasColor = true; R.Color = 0xFFFF00; } Texts = { Lines(Head, W - 50, 4), Lines(Say(TEXT("gui.privacy_link.message")), W - 50, 15), { MCPlainText(Url) } }; }
	int32 High = 36, Wide = Row; for (const auto& T : Texts) { High += T.Num() * Line + Gap; Wide = FMath::Max(Wide, WidestOf(T)); } const int32 Mid = (W - Wide) / 2 + Wide / 2; int32 Y = (H - High) / 2; for (const auto& T : Texts) Y = MCFe_Centered(L, T, Mid, Y, White) + Gap;
	Begin(W, H); static const TCHAR* const Keys[] = { TEXT("chat.link.open"), TEXT("chat.copy"), TEXT("gui.cancel") }; for (const int32 I : { Go, Copy, No }) Button(L, I, Say(Keys[I]), (W - Wide) / 2 + (Wide - Row) / 2 + I * (Each + 4), Y + 16, Each, Mx, My, Ms);
}
void FMCLinkPage::Press(int32 Id) { if (Id == Go) FPlatformProcess::LaunchURL(*Url, nullptr, nullptr); else if (Id == Copy) FPlatformApplicationMisc::ClipboardCopy(*Url); bOpen = false; if (const TFunction<void()> F = OnClose) F(); }

// ---- a message ----

void FMCPopupPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	constexpr int32 Inner = 214, Rim = 18, Between = 6, Under_ = 12; if (bOver) L.Gradient(0, 0, W, H, 0xC0101010, 0xD0101010); else L.MenuBackground(W, H, MCFe_InWorld()); const int32 Num = FMath::Max(Choices.Num(), 1), Each = FMath::Min((Inner - Between * (Num - 1)) / Num, 150), Row = Num * Each + Between * (Num - 1);
	TArray<TArray<FMCRichText>> Texts = { Lines(Bold(Title), Inner) }; for (const FMCRichText& M : Messages) Texts.Add(Lines(M, Inner)); int32 Wide = Row, High = 20; for (const auto& T : Texts) { Wide = FMath::Max(Wide, WidestOf(T)); High += T.Num() * Line + Under_; } const int32 X = (W - Wide) / 2; int32 Y = (H - High) / 2;
	L.Sprite(TEXT("popup/background"), X - Rim, Y - Rim, Wide + 2 * Rim, High + 2 * Rim); for (const auto& T : Texts) Y = MCFe_Centered(L, T, X + Wide / 2, Y, White) + Under_; Begin(W, H); for (int32 I = 0; I < Choices.Num(); ++I) Button(L, I, Choices[I].Text, X + (Wide - Row) / 2 + I * (Each + Between), Y, Each, Mx, My, Ms);
}

// ---- whether to use the list of friends ----

void FMCFriendsConfirmPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	if (Link.bOpen) { Link.Draw(L, W, H, Mx, My, Ms); return; } L.MenuBackground(W, H, MCFe_InWorld()); constexpr int32 Each = 150, Row = 2 * Each + 4; const FMCRichText Title = Under(Say(TEXT("options.friendsList.confirm.title"))), Message = MCFe_WithLink(TEXT("options.friendsList.confirm.message"), TEXT("options.friendsList.confirm.message.link"), 0x5555FF);
	const int32 BoxW = W - 180, BoxH = ::Lines(Message, BoxW).Num() * Line + 8, Wide = FMath::Max(FMath::Max(BoxW + 20, Row), MCGui_Width(Title)), High = BoxH + 71, X = (W - Wide) / 2, Y = (H - High) / 2; L.Sprite(TEXT("friends/background_dark"), X - 18, Y - 18, Wide + 37, High + 37); L.String(Title, X + (Wide - MCGui_Width(Title)) / 2, Y, White);
	Lines = ::Lines(Message, BoxW - 8, 15); TextX = X + (Wide - BoxW) / 2 + BoxW / 2; TextY = Y + 26; MCFe_Centered(L, Lines, TextX, TextY, White); Begin(W, H); FMCButton Box; Box.X = TextX - BoxW / 2; Box.Y = TextY - 4; Box.W = BoxW; Box.H = BoxH; if (Stands()) Edge(L, Box.X, Box.Y, BoxW, BoxH); Part(Text, Box);
	Button(L, Yes, Say(TEXT("options.friendsList.confirm.turnOn")), X + (Wide - Row) / 2, Y + High - 20, Each, Mx, My, Ms); Button(L, No, Say(TEXT("options.friendsList.confirm.turnOff")), X + (Wide - Row) / 2 + Each + 4, Y + High - 20, Each, Mx, My, Ms);
}
bool FMCFriendsConfirmPage::Click(int32 Mx, int32 My) { if (Link.bOpen) return Link.Click(Mx, My); const FMCFocusItem* T = Nav.Items.Num() ? &Nav.Items[0] : nullptr; if (T && Mx >= T->X && My >= T->Y && Mx < T->X + T->W && My < T->Y + T->H && !MCFe_LinkAt(Lines, TextX, TextY, Mx, My)) return false; return FMCSmallPage::Click(Mx, My); } // in the text only the link does something
void FMCFriendsConfirmPage::Press(int32 Id) { if (Id == Text) { Link.Open(MCLinks::PrivacySettings, true); return; } if (const TFunction<void(bool)> F = Callback) F(Id == Yes); }

// ---- a player ----

static FMCPortrait Avatar(TEXT("friend_options_avatar")); static TUniquePtr<FMCLivingVisual> Body; static int32 BodyAge = -1;
void FMCFriendOptionsPage::Open(const FGuid& InId, const FString& InName, bool bInFriend) { *this = FMCFriendOptionsPage(); Fresh(); bFriend = bInFriend; Id = InId; const FMCTabList::FEntry* E = GMCHud.Tab.Find(Id); Name = E ? E->Name : InName; Body = FMCLivingVisual::Create(TEXT("minecraft:player")); BodyAge = -1; }
bool FMCFriendOptionsPage::Reporting() const { return bOpen && GMCReportUi.IsOpen(); }

void FMCFriendOptionsPage::Draw(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	if (Reporting()) { GMCReportUi.Draw(L, W, H, Mx, My, Ms); return; } constexpr int32 DollW = 110, DollH = 160, Top = 21, Foot = 33; const int32 X_ = bAsks ? -1 : Mx, Y_ = bAsks ? -1 : My; const FString In = MCFe_InWorld() ? TEXT("textures/gui/inworld_") : TEXT("textures/gui/"); // under the question nothing lights up
	L.MenuBackground(W, H, MCFe_InWorld()); L.Texture(In + TEXT("menu_list_background.png"), 0, Top, W, H - Foot, W, H - Top - Foot, 32, 32); L.Texture(In + TEXT("header_separator.png"), 0, Top - 2, 0, 0, W, 2, 32, 2); L.Texture(In + TEXT("footer_separator.png"), 0, H - Foot, 0, 0, W, 2, 32, 2); L.Centered(Say(TEXT("gui.player_options.title")), W / 2, 6, White);

	EMCPresence Where = !bFriend && GMCHud.Tab.Find(Id) ? EMCPresence::Online : EMCPresence::Offline; if (bFriend) if (const auto* P = GMCSocial.Presence().FindByPredicate([this](const FMCPresenceDto& D) { return D.Id == Id; })) Where = P->Status; FString State = MCLang(*(TEXT("gui.friends.presence.status.") + FString(MCPresence_Name(Where)).ToLower()));
	if (const EMCFriendVisibility V = GMCSocial.Visibility(Id); V != EMCFriendVisibility::Normal) State = MCLang(V == EMCFriendVisibility::Muted ? TEXT("gui.player_options.status.muted") : TEXT("gui.player_options.status.blocked")).Replace(TEXT("%s"), *State); const FMCRichText NameText = MCPlainText(Name), StateText = MCPlainText(State);
	const int32 NameW = L.WidthOf(NameText), Side = FMath::Max(31 + FMath::Max(NameW, L.WidthOf(StateText)), 200), Cx = (W - DollW - 10 - Side) / 2, Cy = Top + (H - Top - Foot - DollH) / 2, X = Cx + DollW + 10, Y = Cy + 21, Row = Y + 46;

	const int32 Age = (int32)FMath::Fmod(Ms / 50, 1e9); if (Body && Age != BodyAge) { BodyAge = Age; FMCEntityRecord R; R.TypeName = TEXT("minecraft:player"); R.Uuid = Id; R.bOnGround = true; R.Metadata.FindOrAdd(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION).IntVal = 127; Body->Tick(R); }
	if (Body) Avatar.Watch(L, FIntRect(Cx, Cy, Cx + DollW, Cy + DollH), FMath::Max(1, MCGui_ScaleNow()), 72, 0.0625f, FVector2D(X_, Y_), 1.8f, 1.62f, HashCombineFast(GetTypeHash(Id), Age), false, [](const FMCPose& Outer, const float* Turn, FMCItemMeshes& Out) { return Body->EmitTo(Outer, 1, FVector2D(240, 240), Out, Turn); }, 0.0025f);
	L.Fill(X, Y, X + 26, Y + 26, (int32)0xFF000000); for (const TCHAR* Part_ : { TEXT("head:"), TEXT("hat:") }) L.Texture(Part_ + Id.ToString(), X + 1, Y + 1, Part_[1] == 'e' ? 8 : 40, 8, 24, 24, 64, 64); L.String(NameText, X + 31, Y + 4, White); L.String(StateText, X + 31, Y + 15, Where == EMCPresence::Offline ? (int32)0xFFA0A0A0 : (int32)0xFF00FF00);

	Begin(W, H); TArray<FMCButton> Tips; const auto Lay = [&](int32 What, FMCSpriteButton B, bool bWorks) { B.B.Id = 91620 + What; B.B.H = B.B.H; B.B.bActive = bWorks; B.B.bKeyboard = bKeyboard; B.B.bFocused = !bAsks && Stands(); if (What != CopyName) B.Draw(L, X_, Y_, Ms); if (!bAsks) { Part(What, B.B, bWorks && !B.bLoading); if (B.bLoading) B.B.TooltipKey = TEXT("gui.loading"); Tips.Add(B.B); } return B.B.bFocused; };
	const auto Make = [](int32 Bx, int32 By, int32 Bw, const FMCRichText& Text, const TCHAR* Tip = nullptr) { FMCSpriteButton B; B.Set(0, Bx, By, Bw, TEXT(""), nullptr, 0, 0, Tip); B.B.Text = Text; B.bText = true; B.bIcon = false; return B; }; const auto Pictured = [&Make](FMCSpriteButton B, const TCHAR* Sprite, const TCHAR* Lit, int32 Size) { B.Sprite = Sprite; B.SpriteHighlighted = Lit ? Lit : Sprite; B.SW = B.SH = Size; B.bIcon = true; return B; };
	FMCSpriteButton Copy = Make(X + 31, Y + 4, NameW, NameText, TEXT("chat.copy")); Copy.B.H = Line; const bool bOnName = X_ >= X + 31 && X_ < X + 31 + NameW && Y_ >= Y + 4 && Y_ < Y + 13; if (Lay(CopyName, Copy, true) || (bOnName && !bKeyboard)) L.Fill(X + 31, Y + 13, X + 31 + NameW, Y + 14, White);
	const bool bList = GMCSocial.State() == EMCFriendListState::Success; const EMCFriendState Is = bList ? GMCSocial.FriendState(Id) : EMCFriendState::NotFriends; const EMCFriendAction Runs = bList ? GMCSocial.Pending(Id) : EMCFriendAction::None; const bool bRests = Runs == EMCFriendAction::None;
	if (Is == EMCFriendState::RequestReceived)
	{
		FMCSpriteButton Yes = Pictured(Make(X, Row, 98, Say(TEXT("gui.friends.accept")), TEXT("gui.friends.accept.tooltip")), TEXT("friends/accept"), TEXT("friends/accept_highlighted"), 18), No = Pictured(Make(X + 102, Row, 98, Say(TEXT("gui.friends.decline")), TEXT("gui.friends.decline.tooltip")), TEXT("friends/reject"), TEXT("friends/reject_highlighted"), 18); Yes.bLoading = Runs == EMCFriendAction::AcceptIncoming; No.bLoading = Runs == EMCFriendAction::DeclineIncoming; Lay(Accept, Yes, bRests); Lay(Decline, No, bRests);
	}
	else { FMCSpriteButton B = Make(X, Row, 200, Say(Is == EMCFriendState::Friends ? TEXT("gui.player_options.unfriend") : Is == EMCFriendState::RequestSent ? TEXT("gui.player_options.cancel_request") : TEXT("gui.player_options.send_request"))); if (Is == EMCFriendState::RequestSent) B = Pictured(B, TEXT("friends/cancel"), nullptr, 12); B.bLoading = !bRests; Lay(Friend, B, bList && bRests); }
	const bool bMuted = GMCGameScreens.Social.IsHidden(Id); Lay(Mute, Make(X, Row + 26, 200, Say(bMuted ? TEXT("gui.player_options.unmute") : TEXT("gui.player_options.mute")), bMuted ? TEXT("gui.player_options.unmute.tooltip") : TEXT("gui.player_options.mute.tooltip")), true);
	const FMCReportButton R = MCReportUi_PlayerButton(Id); FMCSpriteButton Rb = Make(X, Row + 52, 200, MCPlainText(R.Text), *R.TipKey); if (R.bIcon) Rb = Pictured(Rb, TEXT("icon/draft_report"), nullptr, 15); Lay(Report, Rb, R.bActive); Lay(Done, Make((W - 200) / 2, H - Foot + 6, 200, Say(TEXT("gui.done"))), true);
	if (bAsks) DrawQuestion(L, W, H, Mx, My, Ms); else for (const FMCButton& B : Tips) MCWidgetTooltip(L, B, Mx, My, Ms, W, H);
}
void FMCFriendOptionsPage::DrawQuestion(FMCGuiList& L, int32 W, int32 H, int32 Mx, int32 My, double Ms)
{
	constexpr int32 Inner = 214; const TArray<FMCRichText> Head = Lines(Bold(Say(TEXT("gui.player_options.unfriend"))), Inner), Text = Lines(Say(TEXT("gui.player_options.unfriend.confirm")), Inner); const int32 Wide = FMath::Max3(Inner, WidestOf(Head), WidestOf(Text)), High = (Head.Num() + Text.Num()) * Line + 44, X = (W - Wide) / 2; int32 Y = (H - High) / 2;
	L.InGameBackground(W, H); L.Sprite(TEXT("popup/background"), X - 18, Y - 18, Wide + 36, High + 36); Y = MCFe_Centered(L, Head, X + Wide / 2, Y, White) + 12; Y = MCFe_Centered(L, Text, X + Wide / 2, Y, White) + 12; Button(L, Remove, Say(TEXT("gui.remove")), X + (Wide - Inner) / 2, Y, 104, Mx, My, Ms); Button(L, Keep, Say(TEXT("gui.cancel")), X + (Wide - Inner) / 2 + 110, Y, 104, Mx, My, Ms);
}
void FMCFriendOptionsPage::Escape() { if (bAsks) Ask(false); else bOpen = false; }
void FMCFriendOptionsPage::Press(int32 What)
{
	const auto Now = [this](EMCFriendAction A) { GMCSocial.Perform(Id, A); }; switch (What)
	{
	case CopyName: FPlatformApplicationMisc::ClipboardCopy(*Name); break; case Accept: Now(EMCFriendAction::AcceptIncoming); break; case Decline: Now(EMCFriendAction::DeclineIncoming); break; case Report: MCReportUi_ReportPlayer(Id, Name, GMCSocial.IsBlocked(Id), [] {}); break; case Done: bOpen = false; break; case Remove: Ask(false); Now(EMCFriendAction::RemoveFriend); break; case Keep: Ask(false); break;
	case Friend: switch (GMCSocial.FriendState(Id)) { case EMCFriendState::Friends: Ask(true); break; case EMCFriendState::NotFriends: Now(EMCFriendAction::AddFriend); break; case EMCFriendState::RequestSent: Now(EMCFriendAction::RevokeOutgoing); break; default: break; } break;
	case Mute: { TSet<FGuid>& Hidden = GMCGameScreens.Social.Hidden; const bool bWas = Hidden.Contains(Id); if (bWas) Hidden.Remove(Id); else Hidden.Add(Id); const FString Told = MCLang(bWas ? TEXT("gui.player_options.unmute.feedback") : TEXT("gui.player_options.mute.feedback")).Replace(TEXT("%s"), *Name); GMCHud.Chat.Add(MCPlainText(Told), FMCChat::System); GMCNarrator.SaySystemNow(Told); break; } default: break;
	}
}
bool FMCFriendOptionsPage::Click(int32 Mx, int32 My) { return Reporting() ? GMCReportUi.Click(Mx, My, 0) : FMCSmallPage::Click(Mx, My); }
bool FMCFriendOptionsPage::Typed(int32 Vk, bool bShift, bool bCtrl) { return Reporting() ? GMCReportUi.Key(Vk == 27 ? MCMenuKey::Esc : Vk, bShift, bCtrl) : FMCSmallPage::Key(Vk, bShift); }
