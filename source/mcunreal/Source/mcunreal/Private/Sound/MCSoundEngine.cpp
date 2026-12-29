#include "Sound/MCSoundEngine.h"
#include "MCMem.h"
#include "Sound/MCSoundManager.h" // PlayUi

#include "Async/Async.h"
#include "Containers/Queue.h"
#include "Interfaces/IAudioFormat.h"
#include "Decoders/VorbisAudioInfo.h"
#include "HAL/Event.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "MCUnreal.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCWeather.h" // FMCWeaRandom = LegacyRandomSource
#include "Net/MCServerPacks.h" // Q266: GMCServerPackSounds / GMCServerPackOgg — the pack sounds.json + .ogg overrides
#include "Player/MCOptions.h" // Q279: GMCOptions soundDevice + directionalAudio read at device init (SoundEngine.java:101-103)
#include "HAL/FileManager.h"  // Q266: IFileManager::Get().FileExists in the validateSoundResource port
#include <atomic>

static TAutoConsoleVariable<int32> CVarSndLog(TEXT("mc.SndLog"), 0, TEXT("1 = write every sound the client starts to the log (tests)."));

// ---------------------------------------------------------------- OpenAL (al.h / alc.h / alext.h values)

#include <atomic>
static std::atomic<int32> GSoundCacheCount{ 0 }; static std::atomic<int64> GSoundCacheBytes{ 0 }; // SoundBufferLibrary.debugStats; written by the sound thread
void MCSoundEngine_CacheStats(int32& Count, int64& Bytes) { Count = GSoundCacheCount; Bytes = GSoundCacheBytes; }

namespace
{
	struct FAl
	{
		void* (*OpenDevice)(const char*) = nullptr;
		char (*CloseDevice)(void*) = nullptr;
		void* (*CreateContext)(void*, const int*) = nullptr;
		char (*MakeCurrent)(void*) = nullptr;
		void (*DestroyContext)(void*) = nullptr;
		void (*AlcGetIntegerv)(void*, int, int, int*) = nullptr;
		const char* (*AlcGetString)(void*, int) = nullptr;
		char (*AlcHasExtension)(void*, const char*) = nullptr;
		int (*GetError)() = nullptr;
		const char* (*GetString)(int) = nullptr;
		void (*Enable)(int) = nullptr;
		void (*Listener3f)(int, float, float, float) = nullptr;
		void (*Listenerfv)(int, const float*) = nullptr;
		void (*GenSources)(int, uint32*) = nullptr;
		void (*DeleteSources)(int, const uint32*) = nullptr;
		void (*Sourcef)(uint32, int, float) = nullptr;
		void (*Source3f)(uint32, int, float, float, float) = nullptr;
		void (*Sourcei)(uint32, int, int) = nullptr;
		void (*GetSourcei)(uint32, int, int*) = nullptr;
		void (*SourcePlay)(uint32) = nullptr;
		void (*SourceStop)(uint32) = nullptr;
		void (*SourcePause)(uint32) = nullptr;
		void (*QueueBuffers)(uint32, int, const uint32*) = nullptr;
		void (*UnqueueBuffers)(uint32, int, uint32*) = nullptr;
		void (*GenBuffers)(int, uint32*) = nullptr;
		void (*DeleteBuffers)(int, const uint32*) = nullptr;
		void (*BufferData)(uint32, int, const void*, int, int) = nullptr;
		// EFX: rooms that echo, walls that muffle. Our own, only with ULTRA (Sound/MCSoundRoom.cpp); may be missing
		void (*Source3i)(uint32, int, int, int, int) = nullptr;
		void (*GenEffects)(int, uint32*) = nullptr; void (*Effecti)(uint32, int, int) = nullptr; void (*Effectf)(uint32, int, float) = nullptr;
		void (*GenFilters)(int, uint32*) = nullptr; void (*DeleteFilters)(int, const uint32*) = nullptr; void (*Filteri)(uint32, int, int) = nullptr; void (*Filterf)(uint32, int, float) = nullptr;
		void (*GenSlots)(int, uint32*) = nullptr; void (*Sloti)(uint32, int, int) = nullptr; void (*Slotf)(uint32, int, float) = nullptr; bool bEfx = false;

