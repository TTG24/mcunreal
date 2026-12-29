// Q195: CL/gui/screens/packs/PackSelectionScreen.java + PackSelectionModel.java + TransferableSelectionList.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCTooltip.h" // MCLang(const TCHAR*) MCTooltip.h:27

struct FMCPackScreen
{
	enum class EAction : uint8 { None, OpenFolder, Done }; // footer buttons (PackSelectionScreen.java:121-122)
	enum { CompatCompatible = 0, CompatNewer = 1, CompatOlder = 2, CompatUnknown = 3 }; // PackCompatibility: isCompatible / getDescription keys pack.incompatible.new/old/unknown (PackCompatibility.java:9-12,19; TransferableSelectionList.java:135-160)
	struct FPack
	{
		FString Id;                          // Pack.getId (Entry.getId PackSelectionModel.java:135-137)
		FMCRichText Title, Description;      // getTitle / getExtendedDescription (PackSelectionModel.java:139-147, :82-84 source decorate)
		int32 Compatibility = CompatCompatible;
		bool bRequired = false, bFixed = false; // isRequired / isFixedPosition (PackSelectionModel.java:155-162)
		bool bBottomPos = false;              // PackSelectionConfig defaultPosition: BOTTOM appends at the end, TOP inserts at the front (PackSelectionConfig.java:5, Pack.java:151-175)
		FString Features;                    // getRequestedFeatures beyond the vanilla one (pack.mcmeta features.enabled), joined ", " as FeatureFlags.printMissingFlags does
		FString IconPath;                    // getIconTexture (PackSelectionModel.java:124-127); empty -> textures/misc/unknown_pack.png (PackSelectionScreen.java:70-72)
	};
	TArray<FPack> Available, Selected;        // model.unselected / model.selected (PackSelectionModel.java:22-23,37-40)
	FMCEditBox Search;                        // search EditBox 200x15 (PackSelectionScreen.java:66,115-116)
	FString Clipboard;                        // passed to FMCEditBox::Key
	FMCRichText Title;                        // the screen title StringWidget (PackSelectionScreen.java:113)
	double AvailScroll = 0, SelScroll = 0;    // scrollAmount per list (AbstractScrollArea.java:66-68)
	bool bScrolling = false;                  // a scrollbar is grabbed (AbstractScrollArea.java:70-77)
	int32 ScrollList = -1;                    // 0 available, 1 selected while bScrolling
	int32 FocusList = 1, FocusIdx = -1;       // the focused list and entry; selected list has initial focus semantics (PackSelectionScreen.java:65-72)
	int32 GuiW = 427, GuiH = 240;
	FString PackDir;                          // packDir (PackSelectionScreen.java:83): dropped packs are copied into it
	bool bClientRepo = false;                 // the resource packs: this screen reads PackDir again itself; the data packs are read again by MCMainMenu
	FMCConfirmScreen Confirm; FMCAlertScreen Alert; FMCNoticeWithLinkScreen Notice; bool bConfirm = false, bAlert = false, bNotice = false; // the question or the notice that is open in place of this screen
	int32 LastMx = 0, LastMy = 0; double NextPollMs = 0; FString Seen; // the mouse of the last Draw; the state of PackDir at the last look
	TFunction<void()> OnOpenFolder;                                    // Blaze3D.openPath(packDir) (PackSelectionScreen.java:121)
	TFunction<void(const TArray<FString>&)> OnDone;                    // onClose -> commit -> output(repository) (PackSelectionScreen.java:92-96, PackSelectionModel.java:56-59)

	void Open();                       // fills Available/Selected with the built-in packs (ClientPackSource.java:30-43) + vanilla selected
	void Open(const TArray<FPack>& InAvailable, const TArray<FPack>& InSelected); // Q344 data pack variant: lists from the repository, title dataPack.title (CreateWorldScreen.java:431-437)
	void MoveEntry(int32 ListIdx, int32 Idx, int32 Dir); // move (PackSelectionModel.java:179-185): remove at currentPos, add at currentPos + direction
	void Layout(int32 NewGuiW, int32 NewGuiH);
	bool Escape();                     // escape with a question or notice open: closes only that; false: nothing was open
	void SelectAt(int32 Idx);          // handlePackSelection (TransferableSelectionList.java:285-298): asks before an incompatible pack
	void DropFiles(const TArray<FString>& Files); // onFilesDrop (PackSelectionScreen.java:246-310): ask, copy the packs (never move), tell what was no pack
	void Reload();                     // reload -> findNewPacks (PackSelectionScreen.java:211-216, PackSelectionModel.java:61-67)
	void Poll(double NowMs);           // tick: the Watcher of PackDir and the drop target
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // the caller draws L.MenuBackground first
	EAction Click(int32 Mx, int32 My);
	void Wheel(double ScrollY);
	void Drag(int32 Mx, int32 My, double dY);
	void Release();
	void Key(int32 Vk, bool bShift, bool bCtrl); // Vk = GLFW key/keycode as in MCEditBox (KeyEvent.java:16-18)
	void Char(TCHAR C);

