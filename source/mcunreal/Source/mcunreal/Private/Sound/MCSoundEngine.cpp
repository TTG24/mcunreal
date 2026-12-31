#include "Sound/MCSoundEngine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "MCUnreal.h"
#include "Misc/CoreDelegates.h"
#include "Sound/MCSoundCard.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"

static TAutoConsoleVariable<int32> CVarSndLog(TEXT("mc.SndLog"), 0, TEXT("1 = write every sound the client starts to the log (tests)."));
using FSound = FMCSoundInstance; static float PitchOf(const FSound& S) { return FMath::Clamp(S.GetPitch(), 0.5f, 2.0f); } static float Reach(const FSound& S) { return FMath::Max(S.GetVolume(), 1.0f) * S.File.Attenuation; } // louder than all of it: heard further away
static float HeardWithin(const FSound& S) { return S.bLinear && !S.bRelative ? Reach(S) : MAX_flt; }

FMCSoundEngine& FMCSoundEngine::Get() { static FMCSoundEngine* E = new FMCSoundEngine; return *E; }
FMCSoundEngine::FMCSoundEngine()
{
	for (int32 I = 0; I < (int32)EMCSoundSource::Num; ++I) Gains[I] = Options[I] = 1; Book.Load(); Card = new FMCSoundCard; FCoreDelegates::OnEnginePreExit.AddLambda([this] { Card->Shutdown(); }); if (Card->IsReady()) Book.EachPreload([this](const FString& P) { Card->Preload(P); });
}
bool FMCSoundEngine::HasEvent(const FString& Event) const { return Book.Find(Event) != nullptr; }
const FString* FMCSoundEngine::SubtitleOf(const FString& Event) const { const FMCSoundBook::FEvent* E = Book.Find(Event); return E ? &E->Subtitle : nullptr; }
float FMCSoundEngine::Loudness(const FSound& S) const { const int32 I = (int32)S.Source; return FMath::Clamp(S.GetVolume(), 0.0f, 1.0f) * Gains[I] * Options[0] * (I ? Options[I] : 1); }
FMCSoundEngine::FPlaying* FMCSoundEngine::Find(const FSound* S) { return Playing.FindByPredicate([S](const FPlaying& P) { return &*P.Sound == S; }); }

// ---- beginning and ending ----