		bool Load()
		{
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("MCUnreal/Native/OpenAL.dll"));
			void* H = FPlatformProcess::GetDllHandle(*Path);
			if (!H) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot load %s"), *Path); return false; }
			bool bOk = true;
			auto Fn = [&](auto& F, const TCHAR* Name)
			{
				F = reinterpret_cast<std::remove_reference_t<decltype(F)>>(FPlatformProcess::GetDllExport(H, Name));
				if (!F) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: OpenAL.dll has no %s"), Name); bOk = false; }
			};
			Fn(OpenDevice, TEXT("alcOpenDevice")); Fn(CloseDevice, TEXT("alcCloseDevice")); Fn(CreateContext, TEXT("alcCreateContext"));
			Fn(MakeCurrent, TEXT("alcMakeContextCurrent")); Fn(DestroyContext, TEXT("alcDestroyContext")); Fn(AlcGetIntegerv, TEXT("alcGetIntegerv"));
			Fn(AlcGetString, TEXT("alcGetString")); Fn(AlcHasExtension, TEXT("alcIsExtensionPresent"));
			Fn(GetError, TEXT("alGetError")); Fn(GetString, TEXT("alGetString")); Fn(Enable, TEXT("alEnable"));
			Fn(Listener3f, TEXT("alListener3f")); Fn(Listenerfv, TEXT("alListenerfv"));
			Fn(GenSources, TEXT("alGenSources")); Fn(DeleteSources, TEXT("alDeleteSources")); Fn(Sourcef, TEXT("alSourcef")); Fn(Source3f, TEXT("alSource3f"));
			Fn(Sourcei, TEXT("alSourcei")); Fn(GetSourcei, TEXT("alGetSourcei")); Fn(SourcePlay, TEXT("alSourcePlay")); Fn(SourceStop, TEXT("alSourceStop")); Fn(SourcePause, TEXT("alSourcePause"));
			Fn(QueueBuffers, TEXT("alSourceQueueBuffers")); Fn(UnqueueBuffers, TEXT("alSourceUnqueueBuffers"));
			Fn(GenBuffers, TEXT("alGenBuffers")); Fn(DeleteBuffers, TEXT("alDeleteBuffers")); Fn(BufferData, TEXT("alBufferData"));
			{ bEfx = true; auto Ef = [&](auto& F, const TCHAR* Name) { F = reinterpret_cast<std::remove_reference_t<decltype(F)>>(FPlatformProcess::GetDllExport(H, Name)); bEfx &= F != nullptr; };
				Ef(Source3i, TEXT("alSource3i")); Ef(GenEffects, TEXT("alGenEffects")); Ef(Effecti, TEXT("alEffecti")); Ef(Effectf, TEXT("alEffectf")); Ef(GenFilters, TEXT("alGenFilters")); Ef(DeleteFilters, TEXT("alDeleteFilters")); Ef(Filteri, TEXT("alFilteri")); Ef(Filterf, TEXT("alFilterf")); Ef(GenSlots, TEXT("alGenAuxiliaryEffectSlots")); Ef(Sloti, TEXT("alAuxiliaryEffectSloti")); Ef(Slotf, TEXT("alAuxiliaryEffectSlotf")); }
			return bOk;
		}
	} Al;

	enum
	{
		AL_POSITION = 0x1004, AL_ORIENTATION = 0x100F, AL_PITCH = 0x1003, AL_LOOPING = 0x1007, AL_BUFFER = 0x1009, AL_GAIN = 0x100A, AL_SOURCE_RELATIVE = 0x202,
		AL_SOURCE_STATE = 0x1010, AL_PLAYING = 0x1012, AL_PAUSED = 0x1013, AL_STOPPED = 0x1014, AL_BUFFERS_PROCESSED = 0x1016, AL_REFERENCE_DISTANCE = 0x1020, AL_ROLLOFF_FACTOR = 0x1021, AL_MAX_DISTANCE = 0x1023,
		AL_DISTANCE_MODEL = 0xD000, AL_LINEAR_DISTANCE = 0xD003, AL_SOURCE_DISTANCE_MODEL = 0x200, AL_FORMAT_MONO16 = 0x1101, AL_FORMAT_STEREO16 = 0x1103, AL_VERSION = 0xB002,
		ALC_ATTRIBUTES_SIZE = 0x1002, ALC_ALL_ATTRIBUTES = 0x1003, ALC_MONO_SOURCES = 0x1010, ALC_CONNECTED = 0x313, ALC_DEFAULT_ALL_DEVICES = 0x1012, ALC_ALL_DEVICES = 0x1013,
		ALC_NUM_HRTF_SPECIFIERS_SOFT = 0x1994, ALC_HRTF_SOFT = 0x1992, ALC_HRTF_ID_SOFT = 0x1996, ALC_OUTPUT_LIMITER_SOFT = 0x199A
	};

	FString OggPath(const FString& Rel) { return FPaths::ProjectContentDir() / TEXT("MCUnreal/SoundsOgg") / Rel; }

	struct FOggStream // JOrbisAudioStream, or LoopingAudioStream when bLoop
	{
		TArray<uint8> Bytes;
		FVorbisAudioInfo Info;
		int32 Rate = 0, NumChannels = 0;
		int64 Left = 0;
		bool bLoop = false, bOk = false;

		// PackBytes: the bytes of a pack sounds/*.ogg (GMCServerPackOgg, Q266); null -> the disk file.
		explicit FOggStream(const FString& Rel, bool bInLoop, const TArray<uint8>* PackBytes) : bLoop(bInLoop)
		{
			FSoundQualityInfo Q; FMemory::Memzero(Q);
			const bool bLoaded = PackBytes ? (Bytes = *PackBytes, true) : FFileHelper::LoadFileToArray(Bytes, *OggPath(Rel));
			if (!bLoaded || !Info.ReadCompressedInfo(Bytes.GetData(), Bytes.Num(), &Q)) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot read %s"), *Rel); return; }
			Rate = Q.SampleRate; NumChannels = Q.NumChannels; Left = Q.SampleDataSize;
			bOk = NumChannels == 1 || NumChannels == 2;
			if (!bOk) UE_LOG(LogMCUnreal, Error, TEXT("SOUND: %s has %d channels"), *Rel, NumChannels);
		}
		int32 Format() const { return NumChannels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16; }
		bool ReadSecond(TArray<uint8>& Out) // Channel.calculateBufferSize(format, 1)
		{
			const int64 Want = bLoop ? (int64)Rate * NumChannels * 2 : FMath::Min<int64>((int64)Rate * NumChannels * 2, Left);
			if (!bOk || Want <= 0) return false;
			Out.SetNumUninitialized((int32)Want);
			Info.ReadCompressedData(Out.GetData(), bLoop, (uint32)Want);
			Left -= Want;
			return true;
		}
	};
}

// Q266: the pack registrations for an event name — the minecraft-prefixed id first, then the bare name
// (a pack assets/<ns>/sounds.json key is the Identifier ns/key, SoundManager.java:90).
static const TArray<FMCGPackSoundReg>* MCGPackSoundRegs(const FString& Name)
{
	const TArray<FMCGPackSoundReg>* R = GMCServerPackSounds.Find(TEXT("minecraft/") + Name);
	return R ? R : GMCServerPackSounds.Find(Name);
}

// The merged registry entry (SoundManager.Preparations.handleRegistration, SoundManager.java:258-327): the
// vanilla event registers first (its replace is never true), then each pack registration in Packs order;
// replace swaps the registration (SoundManager.java:261-267), otherwise its sounds append to it (:325).
// False when neither the vanilla events nor any pack knows the event.
static bool MCGMergeSoundEvent(const FString& Name, const FString* VanillaSubtitle, const TArray<FMCSoundFile>* VanillaSounds, FString& OutSubtitle, TArray<FMCSoundFile>& OutSounds)
{
	const TArray<FMCGPackSoundReg>* Regs = MCGPackSoundRegs(Name);
	if (!Regs && !VanillaSounds) return false;
	bool bHas = false;
	if (VanillaSounds) { OutSubtitle = VanillaSubtitle ? *VanillaSubtitle : FString(); OutSounds = *VanillaSounds; bHas = true; }
	if (Regs) for (const FMCGPackSoundReg& R : *Regs)
	{
		if (!bHas || R.bReplace) { OutSubtitle = R.Subtitle; OutSounds = R.Sounds; bHas = true; }
		else OutSounds.Append(R.Sounds);
	}
	return bHas;
}

struct FMCSoundEngine::FChannel // Channel + ChannelAccess.ChannelHandle
{
	std::atomic<bool> bReleased{ false };  // the handle is stopped: the game thread may forget the sound
	std::atomic<bool> bStopWanted{ false };
	bool bStreamPool = false;
	// sound thread only
	uint32 Src = 0;
	bool bPlaying = false;
	TUniquePtr<FOggStream> Stream;
};

// ---------------------------------------------------------------- the sound thread (SoundEngineExecutor + Library)

class FMCSoundThread : public FRunnable
{
public:
	typedef FMCSoundEngine::FChannel FChannel;
	typedef FMCSoundEngine::FChannelPtr FChannelPtr;

	std::atomic<bool> bReady{ false }, bQuit{ false }, bDeviceLost{ false };
	std::atomic<int32> UsedStatic{ 0 }, UsedStream{ 0 };
	int32 MaxStatic = 0, MaxStream = 0;

	FMCSoundThread()
	{
		LoadVorbisLibraries();
		Wake = FPlatformProcess::GetSynchEventFromPool(false);
		Inited = FPlatformProcess::GetSynchEventFromPool(true);
		Runner = FRunnableThread::Create(this, TEXT("MCSound"), 0, TPri_AboveNormal);
		Inited->Wait();
	}

	void Do(TFunction<void()>&& F) { if (bQuit) return; Queue.Enqueue(MoveTemp(F)); Wake->Trigger(); }

	void Shutdown()
	{
		if (!Runner) return;
		bQuit = true; Wake->Trigger();
		Runner->WaitForCompletion(); delete Runner; Runner = nullptr; bReady = false;
	}

