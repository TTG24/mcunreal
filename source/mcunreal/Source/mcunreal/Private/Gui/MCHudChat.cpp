#include "Gui/MCHudChat.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudState.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCServerNotices.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCTooltipBox.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Net/MCServerPacks.h"
#include "Net/MCSignedChat.h"
#include "Player/MCOptions.h"

static double Opt(const TCHAR* Name) { return GMCOptions.Get(Name); }
static int32 Permits() { return (int32)Opt(TEXT("chatVisibility")); } // 0 all, 1 what the game says, 2 nothing
bool MCChat_Allows(bool bCommands) { return bCommands ? Permits() != 2 : Permits() == 0; }
bool MCChat_Shows(EMCMessageSource From) { return From == EMCMessageSource::SystemClient || MCChat_Allows(From == EMCMessageSource::SystemServer); }

namespace
{
constexpr int32 Most = 100, TextH = 9, SigSize = 256; constexpr int32 Grey = 0xAAAAAA;
FMCRestrictionsScreen Restrictions;

struct FPlace // where the lines of the chat are, in its own scale
{
	double Scale = Opt(TEXT("chatScale")), Space = Opt(TEXT("chatLineSpacing")); int32 Wide = FMath::FloorToInt32(Opt(TEXT("chatWidth")) * 280 + 40), High = FMath::FloorToInt32(Opt(GMCChatOpen ? TEXT("chatHeightFocused") : TEXT("chatHeightUnfocused")) * 160 + 20);
	int32 LineH = (int32)(TextH * (Space + 1)), Up = FMath::RoundToInt32(8 * (Space + 1) - 4 * Space), Lines = High / LineH, MaxW = FMath::CeilToInt32(Wide / Scale);
	int32 Bottom(int32 GuiH) const { return FMath::FloorToInt32((GuiH - 40) / Scale); }
};
int32 Ink(float Alpha, int32 Rgb = 0) { return MCArgbColorFromFloat(Alpha, 0, 0, 0) | Rgb; }
FMCRichText Styled(const FString& Text, int32 Rgb, bool bItalic, bool bUnderlined = false) { FMCTextRun R; R.Text = Text; R.bHasColor = true; R.Color = Rgb; R.bItalic = bItalic; R.bUnderlined = bUnderlined; return { R }; }
int64 UnixMs() { return (int64)(FDateTime::UtcNow() - FDateTime::FromUnixTimestamp(0)).GetTotalMilliseconds(); }
TSharedPtr<FMCLoggedMessage> LogOf(const FMCRichText& Text) { const TSharedPtr<FMCLoggedMessage> L = MakeShared<FMCLoggedMessage>(); L->Content = Text; L->TimeMs = UnixMs(); return L; }
bool Muted(const FMCLoggedMessage* M) { const FMCSocialScreen& S = GMCGameScreens.Social; return M && M->bPlayer && M->Sender != S.LocalId && !(GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == M->Sender) && (S.Hidden.Contains(M->Sender) || S.Blocked.Contains(M->Sender)); }
FString Plain(const FMCRichText& Text) { FString Out; for (const FMCTextRun& R : Text) Out += R.Text.StartsWith(TEXT("\uFFFC")) ? FString(TEXT("\uFFFC")) : R.Text; return Out; } // a picture between the letters is one sign here
TArray<FMCRichText> Paragraphs(const FMCRichText& Text) { TArray<FMCRichText> Out; Out.AddDefaulted(); for (const FMCTextRun& R : Text) { TArray<FString> Parts; R.Text.ParseIntoArray(Parts, TEXT("\n"), false); for (int32 I = 0; I < Parts.Num(); ++I) { if (I) Out.AddDefaulted(); if (Parts[I].Len()) { FMCTextRun P = R; P.Text = Parts[I]; Out.Last().Add(MoveTemp(P)); } } } return Out; }
}