EMCPlayResult FMCSoundEngine::Play(const FMCSoundRef& S)
{
	const bool bLog = CVarSndLog.GetValueOnGameThread() != 0; const auto Not = [&](const TCHAR* Why) { if (bLog) UE_LOG(LogMCUnreal, Log, TEXT("SNDSKIP %s: %s"), *S->Event, Why); return EMCPlayResult::NotStarted; }; const auto Tell = [&](const FString& Of) { bool bKnown; Told.Add(Of, &bKnown); return !bKnown; }; if (!S->CanPlay()) return Not(TEXT("the sound cannot play now"));
	const FMCSoundBook::FEvent* E = Book.Find(S->Event); FMCDice Dice(S->Seed); if (!E || !Book.Choose(*E, Dice, S->File)) { const bool bEmpty = E && !E->Sounds.Num(); if (!bEmpty && Tell(S->Event)) UE_LOG(LogMCUnreal, Warning, TEXT("SOUND: unable to play unknown soundEvent '%s'"), *S->Event); return Not(E ? TEXT("empty event") : TEXT("unknown event")); }
	if (!Book.HasFile(S->File.Path)) { if (Tell(S->File.Path)) UE_LOG(LogMCUnreal, Warning, TEXT("SOUND: %s has no file %s"), *S->Event, *S->File.Path); return Not(TEXT("missing sound file")); }
	if (OnPlay) OnPlay(*S, E->Subtitle, HeardWithin(*S)); if (!Card->IsReady()) return Not(TEXT("no sound device")); const float V = Loudness(*S); if (V <= 0 && !S->bCanStartSilent && S->Source != EMCSoundSource::Music) return Not(TEXT("volume 0"));
	FMCSoundCard::FHow How; How.Volume = V; How.Pitch = PitchOf(*S); How.Range = Reach(*S); How.At = FVector3f(S->Pos); How.bLoops = S->bLooping && !S->Delay; How.bByListener = S->bRelative; How.bFades = S->bLinear; const FMCVoicePtr Voice = Card->Play(S->File.Path.ToLower(), Book.OfPack(S->File.Path), S->File.bStream, How); if (!Voice) return Not(TEXT("no free channel"));
	if (bLog) UE_LOG(LogMCUnreal, Log, TEXT("SND %s src=%d vol=%.3f pitch=%.3f pos=(%.2f,%.2f,%.2f) rel=%d loop=%d file=%s"), *S->Event, (int32)S->Source, S->GetVolume(), S->GetPitch(), S->Pos.X, S->Pos.Y, S->Pos.Z, S->bRelative, S->bLooping, *S->File.Path);
	++Started; Playing.RemoveAll([&S](const FPlaying& P) { return P.Sound == S; }); Playing.Add({ S, Voice, Now + 20 }); if (S->bTicking) Ticking.AddUnique(S); return V > 0 ? EMCPlayResult::Started : EMCPlayResult::StartedSilently;
}
void FMCSoundEngine::PlayDelayed(const FMCSoundRef& S, int32 Ticks) { if (FLater* L = Later.FindByPredicate([&S](const FLater& X) { return X.Sound == S; })) L->At = Now + Ticks; else Later.Add({ S, Now + Ticks }); }
void FMCSoundEngine::Stop(const FMCSoundPtr& S) { if (const FPlaying* P = Find(S.Get())) Card->Stop(P->Voice); }
void FMCSoundEngine::StopBy(const FString& Event, int32 Source) { if (Event.IsEmpty() && Source < 0) StopAll(); else for (const FPlaying& P : Playing) if ((Source < 0 || (int32)P.Sound->Source == Source) && (Event.IsEmpty() || P.Sound->Event == Event)) Card->Stop(P.Voice); }
void FMCSoundEngine::StopAll() { for (const FPlaying& P : Playing) Card->Stop(P.Voice); Playing.Reset(); Later.Reset(); Ticking.Reset(); Next.Reset(); for (float& G : Gains) G = 1; }
bool FMCSoundEngine::IsActive(const FMCSoundPtr& S) const { return S && Card->IsReady() && const_cast<FMCSoundEngine*>(this)->Find(S.Get()); }
void FMCSoundEngine::SetPaused(bool bPause) { for (const FPlaying& P : Playing) if (!bPause || (P.Sound->Source != EMCSoundSource::Music && P.Sound->Source != EMCSoundSource::Ui)) Card->Pause(P.Voice, bPause); }

// ---- twenty times a second ----

