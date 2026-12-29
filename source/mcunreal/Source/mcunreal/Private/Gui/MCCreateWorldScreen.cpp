// MCCreateWorldScreen.cpp — Q166: port of c264/net/minecraft/client/gui/screens/worldselection/CreateWorldScreen.java,
// WorldCreationUiState.java and SwitchGrid.java. Line cites are to CreateWorldScreen.java unless another file is named.
#include "Gui/MCCreateWorldScreen.h"
#include "Player/MCOptions.h" // MCOptions_WheelCycles
#include "Gui/MCWorldRepair.h" // MCRichArgs
#include "Gui/MCGuiDraw.h"                // MCGui_Width (Gui/MCGuiDraw.h:14)
#include "Gui/MCTooltip.h"                // MCLang (Gui/MCTooltip.h:28)
#include "Framework/Application/SlateApplication.h" // the Alt key
#include "HAL/PlatformApplicationMisc.h"  // EditBox clipboard ctrl+V/C (MCCommandBlockScreen.cpp:8 precedent)
#include "HAL/PlatformFileManager.h"      // FPlatformFileManager (MCMainMenu.cpp:55 precedent)
#include "HAL/PlatformFile.h"             // complete IPlatformFile: PlatformFileManager.h only forward-declares it (CoreFwd.h:29)
#include "Misc/Paths.h"                   // FPaths::Combine (MCMainMenu.cpp:52 precedent)

// Mth.roundToward(x, 2) (Mth.java), via MenuTabBar.java:52,59; both call sites pass x >= 0
static int32 MCRoundToward2(int32 X) { return ((X + 1) / 2) * 2; }

// Component.translatable(key, args): each %s takes the next argument in order (MCLangArgs verbatim, MCStatsScreen.cpp:13-23)
static FString MCLangArgs(const TCHAR* Key, const TArray<FString>& Args)
{
	FString S = MCLang(Key);
	for (const FString& A : Args)
	{
		const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (I == INDEX_NONE) break;
		S = S.Left(I) + A + S.RightChop(I + 2);
	}
	return S;
}

// String.trim (String.java): strip chars <= ' ' from both ends (WorldCreationUiState.java:103)
static FString MCTrim(const FString& S)
{
	int32 A = 0, B = S.Len();
	while (A < B && S[A] <= TEXT(' ')) ++A;
	while (B > A && S[B - 1] <= TEXT(' ')) --B;
	return S.Mid(A, B - A);
}

// String.hashCode: h = 31 * h + char, int32 wrap (WorldOptions.parseSeed NFE fallback, WorldOptions.java:84)
static int32 MCHashCode(const FString& S)
{
	uint32 H = 0;
	for (int32 I = 0; I < S.Len(); ++I) H = 31u * H + (uint16)S[I];
	return (int32)H;
}

// Long.parseLong: optional +/- sign then digits, no overflow past int64 (WorldOptions.java:79-83)
static bool MCParseSeedLong(const FString& S, int64& Out)
{
	int32 I = 0;
	bool bNeg = false;
	if (I < S.Len() && (S[I] == TEXT('-') || S[I] == TEXT('+'))) { bNeg = S[I] == TEXT('-'); ++I; }
	if (I >= S.Len()) return false;
	uint64 V = 0;
	for (; I < S.Len(); ++I)
	{
		if (S[I] < TEXT('0') || S[I] > TEXT('9')) return false;
		const uint64 D = (uint64)(S[I] - TEXT('0'));
		if (V > (UINT64_MAX - D) / 10) return false; // V * 10 + D overflows uint64 -> NumberFormatException
		V = V * 10 + D;
	}
	if (bNeg)
	{
		if (V > 9223372036854775808ULL) return false; // -9223372036854775808 fits, beyond does not
		Out = (int64)(~V + 1); // two's-complement negate; avoids UB at LLONG_MIN
	}
	else
	{
		if (V > 9223372036854775807ULL) return false;
		Out = (int64)V;
	}
	return true;
}

// WorldOptions.parseSeed (WorldOptions.java:75-86): trim; empty -> OptionalLong.empty (bOk = false);
// Long.parseLong; NumberFormatException -> trimmed.hashCode()
static void MCParseSeed(const FString& In, int64& Out, bool& bOk)
{
	const FString T = MCTrim(In);
	if (T.IsEmpty()) { Out = 0; bOk = false; return; }
	if (MCParseSeedLong(T, Out)) { bOk = true; return; }
	Out = MCHashCode(T);
	bOk = true;
}

// FileUtil.ILLEGAL_FILE_CHARACTERS (FileUtil.java:17)
static bool MCIsIllegalChar(TCHAR C)
{
	switch (C)
	{
	case TEXT('/'): case TEXT('\n'): case TEXT('\r'): case TEXT('\t'): case TEXT('\0'):
	case TEXT('\f'): case TEXT('`'): case TEXT('?'): case TEXT('*'): case TEXT('\\'):
	case TEXT('<'): case TEXT('>'): case TEXT('|'): case TEXT('"'): case TEXT(':'):
		return true;
	default: return false;
	}
}

// FileUtil.sanitizeName (FileUtil.java:23-29): each illegal char -> '_', then replaceAll("[./\"]", '_');
// '/' is already illegal, so only '.' and '"' need the second pass
static FString MCSanitizeName(const FString& In)
{
	FString R = In;
	for (int32 I = 0; I < R.Len(); ++I)
	{
		const TCHAR C = R[I];
		if (MCIsIllegalChar(C) || C == TEXT('.') || C == TEXT('"')) R[I] = TEXT('_');
	}
	return R;
}

// FileUtil.isPathPartPortable (FileUtil.java:83-85) against RESERVED_WINDOWS_FILENAMES (FileUtil.java:20),
// case-insensitive full match: ".*\." (ends in '.') or COM|CLOCK$|CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9],
// each followed by the optional tail (\..*)?: empty or dot-led, so COM1-9/LPT1-9 are exactly 4 chars
// (COM10 is portable since the digit is not in [1-9] and the tail rule does not apply to it)
static bool MCIsPathPartPortable(const FString& Name)
{
	if (Name.EndsWith(TEXT("."))) return false;
	const FString U = Name.ToUpper();
	if (U == TEXT("COM") || U == TEXT("CLOCK$") || U == TEXT("CON") || U == TEXT("PRN") || U == TEXT("AUX") || U == TEXT("NUL")) return false;
	const bool bCOMLPT = U.Len() >= 4 && (U.Left(3) == TEXT("COM") || U.Left(3) == TEXT("LPT")) && U[3] >= TEXT('1') && U[3] <= TEXT('9');
	if (!bCOMLPT) return true;
	if (U.Len() == 4 || U[4] == TEXT('.')) return false; // tail (\..*)? matches: empty or starts with '.'
	return true;
}

