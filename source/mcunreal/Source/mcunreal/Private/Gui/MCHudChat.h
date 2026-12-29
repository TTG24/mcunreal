// MCHudChat.h: the chat: what was said, the lines of it that are on the screen, and the box to write in.
#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Gui/MCCommandHelp.h"
#include "Gui/MCEditBox.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTextActs.h"
#include "Net/MCReport.h"

class UMCConnection;
bool MCChat_Allows(bool bCommands);         // the option "chat": all of it, only commands, or nothing
bool MCChat_Shows(EMCMessageSource From);

struct FMCChat
{
	enum ETag : uint8 { None, System, NotSecure, Modified, Error }; // the mark beside a line
	struct FMsg { FMCRichText Text; uint8 Tag = None; EMCMessageSource From = EMCMessageSource::Player; TArray<uint8> Sig; FString Original; int32 Added = 0; }; // Original: as it was signed, when the server changed it
	struct FRow { FMCRichText Text; TSharedPtr<FMsg> Of; bool bLast = false; };                                                                                     // one line of a message
	TArray<TSharedPtr<FMsg>> Messages; TArray<FRow> Rows; int32 Scroll = 0; bool bNewSinceScroll = false;                                                          // the newest first

	void Add(const FMCRichText& Text, uint8 Tag = System, EMCMessageSource From = EMCMessageSource::SystemClient); // the game says something
	void FromServer(const FMCRichText& Text);
	void Hear(FMsg M, TSharedPtr<FMCLoggedMessage> Log = nullptr, const FString& Spoken = FString()); // a player says something; it may wait (the option "chat delay"). Spoken: for the narrator
	void Delete(const TArray<uint8>& Sig); void ShowAll(); void Tick(); void Reset(); void ScrollBy(int32 Lines);
	void Remember(const FString& Line); static FString Normalize(const FString& S);

	FMCEditBox Box; FMCCommandHelp Help; UMCConnection* Conn = nullptr; bool bDraft = false; // Draft: what was not sent last time
	void Open(const FString& Initial); void Close(bool bKeepDraft); bool Key(const FKey& K, bool bShift, bool bCtrl, FString& OutSubmit); void Char(TCHAR C); void Wheel(double By, bool bShift); void Click(bool bShift); void Suggestions(FMCReader& R);
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bOpen) const; void DrawScreen(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs);
private:
	struct FWait { FMsg Msg; TSharedPtr<FMCLoggedMessage> Log; FString Spoken; }; enum class EUnder : uint8 { Nothing, Words, Queue, Restricted };
	TArray<FWait> Waiting; double LastShown = 0, HadDelay = 0; TArray<TPair<TArray<uint8>, int32>> Deletes; TArray<double> Looks; TArray<FString> Recent; int32 HistoryPos = 0; FString HistoryBuffer, Draft; bool bDraftIsCommand = false, bSubmitted = false, bRestrictions = false, bSeeded = false;
	mutable EUnder Under = EUnder::Nothing; mutable TSharedPtr<const FMCTextActs> UnderActs; // what the mouse was on in the last picture
	void Show(const FWait& W); bool Accept(const FWait& W); void Put(TSharedPtr<FMsg> M); void Cut(const TSharedPtr<FMsg>& M); void Rebuild(); bool Take(const TArray<uint8>& Sig, int32& OutWhen); void Edited(); void History(int32 Way); void SetValue(const FString& V); FString Refusal() const; void OpenRestrictions();
};