	// ChannelAccess.createHandle: null when the pool is full.
	FChannelPtr Acquire(bool bStream)
	{
		if (!bReady || bQuit) return nullptr;
		std::atomic<int32>& Used = bStream ? UsedStream : UsedStatic;
		if (Used.load() >= (bStream ? MaxStream : MaxStatic)) return nullptr;
		++Used;
		FChannelPtr C = MakeShared<FChannel, ESPMode::ThreadSafe>(); C->bStreamPool = bStream;
		Do([this, C]
		{
			Al.GetError(); Al.GenSources(1, &C->Src);
			if (Al.GetError() != 0 || !Context) { C->Src = 0; Release(*C); return; }
			Live.Add(C);
		});
		return C;
	}

	// PackBytes: pack .ogg bytes (GMCServerPackOgg, Q266), read on the game thread; null -> the disk file.
	// The bytes are copied into the Do capture: the sound thread runs it after a pack pop may have rebuilt the map.
	void PlayStatic(const FChannelPtr& C, const FString& Path, const TArray<uint8>* PackBytes)
	{
		const bool bPack = PackBytes != nullptr;
		const TArray<uint8> OggData = bPack ? *PackBytes : TArray<uint8>();
		Do([this, C, Path, bPack, OggData]
		{
			WithBuffer(Path, bPack ? &OggData : nullptr, [this, C](uint32 Buffer)
			{
				if (!C->Src) return;
				if (!Buffer || C->bStopWanted) { Release(*C); return; }
				Al.Sourcei(C->Src, AL_BUFFER, (int)Buffer); Al.SourcePlay(C->Src); C->bPlaying = true;
			});
		});
	}

	void PlayStream(const FChannelPtr& C, const FString& Path, bool bLoop, const TArray<uint8>* PackBytes)
	{
		// The bytes are copied into the capture: the map may be rebuilt by a pack pop while the decode runs.
		Async(EAsyncExecution::ThreadPool, [this, C, Path, bLoop, PackBytes, OggData = PackBytes ? *PackBytes : TArray<uint8>()]
		{
			TSharedPtr<FOggStream, ESPMode::ThreadSafe> Tmp; // only so the lambda stays copyable
			FOggStream* S = new FOggStream(Path, bLoop, PackBytes ? &OggData : nullptr);
			TArray<TArray<uint8>> First;
			for (int32 i = 0; i < 4; ++i) { TArray<uint8> B; if (!S->ReadSecond(B)) break; First.Add(MoveTemp(B)); }
			if (bQuit) { delete S; return; }
			Do([this, C, S, First = MoveTemp(First)]
			{
				C->Stream.Reset(S);
				if (!C->Src) return;
				if (C->bStopWanted || First.Num() == 0) { Release(*C); return; }
				for (const TArray<uint8>& B : First) QueuePcm(*C, B);
				Al.SourcePlay(C->Src); C->bPlaying = true;
			});
		});
	}

	// Vanilla preload only (the engine constructor, MCSoundEngine.cpp:400); pack events preload on first play
	// through the same WithBuffer path (preloadIfRequired, SoundManager.java:312-318,336).
	void Preload(const FString& Path) { Do([this, Path] { WithBuffer(Path, nullptr, [](uint32) {}); }); }

	void Reopen() { Do([this] { Close(); Open(); }); }

	virtual uint32 Run() override
	{ MC_MEM("Sound");
		bLibrary = Al.Load();
		if (bLibrary) Open();
		Inited->Trigger();
		double NextPoll = FPlatformTime::Seconds() + 1.0;
		while (!bQuit)
		{
			Wake->Wait(50);
			TFunction<void()> F;
			while (!bQuit && Queue.Dequeue(F)) F();
			if (!Context) continue;
			TickChannels();
			const double Now = FPlatformTime::Seconds();
			if (Now >= NextPoll) { NextPoll = Now + 1.0; PollDevice(); }
		}
		Close();
		return 0;
	}

private:
	struct FBuffer { uint32 Id = 0; bool bDone = false; TArray<TFunction<void(uint32)>> Waiters; };

	FRunnableThread* Runner = nullptr;
	FEvent* Wake = nullptr;
	FEvent* Inited = nullptr;
	TQueue<TFunction<void()>, EQueueMode::Mpsc> Queue;
	bool bLibrary = false, bEnumerateAll = false, bCanDisconnect = false;
	void* Device = nullptr;
	void* Context = nullptr;
	FString DefaultName;
	int32 Generation = 0;
	TArray<FChannelPtr> Live;
	TMap<FString, FBuffer> Buffers; // SoundBufferLibrary.cache

public: mutable FCriticalSection DevicesLock; mutable TArray<FString> Devices; // DeviceTracker.currentDevices
private: FString OpenName; // Library.currentDeviceName
	FString CurrentDefault() const
	{
		if (!bEnumerateAll) return FString();
		TArray<FString> All; for (const char* P = Al.AlcGetString(nullptr, ALC_ALL_DEVICES); P && *P; P += FCStringAnsi::Strlen(P) + 1) All.Add(UTF8_TO_TCHAR(P)); // refreshes the list; one name after the other, an empty one ends it
		{ FScopeLock Lock(&DevicesLock); Devices = MoveTemp(All); }
		const char* N = Al.AlcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES);
		return N ? FString(UTF8_TO_TCHAR(N)) : FString();
	}

	void Open() // Library.init, called from SoundEngine.loadLibrary (SoundEngine.java:98-112, Library.java:61-104)
	{
		bDeviceLost = false; ++Generation;
		bEnumerateAll = Al.AlcHasExtension(nullptr, "ALC_ENUMERATE_ALL_EXT") != 0;
		DefaultName = CurrentDefault();
		const FString DevOpt = GMCOptions.Strings.FindRef(TEXT("soundDevice")); // options.soundDevice; "" = default device (Options.java:961-986, isSoundDeviceDefault "" check :1008-1010)
		Device = DevOpt.IsEmpty() ? Al.OpenDevice(nullptr) : Al.OpenDevice(TCHAR_TO_UTF8(*DevOpt)); // preferredDevice, else the system default, else null (Library.java:63, openDeviceOrFallback :167-179)
		if (!Device && !DevOpt.IsEmpty()) Device = Al.OpenDevice(nullptr); // fall back to the default device when the named one fails (Library.java:173-175)
		if (!Device) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: no output device; sounds and music are off")); return; }
		TArray<int> Attr; int Hrtf = 0;
		Al.AlcGetIntegerv(Device, ALC_NUM_HRTF_SPECIFIERS_SOFT, 1, &Hrtf);
		if (Hrtf > 0 && GMCOptions.Get(TEXT("directionalAudio")) != 0.0) Attr.Append({ ALC_HRTF_SOFT, 0, ALC_HRTF_ID_SOFT, 0 }); // useHrtf = the directionalAudio option, default false (Library.java:76, Options.java:578-579)
		Attr.Append({ ALC_OUTPUT_LIMITER_SOFT, 1, 0 });
		Context = Al.CreateContext(Device, Attr.GetData());
		if (!Context || !Al.MakeCurrent(Context)) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot create the OpenAL context")); Close(); return; }
		int Size = 0, Total = 30; // getChannelCount
		Al.AlcGetIntegerv(Device, ALC_ATTRIBUTES_SIZE, 1, &Size);
		if (Size > 0)
		{
			TArray<int> A; A.SetNumZeroed(Size); Al.AlcGetIntegerv(Device, ALC_ALL_ATTRIBUTES, Size, A.GetData());
			for (int32 i = 0; i + 1 < Size && A[i] != 0; i += 2) if (A[i] == ALC_MONO_SOURCES) { Total = A[i + 1]; break; }
		}
		MaxStream = FMath::Clamp((int32)FMath::Sqrt((float)Total), 2, 8);
		MaxStatic = FMath::Clamp(Total - MaxStream, 8, 255);
		Al.Enable(AL_SOURCE_DISTANCE_MODEL);
		bCanDisconnect = Al.AlcHasExtension(Device, "ALC_EXT_disconnect") != 0;
		const char* Name = bEnumerateAll ? Al.AlcGetString(Device, ALC_ALL_DEVICES) : nullptr;
		OpenName = Name ? FString(UTF8_TO_TCHAR(Name)) : FString();
		const char* Version = Al.GetString(AL_VERSION);
		UE_LOG(LogMCUnreal, Log, TEXT("SOUND: OpenAL %s on '%s', %d static and %d streaming channels"), Version ? UTF8_TO_TCHAR(Version) : TEXT("?"), Name ? UTF8_TO_TCHAR(Name) : TEXT("?"), MaxStatic, MaxStream);
		Effect = Slot = Filter = 0; if (Al.bEfx && Al.AlcHasExtension(Device, "ALC_EXT_EFX")) { Al.GetError(); Al.GenEffects(1, &Effect); Al.GenSlots(1, &Slot); Al.GenFilters(1, &Filter); Al.Effecti(Effect, 0x8001, 0x0001); /* reverb */ Al.Filteri(Filter, 0x8001, 0x0001); /* low pass */ if (Al.GetError()) Effect = Slot = Filter = 0; } bRoom = Slot != 0; Decay = -1.0f;
		bReady = true;
	}

