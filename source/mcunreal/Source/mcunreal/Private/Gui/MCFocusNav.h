// Moves the focus of a screen with Tab and with the arrow keys.
#pragma once
#include "CoreMinimal.h"

inline uint64 GMCArrowNavFrame = 0; // the last picture in which an arrow moved it

struct FMCFocusItem { int32 X = 0, Y = 0, W = 0, H = 0; bool bActive = true; int32 Payload = 0; };
struct FMCFocusNav
{
	TArray<FMCFocusItem> Items; int32 Focused = -1, ScreenW = 0, ScreenH = 0; // in the order of Tab; Focused: -1: none
	bool Has() const { return Items.IsValidIndex(Focused); }
	int32 PressSelection() const { return Has() && Items[Focused].bActive ? Focused : -1; }
	void Tab(bool bForward) // round and round
	{
		const int32 N = Items.Num(), Step = bForward ? 1 : -1; int32 At = Has() ? Focused : bForward ? -1 : N; for (int32 I = 0; I < N; ++I) { At = (At + Step + N) % N; if (Items[At].bActive) { Focused = At; return; } } if (!Has() || !Items[Focused].bActive) Focused = -1;
	}
	void Arrow(int32 Dir) // 0 up, 1 down, 2 left, 3 right: first to what lies straight ahead, else to what is nearest on that side
	{
		if (!Items.Num()) return; GMCArrowNavFrame = GFrameCounter; const bool bUpDown = Dir < 2; const int32 Sign = Dir & 1 ? 1 : -1; struct FSpan { int32 Near, Far, Lo, Hi; }; // along the way (growing with it), and across
		auto Span = [&](const FMCFocusItem& I) { const int32 A = bUpDown ? I.Y : I.X, L = bUpDown ? I.H : I.W, C = bUpDown ? I.X : I.Y, M = bUpDown ? I.W : I.H; return Sign > 0 ? FSpan{ A, A + L - 1, C, C + M - 1 } : FSpan{ -(A + L - 1), -A, C, C + M - 1 }; };
		const bool bHad = Has(); FSpan From = bHad ? Span(Items[Focused]) : FSpan{ Sign > 0 ? -1 : -(bUpDown ? ScreenH : ScreenW), 0, 0, (bUpDown ? ScreenW : ScreenH) - 1 }; if (bHad) From.Near = ++From.Far; else From.Far = From.Near; int32 Best = -1; TTuple<int64, int64> Least(MAX_int64, MAX_int64); // from just beyond the edge of what has it now
		for (const bool bAhead : { true, false }) { for (int32 I = 0; I < Items.Num(); ++I) if (I != Focused && Items[I].bActive)
		{
			const FSpan S = Span(Items[I]); if (bAhead ? FMath::Max(S.Lo, From.Lo) > FMath::Min(S.Hi, From.Hi) || S.Near < From.Near || (S.Near == From.Near && S.Far <= From.Far) : S.Near <= From.Far) continue;
			const int64 Off = (S.Lo + S.Hi) / 2 - (From.Lo + From.Hi) / 2, Way = S.Near - From.Far; const TTuple<int64, int64> D = bAhead ? MakeTuple((int64)S.Near, (int64)S.Lo) : MakeTuple(Way * Way + Off * Off, (int64)I); if (D < Least) { Least = D; Best = I; }
		} if (Best >= 0) { Focused = Best; return; } }
	}
};
