#include "Sound/MCSoundCard.h"
#include "Async/Async.h"
#include "Decoders/VorbisAudioInfo.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/RunnableThread.h"
#include "Interfaces/IAudioFormat.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Player/MCOptions.h"
#include "Sound/MCSoundBook.h"

// ---- the library ----

namespace
{
#define MC_AL(Do) \
	Do(void*, alcOpenDevice, (const char*)) Do(char, alcCloseDevice, (void*)) Do(void*, alcCreateContext, (void*, const int*)) Do(char, alcMakeContextCurrent, (void*)) Do(void, alcDestroyContext, (void*)) Do(void, alcGetIntegerv, (void*, int, int, int*)) Do(const char*, alcGetString, (void*, int)) Do(char, alcIsExtensionPresent, (void*, const char*)) \
	Do(int, alGetError, ()) Do(const char*, alGetString, (int)) Do(void, alEnable, (int)) Do(void, alListener3f, (int, float, float, float)) Do(void, alListenerfv, (int, const float*)) Do(void, alGenSources, (int, uint32*)) Do(void, alDeleteSources, (int, const uint32*)) Do(void, alSourcef, (uint32, int, float)) Do(void, alSource3f, (uint32, int, float, float, float)) \
	Do(void, alSourcei, (uint32, int, int)) Do(void, alGetSourcei, (uint32, int, int*)) Do(void, alSourcePlay, (uint32)) Do(void, alSourceStop, (uint32)) Do(void, alSourcePause, (uint32)) Do(void, alSourceQueueBuffers, (uint32, int, const uint32*)) Do(void, alSourceUnqueueBuffers, (uint32, int, uint32*)) Do(void, alGenBuffers, (int, uint32*)) Do(void, alDeleteBuffers, (int, const uint32*)) Do(void, alBufferData, (uint32, int, const void*, int, int))
#define MC_EFX(Do) /* echo and walls, may be missing */ \
	Do(void, alSource3i, (uint32, int, int, int, int)) Do(void, alGenEffects, (int, uint32*)) Do(void, alEffecti, (uint32, int, int)) Do(void, alEffectf, (uint32, int, float)) Do(void, alGenFilters, (int, uint32*)) Do(void, alFilteri, (uint32, int, int)) Do(void, alFilterf, (uint32, int, float)) Do(void, alGenAuxiliaryEffectSlots, (int, uint32*)) Do(void, alAuxiliaryEffectSloti, (uint32, int, int)) Do(void, alAuxiliaryEffectSlotf, (uint32, int, float))
#define MC_HOLD(Gives, Name, Takes) Gives (*Name) Takes = nullptr;
MC_AL(MC_HOLD) MC_EFX(MC_HOLD) bool bEffects = false;
bool Library()
{
	void* const L = FPlatformProcess::GetDllHandle(*FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("MCUnreal/Native/OpenAL.dll"))); if (!L) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot load OpenAL.dll")); return false; } bool bAll = true; const auto Get = [L](auto& F, const TCHAR* Name) { F = (std::decay_t<decltype(F)>)FPlatformProcess::GetDllExport(L, Name); return F != nullptr; };
#define MC_NEED(Gives, Name, Takes) if (!Get(Name, TEXT(#Name))) { bAll = false; UE_LOG(LogMCUnreal, Error, TEXT("SOUND: OpenAL.dll has no " #Name)); }
#define MC_WISH(Gives, Name, Takes) bEffects &= Get(Name, TEXT(#Name));
	MC_AL(MC_NEED) bEffects = true; MC_EFX(MC_WISH) return bAll;
}
namespace Al { enum : int { Pitch = 0x1003, Place, Looping = 0x1007, Buffer = 0x1009, Gain, Facing = 0x100F, State, Playing = 0x1012, Paused, Stopped, Played = 0x1016, Near = 0x1020, Rolloff, Far = 0x1023, ByListener = 0x202, Mono = 0x1101, Stereo = 0x1103, OwnModels = 0x200, Version = 0xB002, Model = 0xD000, Straight = 0xD003, DirectFilter = 0x20005, SendFilter }; }
namespace Alc { enum : int { Many = 0x1002, All, Sources = 0x1010, UsualName = 0x1012, AllNames, Connected = 0x313, Head = 0x1992, NumHeads = 0x1994, WhichHead = 0x1996, Limiter = 0x199A }; }

