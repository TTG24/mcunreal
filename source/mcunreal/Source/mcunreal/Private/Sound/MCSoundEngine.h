// What sounds now: every sound of the game goes through here. MCSoundBook knows what the names stand for, MCSoundCard brings it to the device. Places are Minecraft's coordinates. Game thread only.
#pragma once
#include "CoreMinimal.h"
#include "Sound/MCSoundBook.h"

enum class EMCSoundSource : uint8 { Master, Music, Records, Weather, Blocks, Hostile, Neutral, Players, Ambient, Voice, Ui, Num }; // the sliders, by the numbers the server uses
enum class EMCPlayResult : uint8 { NotStarted, Started, StartedSilently };
struct FMCMuffle { float Gain = 1, High = 1, Send = 0; }; // ULTRA: how much of a sound comes through, of its high tones, and into the echo

class FMCSoundInstance : public TSharedFromThis<FMCSoundInstance> // one sound, from the wish until it is over
{
public:
	FMCSoundInstance(const FString& InEvent, EMCSoundSource InSource, float InVolume = 1, float InPitch = 1, int64 InSeed = 0) : Event(InEvent), Source(InSource), Volume(InVolume), Pitch(InPitch), Seed(InSeed) { Event.RemoveFromStart(TEXT("minecraft:")); }
	virtual ~FMCSoundInstance() {}
	FString Event; EMCSoundSource Source; float Volume, Pitch; int64 Seed; FVector Pos = FVector::ZeroVector; FMCSoundFile File;     // Seed: which of the event's sounds; File: the one that was chosen
	bool bRelative = false, bLinear = true, bLooping = false; int32 Delay = 0;                                                        // Pos is seen from the listener; it gets quieter with the distance; again and again, with so many ticks between
	bool bTicking = false, bStopped = false, bCanStartSilent = false;                                                                 // Tick is called; set there: it is over; may begin although nobody hears it yet
	virtual bool CanPlay() const { return true; } virtual void Tick() {} virtual float GetPitch() const { return Pitch * File.Pitch; } float GetVolume() const { return Volume * File.Volume; }
};
using FMCSoundRef = TSharedRef<FMCSoundInstance>; using FMCSoundPtr = TSharedPtr<FMCSoundInstance>;

class FMCSoundEngine
{
public:
	static FMCSoundEngine& Get(); TFunction<void(const FMCSoundInstance&, const FString& SubtitleKey, float Range)> OnPlay; int32 Started = 0;   // for the subtitles; how many have begun since the start of the program
	bool HasEvent(const FString& Event) const; const FString* SubtitleOf(const FString& Event) const;                                 // names without "minecraft:"; null: nobody knows it

	EMCPlayResult Play(const FMCSoundRef& S); void PlayDelayed(const FMCSoundRef& S, int32 Ticks); void QueueTicking(const FMCSoundRef& S) { Next.Add(S); } // now; later; with the next tick
	void Stop(const FMCSoundPtr& S); void StopBy(const FString& Event, int32 Source); void StopAll(); void SetPaused(bool bPause); bool IsActive(const FMCSoundPtr& S) const; int32 NumPlaying() const { return Playing.Num(); } // empty or -1: any. Music and the clicks of the menus do not pause
	void Tick(); void TickPaused(); void SetListener(const FVector& Pos, const FVector& Forward, const FVector& Up);                  // one of the two 20 times a second; every picture
	void SetGain(EMCSoundSource Source, float Gain); void SetOption(EMCSoundSource Source, float Volume);                             // music that fades; the sliders, 0 to 1
	TArray<FString> Devices() const; void Reload(); FString Status() const;                                                           // the names of the output devices; starts anew with the one that is chosen
	bool HasRoom() const; void SetRoom(float Wet, float Seconds, float Bright, float Size); void EachSound(TFunctionRef<bool(const FMCSoundInstance&, FMCMuffle&)> F); // MCSoundRoom.cpp

private:
	struct FPlaying { FMCSoundRef Sound; TSharedPtr<struct FMCVoice> Voice; int32 Stays; }; struct FLater { FMCSoundRef Sound; int32 At; }; // Stays: at least until that tick; At: the tick it begins with
	FMCSoundEngine(); float Loudness(const FMCSoundInstance& S) const; void Again(EMCSoundSource Source); bool Restart(); FPlaying* Find(const FMCSoundInstance* S);
	mutable FMCSoundBook Book; class FMCSoundCard* Card; TArray<FPlaying> Playing; TArray<FMCSoundRef> Ticking, Next; TArray<FLater> Later; TSet<FString> Told; float Gains[(int32)EMCSoundSource::Num], Options[(int32)EMCSoundSource::Num]; int32 Now = 0; double ClickAt = 0; FVector3f Heard[3]; // Told: names the log has been told of; ClickAt: when a new device lets itself be heard
};