// ---- what was said ----
void FMCChat::Cut(const TSharedPtr<FMsg>& M) // into lines as wide as the chat
{
	const FPlace P; const int32 Room = FMath::FloorToInt32(P.Wide / P.Scale) - (M->Tag == Modified ? 15 : 0); TArray<FMCRichText> Lines;
	for (const FMCRichText& Part : Paragraphs(M->Text)) { TArray<FMCRichText> Cuts; MCGui_Split(Part, Room, Cuts); if (!Cuts.Num()) Cuts.AddDefaulted(); for (int32 I = 1; I < Cuts.Num(); ++I) Cuts[I].Insert(MCPlainText(TEXT(" ")), 0); Lines.Append(MoveTemp(Cuts)); }
	for (int32 I = 0; I < Lines.Num(); ++I) { if (GMCChatOpen && Scroll > 0) { bNewSinceScroll = true; ScrollBy(1); } Rows.Insert({ MoveTemp(Lines[I]), M, I == Lines.Num() - 1 }, 0); } if (Rows.Num() > Most) Rows.SetNum(Most);
}
void FMCChat::Put(TSharedPtr<FMsg> M) { M->Added = GMCHudState.TickCount; UE_LOG(LogMCNoise, Log, TEXT("CHATADD tag=%d %s"), M->Tag, *Plain(M->Text)); UE_LOG(LogMCUnreal, Log, TEXT("[CHAT] %s"), *Plain(M->Text).Replace(TEXT("\n"), TEXT("\\n"))); Cut(M); Messages.Insert(MoveTemp(M), 0); if (Messages.Num() > Most) Messages.SetNum(Most); }
void FMCChat::Rebuild() { Rows.Reset(); for (int32 I = Messages.Num() - 1; I >= 0; --I) if (MCChat_Shows(Messages[I]->From)) Cut(Messages[I]); }
void FMCChat::Add(const FMCRichText& Text, uint8 Tag, EMCMessageSource From) { const TSharedPtr<FMsg> M = MakeShared<FMsg>(); M->Text = Text; M->Tag = Tag; M->From = From; GMCNarrator.SaySystemChatQueued(Plain(Text)); Put(M); }
void FMCChat::FromServer(const FMCRichText& Text) { if (!MCChat_Shows(EMCMessageSource::SystemServer)) return; Add(Text, System, EMCMessageSource::SystemServer); MCReport_Context().Log.Push(LogOf(Text)); }
void FMCChat::Show(const FWait& W) { const TSharedPtr<FMsg> M = MakeShared<FMsg>(W.Msg); const FString Say = W.Spoken.Len() ? W.Spoken : Plain(M->Text); if (M->Tag == Error) GMCNarrator.SaySystemChatQueued(Say); else GMCNarrator.SayChatQueued(Say); Put(M); GMCSignedChat.Processed(W.Msg.Sig, true); if (W.Log) MCReport_Context().Log.Push(W.Log); LastShown = FPlatformTime::Seconds(); }
bool FMCChat::Accept(const FWait& W) { const bool bOk = MCChat_Allows(false) && !Muted(W.Log.Get()); if (bOk) Show(W); else GMCSignedChat.Processed(W.Msg.Sig, false); return bOk; }
void FMCChat::Hear(FMsg M, TSharedPtr<FMCLoggedMessage> Log, const FString& Spoken)
{
	if (!Log && M.Tag == System) Log = LogOf(M.Text);
	if (!Log && M.Sig.Num() && GMCSignedChat.Checked && GMCSignedChat.Checked->Sig == M.Sig) { Log = GMCSignedChat.Checked; Log->Trust = M.Tag == Modified ? 1 : M.Tag == NotSecure ? 2 : 0; if (!Log->Content.Num()) Log->Content = MCPlainText(Log->Signed); if (const FMCTabList::FEntry* E = Log->Name.IsEmpty() ? GMCHud.Tab.Find(Log->Sender) : nullptr) Log->Name = E->Name; }
	FWait W{ MoveTemp(M), Log, Spoken }; if (Opt(TEXT("chatDelay")) > 0) Waiting.Add(MoveTemp(W)); else Show(W);
}
void FMCChat::ShowAll() { for (const FWait& W : Waiting) Accept(W); Waiting.Reset(); LastShown = 0; }
bool FMCChat::Take(const TArray<uint8>& Sig, int32& OutWhen) // a message that the server took back stays readable for three seconds
{
	const int32 I = Messages.IndexOfByPredicate([&Sig](const TSharedPtr<FMsg>& M) { return M->Sig.Num() && M->Sig == Sig; }); if (I < 0) return true; FMsg& M = *Messages[I]; OutWhen = M.Added + 60; if (GMCHudState.TickCount < OutWhen) return false;
	M.Text = Styled(MCLang(TEXT("chat.deleted_marker")), Grey, true); M.Sig.Reset(); M.Original.Empty(); M.Tag = System; M.From = EMCMessageSource::SystemServer; Rebuild(); return true;
}
void FMCChat::Delete(const TArray<uint8>& Sig) { if (int32 When = 0; !Take(Sig, When)) Deletes.Emplace(Sig, When); }
void FMCChat::Tick()
{
	static const TCHAR* const Names[] = { TEXT("chatVisibility"), TEXT("chatOpacity"), TEXT("textBackgroundOpacity"), TEXT("chatScale"), TEXT("chatWidth"), TEXT("chatHeightUnfocused"), TEXT("chatHeightFocused") }; TArray<double> Now; for (const TCHAR* N : Names) Now.Add(Opt(N)); if (Looks.Num() && Now != Looks) { if (Now[0] == Looks[0]) { Scroll = 0; bNewSinceScroll = false; } Rebuild(); } Looks = MoveTemp(Now);
	Deletes.RemoveAll([this](const TPair<TArray<uint8>, int32>& D) { int32 When; return GMCHudState.TickCount >= D.Value && Take(D.Key, When); });
	const double Delay = Opt(TEXT("chatDelay")); if (Delay <= 0 && HadDelay > 0) ShowAll(); HadDelay = Delay; if (Delay <= 0) return; if (GMCGameScreens.Kind == FMCGameScreens::EKind::Pause && GMCServerPacks.ServerKey == MCOwnWorldKey()) { LastShown += 0.05; return; } // the own world stands still
	if (FPlatformTime::Seconds() >= LastShown + Delay) while (Waiting.Num()) { const FWait W = MoveTemp(Waiting[0]); Waiting.RemoveAt(0); if (Accept(W)) break; }
}
void FMCChat::Reset() { Waiting.Reset(); LastShown = 0; Messages.Reset(); Rows.Reset(); Deletes.Reset(); Scroll = 0; bNewSinceScroll = false; Help.Reset(); }
void FMCChat::ScrollBy(int32 N) { Scroll = FMath::Max(0, FMath::Min(Scroll + N, Rows.Num() - FPlace().Lines)); if (!Scroll) bNewSinceScroll = false; }