struct FSong // a long sound that is decoded a second at a time
{
	FVorbisAudioInfo Info; FMCSoundCard::FBytes Pack; TArray<uint8> File; int32 Rate = 0, Channels = 0; int64 Left = 0; bool bLoops = false;
	bool Open(const FString& Path) { const TArray<uint8>& B = Pack ? *Pack : File; FSoundQualityInfo Q{}; if ((!Pack && !FFileHelper::LoadFileToArray(File, *FMCSoundBook::OnDisk(Path))) || !Info.ReadCompressedInfo(B.GetData(), B.Num(), &Q) || Q.NumChannels < 1 || Q.NumChannels > 2) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot read %s"), *Path); return false; } Rate = Q.SampleRate; Channels = Q.NumChannels; Left = Q.SampleDataSize; return true; }
	bool Next(TArray<uint8>& Pcm) { const int64 Second = (int64)Rate * Channels * 2, Want = bLoops ? Second : FMath::Min(Second, Left); if (Want <= 0) return false; Pcm.SetNumUninitialized((int32)Want, EAllowShrinking::No); Info.ReadCompressedData(Pcm.GetData(), bLoops, (uint32)Want); Left -= Want; return true; }
};
std::atomic<int32> Kept{ 0 }; std::atomic<int64> KeptBytes{ 0 }; constexpr int64 KeepAll = 48ll << 20; constexpr double Forget = 180; // over that many bytes, those that nobody heard for so many seconds go
}
struct FMCVoice { std::atomic<bool> bOver{ false }, bStop{ false }; bool bLong = false, bPlays = false; uint32 Src = 0; TUniquePtr<FSong> Song; }; // everything after bStop belongs to the thread
void MCSoundEngine_CacheStats(int32& Count, int64& Bytes) { Count = Kept; Bytes = KeptBytes; }

// ---- from other threads ----

