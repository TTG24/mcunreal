// MCFocusNav.h — Q384: the vanilla GUI keyboard focus navigation, written ONCE as a small struct with
// button rectangles; the title screen, pause menu and death screen all use it.
//
// The rule (Screen.java:134-165 keyPressed): TAB (vk 9) -> handleTabNavigation(!hasShiftDown)
// (ContainerEventHandler.java:148-176); GLFW RIGHT 1073741903 / LEFT 1073741904 / DOWN 1073741905 /
// UP 1073741906 -> handleArrowNavigation (CEH:178-192) = nextFocusPathInDirection (CEH:194-237) with
// the vague nearest-centre fallback nextFocusPathVaguelyInDirection (CEH:239-273). Screen.java:152-157:
// a Tab that finds no focus path clears the focus (Screen.java:192-197) and retries once — the wrap
// around. Enter / space / keypad Enter press the focused button (AbstractButton.java:61-71; isSelection
// = RETURN 40 / SPACE 44 / KP_ENTER 88, InputWithModifiers.java:18-20). The focused button draws
// highlighted like mouse-over (AbstractWidget.java:223-230 isHighlighted), inactive buttons are left
// out of the focus pick (AbstractWidget.java:164-170 nextFocusPath null when !isActive), and the first
// keyboard move gives the focus to the first button (Screen.java:157-158: forward Tab from no focus
// starts at child 0; setInitialFocus :175-183 does the same forward Tab when the last input was the
// keyboard).
// Direction codes 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT (ScreenDirection.java:5-9 declaration order);
// opposite = D ^ 1 (:20-27); isPositive = DOWN/RIGHT (:29-34); getAxis UP/DOWN vertical, LEFT/RIGHT
// horizontal (:13-18); isAfter(a, b) = positive ? a > b : a < b (:36-38). Geometry: ScreenRectangle.java
// getBoundInDirection :39-42, getBorder :44-50, overlapsInAxis :56-62, getCenterInAxis :64-66 (int
// division truncates); the screen rectangle is (0, 0, width, height) (Screen.java:711-713).
#pragma once

#include "CoreMinimal.h"

inline uint64 GMCArrowNavFrame = 0; // the frame of the last arrow navigation: an edit box focused by it is not in edit mode yet (EditBox.java:571-578)

// One focusable button rectangle. X/Y/W/H = the widget rectangle (AbstractWidget.getRectangle,
// AW:317-319); bActive = isActive = visible && active (AW:232-235); Payload = the screen's own id
// (title action / pause action / death button), read by the screen after PressSelection/Tab/Arrow.
struct FMCFocusItem
{
	int32 X = 0, Y = 0, W = 0, H = 0;
	bool bActive = true;
	int32 Payload = 0;
};

struct FMCFocusNav
{
	TArray<FMCFocusItem> Items;     // children in insertion order: every tabOrderGroup is 0, the stable sort keeps that order (CEH:151-152)
	int32 Focused = -1;             // the focused child index, -1 = none (Screen.clearFocus, Screen.java:192-197)
	int32 ScreenW = 0, ScreenH = 0; // the screen rectangle (0, 0, width, height) (Screen.java:711-713)

	// getBoundInDirection (ScreenRectangle.java:39-42): positive direction -> coord + length - 1, negative -> coord.
	static int32 Bound(int32 X, int32 Y, int32 W, int32 H, int32 Dir)
	{
		return Dir == 1 ? Y + H - 1 : Dir == 0 ? Y : Dir == 2 ? X : X + W - 1; // DOWN:Y+H-1 UP:Y LEFT:X RIGHT:X+W-1
	}

	// getBorder (ScreenRectangle.java:44-50): the 1px strip on the bound side, stepped in Dir.
	static FMCFocusItem Border(int32 X, int32 Y, int32 W, int32 H, int32 Dir)
	{
		FMCFocusItem B;
		if (Dir < 2) { B.X = X; B.W = W; B.H = 1; B.Y = Dir == 1 ? Y + H : Y - 1; } // vertical axis: bound(Dir) then step(Dir)
		else { B.Y = Y; B.H = H; B.W = 1; B.X = Dir == 3 ? X + W : X - 1; }         // horizontal axis
		return B;
	}

