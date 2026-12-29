// Q165: CL/gui/screens/worldselection/SelectWorldScreen.java + WorldSelectionList.java over AbstractSelectionList.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCProtocol.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) MCTooltip.h:27

struct FMCWorldListScreen
{
	enum class EKind : uint8 { Normal, Corrupted, Symlink }; // LevelSummary / CorruptedLevelSummary / SymlinkLevelSummary (LevelStorageSource.java:275-297)
	enum class EAction : uint8 { None, Join, Create, Edit, Delete, Recreate, Back, Close, SelectUp, SelectDown };
	struct FEntry
	{
		FString Folder, Name; // levelId / getLevelName: name empty -> levelId (LevelSummary.java:50-56)
		int64 LastPlayedMs = -1; // levelVersion.lastPlayed (LevelSummary.java:74-76); -1 = symlink summary (LevelSummary.java:317-319)
		FString GameMode = TEXT("survival"); // GameType name of Data.GameType asInt(0) (LevelSettings.java:14; GameType.java:18-21)
		FString Difficulty = TEXT("normal"); // difficulty_settings.difficulty string key (LevelSettings.java:62 fieldOf("difficulty"); DEFAULT Difficulty.NORMAL :59; names Difficulty.java:11-14)
		bool bHardcore = false, bCheats = false, bLocked = false, bExperimental = false; // difficulty_settings.hardcore / allowCommands / locked / enabled_features (LevelSettings.java:11-20; LevelStorageSource.java:330-333; FeatureFlags.java:28-42)
		FString VersionName; // Data.Version.Name (LevelVersion.java:33)
		int32 DataVersion = 0; // Data."version" (LevelVersion.java:25)
		int32 SavedVersion = MC264::DataVersion; // Data.DataVersion: decides requiresFileFixing
		int32 MinecraftVersionId = MC264::DataVersion; // Data.Version.Id, current data version default (LevelVersion.java:34; MC264::DataVersion)
		FString Series = TEXT("main"); // Data.Version.Series (LevelVersion.java:35); isCompatible = series equal (DataVersion.java)
		FString IconKey; // FaviconTexture.forWorld path (FaviconTexture.java:27-34); empty -> textures/misc/unknown_server.png (:13)
		EKind Kind = EKind::Normal;
	};
	TArray<FEntry> AllWorlds; // currentlyDisplayedLevels: every summary before filtering (WorldSelectionList.java:96,183)
	TArray<FEntry> Worlds; // the filtered rows the list shows (fillLevels :212-231)
	bool bLoading = true; // the LoadingHeader entry is first until the levels arrive (:117,:128-129)
	FString Filter = TEXT(""); // filter = searchBox.getValue (SelectWorldScreen.java:56-60,68)
	int32 Selected = -1; // index into Worlds; -1 = none (getSelectedOpt WorldSelectionList.java:258-261)
	double ScrollAmount = 0;
	bool bScrolling = false; // scrollbar grabbed (AbstractScrollArea.java:70-77)
	bool bKeyboardFocus = false; // the list is focused: selection outline -1 instead of -8355712 (AbstractSelectionList.java:361)
	bool bEditFocus = true; // the search box has the initial focus (SelectWorldScreen.java:135-140)
	int32 LastMx = 0, LastMy = 0;
	int32 GuiW = 427, GuiH = 240;
	TArray<FMCRichText> Tooltip; // setTooltipForNextFrame lines, filled by Draw for the caller to render
	FMCEditBox SearchBox; // SelectWorldScreen.java:55: 200x20 at (width/2 - 100, 21), hint gui.selectWorld.search (:61)
	FString Clipboard; // passed to FMCEditBox::Key (EditBox.java:285-357)