// COPY_COUNTER_PATTERN "(<name>.*) \((<count>\d*)\)" full match (FileUtil.java:18,37-42): greedy name, so the
// separator " (" is the LAST occurrence whose remainder is \d* followed by ')'. No match -> false.
static bool MCSplitCopyCounter(const FString& In, FString& OutBase, FString& OutCount)
{
	const int32 L = In.Len();
	if (L < 2 || In[L - 1] != TEXT(')')) return false;
	for (int32 K = L - 2; K >= 0; --K) // K = index of the space in " ("; name = In.Left(K)
	{
		if (In[K] != TEXT(' ') || In[K + 1] != TEXT('(')) continue;
		bool bDigits = true;
		for (int32 I = K + 2; I < L - 1; ++I)
			if (In[I] < TEXT('0') || In[I] > TEXT('9')) { bDigits = false; break; }
		if (!bDigits) continue;
		OutBase = In.Left(K);
		OutCount = In.Mid(K + 2, L - K - 3); // may be empty -> Integer.parseInt throws (:41)
		return true;
	}
	return false;
}

// Integer.parseInt of the count group (FileUtil.java:41): empty or out of int range -> NumberFormatException
static bool MCParseCount(const FString& S, int32& Out)
{
	if (S.IsEmpty() || S.Len() > 10) return false;
	int64 V = 0;
	for (int32 I = 0; I < S.Len(); ++I)
	{
		if (S[I] < TEXT('0') || S[I] > TEXT('9')) return false;
		V = V * 10 + (S[I] - TEXT('0'));
	}
	if (V > 2147483647LL) return false;
	Out = (int32)V;
	return true;
}

// FileUtil.findAvailableName (FileUtil.java:31-71) with suffix "" at both call sites (WorldCreationUiState.java:106,109):
// sanitize (:32), wrap if not a portable path part (:33-35), split the copy counter (:37-42), truncate base to 255
// (:44-46), then probe "base (count)" (:48-60) against the saves dir. Java probes with createDirectory +
// deleteIfExists (:63-66); DirectoryExists only here (MCMainMenu.cpp:330-349 precedent). Empty return signals the
// Integer.parseInt NumberFormatException the caller catches (:107).
static FString MCFindAvailableName(const FString& BaseDir, const FString& InBase)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	FString Base = MCSanitizeName(InBase);                                 // :32
	if (!MCIsPathPartPortable(Base)) Base = TEXT("_") + Base + TEXT("_");  // :33-35
	FString Split, CountText;
	int32 Count = 0;
	if (MCSplitCopyCounter(Base, Split, CountText))                        // :37-42
	{
		if (!MCParseCount(CountText, Count)) return FString();             // :41 parseInt NFE propagates
		Base = Split;
	}
	if (Base.Len() > 255) Base = Base.Left(255);
	for (;;)
	{
		FString NameToTest = Base;                                         // :49
		if (Count != 0)                                                    // :50-58
		{
			const FString CountSuffix = FString::Printf(TEXT(" (%d)"), Count);
			const int32 Length = 255 - CountSuffix.Len();
			if (NameToTest.Len() > Length) NameToTest = NameToTest.Left(Length); // :52-54
			NameToTest = NameToTest + CountSuffix;                         // :55
		}
		const FString FullPath = FPaths::Combine(BaseDir, NameToTest);     // :61 baseDir.resolve
		if (!PF.DirectoryExists(*FullPath)) return NameToTest;             // :63-66 createDirectory + deleteIfExists probe
		Count = Count + 1;                                                 // :67-69 FileAlreadyExistsException
	}
}

// WorldCreationUiState.findResultFolder (WorldCreationUiState.java:94-114): create the saves folder if missing
// (:95-101), trim (:103), empty -> default world name (:106), findAvailableName; any exception (Integer.parseInt
// NFE on an empty count group) -> the "World" fallback (:107-112)
static FString MCFindResultFolder(const FString& SavesFolder, const FString& Name)
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (!PF.DirectoryExists(*SavesFolder)) PF.CreateDirectoryTree(*SavesFolder);
	const FString Trimmed = MCTrim(Name);
	FString Result = MCFindAvailableName(SavesFolder, Trimmed.IsEmpty() ? MCLang(TEXT("selectWorld.newWorld")) : Trimmed);
	if (Result.IsEmpty()) Result = MCFindAvailableName(SavesFolder, TEXT("World"));
	return Result;
}

// WorldCreationUiState.SelectedGameMode names (WorldCreationUiState.java:292-311): 0 survival, 1 hardcore, 2 creative, 3 spectator (debug)
// Q197: exported (non-static) — MCMainMenu.cpp OnCreate writes the gamemode= server.properties value from it.
FString MCCreateWorld_GameModeName(int32 I)
{
	static const TCHAR* Names[4] = { TEXT("survival"), TEXT("hardcore"), TEXT("creative"), TEXT("spectator") };
	return Names[FMath::Clamp(I, 0, 3)];
}

// Difficulty keys (Difficulty.java:11-14): 0 peaceful, 1 easy, 2 normal, 3 hard
static FString MCDifficultyKey(int32 I)
{
	static const TCHAR* Keys[4] = { TEXT("peaceful"), TEXT("easy"), TEXT("normal"), TEXT("hard") };
	return Keys[FMath::Clamp(I, 0, 3)];
}

// WorldTypeEntry.describePreset (WorldCreationUiState.java:313-321): translatable(key.toLanguageKey("generator"));
// NORMAL tag order (WorldPresetTagsProvider.java:18-23): normal, flat, large_biomes, amplified, single_biome_surface; EXTENDED adds debug_all_block_states (:24)
static FString MCPresetKey(int32 I)
{
	static const TCHAR* Keys[6] = { TEXT("generator.minecraft.normal"), TEXT("generator.minecraft.flat"), TEXT("generator.minecraft.large_biomes"), TEXT("generator.minecraft.amplified"), TEXT("generator.minecraft.single_biome_surface"), TEXT("generator.minecraft.debug_all_block_states") };
	return Keys[FMath::Clamp(I, 0, 5)];
}

static TAutoConsoleVariable<int32> CVarMCCwAlt(TEXT("mc.test.alt"), 0, TEXT("1 = the world type button acts as if Alt was held (tests have no keyboard)."));
void FMCCreateWorldScreen::CycleWorldType(int32 Delta)
{
	const bool bAlt = CVarMCCwAlt.GetValueOnGameThread() != 0 || (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsAltDown()); // DEFAULT_ALT_LIST_SELECTOR = Minecraft.hasAltDown
	const int32 Num = bAlt ? 6 : 5; SetWorldType(((WorldType + Delta) % Num + Num) % Num); // Mth.positiveModulo(index + delta, list.size()): from the debug type the shorter list goes on at its first entries
}

