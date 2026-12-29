#include "Gui/MCTabList.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCReportScreens.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Windows.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
constexpr int32 LineH = 9, HeadW = 9, PingW = 10, Gap = 5, HeartsW = 90, Watching = 3; // GameMode 3 only watches
TCHAR InCase(TCHAR C, DWORD How) { WCHAR In = C, Out = C; return LCMapStringEx(LOCALE_NAME_INVARIANT, How, &In, 1, &Out, 1, nullptr, nullptr, 0) == 1 ? Out : C; }
TCHAR Folded(TCHAR C) { return InCase(InCase(C, LCMAP_UPPERCASE), LCMAP_LOWERCASE); }

TArray<const FMCTabList::FEntry*> Listed(const FMCTabList& Tab, TFunctionRef<FString(const FString&)> TeamName) // as the server orders them, watchers last, then by team and name
{
	struct FRow { const FMCTabList::FEntry* E; FString Team; }; TArray<FRow> Rows; for (const auto& E : Tab.Entries) if (E.bListed) Rows.Add({ &E, TeamName(E.Name) }); constexpr int32 Most = 80;
	Rows.StableSort([](const FRow& A, const FRow& B) { if (A.E->ListOrder != B.E->ListOrder) return A.E->ListOrder > B.E->ListOrder; const bool Wa = A.E->GameMode == Watching, Wb = B.E->GameMode == Watching; if (Wa != Wb) return Wb; const int32 T = MCText_Compare(A.Team, B.Team); return T ? T < 0 : MCText_CompareLoose(A.E->Name, B.E->Name) < 0; });
	TArray<const FMCTabList::FEntry*> Out; for (int32 I = 0; I < FMath::Min(Rows.Num(), Most); ++I) Out.Add(Rows[I].E); return Out;
}

void Hearts(FMCGuiList& L, int32 X, int32 Y, int32 Wide, int32 Score, FMCTabHealth& H, int32 Tick) // two points a heart; what was just lost blinks
{
	H.Update(Score, Tick); const int32 Shown = H.DisplayedValue, Full = (FMath::Max(Score, Shown) + 1) / 2, All = FMath::Max3(Score, Shown, 20) / 2, Step = FMath::Min((Wide - 4) / All, 9); if (Full <= 0) return; const bool bBlink = H.IsBlinking(Tick);
	if (Step <= 3) // too many: as a number, from red to green
	{
		const float Share = FMath::Clamp(Score / 20.0f, 0.0f, 1.0f); const FString N = FString::Printf(TEXT("%.1f"), Score / 2.0f); FMCRichText T = MCPlainText(MCLang(TEXT("multiplayer.player.list.hp")).Replace(TEXT("%s"), *N)); if (L.WidthOf(T) > Wide) T = MCPlainText(N); L.String(T, X + (Wide - L.WidthOf(T)) / 2, Y, 0xFF << 24 | (int32)((1 - Share) * 255) << 16 | (int32)(Share * 255) << 8); return;
	}
	for (int32 I = 0; I < All; ++I) L.Sprite(bBlink ? TEXT("hud/heart/container_blinking") : TEXT("hud/heart/container"), X + I * Step, Y, 9, 9);
	for (int32 I = 0; I < Full; ++I) { auto Part = [&](int32 Value, const TCHAR* Before, const TCHAR* After) { const int32 In = Value - 2 * I; if (In > 0) L.Sprite(FString::Printf(TEXT("hud/heart/%s%s%s"), Before, In > 1 ? TEXT("full") : TEXT("half"), After), X + I * Step, Y, 9, 9); }; if (bBlink) Part(Shown, TEXT(""), TEXT("_blinking")); if (I < 10) Part(Score, TEXT(""), TEXT("")); else Part(Score, TEXT("absorbing_"), TEXT("_blinking")); }
}
const TCHAR* Ping(int32 Ms) { return Ms < 0 ? TEXT("icon/ping_unknown") : Ms < 150 ? TEXT("icon/ping_5") : Ms < 300 ? TEXT("icon/ping_4") : Ms < 600 ? TEXT("icon/ping_3") : Ms < 1000 ? TEXT("icon/ping_2") : TEXT("icon/ping_1"); }
void Joined(const FGuid& Id, int32 Mode) { if (UMCConnection* C = GMCGameScreens.Conn; C && C->GetProfileId() == Id) { C->JoinGameGameType = (uint8)Mode; GMCPlayer.bSpectator = Mode == Watching; if (GMCPlayer.bSpectator) GMCPlayer.Delta.Y = 0; } } // our own game mode has changed
}

int32 MCText_Compare(const FString& A, const FString& B) { const int32 N = FMath::Min(A.Len(), B.Len()); for (int32 I = 0; I < N; ++I) if (const int32 D = (int32)A[I] - (int32)B[I]) return D; return A.Len() - B.Len(); }
int32 MCText_CompareLoose(const FString& A, const FString& B) { const int32 N = FMath::Min(A.Len(), B.Len()); for (int32 I = 0; I < N; ++I) if (A[I] != B[I]) if (const int32 D = (int32)Folded(A[I]) - (int32)Folded(B[I])) return D; return A.Len() - B.Len(); }

