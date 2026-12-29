// Q364 narrator: GameNarrator.java + NarratorStatus.java (26.4 source) spoken through Windows SAPI.
// One background thread owns the COM apartment and the ISpVoice; default OFF => neither exists.
#include "Gui/MCNarrator.h"
#include "Gui/MCHud.h"         // GMCHud.Toasts for the toggle toast (GameNarrator.java:82-96)
#include "Gui/MCGuiOps.h"      // MCPlainText for the toast texts
#include "Gui/MCTooltip.h"     // MCLang
#include "Player/MCOptions.h"  // GMCOptions: narrator, narratorHotkey, soundCategory_voice/master
#include "mcunreal.h"          // LogMCUnreal for the narrated-message log line (GameNarrator.java:73-77)
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"  // FParse::Param for -mcnoinput
#include "Windows/AllowWindowsPlatformTypes.h"
#include <sapi.h>              // ISpVoice, CLSID_SpVoice, SPF_ASYNC/SPF_PURGEBEFORESPEAK (com.mojang.text2speech WindowsNarrator's backend)
#include "Windows/HideWindowsPlatformTypes.h"

FMCNarrator GMCNarrator; // the singleton the controller, MCHudChat and MCOptionsScreens use

namespace
{
	// GameNarrator.logNarratedMessage (:73-77): debug-level only when running in an IDE
	void MCN_LogNarrated(const FString& Message) { UE_LOG(LogMCUnreal, Verbose, TEXT("Narrating: %s"), *Message.Replace(TEXT("\n"), TEXT("\\n"))); }
}

// The voice worker: COM init + ISpVoice creation happen HERE, on this one thread, never on the game thread.
struct FMCNarratorRunnable : FRunnable
{
	virtual uint32 Run() override
	{
		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		ISpVoice* Voice = nullptr;
		if (SUCCEEDED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&Voice)))
		{
			for (;;)
			{
				FMCNarrator::FSpeech Speech;
				if (!GMCNarrator.WorkerPop(Speech)) break; // the queue drained and the OFF cycle asked the thread to stop
				Voice->SetVolume((USHORT)(FMath::Clamp(Speech.Volume, 0.0F, 1.0F) * 100.0F)); // narrator.say(message, interrupt, volume): volume * 100 per utterance
				// interrupt => SPF_PURGEBEFORESPEAK drops whatever is still queued; the OFF cycle's final message speaks
				// synchronously (flags 0) so the audio finishes before the thread exits and COM uninitializes
				const ULONG Flags = Speech.bLast ? 0UL : (Speech.bInterrupt ? (ULONG)(SPF_ASYNC | SPF_PURGEBEFORESPEAK) : (ULONG)SPF_ASYNC);
				Voice->Speak(*Speech.Text, Flags, nullptr);
			}
			Voice->Release();
		}
		CoUninitialize();
		return 0;
	}
	virtual void Stop() override {} // the OFF cycle stops the thread through bThreadStopping, not here
};

const TCHAR* FMCNarrator::StatusKey(int32 Status)
{
	static const TCHAR* Keys[] = { TEXT("options.narrator.off"), TEXT("options.narrator.all"), TEXT("options.narrator.chat"), TEXT("options.narrator.system") }; // NarratorStatus.java:10-13 name keys
	return Keys[FMath::Clamp(Status, 0, 3)];
}

int32 FMCNarrator::GetStatus() const
{
	const int32 V = FMath::FloorToInt(GMCOptions.Get(TEXT("narrator"))); // options.narrator().get() (GameNarrator.java:69-71); Load does not clamp, so wrap like byId (NarratorStatus.java:19-21)
	return (V % 4 + 4) % 4;
}

bool FMCNarrator::IsActive() const
{
	// narrator.active() (GameNarrator.java:99-101): Windows SAPI is always present; -mcnoinput forces the narrator inactive
	return !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput"));
}

void FMCNarrator::Clear()
{
	// GameNarrator.java:103-107: flush the queue only when the status is not OFF and the narrator is active
	if (GetStatus() != StatusOff && IsActive()) { FScopeLock Scope(&Lock); Queue.Reset(); }
}

