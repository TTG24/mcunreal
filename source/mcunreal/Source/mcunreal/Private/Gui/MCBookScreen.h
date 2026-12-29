// MCBookScreen.h: a book: read in the hand or on a lectern, written, and signed.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCMultiLineBox.h"

struct FMCBookScreen
{
	bool bOpen = false;
	void Read(int32 Hand); void Write(int32 Hand); void Stand(int32 ContainerId); // Stand: on a lectern, where the server turns the pages
	void Close(); void Drop() { bOpen = false; Container = -1; }              // Drop: the server closed it
	bool OnLectern() const { return Container >= 0; } bool Typing() const { return bOpen && (PageBox.bFocused || TitleBox.bFocused); }
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); void Click(int32 GuiW, int32 GuiH, double X, double Y, bool bShift); void Key(int32 Vk, bool bShift, bool bCtrl); void Char(TCHAR C);
private:
	enum EPart : int32 { Back, Forward, Done, Sign, Finish, Cancel, Take }; enum EMode : uint8 { Reading, Writing, Signing };
	EMode Mode = Reading; int32 Page = 0, Container = -1, Hand = 0; TArray<FMCRichText> Pages; TArray<FString> Own; FMCMultiLineBox PageBox; FMCEditBox TitleBox; // Own: the pages of a book that is being written
	int32 Count() const { return Mode == Reading ? FMath::Max(1, Pages.Num()) : Own.Num(); } bool Has(EPart Arrow) const; void Turn(int32 By); void Keep(); void ShowPage(); void Press(EPart What); void Send(bool bSigned); void Follow();
	TArray<struct FMCButton> Buttons(int32 GuiW) const; void Lay(int32 GuiW); TSharedPtr<const struct FMCTextActs> WordsAt(int32 GuiW, double X, double Y) const; TArray<FMCRichText> Lines() const;
};