void FMCCreateWorldScreen::Open()
{
	// init (CreateWorldScreen.java:253-271) + WorldCreationUiState defaults (:31-57); openFresh passes
	// WorldPresets.NORMAL (:138) and the default seed/options (:32-34)
	Name = MCLang(TEXT("selectWorld.newWorld")); // DEFAULT_WORLD_NAME.getString() (WorldCreationUiState.java:33)
	GameMode = 0; Difficulty = 2;
	bAllowCommandsSet = false; bAllowCommandsValue = false;
	Seed = TEXT(""); ParsedSeed = 0; bSeedParsed = false;
	bGenerateStructures = true; bBonusChest = false;
	SetWorldType(0); bRecreated = false; bClosed = false;
	Tab = 0; FocusIdx = 0; // selectTab(0, false) (:268); the name box has the focus (GameTab, :651)
	SetName(Name); // :88-92 setName -> findResultFolder (:90)
	// nameEdit (:638-640): EditBox(font, 208, 20, hint enterName), setValue(getName()), responder setName
	NameEdit = FMCEditBox();
	NameEdit.W = 208; NameEdit.H = 20; NameEdit.MaxLength = 32; // MAX_NAME_LENGTH (EditBox.java)
	NameEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); }; // width = font.width(message)
	NameEdit.Hint = MCLang(TEXT("selectWorld.enterName")); // :638 NAME_LABEL
	NameEdit.Value = Name; NameEdit.DisplayPos = 0; NameEdit.Cursor = NameEdit.Highlight = Name.Len(); // setValue moves cursor to end (EditBox.java:101-110)
	// seedEdit (:767-775): EditBox(font, 308, 20, enterSeed), setHint(seedInfo), setValue(getSeed()), responder setSeed
	NameEdit.bFocused = true;
	SeedEdit = FMCEditBox();
	SeedEdit.W = 308; SeedEdit.H = 20; SeedEdit.MaxLength = 32;
	SeedEdit.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	SeedEdit.Hint = MCLang(TEXT("selectWorld.seedInfo")); // :769 SEED_EMPTY_HINT
	SeedEdit.Value = Seed; SeedEdit.DisplayPos = 0; SeedEdit.Cursor = SeedEdit.Highlight = 0;
}

bool FMCCreateWorldScreen::IsAllowCommands() const
{
	// WorldCreationUiState.java:151-159: debug -> true, hardcore -> false, null -> gameMode == CREATIVE, else the set value
	if (bDebug) return true;
	if (IsHardcore()) return false;
	return bAllowCommandsSet ? bAllowCommandsValue : GetGameMode() == 2;
}

void FMCCreateWorldScreen::SetName(const FString& N)
{
	Name = N; // WorldCreationUiState.java:89
	TargetFolder = MCFindResultFolder(SavesFolder, N); // :90 findResultFolder (:94-114)
}

void FMCCreateWorldScreen::SetSeed(const FString& S)
{
	Seed = S; // WorldCreationUiState.java:162
	MCParseSeed(S, ParsedSeed, bSeedParsed); // :163 WorldOptions.parseSeed (WorldOptions.java:75-86)
}

void FMCCreateWorldScreen::ComputeLayout(int32 GuiW, int32 GuiH)
{
	// Label widths via font.width (StringWidget width), cached here because Click/Wheel take no size (MCStatsScreen.h:24 precedent)
	NameLabelW = MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.enterName"))));
	SeedLabelW = MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.enterSeed"))));
	StructLabelW = MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.mapFeatures"))));
	BonusLabelW = MCGui_Width(MCPlainText(MCLang(TEXT("selectWorld.bonusItems"))));
	// GameTab grid (CreateWorldScreen.java:636-652): row heights 33, 20, 20, 20 (labeledElement = StringWidget 9 +
	// spacing 4 + widget 20, CommonLayouts.java:19-21) with rowSpacing 8 -> row Y offsets 0, 41, 69, 97, height 117;
	// width = max(maxColumnWidths) = max(max(NameLabelW, 208), 210). Centered horizontally, y at 1/6 of the area
	// (GridLayoutTab.doLayout: FrameLayout.alignInRectangle(rect, 0.5F, 0.16666667F)); tab area is (0, 24, width,
	// height - 33 - 24) so its height is GuiH - 57 (:277-287).
	const int32 LLW = FMath::Max(NameLabelW, 208);
	GameTabW = FMath::Max(LLW, 210);
	GameTabX = (int32)(0.5f * (float)(GuiW - GameTabW));
	GameTabY = 24 + (int32)(0.16666667f * (float)(GuiH - 57 - 117));
	// WorldTab grid (:747-784): 2 columns with columnSpacing 10, rowSpacing 8; row heights 20, 33, 48 -> Y offsets
	// 0, 28, 69, height 117. Column widths (GridLayout.java:46-51): col0 = max(150, ceil-ish divisor of 308,
	// ceil-ish divisor of SwitchGrid width), col1 = max(150, second divisor). Divisor (Divisor.java): FIRST nextInt
	// = w/2, SECOND = w/2 + (w%2 ? 1 : 0); available width = column sum + columnSpacing * (occupiedColumns - 1)
	// (GridLayout.java:68-76), so each column's divisor uses w - 10. SwitchGrid width = max(310 - 44, label widths)
	// + 44 (SwitchGrid.java:78-79, 138-143).
	const int32 LLS = FMath::Max(SeedLabelW, 308);
	const int32 SW0 = FMath::Max(266, FMath::Max(StructLabelW, BonusLabelW)); // maxColumnWidths[0] (SwitchGrid.java:78: 310 - 44)
	const int32 SGW = SW0 + 44;
	const int32 Q1 = (LLS - 10) / 2, R1 = (LLS - 10) % 2, Q2 = (SGW - 10) / 2, R2 = (SGW - 10) % 2;
	WorldCol0 = FMath::Max(150, FMath::Max(Q1, Q2));
	WorldCol1 = FMath::Max(150, FMath::Max(Q1 + R1, Q2 + R2));
	WorldTabW = WorldCol0 + 10 + WorldCol1;
	WorldTabX = (int32)(0.5f * (float)(GuiW - WorldTabW));
	WorldTabY = 24 + (int32)(0.16666667f * (float)(GuiH - 57 - 117));
	// MoreTab grid (:698-717): three 210-wide buttons, rowSpacing 8 -> rows at 0, 28, 56, height 76
	MoreTabX = (int32)(0.5f * (float)(GuiW - 210));
	MoreTabY = 24 + (int32)(0.16666667f * (float)(GuiH - 57 - 76));
}

void FMCCreateWorldScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	LastGuiW = GuiW;
	LastGuiH = GuiH;
	ComputeLayout(GuiW, GuiH);
	// extractMenuBackground (CreateWorldScreen.java:394-398): tab_header_background over the 24-high header (:395),
	// then menu_background at (0, headerHeight) over the rest (:396-397)
	L.Blur(GuiW, GuiH); // Screen.extractBackground (:454)
	L.Texture(TEXT("textures/gui/tab_header_background.png"), 0, 0, 0, 0, GuiW, 24, 16, 16);
	L.Texture(TEXT("textures/gui/menu_background.png"), 0, 24, 0, 0, GuiW, GuiH, 32, 32);
	// MenuTabBar.arrangeElements (MenuTabBar.java:49-61): tabsWidth = min(400, width) - 28, tabWidth =
	// roundToward(tabsWidth / 3, 2), layout X = roundToward((width - tabsWidth) / 2, 2), Y = 0; HEIGHT 24 (:18)
	const int32 TabsWidth = FMath::Min(400, GuiW) - 28;
	const int32 TabWidth = MCRoundToward2(TabsWidth / 3);
	const int32 LayoutX = MCRoundToward2((GuiW - TabsWidth) / 2);
	// MenuTabBar.extractWidgetRenderState (MenuTabBar.java:39-46): header_separator blits at y = layoutY + layoutH - 2 = 22
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, 22, 0, 0, LayoutX, 2, 32, 2);
	L.Texture(TEXT("textures/gui/header_separator.png"), LayoutX + 3 * TabWidth, 22, 0, 0, GuiW, 2, 32, 2); // verbatim MCStatsScreen.cpp:204
	// All 3 tabs active: CreateWorldScreen never calls setTabActiveState (contrast StatsScreen.java:86-88);
	// TabButton defaults to active (TabButton.java:14-18)
	const bool bTabActive[3] = { true, true, true };
	// Tab titles: createWorld.tab.game/world/more.title (:256-258, :631, :735, :699)
	const TCHAR* TabKeys[3] = { TEXT("createWorld.tab.game.title"), TEXT("createWorld.tab.world.title"), TEXT("createWorld.tab.more.title") };
	for (int32 I = 0; I < 3; ++I)
	{
		const int32 X = LayoutX + I * TabWidth;
		const bool bSelected = Tab == I; // TabButton.isSelected (TabButton.java:34-36)
		const bool bHighlighted = Mx >= X && My >= 0 && Mx < X + TabWidth && My < 24; // isHighlighted = hovered (TabButton.java)
		// MenuTabButton.extractWidgetRenderState (MenuTabBar.java:96-107): SPRITES.get(selected, highlighted) (:79-84)
		L.Sprite(MCWidgetSprite(bSelected, bHighlighted, TEXT("widget/tab_selected"), TEXT("widget/tab"), TEXT("widget/tab_selected_highlighted"), TEXT("widget/tab_highlighted")), X, 0, TabWidth, 24);
		const FMCRichText Label = MCWidgetLabel(MCPlainText(MCLang(TabKeys[I])), bTabActive[I]); // grayed when inactive (MenuTabBar.java:99)
		if (bSelected)
		{
			// menu_background blit (x+2, y+2, right-2, bottom) (MenuTabBar.java:100-102,109-111)
			L.Texture(TEXT("textures/gui/menu_background.png"), X + 2, 2, 0, 0, TabWidth - 4, 22, 32, 32);
			// extractFocusUnderline (MenuTabBar.java:121-126): width = min(font.width(message), w - 4), centered, y + h - 2
			const int32 UlW = FMath::Min(L.WidthOf(Label), TabWidth - 4);
			const int32 Left = X + (TabWidth - UlW) / 2;
			L.Fill(Left, 22, Left + UlW, 23, bTabActive[I] ? -1 : -6250336); // underlineColor = active ? -1 : -6250336 (MenuTabBar.java:99)
		}
		// extractLabel (MenuTabBar.java:113-119): left x+1, top y+(selected?0:3), right x+w-1, bottom y+h, default-centre scrolling
		MCScrollingLabel(L, Label, (X + 1 + X + TabWidth - 1) / 2, X + 1, X + TabWidth - 1, bSelected ? 0 : 3, 24, NowMs);
	}
	// Tab content (:253-259 selectTab, :388-392 extractRenderState); tooltips draw after all widgets (MCWidgets.cpp:82-84)
	TArray<FMCButton> Tips;
	if (Tab == 0) DrawGameTab(L, Tips, Mx, My, NowMs);
	else if (Tab == 1) DrawWorldTab(L, Tips, Mx, My, NowMs);
	else DrawMoreTab(L, Mx, My, NowMs);
	// Footer (CreateWorldScreen.java:261-267): LinearLayout.horizontal().spacing(8) of create + cancel buttons,
	// default width 150 each (Button.java DEFAULT_WIDTH); centered in the 33-high footer as MCStatsScreen.cpp:377-383
	const int32 FX = (int32)(0.5f * (float)(GuiW - 308)), FY = GuiH - 33 + (int32)(0.5f * (33 - 20));
	FMCButton CreateBtn;
	CreateBtn.X = FX; CreateBtn.Y = FY; CreateBtn.W = 150; CreateBtn.H = 20; CreateBtn.Id = 11;
	CreateBtn.Text = MCPlainText(MCLang(TEXT("selectWorld.create"))); // :262 onCreate
	CreateBtn.Draw(L, Mx, My, NowMs);
	FMCButton CancelBtn;
	CancelBtn.X = FX + 158; CancelBtn.Y = FY; CancelBtn.W = 150; CancelBtn.H = 20; CancelBtn.Id = 12; // 150 + spacing 8 (:261)
	CancelBtn.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // CommonComponents.GUI_CANCEL (:263, popScreen :383-386)
	CancelBtn.Draw(L, Mx, My, NowMs);
	// Footer separator LAST (CreateWorldScreen.java:388-392): y = height - footerHeight - 2 = GuiH - 35, 32x2 texture
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, GuiH - 35, 0, 0, GuiW, 2, 32, 2);
	for (const FMCButton& Tip : Tips) MCWidgetTooltip(L, Tip, Mx, My, NowMs, GuiW, GuiH);
}