float FMCNarrator::FinalVoiceVolume() const
{
	// Options.java:1342-1344 getFinalSoundSourceVolume: the category volume times the master volume (VOICE source)
	return (float)GMCOptions.Get(TEXT("soundCategory_voice")) * (float)GMCOptions.Get(TEXT("soundCategory_master"));
}

void FMCNarrator::EnsureStarted()
{
	FScopeLock Scope(&Lock);
	bThreadStopping = false; // re-enabled before the old thread noticed the OFF: keep it running
	if (bThreadLive) return;
	bThreadLive = true;
	if (Thread) { Thread->WaitForCompletion(); delete Thread; Thread = nullptr; } // the previous cycle's finished thread object; bThreadLive is false, so this only waits out its last instructions
	Thread = FRunnableThread::Create(new FMCNarratorRunnable(), TEXT("MCNarratorVoice"));
	if (!Thread) bThreadLive = false; // thread creation failed: stay silent, as an unavailable narrator would
}

void FMCNarrator::Push(const FSpeech& Speech)
{
	if (!IsActive()) return; // -mcnoinput: the narrator is inactive and narrator.say is a no-op, as Java's inactive Narrator does nothing
	EnsureStarted(); // first say/cycle starts the one voice thread; default OFF never reaches here
	FScopeLock Scope(&Lock);
	Queue.Add(Speech);
}

void FMCNarrator::NarrateMessage(const FString& Message, bool bInterrupt, bool bLast)
{
	// GameNarrator.java:65-67: narrator.say(message, interrupt, options.getFinalSoundSourceVolume(SoundSource.VOICE))
	FSpeech S; S.Text = Message; S.Volume = FinalVoiceVolume(); S.bInterrupt = bInterrupt; S.bLast = bLast;
	Push(S);
}

void FMCNarrator::NarrateNotInterrupting(const FString& Message)
{
	// GameNarrator.java:43-49: getString, skip empty, log, narrateMessage(message, false)
	if (Message.IsEmpty()) return;
	MCN_LogNarrated(Message);
	NarrateMessage(Message, false);
}

void FMCNarrator::SayChatQueued(const FString& Message)
{
	// GameNarrator.java:25-29: gated by shouldNarrateChat (NarratorStatus.java:37-39: ALL or CHAT)
	const int32 S = GetStatus();
	if (S != StatusAll && S != StatusChat) return;
	NarrateNotInterrupting(Message);
}

void FMCNarrator::SaySystemChatQueued(const FString& Message)
{
	// GameNarrator.java:31-35: gated by shouldNarrateSystemOrChat (NarratorStatus.java:45-47: ALL, CHAT or SYSTEM)
	const int32 S = GetStatus();
	if (S == StatusOff) return;
	NarrateNotInterrupting(Message);
}

void FMCNarrator::SaySystemQueued(const FString& Message)
{
	// GameNarrator.java:37-41: gated by shouldNarrateSystem (NarratorStatus.java:41-43: ALL or SYSTEM)
	const int32 S = GetStatus();
	if (S != StatusAll && S != StatusSystem) return;
	NarrateNotInterrupting(Message);
}

void FMCNarrator::SaySystemNow(const FString& Message)
{
	// GameNarrator.java:55-63: system status only, non-empty; narrator.clear() then an interrupting say
	if (GetStatus() != StatusAll && GetStatus() != StatusSystem) return;
	if (Message.IsEmpty()) return;
	MCN_LogNarrated(Message);
	if (IsActive())
	{
		Clear(); // :59 narrator.clear() — the status is non-OFF here, so Clear()'s gate matches
		NarrateMessage(Message, true); // :60 narrateMessage(message, true)
	}
}

