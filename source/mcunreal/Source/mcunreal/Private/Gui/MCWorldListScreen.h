// The own worlds.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"
#include "Gui/MCWidgets.h"
#include "Net/MCProtocol.h"

struct FMCWorldListScreen
{
	enum class EKind : uint8 { Normal, Corrupted, Symlink }; enum class EAction : uint8 { None, Join, Create, Edit, Delete, Recreate, Back, Close, SelectUp, SelectDown };
	struct FEntry { FString Folder, Name, VersionName, IconKey, GameMode = TEXT("survival"), Difficulty = TEXT("normal"), Series = TEXT("main"); int64 LastPlayedMs = -1; int32 DataVersion = 0, SavedVersion = MC264::DataVersion, MinecraftVersionId = MC264::DataVersion; bool bHardcore = false, bCheats = false, bLocked = false, bExperimental = false; EKind Kind = EKind::Normal; FString Title() const { return Name.IsEmpty() ? Folder : Name; } }; // DataVersion: how the files lie; SavedVersion: which game wrote them
	TArray<FEntry> AllWorlds, Worlds; TArray<FMCRichText> Tooltip; bool bLoading = true; int32 Selected = -1, GuiW = 427, GuiH = 240; // Worlds: those that fit what was typed
	void Open() { Search.Value.Reset(); Search.Cursor = Search.Highlight = Search.DisplayPos = 0; bTyping = true; List.At = 0; } void Layout(int32 W, int32 H) { GuiW = W; GuiH = H; Fit(); } void Refilter(); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); EAction Click(int32 Mx, int32 My, bool bDouble); EAction Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C); void Wheel(double By) { List.Wheel(By); } void Drag(int32 Mx, int32 My, double dY) { List.Drag(My, dY); } void Release() { List.bHeld = false; }
private:
	FMCRowList List; FMCEditBox Search; bool bTyping = true; void Fit(); TArray<TPair<EAction, FMCButton>> Buttons() const; void Row(FMCGuiList& L, int32 I, FIntPoint M, double NowMs); // bTyping: the focus is in the box, not in the list
};
bool MCWorldList_ReadLevelDat(const TArray<uint8>& Zipped, FMCWorldListScreen::FEntry& Out);