void FMCCreateWorldScreen::DrawGameTab(FMCGuiList& L, TArray<FMCButton>& Tips, int32 Mx, int32 My, double NowMs)
{
	// nameEdit labeledElement (:638-653): vertical LinearLayout spacing 4 (CommonLayouts.java:19-21), StringWidget
	// (height 9) over the 208x20 edit box; cell alignHorizontallyCenter (:652)
	const int32 LLW = FMath::Max(NameLabelW, 208); // LinearLayout width = max(label width, edit width)
	const int32 LLX = GameTabX + (int32)(0.5f * (float)(GameTabW - LLW)); // Mth.lerp(0.5, 0, ...) (AbstractChildWrapper.setX)
	L.String(MCPlainText(MCLang(TEXT("selectWorld.enterName"))), LLX, GameTabY, -1); // NAME_LABEL (:103); StringWidget color -1
	NameEdit.X = LLX; NameEdit.Y = GameTabY + 13; NameEdit.W = 208; NameEdit.H = 20; // label 9 + spacing 4 (:638)
	NameEdit.bFocused = FocusIdx == 0;
	NameEdit.Draw(L, NowMs);
	// nameEdit tooltip (:641-649): translatable("selectWorld.targetFolder", literal(targetFolder).italic);
	FMCButton NameTip;
	NameTip.Id = 0; NameTip.X = NameEdit.X; NameTip.Y = NameEdit.Y; NameTip.W = 208; NameTip.H = 20;
	NameTip.bVisible = false; // hit rect only; the tooltip draws via MCWidgetTooltip
	FMCTextRun Folder; Folder.Text = TargetFolder; Folder.bItalic = true; NameTip.TooltipText = MCRichArgs(TEXT("selectWorld.targetFolder"), { FMCRichText{ Folder } });
	Tips.Add(NameTip);
	// gameMode CycleButton (:654-664): NAME_AND_VALUE over SURVIVAL/HARDCORE/CREATIVE, active = !isDebug (:662),
	// tooltip = getGameMode().getInfo() (:663). Row 1 y = 41 (rows 33, 20, 20, 20 + rowSpacing 8, :636)
	FMCButton GameModeBtn;
	GameModeBtn.Id = 1; GameModeBtn.X = GameTabX; GameModeBtn.Y = GameTabY + 41; GameModeBtn.W = 210; GameModeBtn.H = 20;
	GameModeBtn.bActive = !bDebug;
	GameModeBtn.Text = MCPlainText(MCLangArgs(TEXT("options.generic_value"), { MCLang(TEXT("selectWorld.gameMode")), MCLang(*FString::Printf(TEXT("selectWorld.gameMode.%s"), *MCCreateWorld_GameModeName(GetGameMode()))) })); // :655-657; NAME_AND_VALUE (AbstractCycleButton.java:122-124)
	GameModeBtn.TooltipKey = FString::Printf(TEXT("selectWorld.gameMode.%s.info"), *MCCreateWorld_GameModeName(GetGameMode())); // SelectedGameMode.getInfo (WorldCreationUiState.java:305)
	GameModeBtn.Draw(L, Mx, My, NowMs);
	Tips.Add(GameModeBtn);
	// difficulty CycleButton (:665-675): values Difficulty.values() (Difficulty.java:11-14), active = !isHardcore (:673),
	// tooltip = getDifficulty().getInfo() (Difficulty.java:34-36)
	FMCButton DiffBtn;
	DiffBtn.Id = 2; DiffBtn.X = GameTabX; DiffBtn.Y = GameTabY + 69; DiffBtn.W = 210; DiffBtn.H = 20;
	DiffBtn.bActive = !IsHardcore();
	DiffBtn.Text = MCPlainText(MCLangArgs(TEXT("options.generic_value"), { MCLang(TEXT("options.difficulty")), MCLang(*FString::Printf(TEXT("options.difficulty.%s"), *MCDifficultyKey(GetDifficulty()))) }));
	DiffBtn.TooltipKey = FString::Printf(TEXT("options.difficulty.%s.info"), *MCDifficultyKey(GetDifficulty()));
	DiffBtn.Draw(L, Mx, My, NowMs);
	Tips.Add(DiffBtn);
	// allowCommands CycleButton (:676-684): onOffBuilder NAME_AND_VALUE, active = !isDebug && !isHardcore (:683),
	// tooltip ALLOW_COMMANDS_INFO (:678, :105). The experiments button (:685-694) is stable-only and skipped.
	FMCButton CmdBtn;
	CmdBtn.Id = 3; CmdBtn.X = GameTabX; CmdBtn.Y = GameTabY + 97; CmdBtn.W = 210; CmdBtn.H = 20;
	CmdBtn.bActive = !bDebug && !IsHardcore();
	CmdBtn.Text = MCPlainText(MCLangArgs(TEXT("options.generic_value"), { MCLang(TEXT("selectWorld.allowCommands")), MCLang(IsAllowCommands() ? TEXT("options.on") : TEXT("options.off")) })); // ALLOW_COMMANDS (:632)
	CmdBtn.TooltipKey = TEXT("selectWorld.allowCommands.info");
	CmdBtn.Draw(L, Mx, My, NowMs);
	Tips.Add(CmdBtn);
}