public:
	uint32 Effect = 0, Slot = 0, Filter = 0; std::atomic<bool> bRoom{ false }; float Decay = -1.0f;
	void Room(float Wet, float Seconds, float Bright, float Size) // sound thread. How loud the echo is, how long it lasts, how bright; blocks to the walls
	{
		if (!Slot) return; if (FMath::Abs(Seconds - Decay) > 0.04f || Wet <= 0.0f) { Decay = Seconds; Al.Effectf(Effect, 0x0001, 1.0f); Al.Effectf(Effect, 0x0002, 0.85f); Al.Effectf(Effect, 0x0003, 0.32f); Al.Effectf(Effect, 0x0004, FMath::Clamp(Bright, 0.05f, 1.0f)); Al.Effectf(Effect, 0x0005, FMath::Clamp(Seconds, 0.1f, 12.0f)); Al.Effectf(Effect, 0x0006, FMath::Clamp(0.45f + 0.45f * Bright, 0.1f, 2.0f)); Al.Effectf(Effect, 0x0007, 0.35f); Al.Effectf(Effect, 0x0008, FMath::Clamp(Size / 170.0f, 0.002f, 0.28f)); Al.Effectf(Effect, 0x0009, 1.1f); Al.Effectf(Effect, 0x000A, FMath::Clamp(Size / 120.0f, 0.004f, 0.09f)); Al.Sloti(Slot, 0x0001, (int)Effect); }
		Al.Slotf(Slot, 0x0002, FMath::Clamp(Wet, 0.0f, 1.0f));
	}
	void Muffle(uint32 Src, float Gain, float High, float Send) // sound thread. How much comes through, how much of the high tones, how much goes into the echo
	{
		if (!Filter || !Src) return; if (Gain > 0.995f && High > 0.995f) Al.Sourcei(Src, 0x20005, 0); else { Al.Filterf(Filter, 0x0001, FMath::Clamp(Gain, 0.0f, 1.0f)); Al.Filterf(Filter, 0x0002, FMath::Clamp(High, 0.0f, 1.0f)); Al.Sourcei(Src, 0x20005, (int)Filter); }
		if (Send > 0.01f) { Al.Filterf(Filter, 0x0001, FMath::Clamp(Send, 0.0f, 1.0f)); Al.Filterf(Filter, 0x0002, FMath::Clamp(0.35f + 0.65f * High, 0.0f, 1.0f)); Al.Source3i(Src, 0x20006, (int)Slot, 0, (int)Filter); } else Al.Source3i(Src, 0x20006, 0, 0, 0); // the filter's values are copied by the source
	}
