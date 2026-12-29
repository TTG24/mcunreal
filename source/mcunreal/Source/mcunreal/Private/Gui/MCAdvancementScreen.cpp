// MCAdvancementScreen.cpp — Q42. Vanilla cites (26.4 sources):
//   AdvancementsScreen.java    c264/net/minecraft/client/gui/screens/advancements/  (AS)
//   AdvancementTab.java        same package                                         (AT)
//   AdvancementTabType.java    same package                                         (ATT)
//   AdvancementWidget.java     same package                                         (AW)
//   AdvancementWidgetType.java same package                                         (AWT)
//   GuiGraphicsExtractor.java  c264/net/minecraft/client/gui/                       (GG)
//   AdvancementProgress.java   m264/net/minecraft/advancements/                     (AP)
//   AdvancementType.java       m264/net/minecraft/advancements/                     (ATy)
//   ClientAsset.java           m264/net/minecraft/core/                             (CA)
#include "Gui/MCAdvancementScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_Split, MCGui_WidthF
#include "Gui/MCWidgets.h" // FMCButton: the footer Done button (AS:76)
#include "Gui/MCTooltip.h" // MCLang: gui.advancements (AS:43), advancements.empty (AS:42), advancements.sad_label (AS:41)
#include "Gui/MCTooltipBox.h" // MCTooltip_Draw: the tab-title tooltip (AS:235 setTooltipForNextFrame)

namespace
{
	// WINDOW_WIDTH/HEIGHT 252x140 (AS:26-27), inner window offsets/size (AS:28-31), title offset (AS:32-33), window.png 256x256 (AS:25, 209)

	// Widget geometry constants (AW:27-42): TITLE_BOX_SPRITE "advancements/title_box", HEIGHT 26, BOX_X 0, BOX_WIDTH 200,
	// FRAME_WIDTH 26, ICON_X 8, ICON_Y 5, ICON_WIDTH 26, TITLE_X 32, TITLE_PADDING_TOP 9, TITLE_MAX_WIDTH 163, TITLE_MIN_WIDTH 80.

	// inner window in pose-local coords is (0,0)-(234,113) (AT:138). FMCGuiList has no scissor: drop ops fully outside it.
	bool MCOutsideWindow(double X0, double Y0, double X1, double Y1) { return X1 <= 0 || Y1 <= 0 || X0 >= 234 || Y0 >= 113; }

	// Mth.floor (AT:90-91, 141-142, 160, 162-163; AW:61-62, 202)
	int32 MCFloorD(double V) { return FMath::FloorToInt(V); }

	// horizontalLine(x0, x1, y, col): swap, fill(x0, y, x1 + 1, y + 1, col) (GG:194-201)
	void MCHLine(FMCGuiList& L, int32 X0, int32 X1, int32 Y, int32 Col)
	{
		if (X1 < X0) Swap(X0, X1); // GG:195-198
		if (MCOutsideWindow(X0, Y, X1 + 1.0, Y + 1.0)) return; // no scissor: cut fully-outside lines
		L.Fill(X0, Y, X1 + 1, Y + 1, Col); // GG:200
	}

	// verticalLine(x, y0, y1, col): swap, fill(x, y0 + 1, x + 1, y1, col) (GG:204-210)
	void MCVLine(FMCGuiList& L, int32 X, int32 Y0, int32 Y1, int32 Col)
	{
		if (Y1 < Y0) Swap(Y0, Y1); // GG:205-208
		if (MCOutsideWindow(X, Y0 + 1.0, X + 1.0, Y1)) return; // no scissor: cut fully-outside lines
		L.Fill(X, Y0 + 1, X + 1, Y1, Col); // GG:209
	}

	// AdvancementTabType order ABOVE, BELOW, LEFT, RIGHT with max 8, 8, 5, 5 (ATT:9-68); create() walks the values,
	// index < max picks the type, else index -= max (AT:185-191). Kind 0..3, Idx the in-type index.
	void MCTypeInfo(int32 ScreenIndex, int32& Kind, int32& Idx)
	{
		Idx = ScreenIndex;
		Kind = 3; // past max 26 create() returns null (AT:193), so a stored tab never reaches it; RIGHT is the harmless fallback
		for (int32 T = 0; T < 4; ++T)
		{
			const int32 Max = T < 2 ? 8 : 5; // ABOVE/BELOW max 8 (ATT:22, 37), LEFT/RIGHT max 5 (ATT:52, 67)
			if (Idx < Max) { Kind = T; return; }
			Idx -= Max; // AT:190
		}
	}

	// width/height: ABOVE/BELOW 28x32 (ATT:20-22, 35-37), LEFT/RIGHT 32x28 (ATT:50-52, 65-67)
	void MCTypeSize(int32 Kind, int32& W, int32& H) { W = Kind < 2 ? 28 : 32; H = Kind < 2 ? 32 : 28; }

	// getX: ABOVE/BELOW (width + 4) * index, LEFT -width + 4, RIGHT 248 (ATT:136-143)
	int32 MCTypeGetX(int32 Kind, int32 W, int32 Idx)
	{
		switch (Kind)
		{
		case 0: case 1: return (W + 4) * Idx; // ATT:138-139
		case 2: return -W + 4;                // ATT:140
		default: return 248;                  // ATT:141
		}
	}

	// getY: ABOVE -height + 4, BELOW 136, LEFT/RIGHT height * index (ATT:145-152)
	int32 MCTypeGetY(int32 Kind, int32 H, int32 Idx)
	{
		switch (Kind)
		{
		case 0: return -H + 4;  // ATT:147
		case 1: return 136;     // ATT:148
		default: return H * Idx; // ATT:149-150
		}
	}