void FMCNarrator::UpdateNarratorStatus(int32 Status)
{
	Clear(); // GameNarrator.java:80: the caller already stored the new status (Options.java:958 onSet runs after set), so Clear() gates on it like Java
	const FString Announce = FString::Printf(TEXT("%s : %s"), *MCLang(TEXT("options.narrator")), *MCLang(StatusKey(Status))); // :81 translatable("options.narrator").append(" : ").append(status.getName()).getString()
	NarrateMessage(Announce, true, Status == StatusOff); // :81 narrateMessage(announce, true): spoken with interrupt whatever the new status is, even OFF; the OFF announce is the thread's last message
	if (Status == StatusOff) { FScopeLock Scope(&Lock); bThreadStopping = true; } // :103-107 no speech while OFF => the thread drains, speaks the announce, then exits
	// GameNarrator.java:82-96 toggle toast: SystemToast.addOrUpdate with NARRATOR_TOGGLE (displayTime 5000 default, SystemToast.java:196,214-216)
	FMCRichText MCTitle, MCMsg; // the message is null for the OFF toast (:85), the status name when enabled (:87), notavailable otherwise (:92-94)
	if (IsActive())
	{
		if (Status == StatusOff) MCTitle = MCPlainText(MCLang(TEXT("narrator.toast.disabled"))); // :84-85: disabled toast, no subtitle
		else { MCTitle = MCPlainText(MCLang(TEXT("narrator.toast.enabled"))); MCMsg = MCPlainText(MCLang(StatusKey(Status))); } // :86-88: enabled toast with the status name as the message
	}
	else { MCTitle = MCPlainText(MCLang(TEXT("narrator.toast.disabled"))); MCMsg = MCPlainText(MCLang(TEXT("options.narrator.notavailable"))); } // :89-95: narrator not available
	GMCHud.Toasts.AddSystemToast(MCToastId::NarratorToggle, MCTitle, MCMsg, -1.0);
}

bool FMCNarrator::WorkerPop(FSpeech& OutSpeech)
{
	for (;;)
	{
		{
			FScopeLock Scope(&Lock);
			if (!Queue.IsEmpty()) { OutSpeech = Queue[0]; Queue.RemoveAt(0); return true; }
			if (bThreadStopping) { bThreadLive = false; return false; } // the OFF cycle drained the queue: the thread exits; the next EnsureStarted recreates it
		}
		FPlatformProcess::Sleep(0.05f); // small poll; the narration latency is invisible
	}
}

// ---- Screens ----
FMCRichText MCNarrate_Rich(const TCHAR* Key, const TArray<FMCRichText>& Args) // TranslatableContents.decomposeTemplate
{
	const FString T = MCLang(Key); FMCRichText Out; FString Plain; int32 Next = 0; const auto Flush = [&] { if (!Plain.IsEmpty()) { FMCTextRun R; R.Text = Plain; Out.Add(R); Plain.Reset(); } };
	for (int32 i = 0; i < T.Len(); ++i)
	{
		if (T[i] != '%' || i + 1 >= T.Len()) { Plain.AppendChar(T[i]); continue; }
		if (T[i + 1] == '%') { Plain.AppendChar('%'); ++i; continue; }
		int32 j = i + 1, Index = 0; while (j < T.Len() && FChar::IsDigit(T[j])) Index = Index * 10 + (T[j++] - '0');
		const bool bIndexed = j > i + 1 && j < T.Len() && T[j] == '$'; if (bIndexed) ++j; else j = i + 1;
		if (j >= T.Len() || (T[j] != 's' && T[j] != 'd')) { Plain.AppendChar(T[i]); continue; }
		const int32 Which = bIndexed ? Index - 1 : Next++; Flush(); if (Args.IsValidIndex(Which)) Out.Append(Args[Which]); i = j;
	}
	Flush(); return Out;
}
FString MCNarrate_Text(const TCHAR* Key, const TArray<FString>& Args) { TArray<FMCRichText> A; for (const FString& S : Args) A.Add(MCPlainText(S)); return MCTextString(MCNarrate_Rich(Key, A)); }

