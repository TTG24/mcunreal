// Vanilla 26.4 sound engine: SoundEngine / SoundManager / WeighedSoundEvents (game thread) on top of
// com.mojang.blaze3d.audio Library / Channel / Listener (OpenAL Soft, one dedicated sound thread).
// The library is the OpenAL.dll Minecraft itself ships (Content/MCUnreal/Native), the files are its own .ogg files.
// Positions are Minecraft coordinates. Game thread only, except where noted.
#pragma once

#include "CoreMinimal.h"

enum class EMCSoundSource : uint8 { Master, Music, Records, Weather, Blocks, Hostile, Neutral, Players, Ambient, Voice, Ui, Num }; // SoundSource ordinals

struct FMCSoundFile // Sound (sounds.json entry)
{
	FString Path;          // "minecraft/sounds/..ogg" relative to SoundsOgg, or the event name of a reference
	bool bEvent = false, bStream = false, bPreload = false;
	float Volume = 1.0f, Pitch = 1.0f;
	int32 Weight = 1, Attenuation = 16;
};

class FMCSoundInstance : public TSharedFromThis<FMCSoundInstance> // SoundInstance / AbstractSoundInstance
{
public:
	FMCSoundInstance(const FString& InEvent, EMCSoundSource InSource, float InVolume = 1.0f, float InPitch = 1.0f, int64 InSeed = 0)
		: Event(InEvent), Source(InSource), Volume(InVolume), Pitch(InPitch), Seed(InSeed) { Event.RemoveFromStart(TEXT("minecraft:")); }
	virtual ~FMCSoundInstance() {}

	FString Event;                      // without "minecraft:"
	EMCSoundSource Source;
	float Volume, Pitch;
	int64 Seed;
	FVector Pos = FVector::ZeroVector;
	bool bLooping = false, bRelative = false, bLinear = true;
	int32 Delay = 0;                    // ticks between loops
	bool bTicking = false;              // TickableSoundInstance
	bool bStopped = false;              // AbstractTickableSoundInstance.stopped
	bool bCanStartSilent = false;

	virtual bool CanPlay() const { return true; }
	virtual void Tick() {}
	virtual float GetPitch() const { return Pitch * File.Pitch; }
	float GetVolume() const { return Volume * File.Volume; }

	FMCSoundFile File;                  // resolved by Play
};
typedef TSharedRef<FMCSoundInstance> FMCSoundRef;
typedef TSharedPtr<FMCSoundInstance> FMCSoundPtr;

struct FMCMuffle { float Gain = 1.0f, High = 1.0f, Send = 0.0f; }; // ULTRA: how much of a sound comes through, of its high tones, and into the echo
enum class EMCPlayResult : uint8 { NotStarted, Started, StartedSilently };

class FMCSoundEngine
{
public:
	static FMCSoundEngine& Get();

	bool HasEvent(const FString& Event) const;                 // name without "minecraft:"
	const FString* SubtitleOf(const FString& Event) const;     // translation key; null when the event is unknown

	bool HasRoom() const; void SetRoom(float Wet, float Seconds, float Bright, float Size); void EachSound(TFunctionRef<bool(const FMCSoundInstance&, FMCMuffle&)> F); // Sound/MCSoundRoom.cpp
	EMCPlayResult Play(const FMCSoundRef& S);
	void PlayDelayed(const FMCSoundRef& S, int32 Ticks);
	void QueueTicking(const FMCSoundRef& S) { QueuedTickables.Add(S); }
	void Stop(const FMCSoundPtr& S);
	void StopBy(const FString& Event, int32 Source);           // ClientboundStopSoundPacket; empty name / -1 = any
	void StopAll();
	TArray<FString> Devices() const;                           // the output devices there are now, by their OpenAL names
	void Reload();                                             // SoundManager.reload: device and directional audio of the options, then a click
	bool IsActive(const FMCSoundPtr& S) const;
	void Tick();                                               // 20 Hz
	void TickPaused();                                         // 20 Hz while the game is paused
	void SetPaused(bool bPause);                               // everything but music and UI stands still
	void SetListener(const FVector& Pos, const FVector& Forward, const FVector& Up); // per frame
	void SetGain(EMCSoundSource Source, float Gain);           // updateCategoryVolume (music fades)
	void SetOption(EMCSoundSource Source, float Volume);       // options slider 0..1

	TFunction<void(const FMCSoundInstance&, const FString& SubtitleKey, float Range)> OnPlay; // SoundEventListener
	int32 NumPlaying() const { return Channels.Num(); }
	int32 Started = 0;                                         // sounds started since the program began
	FString Status() const;

private:
	FMCSoundEngine();
	struct FEvent { FString Subtitle; TArray<FMCSoundFile> Sounds; };
	struct FChannel;
	typedef TSharedPtr<FChannel, ESPMode::ThreadSafe> FChannelPtr;
	struct FActive { FMCSoundRef Sound; FChannelPtr Channel; int32 DeleteTime; };

	void LoadEvents();
	int32 WeightOf(const FEvent& E, int32 Depth = 0) const;
	bool Resolve(const FEvent& E, struct FMCWeaRandom& R, FMCSoundFile& Out, int32 Depth = 0) const;
	float CategoryVolume(EMCSoundSource S) const;
	float FinalVolume(float V, EMCSoundSource S) const;
	void ApplyVolumes(EMCSoundSource S);
	void Forget(int32 Index);

	TMap<FString, FEvent> Events;
	TSet<FString> Warned;
	TArray<FActive> Channels;                                  // instanceToChannel, in starting order
	TArray<FMCSoundRef> Ticking, QueuedTickables;
	TArray<TPair<FMCSoundRef, int32>> Queued;                  // queuedSounds: play at tick
	float Gains[(int32)EMCSoundSource::Num], Options[(int32)EMCSoundSource::Num];
	int32 TickCount = 0; double ClickAt = 0; void ReloadClick();
	class FMCSoundThread* Thread = nullptr;
	friend class FMCSoundThread;
};