	// Tab sprite names (ATT:9-68): first/middle/last by index (ATT:101-107), selected vs unselected set (ATT:102-106 -> ATT:99)
	FString MCTypeSprite(int32 Kind, bool bSelected, int32 Idx, int32 Max)
	{
		const TCHAR* Part[3];
		switch (Kind)
		{
		case 0: Part[0] = TEXT("tab_above_left"); Part[1] = TEXT("tab_above_middle"); Part[2] = TEXT("tab_above_right"); break;      // ATT:11-18
		case 1: Part[0] = TEXT("tab_below_left"); Part[1] = TEXT("tab_below_middle"); Part[2] = TEXT("tab_below_right"); break;      // ATT:26-37
		case 2: Part[0] = TEXT("tab_left_top"); Part[1] = TEXT("tab_left_middle"); Part[2] = TEXT("tab_left_bottom"); break;        // ATT:41-48
		default: Part[0] = TEXT("tab_right_top"); Part[1] = TEXT("tab_right_middle"); Part[2] = TEXT("tab_right_bottom"); break;    // ATT:56-63
		}
		const TCHAR* Suf = Idx == 0 ? Part[0] : (Idx == Max - 1 ? Part[2] : Part[1]); // ATT:101-107
		const TCHAR* Sel = bSelected ? TEXT("_selected") : TEXT("");                   // ATT:99, 11-18 selected/unselected pairs
		return FString::Printf(TEXT("advancements/%s%s"), Suf, Sel);
	}

	// frameSprite(type) (AWT:36-43): task/challenge/goal frame, obtained or unobtained (AWT:7-18). Obtained = 0.
	FString MCFrameSprite(bool bObtained, int32 Type)
	{
		const TCHAR* Kind = Type == 1 ? TEXT("challenge") : (Type == 2 ? TEXT("goal") : TEXT("task")); // ATy:14-16; out of range maps to TASK upstream (MCAdvancements.h:23)
		return FString::Printf(TEXT("advancements/%s_frame_%s"), Kind, bObtained ? TEXT("obtained") : TEXT("unobtained"));
	}

	// boxSprite (AWT:7-18): box_obtained / box_unobtained. Obtained = 0.
	FString MCBoxSprite(bool bObtained) { return FString(TEXT("advancements/box_")) + (bObtained ? TEXT("obtained") : TEXT("unobtained")); }

	// addWidget bounds accumulation: x0 = widget x, x1 = x0 + 28, y0 = widget y, y1 = y0 + 27, min/max over all widgets
	// (AT:32-35 Integer.MAX_VALUE/MIN_VALUE seeds, AT:221-235). Widget x/y are already floored ints stored as float (AW:61-62).
	void MCTabBounds(const FMCAdvTab& Tab, int32& MinX, int32& MaxX, int32& MinY, int32& MaxY)
	{
		MinX = TNumericLimits<int32>::Max(); MaxX = TNumericLimits<int32>::Min(); // AT:32-35 Integer.MAX_VALUE/MIN_VALUE
		MinY = TNumericLimits<int32>::Max(); MaxY = TNumericLimits<int32>::Min(); // AT:33-35
		for (const FMCAdvNode& N : Tab.Nodes)
		{
			const int32 X0 = (int32)N.X, X1 = X0 + 28, Y0 = (int32)N.Y, Y1 = Y0 + 27; // AT:223-226
			MinX = FMath::Min(MinX, X0); MaxX = FMath::Max(MaxX, X1); // AT:227-228
			MinY = FMath::Min(MinY, Y0); MaxY = FMath::Max(MaxY, Y1); // AT:229-230
		}
	}

	// scroll (AT:196-204): clamped per axis only when the tab can scroll that way (canScroll* AT:206-212)
	void MCTabScroll(FMCAdvTab& Tab, double DX, double DY)
	{
		int32 MinX, MaxX, MinY, MaxY;
		MCTabBounds(Tab, MinX, MaxX, MinY, MaxY);
		if (MaxX - MinX > 234) Tab.ScrollX = FMath::Clamp(Tab.ScrollX + DX, -(double)(MaxX - 234), 0.0); // AT:197-199
		if (MaxY - MinY > 113) Tab.ScrollY = FMath::Clamp(Tab.ScrollY + DY, -(double)(MaxY - 113), 0.0); // AT:201-203
	}

	TArray<FMCRichText> MCAdvSplit(const FMCRichText& Src, int32 MaxW) { TArray<FMCRichText> Lines; if (MCTextString(Src).Len()) MCGui_Split(Src, MaxW, Lines); return Lines; } // font.split (AW:60), StringSplitter.splitLines (AW:105); no text = no line