void FMCNarrationOutput::Add(EMCNarrated Type, const FString& Text) const // ScreenNarrationCollector.Output.add + NarrationEntry.update
{
	TArray<FMCNarrationCollector::FEntry>& A = To->Entries; int32 i = 0; while (i < A.Num() && (A[i].Type < Type || (A[i].Type == Type && A[i].Depth < Depth))) ++i;
	if (i >= A.Num() || A[i].Type != Type || A[i].Depth != Depth) { FMCNarrationCollector::FEntry E; E.Type = Type; E.Depth = Depth; A.Insert(E, i); }
	FMCNarrationCollector::FEntry& E = A[i]; if (E.Text != Text) { E.Text = Text; E.bNarrated = false; } else if (E.Generation + 1 != To->Generation) E.bNarrated = false; E.Generation = To->Generation;
}
void FMCNarrationOutput::ListPosition(int32 Index, int32 Count, const TCHAR* Key) const { if (Index >= 0 && Count > 1) Add(EMCNarrated::Position, MCNarrate_Text(Key, { LexToString(Index + 1), LexToString(Count) })); }
void FMCNarrationOutput::GridPosition(int32 Index, int32 Count, int32 Columns) const
{
	if (Index >= 0 && Count > 1) Add(EMCNarrated::Position, MCNarrate_Text(TEXT("narrator.position.grid"), { LexToString(Index % Columns + 1), LexToString(FMath::Min(Columns, Count)), LexToString(Index / Columns + 1), LexToString((Count + Columns - 1) / Columns) }));
}
void FMCNarrationOutput::GroupUsage(int32 Count, const TCHAR* Key, int32 Axis) const
{
	if (Count > 1) Add(EMCNarrated::Usage, MCNarrate_Text(Key, { MCLang(Axis == 1 ? TEXT("narration.group_navigation.usage.direction.horizontal") : Axis == 2 ? TEXT("narration.group_navigation.usage.direction.vertical") : TEXT("narration.group_navigation.usage.direction.any")) }));
}
FString FMCNarrationCollector::Collect(bool bForce) // collectNarrationText
{
	FString Out; bool bFirst = true; for (FEntry& E : Entries) if (E.Generation == Generation && (bForce || !E.bNarrated)) { if (!bFirst) Out += TEXT(". "); bFirst = false; Out += E.Text; E.bNarrated = true; } return Out;
}

