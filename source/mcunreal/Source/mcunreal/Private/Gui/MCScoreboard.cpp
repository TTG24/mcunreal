#include "Gui/MCScoreboard.h"
#include "Gui/MCRichText.h"
#include "Gui/MCTabList.h"
#include "Gui/MCTitles.h"

extern const int32 MC_TeamColorRgb[16];
const int32 MC_TeamColorRgb[16] = { 0, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xFFAA00, 0xAAAAAA, 0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF };

namespace
{
using FWords = TFunctionRef<FMCRichText(const FNbtTag&)>;
FMCRichText ReadText(FMCReader& R, FWords Text) { FNbtTag T; FMCNbt_ReadTag(R, T, true); return Text(T); }
enum EFormat : uint8 { Plain, Blank, Styled, Fixed }; // how a number is shown
FMCNumberFormat ReadFormat(FMCReader& R, FWords Text)
{
	FMCNumberFormat F; if (!R.ReadBool()) return F; switch (R.ReadVarInt()) { case 0: F.Kind = Blank; break; case 2: F.Kind = Fixed; F.FixedValue = ReadText(R, Text); break; case 1:
	{
		F.Kind = Styled; FNbtTag S; FMCNbt_ReadTag(R, S, false); if (const FNbtTag* C = S.Find(TEXT("color")); C && C->Type == ENbtType::String) F.Style.bHasColor = MCTextColorParse(C->Str, F.Style.Color); auto On = [&S](const TCHAR* Key) { const FNbtTag* B = S.Find(Key); return B && B->Type == ENbtType::Byte && B->B; };
		F.Style.bBold = On(TEXT("bold")); F.Style.bItalic = On(TEXT("italic")); F.Style.bUnderlined = On(TEXT("underlined")); F.Style.bStrikethrough = On(TEXT("strikethrough")); F.Style.bObfuscated = On(TEXT("obfuscated")); break;
	} default: break; } return F;
}
int32 OneOf(int32 V, int32 N) { return V >= 0 && V < N ? V : 0; }
enum EMethod { Create, Remove, Change, Join, Leave };
}