// ---- drawing ----
void FMCChat::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bOpen) const
{
	const bool bRestricted = bOpen && Permits() != 0; const int32 Total = Rows.Num(); Under = EUnder::Nothing; UnderActs.Reset(); if (!Total && !bRestricted) return; const FPlace P; const int32 Bottom = P.Bottom(GuiH), Mx = FMath::FloorToInt32(GMCHud.MouseX), My = FMath::FloorToInt32(GMCHud.MouseY); const float Text = (float)Opt(TEXT("chatOpacity")) * 0.9f + 0.1f, Back = (float)Opt(TEXT("textBackgroundOpacity"));
	const double WasX = L.OX, WasScale = L.Scale; L.Scale *= P.Scale; L.OX += 4 * L.Scale; const double X = (GMCHud.MouseX - L.OX) / L.Scale, Y = (GMCHud.MouseY - L.OY) / L.Scale; auto In = [&](int32 X0, int32 Y0, int32 X1, int32 Y1) { return bOpen && X >= X0 && X < X1 && Y >= Y0 && Y < Y1; };
	auto Seen = [bOpen](const FRow& R) { if (bOpen) return 1.0f; const float T = FMath::Clamp((1 - (GMCHudState.TickCount - R.Of->Added) / 200.0f) * 10, 0.0f, 1.0f); return T * T; }; struct FLine { const FRow* Row; int32 Low; float Alpha; }; TArray<FLine> Lines; for (int32 I = FMath::Min(Total - Scroll, P.Lines) - 1; I >= 0; --I) if (const float A = Seen(Rows[I + Scroll]); A > 1e-5f) Lines.Add({ &Rows[I + Scroll], Bottom - I * P.LineH, A });
	const int32 Above = Bottom - (Lines.Num() + 1) * P.LineH; for (const FLine& Q : Lines) L.Fill(-4, Q.Low - P.LineH, P.MaxW + 8, Q.Low, Ink(Q.Alpha * Back)); if (Waiting.Num()) L.Fill(-2, Bottom, P.MaxW + 4, Bottom + TextH, Ink(Back)); if (bRestricted) L.Fill(-2, Above, P.MaxW + 8, Above + P.LineH, Ink(Back));

	const FRow* Marked = nullptr; bool bOver = false; // the mark that the mouse is on; Over: on any line of this message
	for (const FLine& Q : Lines)
	{
		const FMsg& M = *Q.Row->Of; const int32 Top = Q.Low - P.Up; const float A = Q.Alpha * Text; L.String(Q.Row->Text, 0, Top, Ink(A, 0xFFFFFF)); const int32 W = L.WidthOf(Q.Row->Text); const bool bHere = In(0, Top, W, Top + TextH); bOver |= bHere; const bool bShowsMark = bOver && Q.Row->bLast; if (Q.Row->bLast) bOver = false;
		if (bHere) if (const TSharedPtr<const FMCTextActs> A2 = MCText_ActsAt(Q.Row->Text, X)) { UnderActs = A2; Under = EUnder::Words; if (A2->bInserts && FMCBoxInput::Shift()) MCGui_RequestCursor(EMCCursor::PointingHand); }
		if (M.Tag == None) continue; L.Fill(-4, Q.Low - P.LineH, -2, Q.Low, Ink(A, M.Tag == Error ? 0xFF5555 : M.Tag == Modified ? 0x606060 : 0xD0D0D0)); if (In(-4, Q.Low - P.LineH, -2, Q.Low)) Marked = Q.Row; if (M.Tag != Modified || !bOpen) continue; const bool bIcon = In(W + 4, Top - 1, W + 13, Top + TextH); if (bIcon || bShowsMark) L.Sprite(TEXT("icon/chat_modified"), W + 4, Top - 1, 9, 9); if (bIcon) Marked = Q.Row;
	}
	const FMCRichText Queue = Waiting.Num() ? MCPlainText(MCLang(TEXT("chat.queue"), { LexToString(Waiting.Num()) })) : FMCRichText(); if (Queue.Num()) { L.String(Queue, 0, Bottom + 1, Ink(0.5f * Text, 0xFFFFFF)); if (In(0, Bottom + 1, L.WidthOf(Queue), Bottom + 10)) Under = EUnder::Queue; }
	if (bRestricted) { const int32 Top = Above + P.LineH - P.Up - 1; FMCRichText Said = Styled(MCLang(TEXT("chat_screen.restricted")), 0xFF5555, false, true); if (L.WidthOf(Said) > P.MaxW) { Said = MCGui_Head(Said, P.MaxW - L.WidthOf(MCPlainText(TEXT("...")))); Said.Append(MCPlainText(TEXT("..."))); } L.String(Said, 0, Top, Ink(Text, 0xFFFFFF)); if (In(0, Top, L.WidthOf(Said), Top + TextH)) Under = EUnder::Restricted; }
	if (bOpen && Total > Lines.Num()) { const int32 Shown = Lines.Num() * P.LineH, High = Shown * Lines.Num() / Total, Low = Bottom - Scroll * Shown / Total, Alpha = (Scroll ? 170 : 96) << 24, BX = P.MaxW + 4; L.Fill(BX, Low - High, BX + 2, Low, Alpha | (bNewSinceScroll ? 0xCC3333 : 0x3333AA)); L.Fill(BX + 1, Low - High, BX + 2, Low, Alpha | 0xCCCCCC); } // how far up one is
	L.OX = WasX; L.Scale = WasScale; if (!bOpen) return; auto Tip = [&](const FMCRichText& Said, int32 Width) { TArray<FMCRichText> Out; for (const FMCRichText& Part : Paragraphs(Said)) { TArray<FMCRichText> Cuts; MCGui_SplitLine(Part, Width, Cuts); Out.Append(Cuts); } MCTooltip_Draw(L, GuiW, GuiH, Mx, My, Out); };
	if (Marked)
	{
		const FMsg& M = *Marked->Of; const TCHAR* const Key = M.Tag == System ? (GMCServerPacks.ServerKey == MCOwnWorldKey() ? TEXT("chat.tag.system_single_player") : TEXT("chat.tag.system")) : M.Tag == NotSecure ? TEXT("chat.tag.not_secure") : M.Tag == Error ? TEXT("chat.tag.error") : TEXT("chat.tag.modified"); FMCRichText Said = MCPlainText(MCLang(Key)); if (M.Tag == Modified) Said.Append(Styled(TEXT("\n") + M.Original, Grey, false)); Tip(Said, 210);
	}
	else if (Under == EUnder::Queue || Under == EUnder::Restricted) { MCGui_RequestCursor(EMCCursor::PointingHand); Tip(MCPlainText(MCLang(Under == EUnder::Queue ? TEXT("chat.queue.tooltip") : TEXT("chat_screen.restricted"))), FMath::Max(GuiW / 2, 200)); } else if (UnderActs) MCText_Explain(L, *UnderActs, GuiW, GuiH, Mx, My);
}
void FMCChat::DrawScreen(FMCGuiList& L, int32 W, int32 H, double NowMs)
{
	const int32 Mx = FMath::FloorToInt32(GMCHud.MouseX), My = FMath::FloorToInt32(GMCHud.MouseY); if (bRestrictions) { Restrictions.GuiW = W; Restrictions.GuiH = H; Restrictions.Draw(L, Mx, My, NowMs); return; } Box.X = 4; Box.Y = H - 12; Box.W = W - 4; Draw(L, W, H, true);
	L.Fill(2, H - 14, W - 2, H - 2, Ink(Opt(TEXT("backgroundForChatOnly")) != 0 ? 0.504f : (float)Opt(TEXT("textBackgroundOpacity")))); Box.Draw(L, NowMs); if (!GMCursorHidden && Mx >= Box.X && Mx < Box.X + Box.W && My >= Box.Y && My < Box.Y + Box.H) MCGui_RequestCursor(Box.bEditable ? EMCCursor::IBeam : EMCCursor::NotAllowed); Help.Draw(L, W, H, Mx, My);
}

