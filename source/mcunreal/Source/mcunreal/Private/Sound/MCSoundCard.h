// The way from decoded sounds to the output device: OpenAL Soft (the OpenAL.dll of the player's own Minecraft, Content/MCUnreal/Native) on a thread of its own. Any call only leaves a task for that thread.
#pragma once
#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "HAL/Runnable.h"
#include <atomic>
struct FMCVoice; using FMCVoicePtr = TSharedPtr<FMCVoice>; // one sound that is being played

class FMCSoundCard : public FRunnable
{
public:
	struct FHow { float Volume = 1, Pitch = 1, Range = 16; FVector3f At = FVector3f::ZeroVector; bool bLoops = false, bByListener = false, bFades = true; }; // bByListener: At is seen from the listener; bFades: is gone at Range
	using FBytes = TSharedPtr<const TArray<uint8>>;

	FMCSoundCard(); void Shutdown(); bool IsReady() const { return bReady; } bool IsLost() const { return bLost; } void Lose() { bLost = true; } void Reopen(); FString Status() const; TArray<FString> Devices() const; // lost: the device went away or another one is wanted; whoever sees it calls Reopen
	FMCVoicePtr Play(const FString& Path, const FBytes& OfPack, bool bLong, const FHow& How);   // null: as many sound as the device can take. bLong: read bit by bit
	static bool IsOver(const FMCVoicePtr& V); void Stop(const FMCVoicePtr& V); void Pause(const FMCVoicePtr& V, bool bPause); void Loudness(const FMCVoicePtr& V, float Volume); void Move(const FMCVoicePtr& V, float Volume, float Pitch, const FVector3f& At);
	void Preload(const FString& Path); void Listener(const FVector3f& At, const FVector3f& Ahead, const FVector3f& Up);
	bool HasRoom() const { return bRoom; } void Room(float Loud, float Seconds, float Bright, float Size); void Muffle(const FMCVoicePtr& V, float Through, float High, float ToRoom); // ULTRA: how loud the echo is, how long it lasts, blocks to the walls; how much of a sound comes through, of its high tones, and into the echo

private:
	struct FDecoded { uint32 Id = 0; int32 Bytes = 0; double Heard = 0; bool bDone = false; TArray<TFunction<void(uint32)>> Wait; };
	FRunnableThread* Runner = nullptr; class FEvent *Wake, *Begun; TQueue<TFunction<void()>, EQueueMode::Mpsc> Tasks; std::atomic<bool> bReady{ false }, bQuit{ false }, bLost{ false }, bRoom{ false }; std::atomic<int32> Short{ 0 }, Long{ 0 }; int32 MostShort = 0, MostLong = 0;
	mutable FCriticalSection NamesLock; TArray<FString> Names; FString Usual, Used; bool bNames = false, bTells = false; // of all devices, of the system's own choice, of the one in use; bTells: says when it is gone
	void *Device = nullptr, *Context = nullptr; int32 Opened = 0; TArray<FMCVoicePtr> Voices; TMap<FString, FDecoded> Decoded; uint32 Echo = 0, EchoSlot = 0, Filter = 0; float EchoLong = -1;
	virtual uint32 Run() override; void Do(TFunction<void()>&& F); void Open(); void Close(); FString Ask(); void Watch(); void Turn(); void Free(FMCVoice& V); void Feed(FMCVoice& V, const TArray<uint8>& Pcm); int32 TakeBack(FMCVoice& V); void Tidy(); void With(const FString& Path, const FBytes& OfPack, TFunction<void(uint32)>&& Then);
};
void MCSoundEngine_CacheStats(int32& Count, int64& Bytes); // decoded sounds that are kept