private:
	void Close()
	{
		bReady = false;
		for (int32 i = Live.Num() - 1; i >= 0; --i) Release(*Live[i]);
		Live.Reset();
		for (auto& KV : Buffers) { if (KV.Value.Id) Al.DeleteBuffers(1, &KV.Value.Id); }
		TMap<FString, FBuffer> Old = MoveTemp(Buffers); Buffers.Reset(); GSoundCacheCount = 0; GSoundCacheBytes = 0;
		for (auto& KV : Old) for (auto& F : KV.Value.Waiters) F(0);
		Effect = Slot = Filter = 0; bRoom = false; if (Context) { Al.MakeCurrent(nullptr); Al.DestroyContext(Context); Context = nullptr; }
		if (Device) { Al.CloseDevice(Device); Device = nullptr; }
	}

	void PollDevice() // DeviceTracker: the device went away, or the system default changed
	{
		if (bDeviceLost) return;
		int Connected = 1;
		if (bCanDisconnect) Al.AlcGetIntegerv(Device, ALC_CONNECTED, 1, &Connected);
		const FString Default = CurrentDefault(), Want = GMCOptions.Strings.FindRef(TEXT("soundDevice")); bool bBack = false, bGone = false;
		{ FScopeLock Lock(&DevicesLock); bBack = !Want.IsEmpty() && OpenName != Want && Devices.Contains(Want); bGone = bEnumerateAll && !OpenName.IsEmpty() && !Devices.Contains(OpenName); }
		if (Connected == 0 || bGone || bBack || (Want.IsEmpty() && Default != DefaultName)) bDeviceLost = true;
	}

	void WithBuffer(const FString& Path, const TArray<uint8>* PackBytes, TFunction<void(uint32)>&& Then) // SoundBufferLibrary.getCompleteBuffer
	{
		// Q266: the cache key carries the pack version — a pack push/pop replaces the .ogg behind the same
		// path, so stale PCM must not be reused (Java re-applies the whole registry on every reload).
		const int32 PackVer = GMCServerPackLangVersion; // bumped on the game thread; the int32 read here is fine
		const FString Key = FString::Printf(TEXT("%d|%s"), PackVer, *Path);
		if (FBuffer* B = Buffers.Find(Key)) { if (B->bDone) Then(B->Id); else B->Waiters.Add(MoveTemp(Then)); return; }
		Buffers.Add(Key).Waiters.Add(MoveTemp(Then));
		// The pack bytes are copied into the capture: a pack pop may rebuild GMCServerPackOgg while the decode runs.
		Async(EAsyncExecution::ThreadPool, [this, Path, Key, Gen = Generation, PackBytes, OggData = PackBytes ? *PackBytes : TArray<uint8>()]
		{
			TArray<uint8> Bytes, Pcm; FSoundQualityInfo Q; FMemory::Memzero(Q);
			{
				FVorbisAudioInfo V;
				const bool bLoaded = PackBytes ? (Bytes = OggData, true) : FFileHelper::LoadFileToArray(Bytes, *OggPath(Path));
				if (bLoaded && V.ReadCompressedInfo(Bytes.GetData(), Bytes.Num(), &Q) && (Q.NumChannels == 1 || Q.NumChannels == 2))
				{
					Pcm.SetNumZeroed(Q.SampleDataSize); V.ExpandFile(Pcm.GetData(), &Q);
				}
				else UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot decode %s"), *Path);
			}
			Do([this, Path, Key, Gen, Pcm = MoveTemp(Pcm), Fmt = Q.NumChannels == 1 ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16, Rate = (int32)Q.SampleRate]
			{
				FBuffer* B = Gen == Generation ? Buffers.Find(Key) : nullptr;
				if (!B) return;
				if (Pcm.Num() > 0 && Context)
				{
					Al.GetError(); Al.GenBuffers(1, &B->Id); Al.BufferData(B->Id, Fmt, Pcm.GetData(), Pcm.Num(), Rate); ++GSoundCacheCount; GSoundCacheBytes += Pcm.Num();
					if (const int E = Al.GetError()) UE_LOG(LogMCUnreal, Error, TEXT("SOUND: OpenAL error %x uploading %s"), E, *Path);
				}
				B->bDone = true;
				const uint32 Id = B->Id; TArray<TFunction<void(uint32)>> W = MoveTemp(B->Waiters); B->Waiters.Reset();
				for (auto& F : W) F(Id);
			});
		});
	}

	void QueuePcm(FChannel& C, const TArray<uint8>& Pcm)
	{
		uint32 B = 0; Al.GenBuffers(1, &B);
		Al.BufferData(B, C.Stream->Format(), Pcm.GetData(), Pcm.Num(), C.Stream->Rate);
		Al.QueueBuffers(C.Src, 1, &B);
	}

	int32 RemoveProcessed(FChannel& C)
	{
		int N = 0; Al.GetSourcei(C.Src, AL_BUFFERS_PROCESSED, &N);
		for (int32 i = 0; i < N; ++i) { uint32 B = 0; Al.UnqueueBuffers(C.Src, 1, &B); if (B) Al.DeleteBuffers(1, &B); }
		return N;
	}

	void Release(FChannel& C) // Channel.destroy + Library.releaseChannel
	{
		if (C.bReleased) return;
		if (C.Src)
		{
			Al.SourceStop(C.Src);
			if (C.Stream) RemoveProcessed(C);
			Al.Sourcei(C.Src, AL_BUFFER, 0); Al.DeleteSources(1, &C.Src); C.Src = 0;
		}
		C.Stream.Reset();
		--(C.bStreamPool ? UsedStream : UsedStatic);
		C.bReleased = true;
	}

	void TickChannels() // ChannelAccess.scheduleTick
	{
		for (int32 i = Live.Num() - 1; i >= 0; --i)
		{
			FChannel& C = *Live[i];
			if (!C.bReleased && C.bPlaying)
			{
				if (C.Stream) // updateStream
				{
					TArray<uint8> Pcm;
					for (int32 N = RemoveProcessed(C); N > 0 && C.Stream->ReadSecond(Pcm); --N) QueuePcm(C, Pcm);
				}
				int State = 0; Al.GetSourcei(C.Src, AL_SOURCE_STATE, &State);
				if (State == AL_STOPPED) Release(C);
			}
			if (C.bReleased) Live.RemoveAtSwap(i);
		}
	}
};

// ---------------------------------------------------------------- SoundEngine

FMCSoundEngine& FMCSoundEngine::Get()
{
	static FMCSoundEngine* E = new FMCSoundEngine; // lives until the program ends; the thread is stopped on exit
	return *E;
}

FMCSoundEngine::FMCSoundEngine()
{
	for (float& G : Gains) G = 1.0f;
	for (float& O : Options) O = 1.0f;
	LoadEvents();
	Thread = new FMCSoundThread;
	FCoreDelegates::OnEnginePreExit.AddLambda([this] { Thread->Shutdown(); });
	if (Thread->bReady) for (const auto& KV : Events) for (const FMCSoundFile& F : KV.Value.Sounds) if (F.bPreload && !F.bEvent) Thread->Preload(F.Path);
}

void FMCSoundEngine::LoadEvents()
{ MC_MEM("Sound");
	const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcsounds.bin");
	TArray<uint8> B;
	if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "MCS2", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot load %s (run Tools/build_sounds.py)"), *Path); return; }
	int32 O = 4; bool bOk = true;
	auto Rd = [&](auto& V) { if (O + (int32)sizeof(V) > B.Num()) { bOk = false; FMemory::Memzero(V); return; } FMemory::Memcpy(&V, B.GetData() + O, sizeof(V)); O += sizeof(V); };
	auto Str = [&] { uint16 N = 0; Rd(N); if (O + N > B.Num()) { bOk = false; return FString(); } const FString S(N, (const UTF8CHAR*)B.GetData() + O); O += N; return S; };
	int32 Num = 0, Files = 0; Rd(Num);
	for (int32 i = 0; i < Num && bOk; ++i)
	{
		const FString Name = Str(); uint8 Replace = 0; Rd(Replace);
		FEvent& E = Events.Add(Name); E.Subtitle = Str();
		uint16 N = 0; Rd(N);
		for (int32 k = 0; k < N && bOk; ++k)
		{
			FMCSoundFile& F = E.Sounds.AddDefaulted_GetRef(); uint8 bE = 0, bS = 0, bP = 0;
			F.Path = Str(); Rd(bE); Rd(F.Volume); Rd(F.Pitch); Rd(F.Weight); Rd(bS); Rd(F.Attenuation); Rd(bP);
			F.bEvent = bE != 0; F.bStream = bS != 0; F.bPreload = bP != 0; ++Files;
		}
	}
	if (!bOk) UE_LOG(LogMCUnreal, Error, TEXT("SOUND: %s is truncated"), *Path);
	UE_LOG(LogMCUnreal, Log, TEXT("SOUND: %d events, %d files"), Events.Num(), Files);
}