	// findOptimalLines (AW:99-118): try TEST_SPLIT_OFFSETS {0, 10, -10, 25, -25} (AW:42, 104) at preferredWidth - margin,
	// first split within distance 10 of preferredWidth wins (AW:106-109), else the closest (AW:111-117).
	TArray<FMCRichText> MCFindOptimalLines(const FMCRichText& Input, int32 PreferredWidth)
	{
		static const int32 TestSplitOffsets[5] = { 0, 10, -10, 25, -25 }; // AW:42
		TArray<FMCRichText> BestSplit; // AW:101 bestSplit = null -> empty here
		float BestDistance = TNumericLimits<float>::Max(); // AW:102 Float.MAX_VALUE
		for (int32 M = 0; M < 5; ++M)
		{
			const TArray<FMCRichText> TestSplit = MCAdvSplit(Input, PreferredWidth - TestSplitOffsets[M]); // AW:105
			float MaxW = 0; // getMaxWidth: StringSplitter.stringWidth, not rounded; orElse 0 (AW:95-97)
			for (const FMCRichText& Line : TestSplit) MaxW = FMath::Max(MaxW, MCGui_WidthF(Line));
			const float Distance = FMath::Abs(MaxW - (float)PreferredWidth); // AW:106 Math.abs(getMaxWidth - preferredWidth)
			if (Distance <= 10.0F) return TestSplit; // AW:107-109
			if (Distance < BestDistance) { BestDistance = Distance; BestSplit = TestSplit; } // AW:111-114
		}
		return BestSplit; // AW:117
	}

	// extractMultilineText (AW:285-291): each line at (x, y + i * 9), text default dropShadow true (GG:285-287)
	void MCDrawMultiline(FMCGuiList& L, const TArray<FMCRichText>& Lines, int32 X, int32 Y, int32 Color)
	{
		for (int32 I = 0; I < Lines.Num(); ++I) L.String(Lines[I], X, Y + I * 9, Color); // AW:288-290
	}

	// isMouseOver (AW:293-303): visible when !hidden or done; rect [x0, x0 + 26] x [y0, y0 + 26] inclusive (AW:295-299)
	bool MCWidgetIsMouseOver(const FMCAdvNode& N, int32 ISX, int32 ISY, int32 MouseX, int32 MouseY)
	{
		if (N.bHidden && !N.bDone) return false; // AW:294, 301
		const int32 X0 = ISX + (int32)N.X, X1 = X0 + 26, Y0 = ISY + (int32)N.Y, Y1 = Y0 + 26; // AW:295-298
		return MouseX >= X0 && MouseX <= X1 && MouseY >= Y0 && MouseY <= Y1; // AW:299
	}

	// extractConnectivity recursion from the root widget (AW:128-155), children in insertion order (AW:152-154, AT:232-234).
	// StartIndex < 0 (tab root not among nodes): recurse from every node whose parent is absent (AT:305-315 parent stays null).
	void MCDrawConnectivity(FMCGuiList& L, const FMCAdvTab& Tab, const TMap<FString, int32>& IdToIndex, int32 StartIndex, int32 ISX, int32 ISY, bool bBackground)
	{
		if (StartIndex < 0)
		{
			for (int32 I = 0; I < Tab.Nodes.Num(); ++I)
			{
				const FMCAdvNode& N = Tab.Nodes[I];
				if (!N.Parent.IsEmpty() && IdToIndex.Contains(N.Parent)) continue; // attached under another node, not a recursion start
				MCDrawConnectivity(L, Tab, IdToIndex, I, ISX, ISY, bBackground);
			}
			return;
		}
		const FMCAdvNode& N = Tab.Nodes[StartIndex];
		if (!N.Parent.IsEmpty())
		{
			if (const int32* P = IdToIndex.Find(N.Parent)) // parent widget present (AT:309-312)
			{
				const FMCAdvNode& Par = Tab.Nodes[*P];
				const int32 DepX = ISX + (int32)Par.X + 13;       // AW:130 xo + parent.x + 13
				const int32 SplitX = ISX + (int32)Par.X + 26 + 4; // AW:131 xo + parent.x + 26 + 4
				const int32 DepY = ISY + (int32)Par.Y + 13;       // AW:132
				const int32 MyX = ISX + (int32)N.X + 13;          // AW:133
				const int32 MyY = ISY + (int32)N.Y + 13;          // AW:134
				const int32 Col = bBackground ? -16777216 : -1;   // AW:135
				if (bBackground) // AW:136-145
				{
					MCHLine(L, SplitX, DepX, DepY - 1, Col);   // AW:137
					MCHLine(L, SplitX + 1, DepX, DepY, Col);    // AW:138
					MCHLine(L, SplitX, DepX, DepY + 1, Col);    // AW:139
					MCHLine(L, MyX, SplitX - 1, MyY - 1, Col);  // AW:140
					MCHLine(L, MyX, SplitX - 1, MyY, Col);      // AW:141
					MCHLine(L, MyX, SplitX - 1, MyY + 1, Col);  // AW:142
					MCVLine(L, SplitX - 1, MyY, DepY, Col);     // AW:143
					MCVLine(L, SplitX + 1, MyY, DepY, Col);     // AW:144
				}
				else // AW:146-149
				{
					MCHLine(L, SplitX, DepX, DepY, Col); // AW:146
					MCHLine(L, MyX, SplitX, MyY, Col);   // AW:147
					MCVLine(L, SplitX, MyY, DepY, Col);  // AW:148
				}
			}
		}
		for (int32 I = 0; I < Tab.Nodes.Num(); ++I) // AW:152-154
			if (Tab.Nodes[I].Parent == N.Id)
				MCDrawConnectivity(L, Tab, IdToIndex, I, ISX, ISY, bBackground);
	}

