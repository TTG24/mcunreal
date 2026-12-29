#include "Gui/MCWinScreen.h"
#include "Dom/JsonObject.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCOwnLogo.h"
#include "Gui/MCRichText.h"
#include "MCUnreal.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MCBlockFx.h"

namespace { constexpr int32 LineH = 12, TextW = 256, UpKey = 82, SpaceKey = 32, LeftCtrl = 1073742048, RightCtrl = 1073742052, White = 0xFFFFFF, Yellow = 0xFFFF55, Grey = 0xAAAAAA; }

bool FMCWinScreen::Open(bool bInPoem, const FString& EndPoemPath, const FString& CreditsPath, const FString& PostCreditsPath, const FString& PlayerName) { *this = FMCWinScreen(); bPoem = bInPoem; if (bPoem) Poem(EndPoemPath, PlayerName); Credits(CreditsPath); if (bPoem) Poem(PostCreditsPath, PlayerName); return true; }
void FMCWinScreen::Poem(const FString& Path, const FString& Player)
{
	TArray<FString> From; if (!FFileHelper::LoadFileToStringArray(From, *Path)) { UE_LOG(LogMCUnreal, Error, TEXT("credits: cannot read %s"), *Path); return; } static const TCHAR* const Hidden = TEXT("\u00A7f\u00A7k\u00A7a\u00A7b"); FRandomStream Dice(From.Num()); // where the text has this, letters flicker
	for (FString& Text : From) { Text.ReplaceInline(TEXT("PLAYERNAME"), *Player, ESearchCase::CaseSensitive); for (int32 At; (At = Text.Find(Hidden, ESearchCase::CaseSensitive)) >= 0;) Text = Text.Left(At) + TEXT("\u00A7f\u00A7k") + FString::ChrN(Dice.RandRange(3, 6), 'X') + Text.Mid(At + 8); TArray<FMCRichText> Parts; MCGui_Split(MCRichText_FromLegacy(Text, FMCTextRun()), TextW, Parts); for (FMCRichText& P : Parts) Lines.Add({ MoveTemp(P) }); Gap(1); } Gap(8);
}
void FMCWinScreen::Credits(const FString& Path)
{
	FString Text; TArray<TSharedPtr<FJsonValue>> Sections; if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Sections)) { UE_LOG(LogMCUnreal, Error, TEXT("credits: cannot read %s"), *Path); return; }
	auto Add = [this](const FString& Words, int32 Ink, bool bMiddle) { FMCTextRun R; R.Text = Words; R.bHasColor = true; R.Color = Ink; Lines.Add({ { R }, bMiddle }); }; auto In = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Key) { const TArray<TSharedPtr<FJsonValue>>* A = nullptr; O->TryGetArrayField(Key, A); return A ? *A : TArray<TSharedPtr<FJsonValue>>(); }; auto Name = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Key) { FString S; O->TryGetStringField(Key, S); return S; };
	for (const auto& Sv : Sections) { const TSharedPtr<FJsonObject> S = Sv->AsObject(); const FString Rule = FString::ChrN(12, '='); Add(Rule, White, true); Add(Name(S, TEXT("section")), Yellow, true); Add(Rule, White, true); Gap(2); for (const auto& Dv : In(S, TEXT("disciplines"))) { const TSharedPtr<FJsonObject> D = Dv->AsObject(); if (const FString N = Name(D, TEXT("discipline")); N.Len()) { Add(N, Yellow, true); Gap(2); }
		for (const auto& Tv : In(D, TEXT("titles"))) { const TSharedPtr<FJsonObject> T = Tv->AsObject(); Add(Name(T, TEXT("title")), Grey, false); for (const auto& Who : In(T, TEXT("names"))) Add(TEXT("           ") + Who->AsString(), White, false); Gap(2); } } }
}

void FMCWinScreen::Key(int32 Code, bool bPressed) { if (Code == UpKey) bBack = bPressed; else if (Code == SpaceKey) bFast = bPressed; else if (Code == LeftCtrl || Code == RightCtrl) { if (bPressed) Boosts.Add(Code); else Boosts.Remove(Code); } }
void FMCWinScreen::Tick(double Ticks, double Height) { const double Speed = (bPoem ? 0.5 : 0.75) * (bFast ? 5 + 15 * Boosts.Num() : 1); Scroll = FMath::Max(0.0, Scroll + Ticks * (bBack ? -Speed : Speed)); bFinished |= Scroll > Lines.Num() * LineH + 2 * (int32)Height + 24; }
void FMCWinScreen::Draw(double Width, double Height, FMCGuiList& L)
{
	if (bPoem) MCBlockFx::MCGui_EndPortal(L, Width, Height); else { L.Blur(Width, Height); L.Texture(TEXT("textures/gui/menu_background.png"), 0, 0, 0, Scroll / 2, Width, Height, 32, 32); } L.Texture(TEXT("textures/misc/credits_vignette.png"), 0, 0, 0, 0, Width, Height, Width, Height);
	const int32 Mid = (int32)(Width / 2); double Y = Height + 50; L.OY = -Scroll; MCOwnLogo_Draw(L, Mid, Y, 4.0, -1); Y += 100; const double Stop = (int32)Height / 2 - LineH / 2; if (const double Last = Y + (Lines.Num() - 1) * LineH - Scroll; Last < Stop) L.OY += Stop - Last; // the last line stays in the middle
	for (const FLine& T : Lines) { const double At = Y + L.OY; if (At > -20 && At < Height) { if (T.bMiddle) L.Centered(T.Text, Mid, Y, -1); else L.String(T.Text, Mid - TextW / 2, Y, -1); } Y += LineH; } L.Restore();
}