// Q266: an event exists when the vanilla table or a pack sounds.json knows it (the registry merge, SoundManager.java:258-268).
bool FMCSoundEngine::HasEvent(const FString& Event) const { return Events.Contains(Event) || MCGPackSoundRegs(Event) != nullptr; }
const FString* FMCSoundEngine::SubtitleOf(const FString& Event) const
{
	// The merged subtitle: vanilla registers first, a pack registration swaps it only when replace (SoundManager.java:258-268).
	static TMap<FString, FString> Cache; // game thread only
	static int32 Ver = -1; // invalidate on pack push/pop (GMCServerPackLangVersion, Q266)
	if (Ver != GMCServerPackLangVersion) { Cache.Empty(); Ver = GMCServerPackLangVersion; }
	const TArray<FMCGPackSoundReg>* Regs = MCGPackSoundRegs(Event);
	const FEvent* V = Events.Find(Event);
	if (!Regs && !V) return nullptr;
	FString& Slot = Cache.Add(Event);
	bool bHas = false;
	if (V) { Slot = V->Subtitle; bHas = true; }
	if (Regs) for (const FMCGPackSoundReg& R : *Regs) if (!bHas || R.bReplace) { Slot = R.Subtitle; bHas = true; }
	return &Slot;
}

int32 FMCSoundEngine::WeightOf(const FEvent& E, int32 Depth) const // WeighedSoundEvents.getWeight
{
	// Q266: a SOUND_EVENT reference resolves in the merged registry (SoundManager.java:286-289), vanilla events first.
	TMap<FString, FMCSoundEngine::FEvent> Cache;
	auto FindEv = [&](const FString& N) -> const FEvent*
	{
		if (const FEvent* C = Cache.Find(N)) return C;
		const FEvent* V = Events.Find(N);
		if (!V && N.StartsWith(TEXT("minecraft/"))) V = Events.Find(N.Mid(10)); // the engine's events are plain names
		FString Sub; TArray<FMCSoundFile> Snds;
		if (!MCGMergeSoundEvent(N, V ? &V->Subtitle : nullptr, V ? &V->Sounds : nullptr, Sub, Snds)) return nullptr;
		FMCSoundEngine::FEvent& M = Cache.Add(N);
		M.Subtitle = MoveTemp(Sub); M.Sounds = MoveTemp(Snds);
		return &M;
	};
	int32 Sum = 0;
	for (const FMCSoundFile& F : E.Sounds)
	{
		if (!F.bEvent) { Sum += F.Weight; continue; }
		const FEvent* R = Depth < 8 ? FindEv(F.Path) : nullptr; if (R) Sum += WeightOf(*R, Depth + 1);
	}
	return Sum;
}

bool FMCSoundEngine::Resolve(const FEvent& E, FMCWeaRandom& R, FMCSoundFile& Out, int32 Depth) const // WeighedSoundEvents.getSound
{
	const int32 Total = WeightOf(E); if (E.Sounds.Num() == 0 || Total == 0 || Depth > 8) return false;
	int32 Index = R.NextIntBound(Total);
	TMap<FString, FMCSoundEngine::FEvent> Cache; // Q266: same merged reference lookup as WeightOf
	auto FindEv = [&](const FString& N) -> const FEvent*
	{
		if (const FEvent* C = Cache.Find(N)) return C;
		const FEvent* V = Events.Find(N);
		if (!V && N.StartsWith(TEXT("minecraft/"))) V = Events.Find(N.Mid(10));
		FString Sub; TArray<FMCSoundFile> Snds;
		if (!MCGMergeSoundEvent(N, V ? &V->Subtitle : nullptr, V ? &V->Sounds : nullptr, Sub, Snds)) return nullptr;
		FMCSoundEngine::FEvent& M = Cache.Add(N);
		M.Subtitle = MoveTemp(Sub); M.Sounds = MoveTemp(Snds);
		return &M;
	};
	for (const FMCSoundFile& F : E.Sounds)
	{
		const FEvent* Ref = F.bEvent ? FindEv(F.Path) : nullptr;
		Index -= F.bEvent ? (Ref ? WeightOf(*Ref) : 0) : F.Weight;
		if (Index >= 0) continue;
		if (!F.bEvent) { Out = F; return true; }
		if (!Resolve(*Ref, R, Out, Depth + 1)) return false;
		Out.Volume *= F.Volume; Out.Pitch *= F.Pitch; Out.bStream |= F.bStream; // the SOUND_EVENT wrap multiplies volume/pitch (SoundManager.java:300-309)
		return true;
	}
	return false;
}

float FMCSoundEngine::CategoryVolume(EMCSoundSource S) const // Options.getFinalSoundSourceVolume
{
	const float M = Options[(int32)EMCSoundSource::Master];
	return S == EMCSoundSource::Master ? M : Options[(int32)S] * M;
}

float FMCSoundEngine::FinalVolume(float V, EMCSoundSource S) const // calculateVolume
{
	return FMath::Clamp(V, 0.0f, 1.0f) * FMath::Clamp(CategoryVolume(S), 0.0f, 1.0f) * Gains[(int32)S];
}