	// extractRenderState recursion (AW:157-174): frame sprite + icon when visible, then children.
	void MCDrawWidgets(FMCGuiList& L, const FMCAdvTab& Tab, const TMap<FString, int32>& IdToIndex, int32 StartIndex, int32 ISX, int32 ISY)
	{
		if (StartIndex < 0)
		{
			for (int32 I = 0; I < Tab.Nodes.Num(); ++I)
			{
				const FMCAdvNode& N = Tab.Nodes[I];
				if (!N.Parent.IsEmpty() && IdToIndex.Contains(N.Parent)) continue;
				MCDrawWidgets(L, Tab, IdToIndex, I, ISX, ISY);
			}
			return;
		}
		const FMCAdvNode& N = Tab.Nodes[StartIndex];
		if (!N.bHidden || N.bDone) // AW:158 !hidden || progress done
		{
			const bool bObtained = N.Percent >= 1.0F; // amount >= 1.0F -> OBTAINED frame (AW:159-165)
			const int32 FX = ISX + (int32)N.X, FY = ISY + (int32)N.Y;
			if (!MCOutsideWindow(FX + 3.0, FY, FX + 29.0, FY + 26.0)) // AW:167 blitSprite at (xo + x + 3, yo + y, 26, 26), cut fully-outside
				L.Sprite(MCFrameSprite(bObtained, N.Type), FX + 3, FY, 26, 26);
			if (!MCOutsideWindow(FX + 8.0, FY + 5.0, FX + 24.0, FY + 21.0)) // AW:168 fakeItem at (xo + x + 8, yo + y + 5), 16x16 (MCGuiOps.h:39)
				L.Item(N.IconItem, FX + 8, FY + 5);
		}
		for (int32 I = 0; I < Tab.Nodes.Num(); ++I) // AW:171-173
			if (Tab.Nodes[I].Parent == N.Id)
				MCDrawWidgets(L, Tab, IdToIndex, I, ISX, ISY);
	}

	// extractContents (AT:137-157) at (WindowLeft, WindowTop) = (leftPos + 9, topPos + 18) (AS:204).
	void MCDrawContents(FMCGuiList& L, const FMCAdvTab& Tab, int32 WindowLeft, int32 WindowTop)
	{
		const double SaveOX = L.OX, SaveOY = L.OY; // pose pushMatrix (AT:139)
		L.OX = WindowLeft; L.OY = WindowTop;       // pose().translate(windowLeft, windowTop) (AT:140)
		L.Clip(0, 0, 234, 113); // enableScissor (AT:138)
		const int32 ISX = MCFloorD(Tab.ScrollX);   // Mth.floor(scrollX) (AT:141)
		const int32 ISY = MCFloorD(Tab.ScrollY);   // Mth.floor(scrollY) (AT:142)
		const int32 Left = ISX % 16, Top = ISY % 16; // intScrollX % 16, intScrollY % 16, Java % truncates like C++ (AT:143-144)

		// Tiled background, x -1..15, y -1..8, 16x16 tiles of the tab background texture at u=v=0 (AT:146-150);
		for (int32 X = -1; X <= 15; ++X)
			for (int32 Y = -1; Y <= 8; ++Y)
			{
				const double TX = Left + 16.0 * X, TY = Top + 16.0 * Y; // AT:148 left + 16 * x, top + 16 * y
				const double X0 = FMath::Max(TX, 0.0), Y0 = FMath::Max(TY, 0.0);
				const double X1 = FMath::Min(TX + 16.0, 234.0), Y1 = FMath::Min(TY + 16.0, 113.0);
				if (X1 > X0 && Y1 > Y0)
					L.Texture(Tab.Background, X0, Y0, X0 - TX, Y0 - TY, X1 - X0, Y1 - Y0, 16, 16); // AT:148 blit(bg, x, y, 0, 0, 16, 16, 16, 16)
			}

		TMap<FString, int32> IdToIndex;
		for (int32 I = 0; I < Tab.Nodes.Num(); ++I) IdToIndex.Add(Tab.Nodes[I].Id, I); // widgets keyed by holder (AT:29, 222)
		int32 RootIndex = INDEX_NONE;
		if (const int32* P = IdToIndex.Find(Tab.Root)) RootIndex = *P; // this.root (AT:28, 152)
		MCDrawConnectivity(L, Tab, IdToIndex, RootIndex, ISX, ISY, true);  // AT:152 background pass
		MCDrawConnectivity(L, Tab, IdToIndex, RootIndex, ISX, ISY, false); // AT:153 foreground pass
		MCDrawWidgets(L, Tab, IdToIndex, RootIndex, ISX, ISY);             // AT:154

		L.Unclip(); L.OX = SaveOX; L.OY = SaveOY; // AT:155-156
	}

	// extractTab (AT:112-123) + AdvancementTabType.extractRenderState (ATT:98-110). Q455: AT:116-122 an unselected tab under the mouse
	// asks the hand; the left/top tests are strict (mouseX > tabX, mouseY > tabY) exactly as Java writes them.
	void MCDrawTab(FMCGuiList& L, const FMCAdvTab& Tab, int32 ScreenIndex, int32 Xo, int32 Yo, bool bSelected, int32 MouseX, int32 MouseY)
	{
		int32 Kind, Idx;
		MCTypeInfo(ScreenIndex, Kind, Idx); // AT:185-191 type assignment
		int32 W, H;
		MCTypeSize(Kind, W, H);
		const int32 TabX = Xo + MCTypeGetX(Kind, W, Idx); // AT:113
		const int32 TabY = Yo + MCTypeGetY(Kind, H, Idx); // AT:114
		const int32 Max = Kind < 2 ? 8 : 5; // ATT:22, 37, 52, 67 for the last-index test (ATT:103)
		L.Sprite(MCTypeSprite(Kind, bSelected, Idx, Max), TabX, TabY, W, H); // ATT:109 blitSprite(sprite, tabX, tabY, width, height)
		if (!bSelected && MouseX > TabX && MouseY > TabY && MouseX < TabX + W && MouseY < TabY + H)
			MCGui_RequestCursor(EMCCursor::PointingHand); // AT:116-121 the hovered unselected tab asks POINTING_HAND
	}

