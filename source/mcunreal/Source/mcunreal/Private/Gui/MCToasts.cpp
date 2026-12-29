#include "Gui/MCToasts.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Player/MCKeyNames.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundLoops.h"

namespace
{
constexpr int32 Social = 5, Yellow = 0xFFFFFF00, Pink = 0xFFFF88FF, Purple = 0xFF500050, Black = 0xFF000000; enum { Challenge = 1, Goal = 2 }; using EKind = FMCToast::EKind; TArray<FMCRichText> Split(const FMCRichText& T, int32 W) { TArray<FMCRichText> R; if (T.Num()) MCGui_Split(T, W, R); return R; }
double Lasts(const FMCToast& T) { constexpr double Usual = 5000; return T.Kind == EKind::Tutorial ? FMath::Max(0.0, T.ShownMs) : (T.ShownMs >= 0 ? T.ShownMs : Usual) * GMCOptions.Get(TEXT("notificationDisplayTime")); }
FMCRichText Say(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
struct FNote { int32 Ticks = 0; double Last = 0; int32 Ink = -1; void Step(double Now) { if (Now <= Last + 25) return; Last = Now; ++Ticks; constexpr int32 Each = 30; static constexpr int32 Inks[] = { 0xE6E6E6, 0xC4C4BC, 0x48DFFF, 0x4B55D4, 0x1BC3C3, 0x759B1B, 0xA0F826, 0xFFFF4C, 0xFFA024, 0xFFADD4, 0xDC392F, 0xF861EC }; constexpr int32 N = UE_ARRAY_COUNT(Inks); const int32 A = Inks[Ticks / Each % N], B = Inks[(Ticks / Each + 1) % N]; Ink = 0xFF; for (const int32 S : { 16, 8, 0 }) Ink = Ink << 8 | FMath::FloorToInt32(FMath::Lerp((float)(A >> S & 255), (float)(B >> S & 255), (Ticks % Each) / (float)Each)); } } Note; // the notes go slowly through the colours
}

void FMCToastSlide::Step(double Now) { if (Since < 0) { Since = Now; bIn = true; } if (bIn && Now - Since <= Takes) FullSince = Now; Full = Now - FullSince; const float P = FMath::Square((float)FMath::Clamp((Now - Since) / Takes, 0.0, 1.0)); Out = bIn ? P : 1 - P; }
bool FMCToastSlide::Turn(double Now) { const bool bTurns = bWanted != bIn; if (bTurns) { Since = Now - (1 - Out) * Takes; bIn = bWanted; } bGone = !bIn && Now - Since > Takes; return bTurns; }

void FMCToasts::FShown::Measure()
{
	Head.Reset(); Body.Reset(); W = 160; H = 32; if (Of.Kind == EKind::System) { constexpr int32 Most = 200; Head = Split(Of.Title, Most); Body = Split(Of.Text, Most); H = 20 + (Head.Num() - 1 + FMath::Max(Body.Num(), 1)) * 12; int32 Words = 0; for (const auto* Part : { &Head, &Body }) for (const FMCRichText& T : *Part) Words = FMath::Max(Words, MCGui_Width(T)); W = FMath::Max(160, Words) + 30; }
	else if (Of.Kind == EKind::Tutorial) { FMCRichText T = Of.Title; for (FMCTextRun& R : T) { R.bHasColor = true; R.Color = Purple & 0xFFFFFF; } Head = Split(T, 126); Head.Append(Split(Of.Text, 126)); } else if (Of.Kind == EKind::Friend) Head = Split(Of.Title, Of.FaceId.IsValid() ? 126 : 149); if (Of.Kind == EKind::Tutorial || Of.Kind == EKind::Friend) H = 10 + FMath::Max(Head.Num(), 2) * 11;
}
void FMCToasts::FShown::Judge() // is it still wanted?
{
	const double Long = Lasts(Of), Full = Slide.Full; if (bNew) { Changed = Full; bNew = false; } switch (Of.Kind)
	{
	case EKind::Tutorial: if (Long > 0) { Bar = FMath::Min(Full / Long, 1.0); if (Full > Long) Slide.bWanted = false; } else if (Of.Progressable) { Bar = FMath::Lerp(Bar, (double)Of.Progress, FMath::Clamp((Full - Changed) / 100, 0.0, 1.0)); Changed = Full; } break;
	case EKind::Recipe: Slide.bWanted = Of.RecipeItems.Num() && Full - Changed < Long; break; case EKind::Friend: if (Full >= Long) Slide.bWanted = false; break; default: Slide.bWanted = Full - Changed < Long; break;
	}
}

void FMCToasts::Each(EKind Kind, TFunctionRef<void(FMCToast&, FShown*)> F) { for (FShown& I : Shown) if (I.Of.Kind == Kind) F(I.Of, &I); for (FMCToast& T : Queued) if (T.Kind == Kind) F(T, nullptr); }
void FMCToasts::AddOrUpdateRecipeToast(int32 Station, int32 Item) { bool bHad = false; Each(EKind::Recipe, [&](FMCToast& T, FShown* I) { if (bHad) return; bHad = true; T.RecipeItems.Emplace(Station, Item); if (I) I->bNew = true; }); if (bHad) return; FMCToast T; T.Kind = EKind::Recipe; T.RecipeItems.Emplace(Station, Item); Add(T); }
void FMCToasts::AddSystemToast(int32 Token, const FMCRichText& Title, const FMCRichText& Text, double ShownMs) { FMCToast N; N.TokenId = Token; N.Title = Title; N.Text = Text; N.ShownMs = ShownMs; bool bHad = false; Each(EKind::System, [&](FMCToast& T, FShown* I) { if (bHad || T.TokenId != Token) return; bHad = true; T = N; if (I) I->bNew = true; }); if (!bHad) Add(N); }
void FMCToasts::ForceHideSystemToast(int32 Token) { Each(EKind::System, [Token](FMCToast& T, FShown*) { if (T.TokenId == Token) T.ShownMs = 0; }); }
void FMCToasts::AddTutorialToast(int32 Owner, int32 Icon, const FMCRichText& Title, const FMCRichText& Text, bool bProgressable) { FMCToast T; T.Kind = EKind::Tutorial; T.TutorialOwner = Owner; T.FrameType = Icon; T.Title = Title; T.Text = Text; T.ShownMs = 0; T.Progressable = bProgressable; Add(T); }
void FMCToasts::SetTutorialProgress(int32 Owner, float P) { Each(EKind::Tutorial, [&](FMCToast& T, FShown*) { if (T.TutorialOwner == Owner) T.Progress = P; }); }
void FMCToasts::HideTutorialToast(int32 Owner) { for (FShown& I : Shown) if (I.Of.Kind == EKind::Tutorial && I.Of.TutorialOwner == Owner) I.Slide.bWanted = false; Queued.RemoveAll([Owner](const FMCToast& T) { return T.Kind == EKind::Tutorial && T.TutorialOwner == Owner; }); }
void FMCToasts::AddSocialInteractionsToast()
{
	constexpr double Long = 8000; const FMCKeyMapping* K = GMCOptions.FindKey(TEXT("key.otherPlayers")); FMCRichText Key = MCPlainText(MCKey_Say(K ? K->Key : FString(TEXT("key.keyboard.p")))); for (FMCTextRun& R : Key) R.bBold = true; AddTutorialToast(-Social, Social, Say(TEXT("tutorial.other_players.title")), MCNarrate_Rich(TEXT("tutorial.other_players.description"), { Key }), true); Queued.Last().ShownMs = Long * GMCOptions.Get(TEXT("notificationDisplayTime")); SocialToastLive = SocialToastAdded = true;
}
void FMCToasts::HideSocialInteractionsToast() { HideTutorialToast(-Social); SocialToastLive = false; }
void FMCToasts::Reset() { Shown.Reset(); Queued.Reset(); SocialToastLive = false; }

void FMCToasts::ShowNowPlayingToast() { if (!bMusic) return; Music = FMCToastSlide(); MusicTimes = GMCOptions.Get(TEXT("notificationDisplayTime")); bMusicOn = true; }
void FMCToasts::SetMusicToastDisplayState(int32 State) { bMusic = State != 0; bMusicOn = false; Music = FMCToastSlide(); Music.bWanted = false; if (State == 2 && GMCOptions.Get(TEXT("soundCategory_master")) * GMCOptions.Get(TEXT("soundCategory_music")) > 0) ShowNowPlayingToast(); }

int32 FMCToasts::FreePlace(int32 Needs) const { for (int32 At = 0; At + Needs <= Places; ++At) if (!Shown.ContainsByPredicate([=](const FShown& I) { return I.Place < At + Needs && At < I.Place + I.Takes; })) return At; return -1; }
void FMCToasts::Tick(double Now, TArray<FString>& Sounds)
{
	bool bHeard = false; for (int32 I = 0; I < Shown.Num();) { FShown& T = Shown[I]; const bool bFirst = T.Slide.Since < 0; T.Slide.Step(Now); T.Judge(); if ((T.Slide.Turn(Now) || bFirst) && !bHeard) { bHeard = true; Sounds.Add(T.Slide.bIn ? TEXT("minecraft:ui.toast.in") : TEXT("minecraft:ui.toast.out")); } if (T.Slide.bGone) Shown.RemoveAt(I); else ++I; }
	for (int32 I = 0; I < Queued.Num();) { FShown N; N.Of = Queued[I]; N.Measure(); N.Takes = FMath::DivideAndRoundUp(N.H, 32); N.Place = FreePlace(N.Takes); if (N.Place < 0) { ++I; continue; } if (N.Of.Kind == EKind::Advancement && N.Of.FrameType == Challenge) Sounds.AddUnique(TEXT("minecraft:ui.toast.challenge_complete")); Shown.Add(MoveTemp(N)); Queued.RemoveAt(I); }
	if (!bMusic || !bMusicOn) return; constexpr double Usual = 5000; Music.Step(Now); if (Music.bWanted) Music.bWanted = Music.Full < Usual * MusicTimes; if (!MCSoundLoops::CurrentSong().IsEmpty()) Note.Step(Now); Music.Turn(Now); if (Music.bGone) bMusicOn = false;
}

void FMCToasts::DrawOne(FMCGuiList& L, const FShown& I) const // from its own corner
{
	const FMCToast& T = I.Of; auto Write = [&L](const TArray<FMCRichText>& Lines, int32 X, int32 Y, int32 Step, int32 Ink) { for (const FMCRichText& Line : Lines) { L.String(Line, X, Y, Ink, false); Y += Step; } }; const int32 Mid = 7 + (FMath::Max(I.Head.Num(), 2) - I.Head.Num()) * 11 / 2; switch (T.Kind)
	{
	case EKind::Advancement:
	{
		L.Sprite(TEXT("toast/advancement"), 0, 0, I.W, I.H); const TArray<FMCRichText> Name = Split(T.Title, 125); const FMCRichText Kind = Say(T.FrameType == Challenge ? TEXT("advancements.toast.challenge") : T.FrameType == Goal ? TEXT("advancements.toast.goal") : TEXT("advancements.toast.task")); const int32 Ink = T.FrameType == Challenge ? Pink : Yellow; constexpr double Change = 1500, Fade = 300; const double Off = I.Slide.Full - Change; auto Faint = [](int32 C, double A) { return (int32)((uint32)(FMath::Clamp(A, 0.0, 1.0) * 255) << 24 | (C & 0xFFFFFF)); };
		if (Name.Num() == 1) { L.String(Kind, 30, 7, Ink, false); L.String(Name[0], 30, 18, -1, false); } else if (Off < 0) L.String(Kind, 30, 11, Faint(Ink, -Off / Fade), false); else Write(Name, 30, I.H / 2 - Name.Num() * 9 / 2, 9, Faint(-1, Off / Fade)); L.Item(T.ItemId, 8, 8); break; // a long name takes the place of the kind
	}
	case EKind::Recipe:
	{
		L.Sprite(TEXT("toast/recipe"), 0, 0, I.W, I.H); L.String(Say(TEXT("recipe.toast.title")), 30, 7, Purple, false); L.String(Say(TEXT("recipe.toast.description")), 30, 18, Black, false); const int32 N = T.RecipeItems.Num(); if (!N) break; const TPair<int32, int32>& R = T.RecipeItems[(int32)(I.Slide.Full / FMath::Max(1.0, Lasts(T) / N)) % N]; const double S = L.Scale; L.Scale = S * 0.6; L.Item(R.Key, 3, 3); L.Scale = S; L.Item(R.Value, 8, 8); break; // all of them, one after the other
	}
	case EKind::System: L.Sprite(TEXT("toast/system"), 0, 0, I.W, I.H); Write(I.Head, 18, I.Body.Num() ? 7 : 12, 12, Yellow); Write(I.Body, 18, 7 + I.Head.Num() * 12, 12, -1); break;
	case EKind::Friend: L.Sprite(TEXT("friends/toast_background"), 0, 0, I.W, I.H); if (T.FaceId.IsValid()) for (const bool bHat : { false, true }) L.Texture((bHat ? TEXT("hat:") : TEXT("head:")) + T.FaceId.ToString(), 6, 6, bHat ? 40 : 8, 8, 20, 20, 64, 64); Write(I.Head, T.FaceId.IsValid() ? 30 : 7, Mid, 11, -1); break;
	case EKind::Tutorial: { static const TCHAR* const Icons[] = { TEXT("toast/movement_keys"), TEXT("toast/mouse"), TEXT("toast/tree"), TEXT("toast/recipe_book"), TEXT("toast/wooden_planks"), TEXT("pause_menu/other_players"), TEXT("toast/right_click") }; L.Sprite(TEXT("toast/tutorial"), 0, 0, I.W, I.H); L.Sprite(Icons[FMath::Clamp(T.FrameType, 0, 6)], 6, 6, 20, 20); Write(I.Head, 30, Mid, 11, Black); if (T.Progressable) { const int32 Y = I.H - 4; const bool bGrows = Lasts(T) > 0 || T.Progress >= I.Bar; L.Fill(3, Y, 157, Y + 1, -1); L.Fill(3, Y, (int32)(3 + 154 * I.Bar), Y + 1, bGrows ? 0xFF005500 : 0xFF550000); } break; }
	}
}
void FMCToasts::Draw(FMCGuiList& L, int32 GuiW, double) const
{
	const double Ox = L.OX, Oy = L.OY, S = L.Scale; for (const FShown& Had : Shown) { FShown I = Had; I.Measure(); L.OX = Ox + S * (GuiW - I.W * I.Slide.Out); L.OY = Oy + S * I.Place * I.H; DrawOne(L, I); } L.OX = Ox; L.OY = Oy; L.Scale = S; if (bMusic && bMusicOn && GMCOptions.Get(TEXT("musicToast")) == 2 && GMCGameScreens.Kind != FMCGameScreens::EKind::Pause) DrawNowPlaying(L, false);
}
void FMCToasts::DrawNowPlaying(FMCGuiList& L, bool bPauseScreen) const { const FString Song = MCSoundLoops::CurrentSong(); if (Song.IsEmpty()) return; if (bPauseScreen) Note.Step(FPlatformTime::Seconds() * 1000); const FMCRichText T = Say(*Song); const int32 W = MCGui_Width(T) + 37; const double Ox = L.OX; if (!bPauseScreen) L.OX += L.Scale * W * (Music.Out - 1); L.Sprite(TEXT("toast/now_playing"), 0, 0, W, 30); L.Sprite(TEXT("icon/music_notes"), 7, 7, 16, 16, Note.Ink); L.String(T, 30, 11, 0xFFD3D3D3, true); L.OX = Ox; }
