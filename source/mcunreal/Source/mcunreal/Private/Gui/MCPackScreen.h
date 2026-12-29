// Choosing packs: on the left those that are there, on the right those in use.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCConfirmScreens.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCRowList.h"

struct FMCPackScreen
{
	enum class EAction : uint8 { None, OpenFolder, Done }; enum EFit : uint8 { Fits, Newer, Older, Unsure }; // Newer: made for a newer game
	struct FPack { FString Id, Features, IconPath; FMCRichText Title, Description; EFit Fit = Fits; bool bRequired = false, bBelow = false; }; // Features: what of the game it turns on; bBelow: it goes under the others
	TArray<FPack> Available, Selected; FString PackDir; int32 GuiW = 427, GuiH = 240; TFunction<void()> OnOpenFolder; TFunction<void(const TArray<FString>&)> OnDone;
	void Open(); void Open(const TArray<FPack>& In, const TArray<FPack>& InUse); void Refresh(TArray<FPack> All); TArray<FString> Chosen() const; void Choose(const TArray<FString>& Ids); bool Escape(); void DropFiles(const TArray<FString>& Files); // Open(): the resource packs; Refresh: the packs that are there now; Choose: one above the other; Escape: false - the page itself may close
	void Layout(int32 W, int32 H); void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); EAction Click(int32 Mx, int32 My); void Wheel(double By); void Drag(int32 Mx, int32 My, double dY) { for (FMCRowList& R : Lists) R.Drag(My, dY); } void Release() { for (FMCRowList& R : Lists) R.bHeld = false; } void Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C);
private:
	enum EPart { None, Take, Drop, Up, Down }; FMCEditBox Search; FMCRichText Title; FMCRowList Lists[2]; TArray<int32> Shown[2]; TSharedPtr<FMCNotice> Over; FString Seen; double NextLook = 0; int32 Side = 1, On = -1; bool bResource = false; // Shown: the packs that fit what was typed; Over: a question in front; Side, On: the pack with the focus
	TArray<FPack>& Packs(int32 S) { return S ? Selected : Available; } bool Can(int32 S, int32 I, EPart P) const; static EPart PartAt(int32 S, FIntPoint In); void Do(int32 S, int32 I, EPart P); void Reset(); void Look(double NowMs); void Row(FMCGuiList& L, int32 S, int32 I, int32 Y, FIntPoint M); void Copy(const TArray<FString>& Files); TArray<FMCButton> Buttons() const; template <typename T> T& Ask(const TCHAR* Key);
};
FMCPackScreen::FPack MCPack_BuiltIn(const FString& Id, const FMCRichText& Title, const FString& About, bool bFeature = false);
void MCPack_ListDataFolder(const FString& Dir, TArray<FMCPackScreen::FPack>& Out, bool bResource = false); // the packs in a folder
bool MCPack_Icon(const FString& Path, TArray<uint8>& Png);
void MCPacks_Want(const FString& Id, bool bOn); // a pack of the game itself on or off