	// extractIcon (AT:125-127) + AdvancementTabType.extractIcon (ATT:112-134): fakeItem at tab position plus per-type offset.
	void MCDrawTabIcon(FMCGuiList& L, const FMCAdvTab& Tab, int32 ScreenIndex, int32 Xo, int32 Yo)
	{
		int32 Kind, Idx;
		MCTypeInfo(ScreenIndex, Kind, Idx);
		int32 W, H;
		MCTypeSize(Kind, W, H);
		int32 X = Xo + MCTypeGetX(Kind, W, Idx); // ATT:113
		int32 Y = Yo + MCTypeGetY(Kind, H, Idx); // ATT:114
		switch (Kind) // ATT:115-131
		{
		case 0: X += 6; Y += 9; break;  // ABOVE
		case 1: X += 6; Y += 6; break;  // BELOW
		case 2: X += 10; Y += 5; break; // LEFT
		default: X += 6; Y += 5; break; // RIGHT
		}
		L.Item(Tab.IconItem, X, Y); // ATT:133 fakeItem(icon, x, y)
	}

	// extractHover (AW:188-283). ScreenXo/ScreenYo = leftPos/topPos passed by extractTooltips (AT:164, AS:228);
	// ScreenW = screen.width (AT:164). Poses already translated by MCDrawTooltips.
	void MCDrawHover(FMCGuiList& L, const FMCAdvTab& Tab, int32 Index, int32 ScreenXo, int32 ScreenYo, int32 ScreenW)
	{
		const FMCAdvNode& N = Tab.Nodes[Index];
		const int32 ISX = MCFloorD(Tab.ScrollX), ISY = MCFloorD(Tab.ScrollY); // AT:162-163 intScrollX/Y handed to extractHover
		// Widget constructor (AW:56-77), recomputed here from the stored node:
		const TArray<FMCRichText> TitleLines = MCAdvSplit(N.Title, 163); // font.split(display.title(), 163) (AW:60, TITLE_MAX_WIDTH AW:40)
		int32 TitleWidth = 0; // max title line width, orElse 0 (AW:63)
		for (const FMCRichText& Line : TitleLines) TitleWidth = FMath::Max(TitleWidth, L.WidthOf(Line));
		TitleWidth = FMath::Max(TitleWidth, 80); // Math.max(..., 80) TITLE_MIN_WIDTH (AW:41, 63)
		// getMaxProgressWidth (AW:84-93): requirements <= 1 -> 0, else font.width("advancements.progress", n, n) + 8.
		// The node stores no requirement count; ProgressText "" = null which happens exactly when requirements <= 1 or no
		// progress (AP:128-140), so the m of the stored "n/m" gives the "m/m" fake (AW:91).
		const int32 MaxProgressWidth = N.ProgressText.IsEmpty() ? 0 : L.WidthOf(MCPlainText(N.ProgressText.RightChop(N.ProgressText.Find(TEXT("/")) + 1) + N.ProgressText.RightChop(FMath::Max(0, N.ProgressText.Find(TEXT("/")))))) + 8; // AW:86-87, 92
		int32 LongestDescLine = 29 + TitleWidth + MaxProgressWidth; // AW:65
		// mergeStyles(display.description(), Style.EMPTY.withColor(type chat color)) (AW:66-69): run colour wins, else the
		// type colour — TASK/GOAL GREEN 5635925, CHALLENGE DARK_PURPLE 11141290 (ATy:14-16; TextColor.java:20-35).
		FMCRichText Desc = N.Description;
		const int32 TypeColor = N.Type == 1 ? 11141290 : 5635925;
		for (FMCTextRun& R : Desc) if (!R.bHasColor) { R.bHasColor = true; R.Color = TypeColor; }
		const TArray<FMCRichText> DescLines = MCFindOptimalLines(Desc, LongestDescLine); // AW:66-69, 99-118
		for (const FMCRichText& Line : DescLines) LongestDescLine = FMath::Max(LongestDescLine, L.WidthOf(Line)); // AW:71-73
		const int32 Width = LongestDescLine + 3 + 5; // AW:75 longestDescLine + TITLE_PADDING_RIGHT 5 + 3 (AW:35-36)
		const int32 TitleBarHeight = 9 * TitleLines.Num() + 9 + 8; // AW:192
		const int32 TitleTop = ISY + (int32)N.Y + (26 - TitleBarHeight) / 2; // AW:193, HEIGHT 26 (AW:28), int division truncates
		const int32 TitleBarBottom = TitleTop + TitleBarHeight; // AW:194
		const int32 DescTextHeight = DescLines.Num() * 9; // AW:195
		const int32 DescHeight = 6 + DescTextHeight; // AW:196
		const bool bLeftSide = ScreenXo + ISX + (int32)N.X + Width + 26 >= ScreenW; // AW:197 screenxo + xo + x + width + 26 >= screenWidth
		const int32 ProgressWidth = N.ProgressText.IsEmpty() ? 0 : L.WidthOf(MCPlainText(N.ProgressText)); // AW:198-199 progressText null -> 0
		const bool bTopSide = TitleBarBottom + DescHeight >= 113; // AW:200
		const float Amount = N.Percent; // AW:201 progress null -> 0.0F, Percent defaults 0
		int32 FirstHalfWidth = MCFloorD(Amount * Width); // Mth.floor(amount * AW:202
		int32 FirstHalf, SecondHalf, IconFrame; // 0 = OBTAINED, 1 = UNOBTAINED (AWT:7-18)
		if (Amount >= 1.0F) { FirstHalfWidth = Width / 2; FirstHalf = 0; SecondHalf = 0; IconFrame = 0; }       // AW:206-210, int division
		else if (FirstHalfWidth < 2) { FirstHalfWidth = Width / 2; FirstHalf = 1; SecondHalf = 1; IconFrame = 1; } // AW:211-215
		else if (FirstHalfWidth > Width - 2) { FirstHalfWidth = Width / 2; FirstHalf = 0; SecondHalf = 0; IconFrame = 1; } // AW:216-220
		else { FirstHalf = 0; SecondHalf = 1; IconFrame = 1; } // AW:221-225
		const int32 SecondBarWidth = Width - FirstHalfWidth; // AW:227
		const int32 TitleLeft = bLeftSide ? ISX + (int32)N.X - Width + 26 + 6 : ISX + (int32)N.X; // AW:228-233
		const int32 BackgroundHeight = TitleBarHeight + DescHeight; // AW:235
		if (!DescLines.IsEmpty()) // AW:236 !
		{
			if (bTopSide) L.Sprite(TEXT("advancements/title_box"), TitleLeft, TitleBarBottom - BackgroundHeight, Width, BackgroundHeight); // AW:237-238
			else L.Sprite(TEXT("advancements/title_box"), TitleLeft, TitleTop, Width, BackgroundHeight); // AW:239-241
		}
		if (FirstHalf != SecondHalf) // AW:244-257 box split between obtained/unobtained halves of the 200 x titleBarHeight sprite
		{
			L.SpriteRegion(MCBoxSprite(FirstHalf == 0), 200, TitleBarHeight, 0, 0, TitleLeft, TitleTop, FirstHalfWidth, TitleBarHeight); // AW:245 BOX_WIDTH 200 (AW:30)
			L.SpriteRegion(MCBoxSprite(SecondHalf == 0), 200, TitleBarHeight, 200 - SecondBarWidth, 0, TitleLeft + FirstHalfWidth, TitleTop, SecondBarWidth, TitleBarHeight); // AW:246-257
		}
		else
			L.Sprite(MCBoxSprite(FirstHalf == 0), TitleLeft, TitleTop, Width, TitleBarHeight); // AW:258-260
		L.Sprite(MCFrameSprite(IconFrame == 0, N.Type), ISX + (int32)N.X + 3, ISY + (int32)N.Y, 26, 26); // AW:262
		const int32 DescLeft = TitleLeft + 5; // AW:263 titleLeft + TITLE_PADDING_RIGHT? source says + 5 (AW:263)
		if (bLeftSide) // AW:264-268
		{
			MCDrawMultiline(L, TitleLines, DescLeft, TitleTop + 9, -1); // AW:265, TITLE_PADDING_TOP 9 (AW:38)
			if (!N.ProgressText.IsEmpty()) L.String(MCPlainText(N.ProgressText), ISX + (int32)N.X - ProgressWidth, TitleTop + 9, -1); // AW:266-268
		}
		else // AW:269-274
		{
			MCDrawMultiline(L, TitleLines, ISX + (int32)N.X + 32, TitleTop + 9, -1); // AW:270 TITLE_X 32 (AW:37)
			if (!N.ProgressText.IsEmpty()) L.String(MCPlainText(N.ProgressText), ISX + (int32)N.X + Width - ProgressWidth - 5, TitleTop + 9, -1); // AW:271-273
		}
		if (bTopSide) MCDrawMultiline(L, DescLines, DescLeft, TitleTop - DescTextHeight + 1, -16711936); // AW:276-277
		else MCDrawMultiline(L, DescLines, DescLeft, TitleBarBottom, -16711936); // AW:278-280
		L.Item(N.IconItem, ISX + (int32)N.X + 8, ISY + (int32)N.Y + 5); // AW:282 fakeItem(icon, xo + x + ICON_X, yo + y + ICON_Y)
	}
}