FMCSoundCard::FMCSoundCard() { LoadVorbisLibraries(); Wake = FPlatformProcess::GetSynchEventFromPool(false); Begun = FPlatformProcess::GetSynchEventFromPool(true); Runner = FRunnableThread::Create(this, TEXT("MCSound"), 0, TPri_AboveNormal); Begun->Wait(); }
void FMCSoundCard::Do(TFunction<void()>&& F) { if (!bQuit) { Tasks.Enqueue(MoveTemp(F)); Wake->Trigger(); } }
void FMCSoundCard::Shutdown() { if (!Runner) return; bQuit = true; Wake->Trigger(); Runner->WaitForCompletion(); delete Runner; Runner = nullptr; }
void FMCSoundCard::Reopen() { bLost = false; Do([this] { Close(); Open(); }); }
FString FMCSoundCard::Status() const { return FString::Printf(TEXT("Sounds: %d/%d + %d/%d"), Short.load(), MostShort, Long.load(), MostLong); }
TArray<FString> FMCSoundCard::Devices() const { FScopeLock Lock(&NamesLock); return Names; }
FMCVoicePtr FMCSoundCard::Play(const FString& Path, const FBytes& OfPack, bool bLong, const FHow& H)
{
	std::atomic<int32>& Now = bLong ? Long : Short; if (!bReady || bQuit || Now >= (bLong ? MostLong : MostShort)) return nullptr; ++Now; FMCVoicePtr V = MakeShared<FMCVoice>(); V->bLong = bLong; Do([this, V, H]
	{
		alGetError(); if (Context) alGenSources(1, &V->Src); if (!Context || alGetError()) V->Src = 0; if (!V->Src) { Free(*V); return; } Voices.Add(V); const uint32 S = V->Src; alSourcef(S, Al::Pitch, H.Pitch); alSourcef(S, Al::Gain, H.Volume); alSourcei(S, Al::Model, H.bFades ? Al::Straight : 0); if (H.bFades) { alSourcef(S, Al::Far, H.Range); alSourcef(S, Al::Rolloff, 1); alSourcef(S, Al::Near, 0); }
		alSourcei(S, Al::Looping, H.bLoops && !V->bLong); alSource3f(S, Al::Place, H.At.X, H.At.Y, H.At.Z); alSourcei(S, Al::ByListener, H.bByListener);
	});
	if (!bLong) { Do([this, V, Path, OfPack] { With(Path, OfPack, [this, V](uint32 Buffer) { if (!V->Src) return; if (!Buffer || V->bStop) { Free(*V); return; } alSourcei(V->Src, Al::Buffer, (int)Buffer); alSourcePlay(V->Src); V->bPlays = true; }); }); return V; }
	Async(EAsyncExecution::ThreadPool, [this, V, Path, OfPack, bLoops = H.bLoops] // the first four seconds are decoded elsewhere
	{
		const TSharedRef<TUniquePtr<FSong>> Song = MakeShared<TUniquePtr<FSong>>(MakeUnique<FSong>()); (*Song)->Pack = OfPack; (*Song)->bLoops = bLoops; TArray<TArray<uint8>> First; if ((*Song)->Open(Path)) for (int32 I = 0; I < 4; ++I) { TArray<uint8> Pcm; if (!(*Song)->Next(Pcm)) break; First.Add(MoveTemp(Pcm)); }
		Do([this, V, Song, First = MoveTemp(First)] { if (!V->Src) return; V->Song = MoveTemp(*Song); if (V->bStop || !First.Num()) { Free(*V); return; } for (const TArray<uint8>& Pcm : First) Feed(*V, Pcm); alSourcePlay(V->Src); V->bPlays = true; });
	});
	return V;
}
bool FMCSoundCard::IsOver(const FMCVoicePtr& V) { return V->bOver; }
void FMCSoundCard::Stop(const FMCVoicePtr& V) { V->bStop = true; Do([V] { if (V->Src) alSourceStop(V->Src); }); }
void FMCSoundCard::Pause(const FMCVoicePtr& V, bool bPause) { Do([V, bPause] { if (!V->Src) return; int Is = 0; alGetSourcei(V->Src, Al::State, &Is); if (bPause && Is == Al::Playing) alSourcePause(V->Src); else if (!bPause && Is == Al::Paused) alSourcePlay(V->Src); }); }
void FMCSoundCard::Loudness(const FMCVoicePtr& V, float Volume) { Do([V, Volume] { if (V->Src) alSourcef(V->Src, Al::Gain, Volume); }); }
void FMCSoundCard::Move(const FMCVoicePtr& V, float Volume, float Pitch, const FVector3f& At) { Do([V, Volume, Pitch, At] { if (V->Src) { alSourcef(V->Src, Al::Gain, Volume); alSourcef(V->Src, Al::Pitch, Pitch); alSource3f(V->Src, Al::Place, At.X, At.Y, At.Z); } }); }
void FMCSoundCard::Preload(const FString& Path) { Do([this, Path] { With(Path, nullptr, [](uint32) {}); }); }
void FMCSoundCard::Listener(const FVector3f& At, const FVector3f& Ahead, const FVector3f& Up) { if (bReady) Do([At, Ahead, Up] { const FVector3f Way[] = { Ahead, Up }; alListener3f(Al::Place, At.X, At.Y, At.Z); alListenerfv(Al::Facing, &Way[0].X); }); }
void FMCSoundCard::Room(float Loud, float Seconds, float Bright, float Size)
{
	Do([=, this]
	{
		if (!EchoSlot) return; if (FMath::Abs(Seconds - EchoLong) > 0.04f || Loud <= 0)
		{
			EchoLong = Seconds; const TPair<int, float> Values[] = { { 1, 1 }, { 2, 0.85f }, { 3, 0.32f }, { 4, FMath::Clamp(Bright, 0.05f, 1.0f) }, { 5, FMath::Clamp(Seconds, 0.1f, 12.0f) }, { 6, FMath::Clamp(0.45f + 0.45f * Bright, 0.1f, 2.0f) }, { 7, 0.35f }, { 8, FMath::Clamp(Size / 170, 0.002f, 0.28f) }, { 9, 1.1f }, { 10, FMath::Clamp(Size / 120, 0.004f, 0.09f) } }; // density, diffusion, gain, its high tones, how long, high tones' share, first echoes and when, the rest and when
			for (const auto& V : Values) alEffectf(Echo, V.Key, V.Value); alAuxiliaryEffectSloti(EchoSlot, 1, (int)Echo);
		}
		alAuxiliaryEffectSlotf(EchoSlot, 2, FMath::Clamp(Loud, 0.0f, 1.0f));
	});
}
void FMCSoundCard::Muffle(const FMCVoicePtr& V, float Through, float High, float ToRoom) // a source copies what the filter says, so one is enough
{
	Do([=, this]
	{
		if (!Filter || !V->Src) return; const auto Let = [this](float All, float Tones) { alFilterf(Filter, 1, FMath::Clamp(All, 0.0f, 1.0f)); alFilterf(Filter, 2, FMath::Clamp(Tones, 0.0f, 1.0f)); return (int)Filter; };
		alSourcei(V->Src, Al::DirectFilter, FMath::Min(Through, High) > 0.995f ? 0 : Let(Through, High)); if (ToRoom > 0.01f) alSource3i(V->Src, Al::SendFilter, (int)EchoSlot, 0, Let(ToRoom, 0.35f + 0.65f * High)); else alSource3i(V->Src, Al::SendFilter, 0, 0, 0);
	});
}