bool FMCSoundEngine::Restart() // true: with a new device
{
	const bool bNew = Card->IsLost(); if (bNew) { UE_LOG(LogMCUnreal, Log, TEXT("SOUND: output device changed, starting the sound system again")); StopAll(); Card->Reopen(); Book.EachPreload([this](const FString& P) { Card->Preload(P); }); } if (ClickAt > 0 && Card->IsReady() && FPlatformTime::Seconds() >= ClickAt) { ClickAt = 0; MCSoundManager::PlayUi(); } return bNew;
}
void FMCSoundEngine::TickPaused() { Restart(); Playing.RemoveAll([](const FPlaying& P) { return P.Sound->Source == EMCSoundSource::Music && FMCSoundCard::IsOver(P.Voice); }); }
void FMCSoundEngine::Tick()
{
	Restart(); ++Now; for (const FMCSoundRef& S : TArray<FMCSoundRef>(MoveTemp(Next))) if (S->CanPlay()) Play(S);
	for (const FMCSoundRef& S : TArray<FMCSoundRef>(Ticking)) // a sound may begin others while it ticks
	{
		const bool bEnds = !S->CanPlay(); S->Tick(); if (bEnds || S->bStopped) Stop(S); if (S->bStopped) continue; const FPlaying* P = Find(&*S); if (!P) continue; const float V = Loudness(*S); Card->Move(P->Voice, V, PitchOf(*S), FVector3f(S->Pos)); if (S->bLooping && V > 0 && Now % 10 == 0 && OnPlay) if (const FString* Subtitle = SubtitleOf(S->Event)) OnPlay(*S, *Subtitle, HeardWithin(*S)); // its subtitle stays
	}
	for (int32 I = Playing.Num() - 1; I >= 0; --I) if (const FPlaying P = Playing[I]; P.Stays <= Now && FMCSoundCard::IsOver(P.Voice)) { Playing.RemoveAt(I); Ticking.Remove(P.Sound); if (P.Sound->bLooping && P.Sound->Delay > 0) PlayDelayed(P.Sound, P.Sound->Delay); }
	TArray<FMCSoundRef> Due; Later.RemoveAll([&](const FLater& L) { if (L.At > Now) return false; Due.Add(L.Sound); return true; }); for (const FMCSoundRef& S : Due) { if (S->bTicking) S->Tick(); Play(S); }
}
void FMCSoundEngine::SetListener(const FVector& Pos, const FVector& Forward, const FVector& Up) { const FVector3f New[] = { FVector3f(Pos), FVector3f(Forward), FVector3f(Up) }; if (!FMemory::Memcmp(New, Heard, sizeof New) && Now % 20) return; FMemory::Memcpy(Heard, New, sizeof New); Card->Listener(New[0], New[1], New[2]); } // again once in a while, the device may be a new one

// ---- how loud ----

void FMCSoundEngine::Again(EMCSoundSource Source) { for (const FPlaying& P : Playing) if (Source == EMCSoundSource::Master || P.Sound->Source == Source) Card->Loudness(P.Voice, Loudness(*P.Sound)); }
void FMCSoundEngine::SetGain(EMCSoundSource Source, float Gain) { Gains[(int32)Source] = FMath::Clamp(Gain, 0.0f, 1.0f); Again(Source); }
void FMCSoundEngine::SetOption(EMCSoundSource Source, float Volume) { Options[(int32)Source] = FMath::Clamp(Volume, 0.0f, 1.0f); Again(Source); }

// ---- the device, and the room of ULTRA ----

TArray<FString> FMCSoundEngine::Devices() const { return Card->Devices(); } TArray<FString> MCSound_Devices() { return FMCSoundEngine::Get().Devices(); }
void FMCSoundEngine::Reload() { Card->Lose(); ClickAt = FPlatformTime::Seconds() + 0.3; } void MCSound_Reload() { FMCSoundEngine::Get().Reload(); }
FString FMCSoundEngine::Status() const { return Card->Status(); }
bool FMCSoundEngine::HasRoom() const { return Card->HasRoom(); }
void FMCSoundEngine::SetRoom(float Wet, float Seconds, float Bright, float Size) { Card->Room(Wet, Seconds, Bright, Size); }
void FMCSoundEngine::EachSound(TFunctionRef<bool(const FMCSoundInstance&, FMCMuffle&)> F) { for (const FPlaying& P : Playing) { FMCMuffle M; if (F(*P.Sound, M)) Card->Muffle(P.Voice, M.Gain, M.High, M.Send); } }

static FAutoConsoleCommand CmdVolume(TEXT("mc.Volume"), TEXT("mc.Volume <master|music|records|weather|blocks|hostile|neutral|players|ambient|voice|ui> <0..1>: the sliders of the Music & Sounds screen."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	TArray<FString> Names; FString(TEXT("master music records weather blocks hostile neutral players ambient voice ui")).ParseIntoArray(Names, TEXT(" ")); if (const int32 I = A.Num() == 2 ? Names.IndexOfByKey(A[0]) : -1; I >= 0) FMCSoundEngine::Get().SetOption((EMCSoundSource)I, FCString::Atof(*A[1]));
}));