void FMCCreateWorldScreen::DrawWorldTab(FMCGuiList& L, TArray<FMCButton>& Tips, int32 Mx, int32 My, double NowMs)
{
	// typeButton (:748-753): CycleButton NAME_AND_VALUE over the NORMAL preset list, 150x20, row 0 col 0.
	// The alt list supplier (:795-808) needs hasAltDown, which the card Key/Click API has no state for, so the
	// normal list (getNormalPresetList, WorldCreationUiState.java:243-245) is always used (deviation).
	FMCButton TypeBtn;
	TypeBtn.Id = 4; TypeBtn.X = WorldTabX; TypeBtn.Y = WorldTabY; TypeBtn.W = 150; TypeBtn.H = 20;
	TypeBtn.Text = MCPlainText(MCLangArgs(TEXT("options.generic_value"), { MCLang(TEXT("selectWorld.mapType")), MCLang(*MCPresetKey(WorldType)) })); // :751 name; describePreset (WorldCreationUiState.java:316-321)
	TypeBtn.TooltipKey = WorldType == 3 ? TEXT("generator.minecraft.amplified.info") : TEXT(""); // :757-761 only when amplified (AMPLIFIED_HELP_TEXT :736, isAmplified WorldCreationUiState.java:323-325)
	TypeBtn.bActive = true; // active = preset() != null (:763); every NORMAL entry carries a preset
	TypeBtn.Draw(L, Mx, My, NowMs);
	Tips.Add(TypeBtn);
	// customizeTypeButton (:765-766): Button default width 150 (Button.java:12-15), row 0 col 1 after columnSpacing 10 (:747);
	// active = !isDebug && getPresetEditor() != null (WorldCreationUiState.java:238-241; PresetEditor.java:28-29 EDITORS = FLAT, SINGLE_BIOME_SURFACE)
	FMCButton CustomBtn;
	CustomBtn.Id = 5; CustomBtn.X = WorldTabX + WorldCol0 + 10; CustomBtn.Y = WorldTabY; CustomBtn.W = 150; CustomBtn.H = 20;
	CustomBtn.Text = MCPlainText(MCLang(TEXT("selectWorld.customizeType"))); // :765
	CustomBtn.bActive = !bDebug && (WorldType == 1 || WorldType == 4);
	CustomBtn.Draw(L, Mx, My, NowMs); // no tooltip (:765-766 set none), so not added to Tips
	// seedEdit labeledElement (:767-776): row 1 (y offset 28: rows 20, 33, 48 + rowSpacing 8, :747), span 2, default cell
	// alignment -> x = columnXOffsets[0] = WorldTabX (GridLayout.java:54-60); label 9 + spacing 4 (CommonLayouts.java:19-21)
	L.String(MCPlainText(MCLang(TEXT("selectWorld.enterSeed"))), WorldTabX, WorldTabY + 28, -1); // SEED_LABEL (:740); StringWidget color -1
	SeedEdit.X = WorldTabX; SeedEdit.Y = WorldTabY + 41; SeedEdit.W = 308; SeedEdit.H = 20;
	SeedEdit.bFocused = FocusIdx == 1;
	SeedEdit.Draw(L, NowMs); // no tooltip: :767-775 only overrides narration, hint, value and responder
	// SwitchGrid (:777-784): builder(310) -> col0 = max(310 - 44, label widths), col1 = 44 (SwitchGrid.java:78-79);
	// its own GridLayout rowSpacing 4 (:77), rows [0 spacer, 4 structures, 28 bonus], height 48; row 2 y offset 69
	const int32 SW0 = FMath::Max(266, FMath::Max(StructLabelW, BonusLabelW)); // maxColumnWidths[0] (SwitchGrid.java:78)
	const int32 SGX = WorldTabX, SGY = WorldTabY + 69;
	// structures (:778-780): label cell align(0, 0.5) -> y = rowY + (20 - 9) * 0.5 (SwitchGrid.java:138-141);
	// button 44x20 alignHorizontallyRight (SwitchGrid.java:159,164) at x = SW0; tooltip = mapFeatures.info (:738, SwitchGrid.java:145-148)
	L.String(MCPlainText(MCLang(TEXT("selectWorld.mapFeatures"))), SGX, SGY + 9, -1); // GENERATE_STRUCTURES (:737)
	FMCButton StructBtn;
	StructBtn.Id = 6; StructBtn.X = SGX + SW0; StructBtn.Y = SGY + 4; StructBtn.W = 44; StructBtn.H = 20;
	StructBtn.bActive = !bDebug; // withIsActiveCondition (:779)
	StructBtn.Text = MCPlainText(MCLang(IsGenerateStructures() ? TEXT("options.on") : TEXT("options.off"))); // displayOnlyValue (SwitchGrid.java:144; CycleButton.java:117-119)
	StructBtn.TooltipKey = TEXT("selectWorld.mapFeatures.info"); // GENERATE_STRUCTURES_INFO (:738)
	StructBtn.Draw(L, Mx, My, NowMs);
	Tips.Add(StructBtn);
	// bonus (:781-782): no withInfo -> no tooltip (SwitchGrid.java:145 hasTooltip needs info != null)
	L.String(MCPlainText(MCLang(TEXT("selectWorld.bonusItems"))), SGX, SGY + 33, -1); // BONUS_CHEST (:739); label y = rowY 28 + 5
	FMCButton BonusBtn;
	BonusBtn.Id = 7; BonusBtn.X = SGX + SW0; BonusBtn.Y = SGY + 28; BonusBtn.W = 44; BonusBtn.H = 20;
	BonusBtn.bActive = !IsHardcore() && !bDebug; // withIsActiveCondition (:782)
	BonusBtn.Text = MCPlainText(MCLang(IsBonusChest() ? TEXT("options.on") : TEXT("options.off")));
	BonusBtn.Draw(L, Mx, My, NowMs);
}

void FMCCreateWorldScreen::DrawMoreTab(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	// Three 210x20 buttons (:703-717), rowSpacing 8 -> rows at 0, 28, 56, height 76; none has a tooltip
	const TCHAR* Keys[3] = { TEXT("selectWorld.gameRules"), TEXT("selectWorld.experiments"), TEXT("selectWorld.dataPacks") }; // :700, EXPERIMENTS_LABEL (:104), :701
	for (int32 I = 0; I < 3; ++I)
	{
		FMCButton B;
		B.Id = 8 + I; B.X = MoreTabX; B.Y = MoreTabY + I * 28; B.W = 210; B.H = 20;
		B.Text = MCPlainText(MCLang(Keys[I]));
		B.Draw(L, Mx, My, NowMs);
	}
}