	// handleTabNavigation (CEH:148-176): focus null forward -> the walk starts at child 0 (:157-158),
	// backward -> listIterator(size) walks down from the last child (:160,163-165); focus set -> forward
	// from index + 1, backward from index (:156). The walk stops at the first active child other than the
	// focused one (nextFocusPath returns leaf(child) only when isActive && !isFocused, AW:164-170).
	void Tab(bool bForward)
	{
		const int32 Count = Items.Num();
		if (Count == 0) return;
		const int32 From = (Focused >= 0 && Focused < Count) ? Focused : -1;
		int32 Next = -1;
		if (From >= 0)
		{
			if (bForward) { for (int32 I = From + 1; I < Count; ++I) if (Items[I].bActive) { Next = I; break; } }
			else { for (int32 I = From - 1; I >= 0; --I) if (Items[I].bActive) { Next = I; break; } }
			if (Next < 0) Focused = -1; // no path on a Tab -> clearFocus() (Screen.java:154-156)
		}
		if (Next < 0) // the retry runs with focus null (Screen.java:156): forward from 0 (:158), backward from size (:160)
		{
			if (bForward) { for (int32 I = 0; I < Count; ++I) if (Items[I].bActive) { Next = I; break; } }
			else { for (int32 I = Count - 1; I >= 0; --I) if (Items[I].bActive) { Next = I; break; } }
		}
		if (Next >= 0) Focused = Next; // changeFocus (Screen.java:159-161)
	}