	// Geometry. Header 8+9+8+20+4 = 49, footer 60 (SelectWorldScreen.java:32); contentsFrame y = min(49+30, H-60-(H-109)) = 49 (HeaderAndFooterLayout.java:104-120).
	int32 ListY() const { return 49; }
	int32 ListH() const { return FMath::Max(0, GuiH - 109); } // layout.getContentHeight = height - header - footer (HeaderAndFooterLayout.java:85-87)
	int32 ListBottom() const { return ListY() + ListH(); }
	int32 RowWidth() const { return 270; } // getRowWidth (WorldSelectionList.java:246-249)
	int32 RowLeft() const { return GuiW / 2 - RowWidth() / 2; } // getRowLeft = getX + width/2 - rowWidth/2 (AbstractSelectionList.java:379-381)
	int32 ScrollBarX() const { return RowLeft() + RowWidth() + 6 + 2; } // getRowRight + scrollbarWidth + 2 (AbstractSelectionList.java:291-294)
	int32 RowCount() const { return Worlds.Num() + (bLoading ? 1 : 0); } // the LoadingHeader entry plus the worlds (WorldSelectionList.java:128)
	int32 RowTop(int32 Index) const { return ListY() + 2 - (int32)ScrollAmount + 36 * Index; } // repositionEntries from getFirstEntryY = getY + 2, itemHeight 36 (AbstractSelectionList.java:100-102,139-148; WorldSelectionList.java:115)
	int32 ContentHeight() const { return 36 * RowCount() + 4; } // every entry height + 4 (AbstractSelectionList.java:193-202)
	int32 MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); } // (AbstractScrollArea.java:83-85)
	int32 ScrollerHeight() const { return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32)); } // (AbstractScrollArea.java:99-103,149)
	int32 ScrollBarY() const { return MaxScroll() == 0 ? ListY() : FMath::Max(ListY(), (int32)ScrollAmount * (ListH() - ScrollerHeight()) / MaxScroll() + ListY()); } // (AbstractScrollArea.java:109-113)
	void SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // clamped 0..maxScrollAmount (AbstractScrollArea.java:66-68)
	void Layout(int32 NewGuiW, int32 NewGuiH) { GuiW = NewGuiW; GuiH = NewGuiH; SetScrollAmount(ScrollAmount); SyncSearchBox(); } // repositionElements (SelectWorldScreen.java:126-133) + refreshScrollAmount (AbstractSelectionList.java:190)
	void SyncSearchBox() { SearchBox.X = (GuiW - 200) / 2; SearchBox.Y = 21; SearchBox.W = 200; SearchBox.H = 20; SearchBox.Hint = MCLang(TEXT("gui.selectWorld.search")); } // :55,61: 22 high row at y = 8 + 9 + 4, hint setStyle(SEARCH_HINT_STYLE)
	void ScrollToSelected(); // scrollToEntry after a keyboard move or a refilter (AbstractSelectionList.java:254-264)
	void Refilter(); // fillLevels with the new filter, selection kept by levelId (WorldSelectionList.java:188-194,212-231)
	bool ShouldOpenCreate() const { return !bLoading && AllWorlds.Num() == 0; } // handleNewLevels: an empty list opens CreateWorldScreen.openFresh (WorldSelectionList.java:170-176)
	void FooterButtons(TArray<FMCButton>& Out) const; // the footer grid with its active rules (SelectWorldScreen.java:80-104,147-172)
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // the caller draws L.MenuBackground first
	EAction Click(int32 Mx, int32 My, bool bDouble);
	void Wheel(double ScrollY);
	void Drag(int32 Mx, int32 My, double dY);
	void Release();
	EAction Key(int32 Vk, bool bShift, bool bCtrl); // Vk = GLFW key or keycode as in MCEditBox (KeyEvent.java:9-18)
	void Char(TCHAR C); // charTyped into the search box, the responder refilters the list (SelectWorldScreen.java:56-60)
};

// level.dat is gzip NBT (LevelStorageSource.java:271-273): inflate the gzip stream with zlib (16 + MAX_WBITS), read the Data tag.
// False when the file cannot be read; the caller then marks Kind = Corrupted (LevelStorageSource.java:288-296). bLocked, IconKey and Kind are the caller's.
bool MCWorldList_ReadLevelDat(const TArray<uint8>& Gz, FMCWorldListScreen::FEntry& Out);