bool FMCCreateWorldScreen::Click(double Mx, double My, bool bShift)
{
	// ContainerEventHandler.mouseClicked (:39-55): first child under the mouse (isMouseOver needs active,
	// AbstractWidget.java:173-175); a consumed click sets the focused widget, clearing any edit-box focus (:47-48).
	ComputeLayout(LastGuiW, LastGuiH);
	auto ClearFocus = [this]() { FocusIdx = -1; NameEdit.bFocused = false; SeedEdit.bFocused = false; }; // setFocused(other widget)
	// Tab bar: MenuTabBar tabs tile [LayoutX, LayoutX + 3 * TabWidth) at y [0, 24) (MenuTabBar.java:49-61);
	// a tab click selects it (TabButton onClick -> selectTab)
	const int32 TabsWidth = FMath::Min(400, LastGuiW) - 28;
	const int32 TabWidth = MCRoundToward2(TabsWidth / 3);
	const int32 LayoutX = MCRoundToward2((LastGuiW - TabsWidth) / 2);
	if (My >= 0 && My < 24 && Mx >= LayoutX && Mx < LayoutX + 3 * TabWidth)
	{
		if (const int32 NewTab = FMath::Clamp((int32)((Mx - LayoutX) / TabWidth), 0, 2); NewTab != Tab) { MCUi_Mark(); Tab = NewTab; } // setCurrentTab clicks on a change (TabManager.java:46)
		ClearFocus();
		return true;
	}
	if (Tab == 0)
	{
		// nameEdit (:638-640): EditBox.onClick needs bFocused first (MCCommandBlockScreen.cpp:280-288 precedent, EditBox.java:406-413)
		const int32 LLW = FMath::Max(NameLabelW, 208);
		const int32 LLX = GameTabX + (int32)(0.5f * (float)(GameTabW - LLW));
		if (Mx >= LLX && My >= GameTabY + 13 && Mx < LLX + 208 && My < GameTabY + 33)
		{
			FocusIdx = 0; NameEdit.bFocused = true; SeedEdit.bFocused = false;
			NameEdit.Click(Mx, bShift);
			return true;
		}
		// gameMode (:654-664): onPress -> cycleValue(shift ? -1 : 1) (AbstractCycleButton.java:60-74); inactive does not consume
		if (Mx >= GameTabX && My >= GameTabY + 41 && Mx < GameTabX + 210 && My < GameTabY + 61)
		{
			if (bDebug) return false; // active = !isDebug (:662)
			const int32 Idx = GetGameMode() == 3 ? -1 : GetGameMode(); // indexOf in [SURVIVAL, HARDCORE, CREATIVE]; DEBUG is not in the list (:656)
			GameMode = ((Idx + (bShift ? -1 : 1)) % 3 + 3) % 3;        // positiveModulo (AbstractCycleButton.java:68-74)
			MCUi_Mark(); ClearFocus();
			return true;
		}
		// difficulty (:665-675): values Difficulty.values() (4), active = !isHardcore (:673)
		if (Mx >= GameTabX && My >= GameTabY + 69 && Mx < GameTabX + 210 && My < GameTabY + 89)
		{
			if (IsHardcore()) return false;
			Difficulty = ((GetDifficulty() + (bShift ? -1 : 1)) % 4 + 4) % 4;
			MCUi_Mark(); ClearFocus();
			return true;
		}
		// allowCommands (:676-684): onOffBuilder over [TRUE, FALSE] (CycleButton.java:17), active = !isDebug && !isHardcore (:683)
		if (Mx >= GameTabX && My >= GameTabY + 97 && Mx < GameTabX + 210 && My < GameTabY + 117)
		{
			if (bDebug || IsHardcore()) return false;
			const int32 Idx = IsAllowCommands() ? 0 : 1;                  // setValue puts the current value's index (:682, AbstractCycleButton.java:92-100)
			const int32 NewIdx = (Idx + (bShift ? -1 : 1) + 2) % 2;       // cycleValue mod 2
			bAllowCommandsSet = true;                                     // setAllowCommands (:146-149)
			bAllowCommandsValue = NewIdx == 0;
			MCUi_Mark(); ClearFocus();
			return true;
		}
	}
	else if (Tab == 1)
	{
		// typeButton (:748-753): always active (:763), cycles the 5 NORMAL presets, with Alt the 6 EXTENDED ones (:750)
		if (Mx >= WorldTabX && My >= WorldTabY && Mx < WorldTabX + 150 && My < WorldTabY + 20)
		{
			CycleWorldType(bShift ? -1 : 1); // setWorldType (:751)
			MCUi_Mark(); ClearFocus();
			return true;
		}
		// customizeTypeButton (:765-766): openPresetEditor (:788-793) as the returned action
		if (Mx >= WorldTabX + WorldCol0 + 10 && My >= WorldTabY && Mx < WorldTabX + WorldCol0 + 10 + 150 && My < WorldTabY + 20)
		{
			if (bDebug || (WorldType != 1 && WorldType != 4)) return false; // active (:766)
			if (OnCustomise) OnCustomise();
			MCUi_Mark(); ClearFocus();
			return true;
		}
		// seedEdit (:767-775): same focus handoff as nameEdit
		if (Mx >= WorldTabX && My >= WorldTabY + 41 && Mx < WorldTabX + 308 && My < WorldTabY + 61)
		{
			FocusIdx = 1; SeedEdit.bFocused = true; NameEdit.bFocused = false;
			SeedEdit.Click(Mx, bShift);
			return true;
		}
		// SwitchGrid switches: CycleButton on the displayed state; the listener stores the new value
		// (SwitchGrid.java:159 -> setGenerateStructures :171-174 / setBonusChest :180-183). mod 2 makes +/-1 identical.
		const int32 SW0 = FMath::Max(266, FMath::Max(StructLabelW, BonusLabelW));
		if (Mx >= WorldTabX + SW0 && My >= WorldTabY + 73 && Mx < WorldTabX + SW0 + 44 && My < WorldTabY + 93)
		{
			if (bDebug) return false; // withIsActiveCondition !isDebug (:779)
			bGenerateStructures = !IsGenerateStructures();
			MCUi_Mark(); ClearFocus();
			return true;
		}
		if (Mx >= WorldTabX + SW0 && My >= WorldTabY + 97 && Mx < WorldTabX + SW0 + 44 && My < WorldTabY + 117)
		{
			if (IsHardcore() || bDebug) return false; // withIsActiveCondition (:782)
			bBonusChest = !IsBonusChest();
			MCUi_Mark(); ClearFocus();
			return true;
		}
	}
	else // Tab == 2 (MoreTab, :703-717): plain buttons, always active
	{
		if (Mx >= MoreTabX && My >= MoreTabY && Mx < MoreTabX + 210 && My < MoreTabY + 20)
		{
			if (OnGameRules) OnGameRules(); // openGameRulesScreen (:705, :720-731)
			MCUi_Mark(); ClearFocus();
			return true;
		}
		if (Mx >= MoreTabX && My >= MoreTabY + 28 && Mx < MoreTabX + 210 && My < MoreTabY + 48)
		{
			if (OnExperiments) OnExperiments(); // openExperimentsScreen (:706-712)
			MCUi_Mark(); ClearFocus();
			return true;
		}
		if (Mx >= MoreTabX && My >= MoreTabY + 56 && Mx < MoreTabX + 210 && My < MoreTabY + 76)
		{
			if (OnDataPacks) OnDataPacks(); // openDataPackSelectionScreen (:713-717)
			MCUi_Mark(); ClearFocus();
			return true;
		}
	}
	// Footer (:261-267, :357-359 in the cpp): create -> onCreate (:262), cancel -> popScreen (:263, :378-386)
	const int32 FX = (int32)(0.5f * (float)(LastGuiW - 308)), FY = LastGuiH - 33 + (int32)(0.5f * (33 - 20));
	if (Mx >= FX && My >= FY && Mx < FX + 150 && My < FY + 20)
	{
		if (OnCreate) OnCreate();
		MCUi_Mark(); ClearFocus();
		return true;
	}
	if (Mx >= FX + 158 && My >= FY && Mx < FX + 158 + 150 && My < FY + 20)
	{
		bClosed = true; // popScreen (:383-386)
		if (OnCancel) OnCancel();
		MCUi_Mark(); ClearFocus();
		return true;
	}
	return false; // empty space: no child consumed the click, focus is preserved (ContainerEventHandler.java:41-43)
}