FMCRichText MC_FormatScoreValue(const FMCNumberFormat& F, int32 Value) { if (F.Kind == Fixed) return F.FixedValue; FMCRichText Out; if (F.Kind != Blank) { FMCTextRun R; if (F.Kind == Styled) R = F.Style; R.Text = FString::FromInt(Value); Out.Add(R); } return Out; }
void FMCScoreboard::ReadObjective(FMCReader& R, FWords Text)
{
	const FString Name = R.ReadUtf(); const int32 Method = R.ReadByte(); if (Method == Remove) { Objectives.Remove(Name); for (auto It = DisplayObjectives.CreateIterator(); It; ++It) if (It.Value() == Name) It.RemoveCurrent(); for (auto& P : PlayerScores) P.Value.Remove(Name); return; }
	FMCObjective O; O.DisplayName = ReadText(R, Text); O.RenderType = R.ReadVarInt(); O.NumberFormat = ReadFormat(R, Text); if (Method == Create || Objectives.Contains(Name)) Objectives.Add(Name, MoveTemp(O));
}
void FMCScoreboard::ReadDisplay(FMCReader& R) { const int32 Slot = OneOf(R.ReadVarInt(), 19); const FString Name = R.ReadUtf(); if (Name.IsEmpty()) DisplayObjectives.Remove(Slot); else DisplayObjectives.Add(Slot, Name); }
void FMCScoreboard::ReadScore(FMCReader& R, FWords Text)
{
	const FString Owner = R.ReadUtf(), Of = R.ReadUtf(); FMCPlayerScore S; S.Value = R.ReadVarInt(); S.bHasDisplay = R.ReadBool(); if (S.bHasDisplay) S.Display = ReadText(R, Text); S.NumberFormat = ReadFormat(R, Text); S.bHasNumberFormat = S.NumberFormat.Kind != Plain; if (Objectives.Contains(Of)) PlayerScores.FindOrAdd(Owner).Add(Of, MoveTemp(S));
}
void FMCScoreboard::ReadResetScore(FMCReader& R) { const FString Owner = R.ReadUtf(); if (!R.ReadBool()) { PlayerScores.Remove(Owner); return; } const FString Of = R.ReadUtf(); if (auto* S = PlayerScores.Find(Owner)) { S->Remove(Of); if (S->IsEmpty()) PlayerScores.Remove(Owner); } }
void FMCScoreboard::ReadTeam(FMCReader& R, FWords Text)
{
	const FString Name = R.ReadUtf(); const int32 Method = R.ReadByte(); if (Method == Create) Teams.FindOrAdd(Name).Name = Name; FMCPlayerTeam* T = Teams.Find(Name); if (!T) return; if (Method == Remove) { for (const FString& P : T->Players) TeamOfPlayer.Remove(P); Teams.Remove(Name); return; }
	if (Method == Create || Method == Change) { T->DisplayName = ReadText(R, Text); T->Prefix = ReadText(R, Text); T->Suffix = ReadText(R, Text); T->NameTagVisibility = OneOf(R.ReadVarInt(), 4); T->CollisionRule = OneOf(R.ReadVarInt(), 4); if (R.ReadBool()) T->ColorId = OneOf(R.ReadVarInt(), 16); const int32 May = R.ReadByte(); T->bAllowFriendlyFire = (May & 1) != 0; T->bSeeFriendlyInvisibles = (May & 2) != 0; if (Method == Change) return; }
	for (int32 N = R.ReadVarInt(); N > 0; --N) // nobody is in two teams
	{
		const FString P = R.ReadUtf(); const FString* Now = TeamOfPlayer.Find(P); if (Method == Leave) { if (Now && *Now == Name) { TeamOfPlayer.Remove(P); T->Players.Remove(P); } continue; } if (FMCPlayerTeam* Old = Now && *Now != Name ? Teams.Find(*Now) : nullptr) Old->Players.Remove(P); TeamOfPlayer.Add(P, Name); T->Players.AddUnique(P);
	}
}
FMCRichText FMCScoreboard::NameWithTeam(const FString& Holder, const FMCRichText& Name) const
{
	const FMCPlayerTeam* T = TeamOf(Holder); if (!T) return Name; FMCRichText Out = T->Prefix; Out.Append(Name); Out.Append(T->Suffix); if (T->ColorId >= 0) for (FMCTextRun& R : Out) if (!R.bHasColor) { R.bHasColor = true; R.Color = MC_TeamColorRgb[T->ColorId & 15]; } return Out;
}
void FMCScoreboard::DrawSidebar(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& Me) const // on the right, the one for the own team first
{
	constexpr int32 Sidebar = 1, ForTeams = 3, Most = 15, LineH = 9, Red = 0xFF5555; const FMCPlayerTeam* Mine = TeamOf(Me); const FMCObjective* Goal = nullptr; FString Of; for (const int32 Slot : { Mine && Mine->ColorId >= 0 ? ForTeams + Mine->ColorId : -1, Sidebar }) if (const FString* N = Goal ? nullptr : DisplayObjectives.Find(Slot)) { Goal = Objectives.Find(*N); Of = *N; } if (!Goal) return;
	struct FRow { FString Owner; int32 Value; const FMCPlayerScore* S; }; TArray<FRow> Rows; for (const auto& P : PlayerScores) if (const FMCPlayerScore* S = P.Value.Find(Of); S && !P.Key.StartsWith(TEXT("#"))) Rows.Add({ P.Key, S->Value, S }); Rows.Sort([](const FRow& A, const FRow& B) { return A.Value != B.Value ? A.Value > B.Value : MCText_CompareLoose(A.Owner, B.Owner) < 0; }); if (Rows.Num() > Most) Rows.SetNum(Most); // # hides one
	FMCNumberFormat Usual; Usual.Kind = Styled; Usual.Style.bHasColor = true; Usual.Style.Color = Red; struct FLine { FMCRichText Name, Score; int32 ScoreW; }; TArray<FLine> Lines; const int32 TitleW = L.WidthOf(Goal->DisplayName), Colon = L.WidthOf(MCPlainText(TEXT(": "))); int32 Wide = TitleW;
	for (const FRow& R : Rows) { FLine& N = Lines.AddDefaulted_GetRef(); N.Name = NameWithTeam(R.Owner, R.S->bHasDisplay ? R.S->Display : MCPlainText(R.Owner)); N.Score = MC_FormatScoreValue(R.S->bHasNumberFormat ? R.S->NumberFormat : Goal->NumberFormat.Kind ? Goal->NumberFormat : Usual, R.Value); N.ScoreW = L.WidthOf(N.Score); Wide = FMath::Max(Wide, L.WidthOf(N.Name) + (N.ScoreW ? Colon + N.ScoreW : 0)); }
	const int32 X = GuiW - Wide - 3, End = GuiW - 1, Low = GuiH / 2 + Lines.Num() * LineH / 3, Top = Low - Lines.Num() * LineH; L.Fill(X - 2, Top - LineH - 1, End, Top - 1, MCTextBackgroundArgb(0.4f)); L.Fill(X - 2, Top - 1, End, Low, MCTextBackgroundArgb(0.3f)); L.String(Goal->DisplayName, X + Wide / 2 - TitleW / 2, Top - LineH, -1, false);
	for (int32 I = 0; I < Lines.Num(); ++I) { L.String(Lines[I].Name, X, Top + I * LineH, -1, false); L.String(Lines[I].Score, End - Lines[I].ScoreW, Top + I * LineH, -1, false); }
}
