// What boxes to write in share: which letters may stand in them, where a letter, a word or a line ends, and the keys.
#pragma once
#include "CoreMinimal.h"

namespace MCTextEdit
{
	enum EKey { Backspace = 8, Return = 13, Delete = 127, KeyA = 97, KeyC = 99, KeyV = 118, KeyX = 120, Home = 1073741898, PageUp = 1073741899, End = 1073741901, PageDown = 1073741902, Right = 1073741903, Left = 1073741904, Down = 1073741905, Up = 1073741906, PadReturn = 1073741912 };
	inline bool First(TCHAR C) { return C >= 0xD800 && C <= 0xDBFF; } inline bool Second(TCHAR C) { return C >= 0xDC00 && C <= 0xDFFF; } // halves of one letter
	inline bool Allowed(TCHAR C) { return C >= 32 && C != 127 && C != 167; }
	inline FString Clean(const FString& S, bool bLines) { FString Out; for (const TCHAR C : S) if (Allowed(C) || (bLines && C == TEXT('\n'))) Out.AppendChar(C); return Out; }
	inline FString Cut(const FString& S, int32 N) { return S.Len() <= N ? S : S.Left(N > 0 && First(S[N - 1]) ? N - 1 : FMath::Max(N, 0)); } // never half a letter
	inline int32 Step(const FString& S, int32 At, int32 N) { for (; N > 0 && At < S.Len(); --N) At += First(S[At]) && At + 1 < S.Len() && Second(S[At + 1]) ? 2 : 1; for (; N < 0 && At > 0; ++N) At -= Second(S[At - 1]) && At > 1 && First(S[At - 2]) ? 2 : 1; return At; }
	template <typename F> int32 Word(const FString& S, int32 At, bool bBack, F&& Gap) // to the start of this word or of the next one
	{
		if (bBack) { while (At > 0 && Gap(S[At - 1])) --At; while (At > 0 && !Gap(S[At - 1])) --At; } else { while (At < S.Len() && !Gap(S[At])) ++At; while (At < S.Len() && Gap(S[At])) ++At; } return At;
	}
	template <typename F> int32 Fit(const FString& S, int32 From, int32 To, float Room, F&& Width) { for (int32 At = From; At < To;) { const int32 Next = Step(S, At, 1); Room -= Width(S.Mid(At, Next - At)); if (Room < 0) return At; At = Next; } return To; } // the end of what fits
	inline bool Blink(double Ms) { return (int64)Ms / 300 % 2 == 0; }
	inline bool Shortcut(int32 Key, bool bShift, bool bCtrl, int32 Is) { return Key == Is && bCtrl && !bShift; }
}