// ---- on the thread ----

uint32 FMCSoundCard::Run()
{
	MC_MEM("Sound"); const bool bLibrary = Library(); if (bLibrary) Open(); Begun->Trigger(); double Look = 0; TFunction<void()> F; while (!bQuit)
	{
		Wake->Wait(50); while (!bQuit && Tasks.Dequeue(F)) { F(); F.Reset(); } if (!Context) continue; Turn(); if (const double Now = FPlatformTime::Seconds(); Now > Look) { Look = Now + 1; Watch(); Tidy(); }
	}
	if (bLibrary) Close(); return 0;
}
FString FMCSoundCard::Ask() // for the names of all devices, one after the other with an empty one at the end; gives the one the system would take
{
	if (!bNames) return FString(); TArray<FString> All; for (const char* P = alcGetString(nullptr, Alc::AllNames); P && *P; P += FCStringAnsi::Strlen(P) + 1) All.Add(UTF8_TO_TCHAR(P)); { FScopeLock Lock(&NamesLock); Names = MoveTemp(All); } return UTF8_TO_TCHAR(alcGetString(nullptr, Alc::UsualName));
}
void FMCSoundCard::Watch() // is the device still there, and is it still the one that is wanted
{
	if (bLost) return; int Is = 1; if (bTells) alcGetIntegerv(Device, Alc::Connected, 1, &Is); const FString Now = Ask(), Want = GMCOptions.Strings.FindRef(TEXT("soundDevice")); FScopeLock Lock(&NamesLock); const bool bGone = bNames && !Used.IsEmpty() && !Names.Contains(Used), bBack = !Want.IsEmpty() && Used != Want && Names.Contains(Want); if (!Is || bGone || bBack || (Want.IsEmpty() && Now != Usual)) bLost = true;
}
void FMCSoundCard::Open()
{
	++Opened; bNames = alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT") != 0; Usual = Ask(); const FString Want = GMCOptions.Strings.FindRef(TEXT("soundDevice")); if (!Want.IsEmpty()) Device = alcOpenDevice(TCHAR_TO_UTF8(*Want)); if (!Device) Device = alcOpenDevice(nullptr); if (!Device) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: no output device; sounds and music are off")); return; }
	TArray<int> Wish = { Alc::Limiter, 1 }; int Heads = 0; alcGetIntegerv(Device, Alc::NumHeads, 1, &Heads); if (Heads > 0 && GMCOptions.Get(TEXT("directionalAudio"))) Wish.Append({ Alc::Head, 0, Alc::WhichHead, 0 }); Wish.Add(0); Context = alcCreateContext(Device, Wish.GetData()); if (!Context || !alcMakeContextCurrent(Context)) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: the device cannot be used")); Close(); return; }
	int Num = 0, All = 30; alcGetIntegerv(Device, Alc::Many, 1, &Num); TArray<int> Is; Is.SetNumZeroed(FMath::Max(Num, 2)); if (Num > 0) alcGetIntegerv(Device, Alc::All, Num, Is.GetData()); for (int32 I = 0; I + 1 < Num && Is[I]; I += 2) if (Is[I] == Alc::Sources) { All = Is[I + 1]; break; }
	MostLong = FMath::Clamp((int32)FMath::Sqrt((float)All), 2, 8); MostShort = FMath::Clamp(All - MostLong, 8, 255); alEnable(Al::OwnModels); bTells = alcIsExtensionPresent(Device, "ALC_EXT_disconnect") != 0; Used = bNames ? UTF8_TO_TCHAR(alcGetString(Device, Alc::AllNames)) : TEXT("");
	if (bEffects && alcIsExtensionPresent(Device, "ALC_EXT_EFX")) { alGetError(); alGenEffects(1, &Echo); alGenAuxiliaryEffectSlots(1, &EchoSlot); alGenFilters(1, &Filter); alEffecti(Echo, 0x8001, 1); alFilteri(Filter, 0x8001, 1); /* an echo; fewer high tones */ if (alGetError()) Echo = EchoSlot = Filter = 0; } EchoLong = -1; bRoom = EchoSlot != 0;
	UE_LOG(LogMCUnreal, Log, TEXT("SOUND: OpenAL %s on '%s', %d static and %d streaming channels"), UTF8_TO_TCHAR(alGetString(Al::Version)), *Used, MostShort, MostLong); bReady = true;
}
void FMCSoundCard::Close()
{
	bReady = bRoom = false; for (const FMCVoicePtr& V : TArray<FMCVoicePtr>(Voices)) Free(*V); Voices.Reset(); TMap<FString, FDecoded> Old = MoveTemp(Decoded); Decoded.Reset(); for (auto& D : Old) { if (D.Value.Id) alDeleteBuffers(1, &D.Value.Id); for (auto& F : D.Value.Wait) F(0); } Kept = 0; KeptBytes = 0; Echo = EchoSlot = Filter = 0;
	if (Context) { alcMakeContextCurrent(nullptr); alcDestroyContext(Context); Context = nullptr; } if (Device) { alcCloseDevice(Device); Device = nullptr; }
}
void FMCSoundCard::With(const FString& Path, const FBytes& OfPack, TFunction<void(uint32)>&& Then) // Then gets the decoded sound, now or when it is ready; 0: it cannot be read
{
	const FString Key = OfPack ? FString::Printf(TEXT("%p|"), OfPack.Get()) + Path : Path; if (FDecoded* D = Decoded.Find(Key)) { D->Heard = FPlatformTime::Seconds(); if (D->bDone) Then(D->Id); else D->Wait.Add(MoveTemp(Then)); return; }
	Decoded.Add(Key).Wait.Add(MoveTemp(Then)); Async(EAsyncExecution::ThreadPool, [this, Path, Key, OfPack, For = Opened]
	{
		TArray<uint8> File, Pcm; FSoundQualityInfo Q{}; FVorbisAudioInfo Info; if (!OfPack) FFileHelper::LoadFileToArray(File, *FMCSoundBook::OnDisk(Path)); const TArray<uint8>& B = OfPack ? *OfPack : File; if (B.Num() && Info.ReadCompressedInfo(B.GetData(), B.Num(), &Q) && (Q.NumChannels == 1 || Q.NumChannels == 2)) { Pcm.SetNumZeroed(Q.SampleDataSize); Info.ExpandFile(Pcm.GetData(), &Q); } else UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot decode %s"), *Path);
		Do([this, Key, For, OfPack, Pcm = MoveTemp(Pcm), Sort = Q.NumChannels == 1 ? Al::Mono : Al::Stereo, Rate = (int)Q.SampleRate]
		{
			FDecoded* D = For == Opened ? Decoded.Find(Key) : nullptr; if (!D) return; if (Pcm.Num() && Context) { alGetError(); alGenBuffers(1, &D->Id); alBufferData(D->Id, Sort, Pcm.GetData(), Pcm.Num(), Rate); if (const int E = alGetError()) UE_LOG(LogMCUnreal, Error, TEXT("SOUND: OpenAL error %x with %s"), E, *Key); D->Bytes = Pcm.Num(); ++Kept; KeptBytes += Pcm.Num(); }
			D->bDone = true; D->Heard = FPlatformTime::Seconds(); const uint32 Id = D->Id; for (const auto& F : TArray<TFunction<void(uint32)>>(MoveTemp(D->Wait))) F(Id);
		});
	});
}
void FMCSoundCard::Tidy() // one that still sounds is refused by the library, and stays
{
	if (KeptBytes <= KeepAll) return; const double Old = FPlatformTime::Seconds() - Forget; for (auto It = Decoded.CreateIterator(); It && KeptBytes > KeepAll; ++It) { const FDecoded& D = It->Value; if (!D.bDone || !D.Id || D.Heard > Old) continue; alGetError(); alDeleteBuffers(1, &D.Id); if (alGetError()) continue; --Kept; KeptBytes -= D.Bytes; It.RemoveCurrent(); }
}
void FMCSoundCard::Feed(FMCVoice& V, const TArray<uint8>& Pcm) { uint32 B = 0; alGenBuffers(1, &B); alBufferData(B, V.Song->Channels == 1 ? Al::Mono : Al::Stereo, Pcm.GetData(), Pcm.Num(), V.Song->Rate); alSourceQueueBuffers(V.Src, 1, &B); }
int32 FMCSoundCard::TakeBack(FMCVoice& V) { int N = 0; alGetSourcei(V.Src, Al::Played, &N); for (int32 I = 0; I < N; ++I) { uint32 B = 0; alSourceUnqueueBuffers(V.Src, 1, &B); if (B) alDeleteBuffers(1, &B); } return N; }
void FMCSoundCard::Free(FMCVoice& V)
{
	if (V.bOver) return; if (V.Src) { alSourceStop(V.Src); if (V.Song) TakeBack(V); alSourcei(V.Src, Al::Buffer, 0); alDeleteSources(1, &V.Src); V.Src = 0; } V.Song.Reset(); --(V.bLong ? Long : Short); V.bOver = true;
}
void FMCSoundCard::Turn()
{
	TArray<uint8> Pcm; for (int32 I = Voices.Num() - 1; I >= 0; --I)
	{
		FMCVoice& V = *Voices[I]; if (!V.bOver && V.bPlays) { if (V.Song) for (int32 N = TakeBack(V); N > 0 && V.Song->Next(Pcm); --N) Feed(V, Pcm); int Is = 0; alGetSourcei(V.Src, Al::State, &Is); if (Is == Al::Stopped) Free(V); } if (V.bOver) Voices.RemoveAtSwap(I);
	}
}