bool FMCCreateWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clipboard)
{
	// CreateWorldScreen.keyPressed (:364-376): tabNavigationBar first, then super.keyPressed (Screen.java:133-165:
	// escape :135-138, focused widget :140-142, focus navigation :144-162), then isConfirmation -> onCreate (:370-372)
	if (bCtrl && Vk >= 48 && Vk <= 57) // Ctrl+digits (TabNavigationBar.java:229-234; numeric key value :245-247, MCSocialScreen.cpp:332-338 precedent)
	{
		const int32 Num = Vk - 48;
		Tab = FMath::Clamp(((Num - 1) % 10 + 10) % 10, 0, 2); // Math.floorMod(numeric - 1, 10) then clamp to the 3 tabs (:232, :247)
		return true;
	}
	if (Vk == 9 || Vk == 43) // Tab: Ctrl+Tab cycles via isCycleFocus (TabNavigationBar.java:248-251); plain Tab does widget
	{                        // focus navigation in vanilla (Screen.java:144-145), mapped to tab cycling here (MCSocialScreen.cpp:340-346 precedent)
		Tab = ((Tab + (bShift ? -1 : 1)) % 3 + 3) % 3; // shift -> currentTab - 1 else + 1 (:249); floorMod over 3 tabs (:250); all tabs active (:251)
		return true;
	}
	if (Vk == 41) // escape (InputWithModifiers.java:26-28) closes the screen even while typing (Screen.java:135-138)
	{
		bClosed = true;
		if (OnCancel) OnCancel(); // onClose -> popScreen (:378-386)
		return true;
	}
	if (FocusIdx >= 0) // super.keyPressed :140-142 -> the focused EditBox (EditBox.java:285-357)
	{
		FMCEditBox& Box = FocusIdx == 0 ? NameEdit : SeedEdit;
		int32 EditVk = 0;
		if (Vk == 8 || Vk == 127 || Vk == 1073741898 || Vk == 1073741901 || Vk == 1073741903 || Vk == 1073741904) EditVk = Vk; // :292-325 each returns true
		else if (bCtrl && (Vk == 97 || Vk == 99 || Vk == 118 || Vk == 120)) EditVk = Vk; // isSelectAll/Copy/Paste/Cut (InputWithModifiers.java:66-80, :327-346)
		if (EditVk)
		{
			const FString Before = Box.Value;
			const FString Had = Clipboard;
			if (EditVk == 118) FPlatformApplicationMisc::ClipboardPaste(Clipboard); // :334-339 getClipboard
			Box.Key(EditVk, bShift, bCtrl, Clipboard);
			if (EditVk != 118 && Clipboard != Had) FPlatformApplicationMisc::ClipboardCopy(*Clipboard); // :331-333, :340-346 setClipboard
			if (Box.Value != Before) // insertText/deleteText fire the responder (:640 setName, :775 setSeed); cursor moves do not
			{
				if (FocusIdx == 0) SetName(Box.Value);
				else SetSeed(Box.Value);
			}
			return true; // every handled branch of EditBox.keyPressed returns true (:297-350)
		}
	}
	if (Vk == 40 || Vk == 88) // isConfirmation = RETURN or KP_ENTER (InputWithModifiers.java:22-24) -> onCreate (:370-372)
	{
		if (OnCreate) OnCreate();
		return true;
	}
	return false;
}

void FMCCreateWorldScreen::Char(TCHAR C)
{
	if (C < 32 || C == 127) return; // same filter as FMCChat::Char (MCHudChat.cpp:190); isAllowedChatCharacter (EditBox.java:374)
	if (FocusIdx < 0) return;       // charTyped goes to the focused widget only (ContainerEventHandler.java:94-96)
	FMCEditBox& Box = FocusIdx == 0 ? NameEdit : SeedEdit;
	const FString Before = Box.Value;
	Box.Char(C); // insertText (EditBox.java:376)
	if (Box.Value != Before)
	{
		if (FocusIdx == 0) SetName(Box.Value); // responder (:640)
		else SetSeed(Box.Value);               // responder (:775)
	}
}

void FMCCreateWorldScreen::Wheel(double Mx, double My, double ScrollY)
{
	if (ScrollY == 0 || !MCOptions_WheelCycles()) return;
	const int32 D = ScrollY > 0 ? -1 : 1; // AbstractCycleButton.mouseScrolled (:82-90): scrollY > 0 -> cycleValue(-1), < 0 -> cycleValue(1)
	ComputeLayout(LastGuiW, LastGuiH);
	// ContainerEventHandler.java:79-81: the child under the mouse gets mouseScrolled; isMouseOver needs active
	// (AbstractWidget.java:173-175), so inactive buttons never scroll. Focus is untouched (mouseScrolled does not set it).
	if (Tab == 0)
	{
		if (Mx >= GameTabX && My >= GameTabY + 41 && Mx < GameTabX + 210 && My < GameTabY + 61 && !bDebug)
		{
			const int32 Idx = GetGameMode() == 3 ? -1 : GetGameMode(); // DEBUG is not in the values list (AbstractCycleButton.java:92-100)
			GameMode = ((Idx + D) % 3 + 3) % 3;
		}
		else if (Mx >= GameTabX && My >= GameTabY + 69 && Mx < GameTabX + 210 && My < GameTabY + 89 && !IsHardcore())
		{
			Difficulty = ((GetDifficulty() + D) % 4 + 4) % 4;
		}
		else if (Mx >= GameTabX && My >= GameTabY + 97 && Mx < GameTabX + 210 && My < GameTabY + 117 && !bDebug && !IsHardcore())
		{
			const int32 Idx = IsAllowCommands() ? 0 : 1;
			bAllowCommandsSet = true;
			bAllowCommandsValue = (Idx + D + 2) % 2 == 0; // mod 2: the toggled value is the other one (:68-74, CycleButton.java:17)
		}
	}
	else if (Tab == 1)
	{
		const int32 SW0 = FMath::Max(266, FMath::Max(StructLabelW, BonusLabelW));
		if (Mx >= WorldTabX && My >= WorldTabY && Mx < WorldTabX + 150 && My < WorldTabY + 20)
		{
			CycleWorldType(D); // typeButton is always active (:763)
		}
		else if (Mx >= WorldTabX + SW0 && My >= WorldTabY + 73 && Mx < WorldTabX + SW0 + 44 && My < WorldTabY + 93 && !bDebug)
		{
			bGenerateStructures = !IsGenerateStructures(); // listener stores the toggled value (SwitchGrid.java:159)
		}
		else if (Mx >= WorldTabX + SW0 && My >= WorldTabY + 97 && Mx < WorldTabX + SW0 + 44 && My < WorldTabY + 117 && !IsHardcore() && !bDebug)
		{
			bBonusChest = !IsBonusChest();
		}
	}
	// MoreTab buttons and the footer are plain Buttons: mouseScrolled is not overridden (AbstractWidget.java default -> false)
}