static FMCNarratable MCNarr_Make(int32 Id, bool bFocused, bool bHovered, TFunction<void(const FMCNarrationOutput&)> Update) { FMCNarratable N; N.Id = Id; N.bFocused = bFocused; N.bHovered = bHovered; N.Update = MoveTemp(Update); return N; }
FMCNarratable MCNarrate_Button(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered)
{
	return MCNarr_Make(Id, bFocused, bHovered, [=](const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.button"), { Label })); O.Add(EMCNarrated::Usage, MCLang(bFocused ? TEXT("narration.button.usage.focused") : TEXT("narration.button.usage.hovered"))); if (!Tooltip.IsEmpty()) O.Add(EMCNarrated::Hint, Tooltip); });
}
FMCNarratable MCNarrate_Checkbox(int32 Id, const FString& Label, const FString& Tooltip, bool bSelected, bool bFocused, bool bHovered)
{
	return MCNarr_Make(Id, bFocused, bHovered, [=](const FMCNarrationOutput& O)
	{
		O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.button"), { Label })); // Checkbox does not change createNarrationMessage
		O.Add(EMCNarrated::Usage, MCLang(*FString::Printf(TEXT("narration.checkbox.usage.%s.%s"), bFocused ? TEXT("focused") : TEXT("hovered"), bSelected ? TEXT("uncheck") : TEXT("check")))); if (!Tooltip.IsEmpty()) O.Add(EMCNarrated::Hint, Tooltip);
	});
}
FMCNarratable MCNarrate_Slider(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered, bool bCanChange)
{
	return MCNarr_Make(Id, bFocused, bHovered, [=](const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.slider"), { Label })); O.Add(EMCNarrated::Usage, MCLang(!bFocused ? TEXT("narration.slider.usage.hovered") : bCanChange ? TEXT("narration.slider.usage.focused") : TEXT("narration.slider.usage.focused.keyboard_cannot_change_value"))); if (!Tooltip.IsEmpty()) O.Add(EMCNarrated::Hint, Tooltip); });
}
FMCNarratable MCNarrate_Box(int32 Id, const FString& Label, const FString& Value, bool bFocused, bool bHovered)
{
	return MCNarr_Make(Id, bFocused, bHovered, [=](const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, MCNarrate_Text(TEXT("gui.narrate.editBox"), { Label, Value })); });
}
FMCNarratable MCNarrate_Message(int32 Id, const FString& Text, bool bFocused, bool bHovered) { return MCNarr_Make(Id, bFocused, bHovered, [=](const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, Text); }); }

namespace
{
	struct FMCNarrScreen // the narration fields of the open Screen (Screen.java:87-92)
	{
		FString Name; FMCNarrationCollector State; double Next = TNumericLimits<double>::Max(), Suppress = TNumericLimits<double>::Lowest(); EMCNarrationTrigger By = EMCNarrationTrigger::System; int32 Last = MIN_int32; uint64 Frame = 0; double Mx = 0, My = 0;
	};
	FMCNarrScreen GNarrScreen; bool bNarrKeyboard = false;

	void MCNarr_Run(bool bOnlyChanged, EMCNarrationTrigger By, const FString& Title, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation) // runNarration + updateNarrationState + updateNarratedWidget
	{
		FMCNarrScreen& S = GNarrScreen; ++S.State.Generation; FMCNarrationOutput O; O.To = &S.State; O.Trigger = By; O.Add(EMCNarrated::Title, Title);
		TArray<FMCNarratable> W; Widgets(W); int32 Best = -1, BestPriority = 0, Low = -1; const int32 LastId = By == EMCNarrationTrigger::Keyboard ? MIN_int32 : S.Last;
		for (int32 i = 0; i < W.Num(); ++i) // findNarratableWidget
		{
			const int32 P = By == EMCNarrationTrigger::Mouse && !W[i].bHovered ? 0 : W[i].bFocused ? 2 : W[i].bHovered ? 1 : 0; // NarrationPriority.of
			if (P == 2) { if (W[i].Id != LastId) { Best = i; BestPriority = 2; break; } Low = i; } else if (P > BestPriority) { Best = i; BestPriority = P; }
		}
		if (Best < 0 && Low >= 0) { Best = Low; BestPriority = 2; }
		if (Best >= 0)
		{
			if (BestPriority == 2) S.Last = W[Best].Id;
			if (W.Num() > 1) { O.Add(EMCNarrated::Position, MCNarrate_Text(TEXT("narrator.position.screen"), { LexToString(Best + 1), LexToString(W.Num()) })); if (BestPriority == 2) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.component_list.usage"))); }
			W[Best].Update(O.Nest());
		}
		else if (bNavigation) O.Add(EMCNarrated::Usage, MCLang(TEXT("narrator.screen.usage")));
		const FString Text = S.State.Collect(!bOnlyChanged); if (!Text.IsEmpty()) GMCNarrator.SaySystemNow(Text);
	}
}

void MCNarrate_Input(EMCNarrationTrigger By) // afterKeyboardAction :591, afterMouseAction :587, scheduleNarration :579
{
	if (By != EMCNarrationTrigger::System) bNarrKeyboard = By == EMCNarrationTrigger::Keyboard;
	GNarrScreen.Next = FPlatformTime::Seconds() * 1000.0 + (By == EMCNarrationTrigger::System ? 0.0 : 200.0); GNarrScreen.By = By; GNarrScreen.Suppress = TNumericLimits<double>::Lowest();
}
bool MCNarrate_LastWasKeyboard() { return bNarrKeyboard; }

void MCNarrate_Screen(const FString& Screen, const FString& Title, double, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation)
{
	if (!GMCNarrator.IsActive()) return; // shouldRunNarration
	FMCNarrScreen& S = GNarrScreen; const double Now = FPlatformTime::Seconds() * 1000.0;
	if (S.Name != Screen || GFrameCounter > S.Frame + 2) // init: triggerImmediateNarration(false), then quiet until the next key, or two seconds after a click (Screen.java:399-403)
	{
		S = FMCNarrScreen(); S.Name = Screen; S.Mx = GMCHud.MouseX; S.My = GMCHud.MouseY; MCNarr_Run(false, EMCNarrationTrigger::System, Title, Widgets, bNavigation);
		S.Suppress = bNarrKeyboard ? TNumericLimits<double>::Max() : Now + 2000.0;
	}
	S.Frame = GFrameCounter;
	if (GMCHud.MouseX != S.Mx || GMCHud.MouseY != S.My) { S.Mx = GMCHud.MouseX; S.My = GMCHud.MouseY; S.Next = Now + 750.0; S.By = EMCNarrationTrigger::Mouse; bNarrKeyboard = false; } // afterMouseMove :583
	if (Now > S.Next && Now > S.Suppress) { MCNarr_Run(true, S.By, Title, Widgets, bNavigation); S.Next = TNumericLimits<double>::Max(); } // handleDelayedNarration :599
}