// mouseClicked left-button tab loop (AS:114-124): xo/yo recomputed (AS:115-116), first tab under the mouse selected.
static int32 MCAdvTabAt(const TArray<FMCAdvTab>& Tabs, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	const int32 Xo = (GuiW - 252) / 2, Yo = (GuiH - 140) / 2; // AS:115-116 (width - 252) / 2, (height - 140) / 2
	for (int32 I = 0; I < Tabs.Num(); ++I)
	{
		int32 Kind, Idx;
		MCTypeInfo(I, Kind, Idx);
		int32 W, H;
		MCTypeSize(Kind, W, H);
		const int32 X = Xo + MCTypeGetX(Kind, W, Idx), Y = Yo + MCTypeGetY(Kind, H, Idx); // ATT:155-156
		if (MouseX > X && MouseX < X + W && MouseY > Y && MouseY < Y + H) return I; // ATT:157 strict inequalities; AS:119-121 break
	}
	return -1; // no tab hit
}

int32 FMCAdvancementScreen::HitTab(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	// mouseClicked (AS:113-127): the tab loop runs first (AS:114-124), then super.mouseClicked dispatches the footer
	// Done button (AbstractWidget.mouseClicked AW:122-137); its onClick is onClose (AS:76, 89-91), flagged here so
	// FMCHud::Draw can run the same close sequence as the controller's Escape path (MCUnrealPlayerController.cpp:1543-1548).
	const int32 BX = (int32)(0.5 * (GuiW - 200)), BY = GuiH - 33 + (int32)(0.5 * (33 - 20)); // Button.builder(GUI_DONE).width(200) (AS:76) centred in the 33-high footer (HeaderAndFooterLayout.java:11,22,34,111-114; FrameLayout.java:113-115; height 20 = DEFAULT_HEIGHT, MCWidgets.h:39)
	if (MouseX >= BX && MouseY >= BY && MouseX < BX + 200 && MouseY < BY + 20) bClosed = true; // areCoordinatesInRectangle (AW:321-323), left button only (the controller filters, MCUnrealPlayerController.cpp:1666)
	return MCAdvTabAt(Tabs, GuiW, GuiH, MouseX, MouseY); // AS:115-123
}

