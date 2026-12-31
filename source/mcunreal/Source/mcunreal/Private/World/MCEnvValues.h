// MCEnvValues.h: the values that make up the look of a place (colours of sky and fog, how far one sees, where the sun stands), how they change each other and how they change with time.
#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FJsonValue;

struct FMCAttr // one value. A colour in X Y Z with its strength in W, or a number in X
{
	enum EStorm : uint8 { Dry, Greyer, Darker, Toward }; // what rain and thunder do to it
	FString Key, Short; FVector4f Usual = FVector4f(0, 0, 0, 0); bool bColor = false, bStep = false, bAngle = false, bByPlace = false; // Step: it jumps from one value to the next; it goes over from one biome to the next, not at the border
	EStorm Storm = Dry; FVector4f Rain, Thunder;
	static int32 Id(const FString& KeyOrShort); static int32 Id(const TCHAR* Literal); // the second: for texts in the code, found by where they lie
	static const FMCAttr& Of(int32 Id);
};

struct FMCAttrChange // one layer: a value that takes the place of the one below it, or changes it
{
	enum EHow : uint8 { Replace, Times, Most, Least, Plus, Minus, Blend, PlusColor, MinusColor, BlendColor, Grey, And, Nand, Or, Nor, Xor, Xnor }; uint8 How = Replace; FVector4f By = FVector4f(0, 0, 0, 0);
	FVector4f On(const FVector4f& V) const;
	static uint8 HowOf(const FString& Word, bool bColor); static FVector4f Read(const FMCAttr& A, uint8 How, const TSharedPtr<FJsonValue>& V); static FMCAttrChange Read(const FMCAttr& A, const TSharedPtr<FJsonValue>& V); // V: a plain value, or { modifier, argument }
};

struct FMCEase // how a value goes from one key to the next
{
	uint8 Shape = 0; float X1 = 0, Y1 = 0, X2 = 0, Y2 = 0; // 0 straight, 1 it jumps, 2 a curve with two handles, from 3 on ten shapes in three ways each
	float At(float X) const; void Read(const FJsonObject& O);
};

struct FMCTimeKeys // values at certain ticks, again and again every Period ticks
{
	uint8 How = 0; FMCEase Ease; TArray<int32> Ticks; TArray<FVector4f> Values; TArray<TSharedPtr<FJsonValue>> Things; // Things: for values that are no numbers (particles, music); How is then 1 when they come on top of what is there
	float Between(int32 Period, int64 Tick, int32& A, int32& B) const; // which two, and how far from the first to the second
	FMCAttrChange Now(int32 Period, int64 Tick) const { int32 A, B; const float X = Between(Period, Tick, A, B); return { How, FMath::Lerp(Values[A], Values[B], X) }; }
};

float MCEnv_Number(const TSharedPtr<FJsonValue>& V); FVector4f MCEnv_Value(const TSharedPtr<FJsonValue>& V); // yes, no, a number, "#rrggbb", "#aarrggbb" or the name of a phase of the moon
FVector4f MCEnv_Rgb(uint32 Rgb);