// ---- writing ----
void FMCChat::SetValue(const FString& V) { constexpr int32 End = 1073741901; Box.Value = V.Left(Box.MaxLength); Box.DisplayPos = Box.Cursor = Box.Highlight = 0; FString None; Box.Key(End, false, false, None); }
void FMCChat::Open(const FString& Initial)
{
	Box = FMCEditBox(); Box.MaxLength = 256; Box.bBordered = false; Box.bFocused = true; Box.X = 4; Box.W = 1 << 20; Box.H = 12; Box.FocusedMs = FPlatformTime::Seconds() * 1000; Box.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; Box.Formatters.Add([this](const FString& T, int32) { return bDraft && T.Len() ? Styled(T, Grey, true) : FMCRichText(); }); Help.Attach(Box, Conn, true);
	HistoryPos = Recent.Num(); HistoryBuffer.Empty(); bSubmitted = false; const bool bOld = Draft.Len() && (!Initial.StartsWith(TEXT("/")) || bDraftIsCommand); SetValue(bOld ? Draft : Initial); Draft.Empty(); bDraftIsCommand = false; Edited(); if (Initial.IsEmpty()) { bDraft = bOld; Help.Close(); }
}
void FMCChat::Close(bool bKeepDraft)
{
	const bool bKeeps = bKeepDraft || (bSubmitted && Opt(TEXT("saveChatDrafts")) != 0); if (!bKeeps) Draft.Empty(); else if (!bDraft && !Box.Value.TrimStartAndEnd().IsEmpty()) { Draft = Box.Value; bDraftIsCommand = Draft.StartsWith(TEXT("/")); } bSubmitted = false; Scroll = 0; bNewSinceScroll = false; Help.Reset(); Box.Value.Empty();
}
FString FMCChat::Normalize(const FString& S) { TArray<FString> Words; S.ParseIntoArrayWS(Words); return FString::Join(Words, TEXT(" ")).Left(256); }
FString FMCChat::Refusal() const { const bool bCommand = Box.Value.StartsWith(TEXT("/")); return Box.Value.TrimStartAndEnd().IsEmpty() || MCChat_Allows(bCommand) ? FString() : MCLang(bCommand ? TEXT("chat_screen.commands_not_allowed") : TEXT("chat_screen.messages_not_allowed")); }
void FMCChat::Edited() { bDraft = false; Help.Refusal = Refusal(); Help.Look(); }
void FMCChat::Suggestions(FMCReader& R) { if (GMCChatOpen) Help.Answer(R); }
void FMCChat::Char(TCHAR C) { if (C < 32 || C == 127) return; const FString Had = Box.Value; Box.Char(C); if (Box.Value != Had) Edited(); }
void FMCChat::Remember(const FString& Line) // for the up key; commands are kept in a file for the next time
{
	static TArray<FString> Commands; const FString File = FPaths::ProjectSavedDir() / TEXT("command_history.txt"); if (!bSeeded) { bSeeded = true; if (FFileHelper::LoadFileToStringArray(Commands, *File)) Recent.Append(Commands); }
	auto Push = [&Line](TArray<FString>& To, int32 Room) { if (To.Num() && To.Last().Equals(Line, ESearchCase::CaseSensitive)) return false; if (To.Num() >= Room) To.RemoveAt(0, To.Num() - Room + 1); To.Add(Line); return true; }; Push(Recent, Most); if (Line.StartsWith(TEXT("/")) && Push(Commands, 50)) FFileHelper::SaveStringArrayToFile(Commands, *File);
}
void FMCChat::History(int32 Way) { const int32 To = FMath::Clamp(HistoryPos + Way, 0, Recent.Num()); if (To == HistoryPos) return; if (HistoryPos == Recent.Num()) HistoryBuffer = Box.Value; HistoryPos = To; SetValue(To == Recent.Num() ? HistoryBuffer : Recent[To]); Edited(); Help.Close(); }
bool FMCChat::Key(const FKey& K, bool bShift, bool bCtrl, FString& Out)
{
	if (bRestrictions) { if (const int32 Code = MCMenuKey::Of(K)) Restrictions.Key(Code, bShift); return false; }
	const FString Had = Box.Value; if (Help.Key(K, bShift)) { if (Box.Value != Had) bDraft = false; return false; } if (bDraft && K == EKeys::BackSpace) { SetValue(FString()); Edited(); return true; }
	if (K == EKeys::Enter) { if (Refusal().IsEmpty()) { Out = Normalize(Box.Value); bSubmitted = true; } return true; } if (K == EKeys::Up || K == EKeys::Down) { History(K == EKeys::Up ? -1 : 1); return false; }
	if (K == EKeys::PageUp || K == EKeys::PageDown) { const int32 Page = FPlace().Lines - 1; ScrollBy(K == EKeys::PageUp ? Page : -Page); return false; } Box.Press(K, bShift, bCtrl); if (Box.Value != Had) Edited(); return false;
}
void FMCChat::Wheel(double By, bool bShift) { const int32 Mx = FMath::FloorToInt32(GMCHud.MouseX), My = FMath::FloorToInt32(GMCHud.MouseY); By = FMath::Clamp(By, -1.0, 1.0); if (bRestrictions) Restrictions.Wheel(Mx, My, By); else if (!Help.Wheel(Mx, My, By)) ScrollBy((int32)(bShift ? By : By * 7)); }
void FMCChat::Click(bool bShift)
{
	const int32 Mx = FMath::FloorToInt32(GMCHud.MouseX), My = FMath::FloorToInt32(GMCHud.MouseY); if (bRestrictions) { Restrictions.Click(Mx, My); return; } if (Help.Click(Mx, My)) return; if (!bShift && Under == EUnder::Restricted) { OpenRestrictions(); return; } if (!bShift && Under == EUnder::Queue) { if (Waiting.Num()) { const FWait W = MoveTemp(Waiting[0]); Waiting.RemoveAt(0); Accept(W); } return; }
	if (UnderActs && bShift && UnderActs->bInserts) { for (const TCHAR C : UnderActs->Insertion) Box.Char(C); Edited(); return; } if (UnderActs && !bShift && UnderActs->Click) { const TSharedPtr<const FMCTextActs> A = UnderActs; const FString Had = Box.Value; MCText_Follow(*A, Conn, &Box); if (Box.Value != Had) Edited(); return; } if (My >= Box.Y && My < Box.Y + Box.H) Box.Click(Mx, bShift);
}
void FMCChat::OpenRestrictions() // says what is switched off, and leads to where it can be changed
{
	Restrictions.Open(Permits(), GMCServerPacks.ServerKey != MCOwnWorldKey() && !GMCSocial.Flags.bChatAllowed, GMCSocial.Flags.bChatFriendsOnly); Restrictions.Back = [this] { bRestrictions = false; }; Restrictions.OpenSettings = [] { GMCGameScreens.OpenLinkConfirm(TEXT("https://aka.ms/MinecraftJavaXboxPrivacyAndSafety")); };
	Restrictions.Go = [this](FMCRestrictionsScreen::EGo To) { if (To == FMCRestrictionsScreen::EGo::Account) { GMCGameScreens.OpenLinkConfirm(MCLinks::AccountSettings); return; } bRestrictions = false; MCMenu_CloseChat(); GMCGameScreens.Close(); GMCGameScreens.Open(FMCGameScreens::EKind::Options); GMCGameScreens.Options.Open(FMCOptionsScreens::EPage::Chat); }; bRestrictions = true;
}
