// The music: one song, a long silence, another song.
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "Sound/MCPlaceSounds.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"
#include "World/MCEnvironment.h"

namespace
{
constexpr int32 Breath = 100; constexpr float Quiet = 1e-4f; FMCSoundPtr Playing; float Loud = 1; int32 Silence = Breath; bool bToldOf = false;
int32 Between(int32 A, int32 B) { return A < B ? A + MCSound_Random().Below(B - A + 1) : A; }
int32 Longest() { static constexpr int32 Ticks[] = { 24000, 12000, 0 }; return Ticks[FMath::Clamp((int32)GMCOptions.Get(TEXT("musicFrequency")), 0, 2)]; } // the option: usual, often, always
TOptional<FMCSong> Wanted(bool bInPlay)
{
	if (!bInPlay) return FMCSong{ TEXT("music.menu"), 20, 600, true }; if (FMCEnvironment::Get().LevelId() == TEXT("minecraft:the_end") && GMCHud.Boss.Music()) return FMCSong{ TEXT("music.dragon"), 0, 0, true }; const FMCSongs& S = MCPlaceSounds::Songs(); const UMCConnection* C = MCSound_Connection(); TOptional<FMCSong> R = GMCPlayer.bEyeInWater && S.Underwater ? S.Underwater : C && C->IsInstabuild() && GMCPlayer.bMayFly && S.Creative ? S.Creative : S.Usual; if (R) R->Sound.RemoveFromStart(TEXT("minecraft:")); return R;
}
int32 Pause(const TOptional<FMCSong>& S) { const int32 Most = Longest(); return !S || !Most ? (S ? Breath : Most) : Between(FMath::Min(S->Min, Most), FMath::Min(S->Max, Most)); }
void Hush() { if (Playing) FMCSoundEngine::Get().Stop(Playing); Playing = nullptr; }
bool Fade(float To) // false: it can no longer be heard
{
	if (Loud < To) Loud = FMath::Min(To, Loud + FMath::Clamp(Loud, 5e-4f, 5e-3f)); else { Loud = FMath::Lerp(To, Loud, 0.97f); if (Loud - To < Quiet) Loud = To; } if (Loud > Quiet) FMCSoundEngine::Get().SetGain(EMCSoundSource::Music, Loud); return Loud > Quiet;
}
}
void MCSoundLoops::TickMusic(bool bInPlay)
{
	FMCSoundEngine& Engine = FMCSoundEngine::Get(); const TOptional<FMCSong> S = Wanted(bInPlay); const float To = bInPlay ? MCPlaceSounds::Volume() : 1; if (Playing && Loud != To && !Fade(To)) { Hush(); GMCHud.Toasts.HideNowPlayingToast(); Silence = Pause(S) + Breath; return; } if (!S) { Silence = FMath::Max(Silence, Breath); return; }
	if (Playing && S->bAtOnce && S->Sound != Playing->Event) { Engine.Stop(Playing); Silence = Between(0, S->Min / 2); } if (Playing && !Engine.IsActive(Playing)) { Playing = nullptr; Silence = FMath::Min(Silence, Pause(S)); } Silence = FMath::Min(Silence, S->Max); if (Playing || GMCGameScreens.Kind == FMCGameScreens::EKind::LevelLoading || --Silence > 0) return;
	const FMCSoundRef New = MakeShared<FMCSoundInstance>(S->Sound, EMCSoundSource::Music, 1.0f, 1.0f, MCSound_Random().Long()); New->bRelative = true; New->bLinear = false; const EMCPlayResult Went = Engine.Play(New); if (Went != EMCPlayResult::NotStarted) Playing = New; bToldOf = Went == EMCPlayResult::Started; if (bToldOf) GMCHud.Toasts.ShowNowPlayingToast(); else if (!Playing) GMCHud.Toasts.HideNowPlayingToast(); Silence = MAX_int32;
}
FString MCSoundLoops::CurrentSong() { return Playing ? Playing->Event : FString(); }
void MCSoundLoops::StopPlaying() { if (Playing) GMCHud.Toasts.HideNowPlayingToast(); Hush(); Silence = Pause(Wanted(true)) + Breath; }
void MCSoundLoops::SetMusicFrequency() { Silence = Pause(Wanted(MCSound_Connection() != nullptr)); }
void MCSoundLoops::MusicToastIfNeeded() { if (bToldOf) return; GMCHud.Toasts.ShowNowPlayingToast(); bToldOf = true; }
