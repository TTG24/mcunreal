// Dice that fall the same for the same start: the server and every client then agree on what the world looks like. A linear generator with 48 bits.
#pragma once
#include "CoreMinimal.h"

struct FMCDice
{
	FMCDice(int64 From = 0) { Start(From); } void Start(int64 From) { State = ((uint64)From ^ Step) & Most; bSpare = false; }
	int32 Bits(int32 N) { State = (State * Step + 11) & Most; return (int32)(uint32)(State >> (48 - N)); } int64 Long() { const int64 High = Bits(32); return (int64)((uint64)High << 32) + Bits(32); } float Unit() { return Bits(24) / (float)(1 << 24); } double Fine() { const int64 High = Bits(26); return ((High << 27) + Bits(27)) / (double)(1ll << 53); } // Unit, Fine: from 0 up to 1
	int32 Below(int32 N) { if (FMath::IsPowerOfTwo(N)) return (int32)((int64)N * Bits(31) >> 31); int64 V, Left; do { V = Bits(31); Left = V % N; } while (V - Left + N - 1 > MAX_int32); return (int32)Left; } // the last numbers do not come round evenly: thrown again
	double Bell() // most of them around 0; they come in pairs
	{
		if (bSpare) { bSpare = false; return Spare; } double X, Y, R; do { X = 2 * Fine() - 1; Y = 2 * Fine() - 1; R = X * X + Y * Y; } while (R >= 1 || R == 0); const double Far = FMath::Sqrt(-2 * FMath::Loge(R) / R); Spare = Y * Far; bSpare = true; return X * Far;
	}
private:
	static constexpr uint64 Step = 0x5DEECE66Dull, Most = (1ull << 48) - 1; uint64 State = 0; double Spare = 0; bool bSpare = false;
};