EMCPlayResult FMCSoundEngine::Play(const FMCSoundRef& S)
{
	auto Skip = [&](const TCHAR* Why) { if (CVarSndLog.GetValueOnGameThread() != 0) UE_LOG(LogMCUnreal, Log, TEXT("SNDSKIP %s: %s"), *S->Event, Why); return EMCPlayResult::NotStarted; };
	if (!S->CanPlay()) return Skip(TEXT("the sound cannot play now"));
	// Java reload() clears alreadyHadWarning when a pack push/pop bumps the version (SoundEngine.java:85-96, Q266)
	static int32 PackVer = -1;
	static TSet<FString> Missing;
	if (PackVer != GMCServerPackLangVersion) { PackVer = GMCServerPackLangVersion; Warned.Empty(); Missing.Empty(); }
	// Q266: the registry entry is the vanilla event merged with the pack sounds.json registrations (MCGMergeSoundEvent).
	FMCSoundEngine::FEvent Merged;
	const FEvent* Vanilla = Events.Find(S->Event);
	const FEvent* E = Vanilla;
	FString MSub; TArray<FMCSoundFile> MSounds;
	if (MCGMergeSoundEvent(S->Event, Vanilla ? &Vanilla->Subtitle : nullptr, Vanilla ? &Vanilla->Sounds : nullptr, MSub, MSounds))
	{
		Merged.Subtitle = MoveTemp(MSub); Merged.Sounds = MoveTemp(MSounds); E = &Merged;
	}
	FMCWeaRandom R; R.Seed = ((uint64)S->Seed ^ 25214903917ULL) & 281474976710655ULL;
	if (!E || !Resolve(*E, R, S->File))
	{
		bool bKnown = false; if (!(E && E->Sounds.Num() == 0)) { Warned.Add(S->Event, &bKnown); if (!bKnown) UE_LOG(LogMCUnreal, Warning, TEXT("SOUND: unable to play unknown soundEvent '%s'"), *S->Event); }
		return Skip(E ? TEXT("empty event") : TEXT("unknown event"));
	}
	// validateSoundResource (SoundManager.java:152-160): a resolved FILE whose .ogg no pack and no disk provides
	// is not added to the event; the warn-once set stands in for the LOGGER.warn at registration time.
	const FString LPath = S->File.Path.ToLower();
	if (!GMCServerPackOgg.Contains(LPath) && !IFileManager::Get().FileExists(*OggPath(LPath)))
	{
		if (!Missing.Contains(LPath)) { Missing.Add(LPath); UE_LOG(LogMCUnreal, Warning, TEXT("SOUND: File %s does not exist, cannot add it to event %s"), *LPath, *S->Event); }
		return Skip(TEXT("missing sound file"));
	}
	const float InstanceVolume = S->GetVolume(), Range = FMath::Max(InstanceVolume, 1.0f) * S->File.Attenuation;
	const float V = FinalVolume(InstanceVolume, S->Source), P = FMath::Clamp(S->GetPitch(), 0.5f, 2.0f);
	if (OnPlay) OnPlay(*S, E->Subtitle, S->bLinear && !S->bRelative ? Range : TNumericLimits<float>::Max()); // getRange (SoundEngine.java:303-313): attenuation != NONE (LINEAR) and not relative -> the distance, else infinite; the subtitles show either way
	if (!Thread->bReady) return Skip(TEXT("no sound device")); // Java notifies the listeners before the loaded check (SoundEngine.java:370-376)
	bool bSilent = false;
	if (V == 0.0f) { if (!S->bCanStartSilent && S->Source != EMCSoundSource::Music) return Skip(TEXT("volume 0")); bSilent = true; }

	const bool bAutoLoop = S->bLooping && S->Delay == 0, bStream = S->File.bStream;
	const FChannelPtr C = Thread->Acquire(bStream);
	if (!C) { UE_LOG(LogMCUnreal, Verbose, TEXT("SOUND: no free channel for %s"), *S->Event); return Skip(TEXT("no free channel")); }
	++Started;
	if (CVarSndLog.GetValueOnGameThread() != 0)
		UE_LOG(LogMCUnreal, Log, TEXT("SND %s src=%d vol=%.3f pitch=%.3f pos=(%.2f,%.2f,%.2f) rel=%d loop=%d file=%s"), *S->Event, (int32)S->Source, InstanceVolume, S->GetPitch(), S->Pos.X, S->Pos.Y, S->Pos.Z, S->bRelative, S->bLooping, *S->File.Path);
	Channels.RemoveAll([&](const FActive& A) { return A.Sound == S; });
	Channels.Add({ S, C, TickCount + 20 });
	Thread->Do([C, V, P, Range, bLoop = bAutoLoop && !bStream, bRel = S->bRelative, bLinear = S->bLinear, X = FVector3f(S->Pos)]
	{
		const uint32 Src = C->Src; if (!Src) return;
		Al.Sourcef(Src, AL_PITCH, P); Al.Sourcef(Src, AL_GAIN, V);
		if (bLinear) { Al.Sourcei(Src, AL_DISTANCE_MODEL, AL_LINEAR_DISTANCE); Al.Sourcef(Src, AL_MAX_DISTANCE, Range); Al.Sourcef(Src, AL_ROLLOFF_FACTOR, 1.0f); Al.Sourcef(Src, AL_REFERENCE_DISTANCE, 0.0f); }
		else Al.Sourcei(Src, AL_DISTANCE_MODEL, 0);
		Al.Sourcei(Src, AL_LOOPING, bLoop ? 1 : 0); Al.Source3f(Src, AL_POSITION, X.X, X.Y, X.Z); Al.Sourcei(Src, AL_SOURCE_RELATIVE, bRel ? 1 : 0);
	});
	// Q266: a pack .ogg is looked up in GMCServerPackOgg (game thread) and its bytes travel with the request.
	const TArray<uint8>* PackOgg = GMCServerPackOgg.Find(LPath);
	if (bStream) Thread->PlayStream(C, S->File.Path, bAutoLoop, PackOgg); else Thread->PlayStatic(C, S->File.Path, PackOgg);
	if (S->bTicking) Ticking.AddUnique(S);
	return bSilent ? EMCPlayResult::StartedSilently : EMCPlayResult::Started;
}

// Java queuedSounds is a Map keyed by instance (SoundEngine.java:268, :478-480): put replaces the earlier time of the same instance
static void MCSoundQueueDelayed(TArray<TPair<FMCSoundRef, int32>>& Queued, const FMCSoundRef& S, int32 Time)
{
	const int32 Q = Queued.IndexOfByPredicate([&S](const TPair<FMCSoundRef, int32>& P) { return P.Key == S; });
	if (Q != INDEX_NONE) Queued[Q].Value = Time;
	else Queued.Add(TPair<FMCSoundRef, int32>(S, Time));
}
void FMCSoundEngine::PlayDelayed(const FMCSoundRef& S, int32 Ticks) { MCSoundQueueDelayed(Queued, S, TickCount + Ticks); }

void FMCSoundEngine::Stop(const FMCSoundPtr& S)
{
	if (!S) return;
	for (const FActive& A : Channels) if (A.Sound == S.ToSharedRef())
	{
		A.Channel->bStopWanted = true;
		Thread->Do([C = A.Channel] { if (C->Src) Al.SourceStop(C->Src); });
	}
}

void FMCSoundEngine::StopBy(const FString& Event, int32 Source)
{
	if (Event.IsEmpty() && Source < 0) { StopAll(); return; }
	for (const FActive& A : TArray<FActive>(Channels)) if ((Source < 0 || (int32)A.Sound->Source == Source) && (Event.IsEmpty() || A.Sound->Event == Event)) Stop(A.Sound);
}

void FMCSoundEngine::StopAll()
{
	for (const FActive& A : Channels) Stop(A.Sound);
	Channels.Reset(); Queued.Reset(); Ticking.Reset(); QueuedTickables.Reset();
	for (float& G : Gains) G = 1.0f;
}

bool FMCSoundEngine::IsActive(const FMCSoundPtr& S) const
{
	// Java isActive (SoundEngine.java:343-351): !loaded -> false; the FActive entry (DeleteTime = play tick + 20, set in Play)
	// stays in Channels for the whole 20 tick delete window, so isActive stays true while it is there
	if (!Thread->bReady) return false;
	return S && Channels.ContainsByPredicate([&](const FActive& A) { return A.Sound == S.ToSharedRef(); });
}

void FMCSoundEngine::SetPaused(bool bPause) // pauseAllExcept(MUSIC, UI) / resume (SoundEngine.java:462-476), Channel.pause / unpause
{
	for (const FActive& A : Channels)
	{
		if (bPause && (A.Sound->Source == EMCSoundSource::Music || A.Sound->Source == EMCSoundSource::Ui)) continue;
		Thread->Do([C = A.Channel, bPause]
		{
			if (!C->Src) return; int State = 0; Al.GetSourcei(C->Src, AL_SOURCE_STATE, &State);
			if (bPause ? State == AL_PLAYING : State == AL_PAUSED) { if (bPause) Al.SourcePause(C->Src); else Al.SourcePlay(C->Src); }
		});
	}
}

TArray<FString> FMCSoundEngine::Devices() const { FScopeLock Lock(&Thread->DevicesLock); return Thread->Devices; }
void FMCSoundEngine::Reload() { Thread->bDeviceLost = true; ClickAt = FPlatformTime::Seconds() + 0.3; } // the next tick starts the sound system again
TArray<FString> MCSound_Devices() { return FMCSoundEngine::Get().Devices(); }
void MCSound_Reload() { FMCSoundEngine::Get().Reload(); }

