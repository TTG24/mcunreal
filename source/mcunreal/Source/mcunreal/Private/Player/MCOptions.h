// MCOptions.h: every setting of the game: what it is called, what it may be, and what it is now. Written to options.txt with the names that players know.
#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Player/MCKeyNames.h"

struct FMCOption
{
	enum EType { Bool, Int, Float, Enum, String };
	FString Key, Caption, Says; EType Type = Bool; double Value = 0, Default = 0, Min = 0, Max = 1; TArray<FString> EnumKeys; // Says: how a value is written on a button; EnumKeys: how it is written in the file
	FString Text(double V) const;
};
struct FMCKeyMapping { FString Name, Category, DefaultKey, Key, Title; }; // Title: only for keys of mods, their names as they are written
struct FMCOptions
{
	TArray<FMCOption> List; TArray<FMCKeyMapping> Keys; TMap<FString, FString> Strings; // Strings: the settings that are words
	FMCOptions();
	FMCOption* Find(FStringView Key); FMCKeyMapping* FindKey(FStringView Name); double Get(FStringView Key) const; void Set(FStringView Key, double V);
	void Load(const FString& File); void Save(const FString& File) const;
private:
	TMap<FString, int32> Index; int32 KeysAfter = 0; bool bPreset = false; void Take(int32 Preset); FString Written(const FMCOption& O) const; bool Read(FMCOption& O, const FString& V); // KeysAfter: where the keys stand in the file
};
extern FMCOptions GMCOptions;
FIntVector MCOptions_FullscreenMode(); // width, height, rate; zero: the screen's own
int32 MCModelPartsMask();              // which parts of the own skin are shown
bool MCOptions_WheelCycles();          // the wheel changes the setting under the mouse
bool MCOptions_Potato();               // everything as low as it goes