const FMCTabList::FEntry* FMCTabList::Find(const FGuid& Id) const { return Entries.FindByPredicate([&Id](const FEntry& E) { return E.Id == Id; }); }
void FMCTabList::Reset() { bHasHeader = bHasFooter = false; Entries.Empty(); HealthStates.Empty(); if (!GMCHud.bKeepChat) Seen.Empty(); MCReportUi_Removed(); }
void FMCTabList::ReadUpdate(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text) // one byte says what follows for every player
{
	enum { Adds = 1, Chats = 2, Modes = 4, Lists = 8, Pings = 16, Names = 32, Orders = 64, Hats = 128 }; const uint8 What = R.ReadUByte();
	for (int32 N = R.ReadVarInt(); N > 0; --N)
	{
		const FGuid Id = R.ReadUUID(); FEntry* E = const_cast<FEntry*>(Find(Id)); FEntry Nobody; const bool bNew = !E && (What & Adds); FEntry& To = bNew ? Entries.AddDefaulted_GetRef() : E ? *E : Nobody; // read all the same when we do not know them
		if (What & Adds) { FEntry New; New.Id = Id; New.Name = R.ReadUtf(64); for (int32 P = R.ReadVarInt(); P > 0; --P) { const FString Key = R.ReadUtf(256), Value = R.ReadUtf(), Sig = R.ReadBool() ? R.ReadUtf(4096) : FString(); if (Key == TEXT("textures")) { New.SkinTexture = Value; New.SkinSignature = Sig; } } if (bNew) { Discovered.Add(New.Name, Id); To = MoveTemp(New); } }
		if (What & Chats) { FMCChatKey K; if (R.ReadBool()) { K.Session = R.ReadUUID(); K.Expires = R.ReadLong(); const int32 A = R.ReadVarInt(); K.Key = R.ReadBytes(A); const int32 B = R.ReadVarInt(); K.LastSig = R.ReadBytes(B); } const bool bKnown = bNew || E; if (!bKnown || !K.Has() || !GMCSignedChat.Accept(K, Id)) K = FMCChatKey(); K.LastSig.Reset(); To.Chat = MoveTemp(K); }
		if (What & Modes) { const int32 Mode = FMath::Clamp(R.ReadVarInt(), 0, 3); if (Mode != To.GameMode && (bNew || E)) Joined(Id, Mode); To.GameMode = Mode; } if (What & Lists) To.bListed = R.ReadBool(); if (What & Pings) To.Latency = R.ReadVarInt();
		if (What & Names) { To.bHasDisplay = R.ReadBool(); FNbtTag T; if (To.bHasDisplay && FMCNbt_ReadTag(R, T, true)) To.Display = Text(T); } if (What & Orders) To.ListOrder = R.ReadVarInt(); if (What & Hats) To.bShowHat = R.ReadBool();
	}
}
void FMCTabList::ReadRemove(FMCReader& R) { for (int32 N = R.ReadVarInt(); N > 0; --N) { const FGuid Id = R.ReadUUID(); if (const FEntry* E = Find(Id)) { if (FEntry* S = Seen.Find(Id)) *S = *E; Entries.RemoveAll([&Id](const FEntry& O) { return O.Id == Id; }); } } }
void FMCTabList::ReadHeaderFooter(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text) { FNbtTag A, B; if (!FMCNbt_ReadTag(R, A, true) || !FMCNbt_ReadTag(R, B, true)) return; Header = Text(A); Footer = Text(B); bHasHeader = !MCTextString(Header).IsEmpty(); bHasFooter = !MCTextString(Footer).IsEmpty(); }
void FMCTabList::SetVisible(bool bNow, TFunctionRef<FString(const FString&)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate)
{
	if (bVisible == bNow) return; bVisible = bNow; HealthStates.Empty(); if (!bNow) return; TArray<FString> Names; for (const FEntry* E : Listed(*this, TeamName)) Names.Add(MCTextString(Decorate(*E))); FString Say = MCLang(TEXT("multiplayer.player.list.narration")); Say.ReplaceInline(TEXT("%s"), *FString::Join(Names, TEXT(", ")), ESearchCase::CaseSensitive); GMCNarrator.SaySystemNow(Say); // read aloud
}
void FMCTabList::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bShowHeads, const FMCScoreboard& Board, const FString* ListObjectiveName, int32 GuiTicks, TFunctionRef<FString(const FString& Name)> TeamName, TFunctionRef<FMCRichText(const FEntry&)> Decorate) const
{
	struct FRow { const FEntry* E; FMCRichText Name, Score; int32 Value = 0; }; TArray<FRow> Rows; const FMCObjective* Goal = ListObjectiveName ? Board.Objectives.Find(*ListObjectiveName) : nullptr; constexpr int32 AsHearts = 1, Yellow = 0xFFFF55; const bool bHearts = Goal && Goal->RenderType == AsHearts; int32 NameW = 0, ScoreW = 0;
	FMCNumberFormat Usual; Usual.Kind = 2; Usual.Style.bHasColor = true; Usual.Style.Color = Yellow; const int32 Space = L.WidthOf(MCPlainText(TEXT(" "))); TSet<FGuid> Here; for (const FEntry* E : Listed(*this, TeamName))
	{
		FRow& R = Rows.Add_GetRef({ E, Decorate(*E) }); Here.Add(E->Id); NameW = FMath::Max(NameW, L.WidthOf(R.Name)); const auto* Of = Goal ? Board.PlayerScores.Find(E->Name) : nullptr; const FMCPlayerScore* S = Of ? Of->Find(*ListObjectiveName) : nullptr; if (!S) continue; R.Value = S->Value; if (bHearts) continue;
		R.Score = MC_FormatScoreValue(S->bHasNumberFormat ? S->NumberFormat : Goal->NumberFormat.Kind ? Goal->NumberFormat : Usual, S->Value); if (const int32 W = L.WidthOf(R.Score); W > 0) ScoreW = FMath::Max(ScoreW, W + Space);
	}
	if (bHearts) ScoreW = HeartsW; for (auto It = HealthStates.CreateIterator(); It; ++It) if (!Here.Contains(It.Key())) It.RemoveCurrent();
	constexpr int32 High = 20, Shade = 0x80000000; const int32 N = Rows.Num(), Cols = FMath::Max(1, FMath::DivideAndRoundUp(N, High)), PerCol = FMath::DivideAndRoundUp(N, Cols), Heads = bShowHeads ? HeadW : 0, Slot = FMath::Min(Cols * (Heads + NameW + ScoreW + 13), GuiW - 50) / Cols, All = Slot * Cols + (Cols - 1) * Gap, Mid = GuiW / 2; // columns of twenty
	TArray<FMCRichText> Above, Below; int32 Wide = All; auto Wrap = [&](bool bHas, const FMCRichText& T, TArray<FMCRichText>& Out) { if (bHas) MCGui_Split(T, GuiW - 50, Out); for (const FMCRichText& S : Out) Wide = FMath::Max(Wide, L.WidthOf(S)); }; Wrap(bHasHeader, Header, Above); Wrap(bHasFooter, Footer, Below);
	int32 Y = 10; auto Plate = [&](int32 Lines) { L.Fill(Mid - Wide / 2 - 1, Y - 1, Mid + Wide / 2 + 1, Y + Lines * LineH, Shade); }; auto Write = [&](const TArray<FMCRichText>& T) { if (!T.Num()) return; Plate(T.Num()); for (const FMCRichText& S : T) { L.String(S, Mid - L.WidthOf(S) / 2, Y, -1); Y += LineH; } ++Y; }; Write(Above); Plate(PerCol);
	const int32 Back = GMCOptions.Get(TEXT("backgroundForChatOnly")) != 0 ? 0x20FFFFFF : FMath::FloorToInt32(GMCOptions.Get(TEXT("textBackgroundOpacity")) * 255) << 24; for (int32 I = 0; I < N; ++I)
	{
		const FRow& R = Rows[I]; const FEntry& E = *R.E; const int32 X = Mid - All / 2 + I / PerCol * (Slot + Gap), Ry = Y + I % PerCol * LineH, Nx = X + Heads; const bool bWatches = E.GameMode == Watching; L.Fill(X, Ry, X + Slot, Ry + 8, Back);
		if (bShowHeads) { const TCHAR* Over = E.Name == TEXT("Dinnerbone") || E.Name == TEXT("Grumm") ? TEXT("f") : TEXT(""); auto Face = [&](const TCHAR* Part, int32 U) { L.Texture(FString::Printf(TEXT("%s%s:%s"), Part, Over, *E.Id.ToString()), X, Ry, U, 8, 8, 8, 64, 64, -1); }; Face(TEXT("head"), 8); if (E.bShowHat) Face(TEXT("hat"), 40); } // two of them are upside down
		constexpr int32 White = -1, Pale = 0x90FFFFFF; L.String(R.Name, Nx, Ry, bWatches ? Pale : White); L.Sprite(Ping(E.Latency), X + Slot - PingW - 1, Ry, PingW, 8); if (!Goal || bWatches || ScoreW <= 5) continue; const int32 Sx = Nx + NameW + 1; if (!bHearts) { L.String(R.Score, Sx + ScoreW - L.WidthOf(R.Score), Ry, White); continue; }
		FMCTabHealth* H = HealthStates.Find(E.Id); if (!H) { H = &HealthStates.Add(E.Id); H->Init(R.Value); } Hearts(L, Sx, Ry, ScoreW, R.Value, *H, GuiTicks);
	}
	Y += PerCol * LineH + 1; Write(Below);
}
