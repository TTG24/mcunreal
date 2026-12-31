// What the names of sounds stand for: the game's own list (Data/mcsounds.bin) together with those of the packs. Game thread only.
#pragma once
#include "CoreMinimal.h"
struct FMCDice;

struct FMCSoundFile // one of the sounds an event may choose
{
	FString Path; bool bEvent = false, bStream = false, bPreload = false; float Volume = 1, Pitch = 1; int32 Weight = 1, Attenuation = 16; // Path: "minecraft/sounds/dig/stone1.ogg", or with bEvent the name of another event. bStream: long, is read bit by bit. Attenuation: blocks it is heard at full volume
};
class FMCSoundBook
{
public:
	struct FEvent { FString Subtitle; TArray<FMCSoundFile> Sounds; TArray<int32> Shares; int32 All = -1; }; // Shares: how often each is chosen, All: together
	void Load(); int32 Num() const { return Own.Num(); } const FEvent* Find(const FString& Name); // null: nobody knows it. Put together once, until other packs come
	bool Choose(const FEvent& E, FMCDice& Dice, FMCSoundFile& Out, int32 Deep = 0); void EachPreload(TFunctionRef<void(const FString& Path)> Do) const;
	bool HasFile(const FString& Path); static FString OnDisk(const FString& Path); TSharedPtr<const TArray<uint8>> OfPack(const FString& Path); // null: it is a file of the game
private:
	TMap<FString, FEvent> Own; TMap<FString, TUniquePtr<FEvent>> Made; TMap<FString, bool> There; TMap<FString, TSharedPtr<const TArray<uint8>>> Packed; int32 Version = -1; void Fresh(); int32 Weigh(FEvent& E);
};