	// handleArrowNavigation (CEH:178-192) + nextFocusPathInDirection (CEH:194-237) +
	// nextFocusPathVaguelyInDirection (CEH:239-273). Dir = 0 UP, 1 DOWN, 2 LEFT, 3 RIGHT.
	void Arrow(int32 Dir)
	{
		const int32 Count = Items.Num();
		if (Count == 0) return;
		GMCArrowNavFrame = GFrameCounter;
		const bool bPos = Dir == 1 || Dir == 3; // isPositive (ScreenDirection.java:29-34)
		const int32 Opp = Dir ^ 1;              // getOpposite (ScreenDirection.java:20-27)
		const bool bVert = Dir < 2;             // UP/DOWN -> vertical axis (ScreenDirection.java:13-18)
		const bool bHasFocus = Focused >= 0 && Focused < Count;
		// focusedRectangle: the focused child's border in Dir, else the screen's border in the opposite
		// direction (CEH:181-191; GuiEventListener.java:78-80; screen rect (0,0,W,H), Screen.java:711-713).
		const FMCFocusItem Foc = bHasFocus
			? Border(Items[Focused].X, Items[Focused].Y, Items[Focused].W, Items[Focused].H, Dir)
			: Border(0, 0, ScreenW, ScreenH, Opp);
		const int32 FocusedFirstBound = Bound(Foc.X, Foc.Y, Foc.W, Foc.H, Opp); // focusedFirstBound (CEH:203)
		TArray<int32> Cand;
		for (int32 I = 0; I < Count; ++I)
		{
			if (bHasFocus && I == Focused) continue; // the excluded child (CEH:207)
			const FMCFocusItem& C = Items[I];
			// overlapsInAxis on the other axis (CEH:209; ScreenRectangle.java:56-62): max lowers <= min uppers
			if (bVert ? FMath::Max(C.X, Foc.X) > FMath::Min(C.X + C.W - 1, Foc.X + Foc.W - 1)
			          : FMath::Max(C.Y, Foc.Y) > FMath::Min(C.Y + C.H - 1, Foc.Y + Foc.H - 1)) continue;
			const int32 ChildFirstBound = Bound(C.X, C.Y, C.W, C.H, Opp); // childFirstBound (CEH:210)
			if (bPos ? ChildFirstBound > FocusedFirstBound : FocusedFirstBound > ChildFirstBound) Cand.Add(I); // direction.isAfter (CEH:211-212)
			else if (ChildFirstBound == FocusedFirstBound
				&& (bPos ? Bound(C.X, C.Y, C.W, C.H, Dir) > Bound(Foc.X, Foc.Y, Foc.W, Foc.H, Dir)
				         : Bound(Foc.X, Foc.Y, Foc.W, Foc.H, Dir) > Bound(C.X, C.Y, C.W, C.H, Dir))) Cand.Add(I); // (CEH:213-216)
		}
		// sort (CEH:221-227): primary bound(Opposite) with Opposite's coordinateValueComparator — positive
		// dir ascending, negative descending (ScreenDirection.java:11,40-42); secondary bound(Opposite(positiveOther))
		// ascending (positiveOther = RIGHT/DOWN, ScreenAxis.java:14-19); stable, so equal keys keep child order.
		Cand.Sort([this, bPos, bVert, Opp](int32 A, int32 B)
		{
			const int32 PA = Bound(Items[A].X, Items[A].Y, Items[A].W, Items[A].H, Opp);
			const int32 PB = Bound(Items[B].X, Items[B].Y, Items[B].W, Items[B].H, Opp);
			if (PA != PB) return bPos ? PA < PB : PA > PB;
			const int32 SA = bVert ? Items[A].X : Items[A].Y, SB = bVert ? Items[B].X : Items[B].Y; // bound(LEFT) / bound(UP) (CEH:224-226)
			return SA != SB ? SA < SB : A < B;
		});
		for (int32 I : Cand) if (Items[I].bActive) { Focused = I; return; } // first non-null nextFocusPath wins (CEH:229-234; AW:164-170)
		// vague fallback (CEH:239-273): from the focused strip's side centre, the nearest child on the far side first.
		const int32 FocusedSide = Bound(Foc.X, Foc.Y, Foc.W, Foc.H, Dir);    // focusedSideCenter axis coordinate (CEH:248)
		const int32 FocusedCentre = bVert ? (Foc.X + Foc.W - 1 + Foc.X) / 2 : (Foc.Y + Foc.H - 1 + Foc.Y) / 2; // getCenterInAxis(otherAxis), int division (SR:64-66; CEH:248)
		TArray<TPair<int64, int32>> Dist;                                    // distanceSquared (long, CEH:257-258), child index
		for (int32 I = 0; I < Count; ++I)
		{
			if (bHasFocus && I == Focused) continue;                         // excluded (CEH:251)
			const FMCFocusItem& C = Items[I];
			const int32 ChildSide = Bound(C.X, C.Y, C.W, C.H, Opp);          // childOpposingSideCenter (CEH:253-255)
			if (!(bPos ? ChildSide > FocusedSide : FocusedSide > ChildSide)) continue; // direction.isAfter (CEH:256)
			const int32 ChildCentre = bVert ? (C.X + C.W - 1 + C.X) / 2 : (C.Y + C.H - 1 + C.Y) / 2;
			const int64 DSide = (int64)(ChildSide - FocusedSide), DCentre = (int64)(ChildCentre - FocusedCentre);
			Dist.Add(MakeTuple(DSide * DSide + DCentre * DCentre, I));       // Vector2i.distanceSquared (CEH:257)
		}
		Dist.Sort([](const TPair<int64, int32>& A, const TPair<int64, int32>& B) { return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value; }); // (CEH:263)
		for (const TPair<int64, int32>& P : Dist) if (Items[P.Value].bActive) { Focused = P.Value; return; } // first non-null nextFocusPath (CEH:265-270)
	}

	// Enter / space / keypad Enter press the focused button (AbstractButton.java:61-71 keyPressed):
	// !isActive -> nothing, otherwise the screen runs the button's onPress. The vk check (40/44/88)
	// belongs to the caller. Returns the item index or -1.
	int32 PressSelection() const
	{
		return (Focused >= 0 && Focused < Items.Num() && Items[Focused].bActive) ? Focused : -1;
	}
};