void FMCAdvancementScreen::Drag(double DX, double DY)
{
	// mouseDragged: the first event only marks the drag start (AS:171-175 isScrolling), then only the selected tab scrolls (AS:173-175)
	if (!bScrolling) { bScrolling = true; return; } // AS:171-172
	if (Selected < 0 || Selected >= Tabs.Num()) return; // selectedTab null check (AS:173)
	MCTabScroll(Tabs[Selected], DX, DY); // AS:174 selectedTab.scroll(dx, dy)
}

void FMCAdvancementScreen::Wheel(double ScrollX, double ScrollY)
{
	if (Selected < 0 || Selected >= Tabs.Num()) return; // selectedTab null check (AS:188)
	MCTabScroll(Tabs[Selected], -ScrollX * 16.0, ScrollY * 16.0); // AS:189 scroll(-scrollX * 16.0, scrollY * 16.0)
}

void FMCAdvancementScreen::Tick(int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	// tick() (AS:103-110): selectedTab.tick(mouseX - leftPos - 9, mouseY - topPos - 18) with leftPos/topPos from repositionElements (AS:83-84)
	if (Selected < 0 || Selected >= Tabs.Num()) return; // selectedTab null (AS:105)
	const FMCAdvTab& Tab = Tabs[Selected];
	const int32 RelX = MouseX - (GuiW - 252) / 2 - 9, RelY = MouseY - (GuiH - 140) / 2 - 18; // AS:108
	bool bHovering = false;
	if (RelX > 0 && RelX < 234 && RelY > 0 && RelY < 113) // AT:89 inner-window test
	{
		const int32 ISX = MCFloorD(Tab.ScrollX), ISY = MCFloorD(Tab.ScrollY); // AT:90-91
		for (int32 I = 0; I < Tab.Nodes.Num(); ++I) // AT:93-99 first widget under the mouse
			if (MCWidgetIsMouseOver(Tab.Nodes[I], ISX, ISY, RelX, RelY)) { bHovering = true; Hovered = I; break; }
	}
	if (bHovering) Fade = FMath::Clamp(Fade + 0.06F, 0.0F, 0.3F);         // AT:102-103
	else { Fade = FMath::Clamp(Fade - 0.12F, 0.0F, 1.0F); Hovered = -1; } // AT:104-108 fade down, hovered cleared
}

void FMCAdvancementScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 MouseX, int32 MouseY)
{
	const int32 Left = (GuiW - 252) / 2; // repositionElements leftPos (AS:83)
	const int32 Top = (GuiH - 140) / 2;  // repositionElements topPos (AS:84)
	FMCAdvTab* Tab = Selected >= 0 && Selected < Tabs.Num() ? &Tabs[Selected] : nullptr; // selectedTab (AS:50)

	// Layout widgets draw first: super.extractRenderState (AS:146) renders the renderables added in init — the title
	// header (AS:65) and the Done button (AS:76) — before the nextStratum/inside/window strata below.
	// addTitleHeader (AS:65 -> HeaderAndFooterLayout.java:130-132): a StringWidget of height 9 (StringWidget.java:15)
	// centred in the 33px header frame (HeaderAndFooterLayout.java:11,22,33,107-110; FrameLayout.java:113-115),
	// y = (int)(0.5 * (33 - 9)) = 12; TITLE = translatable("gui.advancements") (AS:43).
	const FMCRichText TitleHeader = MCPlainText(MCLang(TEXT("gui.advancements")));
	L.String(TitleHeader, (int32)(0.5 * (GuiW - L.WidthOf(TitleHeader))), 12, -1); // alignInDimension x, int truncation (FrameLayout.java:113-115)
	// Done button (AS:76): Button.builder(GUI_DONE, onClose).width(200), centred in the 33-high footer
	// (HeaderAndFooterLayout.java:34,111-114; FrameLayout.java:113-115; height 20 = DEFAULT_HEIGHT, MCWidgets.h:39),
	// same rectangle and placement as the stats screen's (MCStatsScreen.cpp Done button).
	FMCButton Done;
	Done.X = (int32)(0.5 * (GuiW - 200));
	Done.Y = GuiH - 33 + (int32)(0.5 * (33 - 20));
	Done.W = 200;
	Done.H = 20;
	Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // CommonComponents.GUI_DONE
	Done.Draw(L, MouseX, MouseY, 0.0); // NowMs only drives the scrolling label (MCWidgets.cpp:44); this Draw has no time source and "Done" never overflows 200px

	// extractRenderState order (AS:145-162): extractInside, extractWindow, cursor, extractTooltips. FMCGuiList has no
	// strata or cursor ops; nextStratum (AS:147, 149) and requestCursor (AS:151-159) drop out.
	// extractInside (AS:196-206)
	if (!Tab)
	{
		L.Fill(Left + 9, Top + 18, Left + 9 + 234, Top + 18 + 113, -16777216); // AS:199 inner-window fill
		const FMCRichText Empty = MCPlainText(MCLang(TEXT("advancements.empty")));   // NO_ADVANCEMENTS_LABEL (AS:42)
		const FMCRichText Sad = MCPlainText(MCLang(TEXT("advancements.sad_label"))); // VERY_SAD_LABEL (AS:41)
		L.Centered(Empty, Left + 9 + 117, Top + 18 + 56 - 9 / 2, -1); // AS:200-201 midX, 9 /
		L.Centered(Sad, Left + 9 + 117, Top + 18 + 113 - 9, -1);      // AS:202
	}
	else
	{
		if (!Tab->bCentered) // centerIfNeeded (AT:129-135), run per tab when tabs are (re)built (AS:269-271)
		{
			int32 MinX, MaxX, MinY, MaxY;
			MCTabBounds(*Tab, MinX, MaxX, MinY, MaxY);
			Tab->ScrollX = 117 - (MaxX + MinX) / 2; // AT:131, int division truncates
			Tab->ScrollY = 56 - (MaxY + MinY) / 2;  // AT:132
			Tab->bCentered = true;                  // AT:133
		}
		MCDrawContents(L, *Tab, Left + 9, Top + 18); // AS:204 tab.extractContents(graphics, leftPos + 9, topPos + 18)
	}

	// extractWindow (AS:208-221)
	L.Texture(TEXT("textures/gui/advancements/window.png"), Left, Top, 0, 0, 252, 140, 256, 256); // WINDOW_LOCATION (AS:25), blit u=v=0 252x140 from 256x256 (AS:209)
	if (Tabs.Num() > 1) // AS:210 tabs.size() > 1: tabs drawn in two separate loops
	{
		for (int32 I = 0; I < Tabs.Num(); ++I) MCDrawTab(L, Tabs[I], I, Left, Top, Tab == &Tabs[I], MouseX, MouseY); // AS:211-213 extractTab, selected flag
		for (int32 I = 0; I < Tabs.Num(); ++I) MCDrawTabIcon(L, Tabs[I], I, Left, Top);              // AS:215-217 extractIcon
	}
	// Window title: selected tab's title or "gui.advancements" (AS:43, 220), at (leftPos + 8, topPos + 6) (AS:32-33),
	// colour -12566464, shadow false (AS:220; GG:295-301).
	L.String(Tab ? Tab->Title : MCPlainText(MCLang(TEXT("gui.advancements"))), Left + 8, Top + 6, -12566464, false);

	// Q455: AS:151-158 while dragging (isScrolling :51, set at :172, cleared at :167/:182) over a selected tab the screen asks the resize
	// cursor for the axes that tab can scroll (canScrollHorizontally/Vertically AT:206-212 = bounds span > 234 / > 113, same MCTabBounds
	// the scroll clamp uses at :129-130); neither axis scrolls -> no request. It runs after extractWindow (:150), so it overrides the
	// hovered tab's hand (AT:121) while dragging.
	if (bScrolling && Tab)
	{
		int32 Q455MinX, Q455MaxX, Q455MinY, Q455MaxY;
		MCTabBounds(*Tab, Q455MinX, Q455MaxX, Q455MinY, Q455MaxY);
		const bool bQ455H = Q455MaxX - Q455MinX > 234, bQ455V = Q455MaxY - Q455MinY > 113; // AT:206-212
		if (bQ455H && bQ455V) MCGui_RequestCursor(EMCCursor::ResizeAll);      // AS:152-153
		else if (bQ455H) MCGui_RequestCursor(EMCCursor::ResizeEW);            // AS:154-155
		else if (bQ455V) MCGui_RequestCursor(EMCCursor::ResizeNS);            // AS:156-157
	}

	// Hover state (Fade, Hovered) is updated by Tick (AS:103-110), called per frame from the controller tick.

	// extractTooltips (AS:223-239): selected-tab tooltips inside pose translate(leftPos + 9, topPos + 18) (AS:225-229).
	if (Tab)
	{
		const double SaveOX = L.OX, SaveOY = L.OY; // AS:225 pushMatrix
		L.OX += Left + 9; L.OY += Top + 18;        // AS:226 translate(leftPos + 9, topPos + 18)
		L.Fill(0, 0, 234, 113, MCFloorD(Fade * 255.0) << 24); // AT:160 fade overlay, Mth.floor(fade * 255.0F) << 24
		if (Hovered >= 0) MCDrawHover(L, *Tab, Hovered, Left, Top, GuiW); // AT:161-165 extractHover(fade, leftPos, topPos, screen.width)
		L.OX = SaveOX; L.OY = SaveOY; // AS:229 popMatrix
	}

	// Tab-title tooltip over the hovered tab (AS:232-238): setTooltipForNextFrame(font, tab.getTitle(), mouseX, mouseY),
	// the plain setter -> one line, no extra space (MCTooltipBox.h:34); MCAdvTabAt is the isMouseOver test (ATT:157).
	if (Tabs.Num() > 1)
	{
		const int32 Hit = MCAdvTabAt(Tabs, GuiW, GuiH, MouseX, MouseY); // AS:234
		if (Hit >= 0) MCTooltip_Draw(L, GuiW, GuiH, MouseX, MouseY, TArray<FMCRichText>{ Tabs[Hit].Title }, FString(), 0); // AS:235
	}
}