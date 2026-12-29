// Q364 narrator: GameNarrator.java + NarratorStatus.java (26.4 source) on Windows SAPI (sapi.h ISpVoice).
// Ctrl+B cycling lives in MCUnrealPlayerController (KeyboardHandler.java:497-504), chat hooks in MCHudChat.cpp (ChatListener.java).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Templates/Function.h"

struct FMCNarratorRunnable; // the one voice worker thread, defined in MCNarrator.cpp; owns the ISpVoice lifetime

struct FMCNarrator
{
	enum { StatusOff = 0, StatusAll = 1, StatusChat = 2, StatusSystem = 3 }; // NarratorStatus.java:10-13 ids; byId wraps with mod 4 (:19-21)

	void SayChatQueued(const FString& Message);        // GameNarrator.java:25-29: spoken only when the status narrates chat (NarratorStatus.java:37-39)
	void SaySystemChatQueued(const FString& Message);  // GameNarrator.java:31-35: spoken when the status narrates system or chat (NarratorStatus.java:45-47)
	void SaySystemQueued(const FString& Message);      // GameNarrator.java:37-41: spoken when the status narrates system (NarratorStatus.java:41-43)
	void SaySystemNow(const FString& Message);         // GameNarrator.java:55-63: clear the queue, then speak immediately with interrupt
	void UpdateNarratorStatus(int32 Status);           // GameNarrator.java:79-97: clear, announce the new status (even OFF), show the toggle toast
	bool IsActive() const;                             // GameNarrator.java:99-101 narrator.active(): false with -mcnoinput; Windows SAPI is always there otherwise
	void Clear();                                      // GameNarrator.java:103-107: flush the queued speech unless the current status is OFF

private:
	struct FSpeech { FString Text; float Volume = 1.0F; bool bInterrupt = false; bool bLast = false; }; // one queued utterance; bLast = the OFF cycle's final message: the thread speaks it, then exits

	void EnsureStarted();                                             // lazily start the single voice thread + ISpVoice; default OFF => no thread and no COM object exists
	void Push(const FSpeech& Speech);                                  // queue one utterance; the voice thread picks it up (narrator.say)
	void NarrateMessage(const FString& Message, bool bInterrupt, bool bLast = false); // GameNarrator.java:65 GameNarrator.java:65-67
	void NarrateNotInterrupting(const FString& Message);               // GameNarrator.java:43-49: skip empty messages, log, speak without interrupting
	float FinalVoiceVolume() const;                                    // Options.java:1342-1344 getFinalSoundSourceVolume(VOICE): soundCategory_voice * soundCategory_master
	int32 GetStatus() const;                                           // GameNarrator.java:69-71 options.narrator().get(), wrapped to 0..3 like NarratorStatus.byId (:19-21)
	bool WorkerPop(FSpeech& OutSpeech);                                 // worker side: wait for the next utterance; false = the queue drained and the OFF cycle asked the thread to stop
	static const TCHAR* StatusKey(int32 Status);                       // NarratorStatus.java:10-13 name keys ("options.narrator.off"/".all"/".chat"/".system")

	mutable FCriticalSection Lock;             // guards Queue/bThreadStopping/bThreadLive
	mutable TArray<FSpeech> Queue;             // utterances waiting for the voice thread (Narrator's internal queue)
	FRunnableThread* Thread = nullptr;         // the ONE background thread, alive only while the narrator is on
	bool bThreadStopping = false;              // set by the OFF cycle: the thread drains the queue, speaks the last message, then exits
	bool bThreadLive = false;                  // the voice thread is running; guarded by Lock
	friend struct FMCNarratorRunnable;
};

extern FMCNarrator GMCNarrator; // singleton like GMCOptions / GMCHud

// ---- What a screen says (gui/narration: ScreenNarrationCollector, NarrationElementOutput, GroupNarration, NarratableEntry; the timers of Screen.java:563-712) ----
// A screen calls MCNarrate_Screen once a frame while it is drawn, and MCNarrate_Input after each key or click it was given. Nothing else is needed:
// opening it speaks the title and the first widget, moving the focus or the mouse speaks what changed.
enum class EMCNarrated : uint8 { Title, Position, Hint, Usage }; // NarratedElementType, in the order they are spoken
enum class EMCNarrationTrigger : uint8 { System, Keyboard, Mouse }; // NarrationTrigger

FString MCNarrate_Text(const TCHAR* Key, const TArray<FString>& Args);         // a translation with its arguments (%s, %d, %1$s, %%)
FMCRichText MCNarrate_Rich(const TCHAR* Key, const TArray<FMCRichText>& Args); // the same with styled arguments

struct FMCNarrationOutput // NarrationElementOutput
{
	struct FMCNarrationCollector* To = nullptr; int32 Depth = 0; EMCNarrationTrigger Trigger = EMCNarrationTrigger::System;
	void Add(EMCNarrated Type, const FString& Text) const;
	FMCNarrationOutput Nest() const { FMCNarrationOutput O = *this; ++O.Depth; return O; }
	void ListPosition(int32 Index, int32 Count, const TCHAR* Key = TEXT("narrator.position.list")) const; // GroupNarration.list(key).narratePosition
	void GridPosition(int32 Index, int32 Count, int32 Columns) const;                                    // GroupNarration.grid(columns, ..).narratePosition
	void GroupUsage(int32 Count, const TCHAR* Key, int32 Axis = 0) const;                                // GroupNarration.narrateUsage; Axis 0 any, 1 horizontal, 2 vertical
};

struct FMCNarrationCollector // ScreenNarrationCollector
{
	struct FEntry { EMCNarrated Type; int32 Depth; FString Text; int32 Generation = -1; bool bNarrated = false; };
	TArray<FEntry> Entries; int32 Generation = 0;  // sorted by type, then depth
	FString Collect(bool bForce);                  // collectNarrationText
};

struct FMCNarratable // NarratableEntry: only widgets that are visible and active, in the order of the screen (inactive buttons are never spoken, NarratableEntry.isActive)
{
	int32 Id = 0; bool bFocused = false, bHovered = false; TFunction<void(const FMCNarrationOutput&)> Update;
};
FMCNarratable MCNarrate_Button(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered);   // AbstractWidget.defaultButtonNarrationText + the tooltip as hint
FMCNarratable MCNarrate_Checkbox(int32 Id, const FString& Label, const FString& Tooltip, bool bSelected, bool bFocused, bool bHovered); // Checkbox.updateWidgetNarration
FMCNarratable MCNarrate_Slider(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered, bool bCanChange = true); // AbstractSliderButton.updateWidgetNarration; bCanChange = canChangeValue
FMCNarratable MCNarrate_Box(int32 Id, const FString& Label, const FString& Value, bool bFocused, bool bHovered);        // EditBox and MultiLineEditBox
FMCNarratable MCNarrate_Message(int32 Id, const FString& Text, bool bFocused, bool bHovered);                           // FocusableTextWidget

void MCNarrate_Screen(const FString& Screen, const FString& Title, double NowMs, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation = true); // Screen = any text that names this one opening of the screen; Title = getNarrationMessage
void MCNarrate_Input(EMCNarrationTrigger By);       // afterKeyboardAction, afterMouseAction; System = scheduleNarration
bool MCNarrate_LastWasKeyboard();                   // Minecraft.getLastInputType().isKeyboard, as far as MCNarrate_Input was told