void FMCSoundEngine::ReloadClick() { if (ClickAt > 0 && FPlatformTime::Seconds() >= ClickAt && Thread->bReady) { ClickAt = 0; MCSoundManager::PlayUi(); } }

void FMCSoundEngine::TickPaused() // tickMusicWhenPaused (SoundEngine.java:315-329)
{
	if (Thread->bDeviceLost) { StopAll(); Thread->bDeviceLost = false; Thread->Reopen(); }
	ReloadClick();
	Channels.RemoveAll([](const FActive& A) { return A.Sound->Source == EMCSoundSource::Music && A.Channel->bReleased; });
}

void FMCSoundEngine::Tick()
{
	if (Thread->bDeviceLost) { UE_LOG(LogMCUnreal, Log, TEXT("SOUND: output device changed, starting the sound system again")); StopAll(); Thread->bDeviceLost = false; Thread->Reopen();
		// Java reload() -> loadLibrary() preloads the preload sounds again on every init (SoundEngine.java:85-112); the tasks run after Open
		for (const auto& KV : Events) for (const FMCSoundFile& F : KV.Value.Sounds) if (F.bPreload && !F.bEvent) Thread->Preload(F.Path); }

	ReloadClick();
	++TickCount; // tickInGameSound
	{
		TArray<FMCSoundRef> New = MoveTemp(QueuedTickables); QueuedTickables.Reset();
		for (const FMCSoundRef& S : New) if (S->CanPlay()) Play(S);
	}
	for (const FMCSoundRef& S : TArray<FMCSoundRef>(Ticking))
	{
		if (!S->CanPlay()) Stop(S);
		S->Tick();
		if (S->bStopped) { Stop(S); continue; }
		const FActive* A = Channels.FindByPredicate([&](const FActive& X) { return X.Sound == S; }); if (!A) continue;
		const float V = FinalVolume(S->GetVolume(), S->Source), P = FMath::Clamp(S->GetPitch(), 0.5f, 2.0f);
		Thread->Do([C = A->Channel, V, P, X = FVector3f(S->Pos)] { if (C->Src) { Al.Sourcef(C->Src, AL_GAIN, V); Al.Sourcef(C->Src, AL_PITCH, P); Al.Source3f(C->Src, AL_POSITION, X.X, X.Y, X.Z); } });
		if (S->bLooping && TickCount % 10 == 0 && V > 0.0f && OnPlay)
			if (const FString* Sub = SubtitleOf(S->Event)) OnPlay(*S, *Sub, S->bLinear && !S->bRelative ? FMath::Max(S->GetVolume(), 1.0f) * S->File.Attenuation : TNumericLimits<float>::Max()); // Q266: the merged subtitle
	}
	for (int32 i = 0; i < Channels.Num(); )
	{
		if (!Channels[i].Channel->bReleased || Channels[i].DeleteTime > TickCount) { ++i; continue; }
		const FMCSoundRef S = Channels[i].Sound;
		if (S->bLooping && S->Delay > 0) MCSoundQueueDelayed(Queued, S, TickCount + S->Delay); // queuedSounds.put replaces (SoundEngine.java:268)
		Channels.RemoveAt(i);
		// Java tickingSounds.remove(instance) (:280-282) removes one occurrence only
		if (const int32 T = Ticking.IndexOfByPredicate([&S](const FMCSoundRef& X) { return X == S; }); T != INDEX_NONE) Ticking.RemoveAt(T);
	}
	for (int32 i = 0; i < Queued.Num(); )
	{
		if (TickCount < Queued[i].Value) { ++i; continue; }
		const FMCSoundRef S = Queued[i].Key; Queued.RemoveAt(i);
		if (S->bTicking) S->Tick();
		Play(S);
	}
}

// ULTRA, Echoes & Muffled Sound: Sound/MCSoundRoom.cpp works out the room; here it reaches the sources
bool FMCSoundEngine::HasRoom() const { return Thread->bRoom; }
void FMCSoundEngine::SetRoom(float Wet, float Seconds, float Bright, float Size) { Thread->Do([T = Thread, Wet, Seconds, Bright, Size] { T->Room(Wet, Seconds, Bright, Size); }); }
void FMCSoundEngine::EachSound(TFunctionRef<bool(const FMCSoundInstance&, FMCMuffle&)> F)
{
	for (const FActive& A : Channels) { FMCMuffle M; if (F(*A.Sound, M)) Thread->Do([T = Thread, C = A.Channel, M] { T->Muffle(C->Src, M.Gain, M.High, M.Send); }); }
}

void FMCSoundEngine::SetListener(const FVector& Pos, const FVector& Forward, const FVector& Up)
{
	if (!Thread->bReady) return;
	Thread->Do([P = FVector3f(Pos), F = FVector3f(Forward), U = FVector3f(Up)]
	{
		const float O[6] = { F.X, F.Y, F.Z, U.X, U.Y, U.Z };
		Al.Listener3f(AL_POSITION, P.X, P.Y, P.Z); Al.Listenerfv(AL_ORIENTATION, O);
	});
}

void FMCSoundEngine::ApplyVolumes(EMCSoundSource Source)
{
	for (const FActive& A : Channels) if (Source == EMCSoundSource::Master || A.Sound->Source == Source)
		Thread->Do([C = A.Channel, V = FinalVolume(A.Sound->GetVolume(), A.Sound->Source)] { if (C->Src) Al.Sourcef(C->Src, AL_GAIN, V); });
}

void FMCSoundEngine::SetGain(EMCSoundSource Source, float Gain) { Gains[(int32)Source] = FMath::Clamp(Gain, 0.0f, 1.0f); ApplyVolumes(Source); }
void FMCSoundEngine::SetOption(EMCSoundSource Source, float Volume) { Options[(int32)Source] = FMath::Clamp(Volume, 0.0f, 1.0f); ApplyVolumes(Source); }

FString FMCSoundEngine::Status() const // DebugEntrySoundMood / getChannelDebugString
{
	return FString::Printf(TEXT("Sounds: %d/%d + %d/%d"), Thread->UsedStatic.load(), Thread->MaxStatic, Thread->UsedStream.load(), Thread->MaxStream);
}

static FAutoConsoleCommand CmdVolume(TEXT("mc.Volume"), TEXT("mc.Volume <master|music|records|weather|blocks|hostile|neutral|players|ambient|voice|ui> <0..1>: the sliders of the Music & Sounds screen."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
	{
		static const TCHAR* Names[] = { TEXT("master"), TEXT("music"), TEXT("records"), TEXT("weather"), TEXT("blocks"), TEXT("hostile"), TEXT("neutral"), TEXT("players"), TEXT("ambient"), TEXT("voice"), TEXT("ui") };
		if (A.Num() == 2) for (int32 i = 0; i < UE_ARRAY_COUNT(Names); ++i) if (A[0].Equals(Names[i], ESearchCase::IgnoreCase)) FMCSoundEngine::Get().SetOption((EMCSoundSource)i, FCString::Atof(*A[1]));
	}));