	// Geometry: header 4+9+4+9+4+15+4 = 49 (PackSelectionScreen.java:110), footer 33 (HeaderAndFooterLayout.java:22), contents y = 49, h = H-82 (:85-87, :117-119).
	int32 ListY() const { return 49; }
	int32 ListH() const { return FMath::Max(0, GuiH - 82); }
	int32 ListX(int32 ListIdx) const { return ListIdx == 0 ? GuiW / 2 - 15 - 200 : GuiW / 2 + 15; } // repositionElements (PackSelectionScreen.java:167-173)
	const TArray<FPack>& List(int32 ListIdx) const { return ListIdx == 0 ? Available : Selected; }
	TArray<FPack>& ListMut(int32 ListIdx) { return ListIdx == 0 ? Available : Selected; }
	bool MatchesFilter(const FPack& P) const; // filterEntries (PackSelectionScreen.java:146-162): id, title or description contains the lowercased search
	int32 RowCount(int32 ListIdx) const { return List(ListIdx).Num() + 1; } // the HeaderEntry plus the packs (TransferableSelectionList.java:63-67)
	int32 ContentHeight(int32 ListIdx) const { return 13 + 36 * List(ListIdx).Num() + 4; } // header 13 = (int)(9.0F*1.5F) (TransferableSelectionList.java:63), rows 36 (TransferableSelectionList.java:39), +4 (AbstractSelectionList.java:193-202)
	int32 MaxScroll(int32 ListIdx) const { return FMath::Max(0, ContentHeight(ListIdx) - ListH()); }
	int32 ScrollerHeight(int32 ListIdx) const { return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight(ListIdx)), 32, FMath::Max(ListH() - 8, 32)); } // (AbstractScrollArea.java:99-103)
	double Scroll(int32 ListIdx) const { return ListIdx == 0 ? AvailScroll : SelScroll; }
	void SetScroll(int32 ListIdx, double V) { if (ListIdx == 0) AvailScroll = FMath::Clamp(V, 0.0, (double)MaxScroll(0)); else SelScroll = FMath::Clamp(V, 0.0, (double)MaxScroll(1)); }
	int32 ScrollBarX(int32 ListIdx) const { return ListX(ListIdx) + 196 + 6 + 2; } // getRowLeft + rowWidth + scrollbarWidth + 2 (AbstractSelectionList.java:291-294, TransferableSelectionList.java:46-48,51-53)
	int32 ScrollBarY(int32 ListIdx) const { return MaxScroll(ListIdx) == 0 ? ListY() : FMath::Max(ListY(), (int32)(Scroll(ListIdx) * (double)(ListH() - ScrollerHeight(ListIdx)) / MaxScroll(ListIdx)) + ListY()); } // (AbstractScrollArea.java:109-113)
	int32 RowTop(int32 ListIdx, int32 Idx) const { return ListY() + 2 - (int32)Scroll(ListIdx) + (Idx == 0 ? 0 : 13 + 36 * (Idx - 1)); } // getFirstEntryY = getY + 2 (AbstractSelectionList.java:100-102), header 13 then 36 rows (repositionEntries :139-148)
	bool DoneActive() const { return Selected.Num() > 0; } // doneButton.active = !selectedPackList.children().isEmpty (PackSelectionScreen.java:207-209)
};

// Q344: one built-in datapack row for the data pack screen (ServerPacksSource.java:31-35,57-69). Title = the pack title
// (vanilla translatable dataPack.vanilla.name ServerPacksSource.java:32, FEATURE literal id :57-59); DescText = the raw
// description (dataPack.vanilla.description :24-26 / dataPack.<id>.description Main.java:167,175,181); bFeature picks the
// pack.source.feature vs pack.source.builtin decoration (PackSource.java:10-11); bBottom = Position.BOTTOM (vanilla,
// ServerPacksSource.java:34) vs TOP (FEATURE, :35).
FMCPackScreen::FPack MCPack_DataBuiltIn(const FString& Id, const FMCRichText& Title, const FString& DescText, bool bFeature, bool bBottom);

// Q350: list the packs of a folder like FolderRepositorySource.discoverPacks (FolderRepositorySource.java:66-85) with the
// PackDetector rules (PackDetector.java:36-41): sub-folders holding a regular pack.mcmeta and .zip files holding one at
// their root. Each entry appended to Out: id = "file/" + name, title = literal name (FolderRepositorySource.java:61-64),
// description and supported formats from pack.mcmeta (Pack.java:45-72, PackMetadataSection.java:11-28); packs without a
// readable description are skipped like Java's null packs (FolderRepositorySource.java:51-54). Unsorted; the caller sorts.
void MCPack_ListDataFolder(const FString& Dir, TArray<FMCPackScreen::FPack>& Out, bool bClient = false); // bClient: resource packs (format 104)
bool MCPack_Icon(const FString& Path, TArray<uint8>& Png); // pack.png of a zip or folder pack
void MCPacks_Want(const FString& Id, bool bOn); // PackRepository.addPack / removePack, saved in the options; the caller reloads