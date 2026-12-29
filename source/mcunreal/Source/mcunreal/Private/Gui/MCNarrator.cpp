#include "Gui/MCNarrator.h"
#include "Gui/MCRichText.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/CommandLine.h"
#include "Player/MCOptions.h"
#include "mcunreal.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <sapi.h>
#include "Windows/HideWindowsPlatformTypes.h"

FMCNarrator GMCNarrator;

namespace
{
struct FVoice final : FRunnable // the voice of Windows, on a thread that sleeps until there is something to say
{
	struct FWords { FString Text; float Loud; bool bNow; }; FCriticalSection Lock; TArray<FWords> Queue; FEvent* Wake = FPlatformProcess::GetSynchEventFromPool(false);
	static FVoice& Get() { static FVoice* V = [] { FVoice* N = new FVoice; FRunnableThread::Create(N, TEXT("MCNarratorVoice"), 0, TPri_BelowNormal); return N; }(); return *V; }
	void Say(const FString& Text, bool bNow) { if (Text.IsEmpty()) return; UE_LOG(LogMCUnreal, Verbose, TEXT("Narrating: %s"), *Text.Replace(TEXT("\n"), TEXT("\\n"))); { FScopeLock L(&Lock); if (bNow) Queue.Reset(); Queue.Add({ Text, (float)FMath::Clamp(GMCOptions.Get(TEXT("soundCategory_voice")) * GMCOptions.Get(TEXT("soundCategory_master")), 0.0, 1.0), bNow }); } Wake->Trigger(); }
	uint32 Run() override
	{
		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED); ISpVoice* Voice = nullptr; if (FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**)&Voice))) return 1; for (;;)
		{
			TArray<FWords> Next; { FScopeLock L(&Lock); Next = MoveTemp(Queue); Queue.Reset(); } if (!Next.Num()) { Wake->Wait(); continue; } for (const FWords& W : Next) { Voice->SetVolume((USHORT)(W.Loud * 100)); Voice->Speak(*W.Text, SPF_ASYNC | (W.bNow ? SPF_PURGEBEFORESPEAK : 0), nullptr); }
		}
	}
};
int32 Setting() { const int32 V = (int32)GMCOptions.Get(TEXT("narrator")); return V >= 0 && V <= 3 ? V : 0; } FString SettingName(int32 S) { static const TCHAR* const Names[] = { TEXT("options.narrator.off"), TEXT("options.narrator.all"), TEXT("options.narrator.chat"), TEXT("options.narrator.system") }; return MCLang(Names[FMath::Clamp(S, 0, 3)]); }
void Say(const FString& S, bool bNow, std::initializer_list<int32> When) { const int32 Is = Setting(); if (GMCNarrator.IsActive()) for (const int32 W : When) if (W == Is) FVoice::Get().Say(S, bNow); }
}
bool FMCNarrator::IsActive() const { static const bool bVoice = !FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")); return bVoice; }
void FMCNarrator::SayChatQueued(const FString& S) { Say(S, false, { StatusAll, StatusChat }); }
void FMCNarrator::SaySystemChatQueued(const FString& S) { Say(S, false, { StatusAll, StatusChat, StatusSystem }); }
void FMCNarrator::SaySystemQueued(const FString& S) { Say(S, false, { StatusAll, StatusSystem }); }
void FMCNarrator::SaySystemNow(const FString& S) { Say(S, true, { StatusAll, StatusSystem }); }
void FMCNarrator::UpdateNarratorStatus(int32 Status)
{
	const bool bVoice = IsActive(), bOn = bVoice && Status != StatusOff; if (bVoice) FVoice::Get().Say(MCLang(TEXT("options.narrator")) + TEXT(" : ") + SettingName(Status), true); GMCHud.Toasts.AddSystemToast(MCToastId::NarratorToggle, MCPlainText(MCLang(bOn ? TEXT("narrator.toast.enabled") : TEXT("narrator.toast.disabled"))), bOn ? MCPlainText(SettingName(Status)) : bVoice ? FMCRichText() : MCPlainText(MCLang(TEXT("options.narrator.notavailable"))), -1.0);
}

FMCRichText MCNarrate_Rich(const TCHAR* Key, const TArray<FMCRichText>& Args) { return MCText_Fill(MCLang(Key), Args); }
FString MCNarrate_Text(const TCHAR* Key, const TArray<FString>& Args) { TArray<FMCRichText> A; for (const FString& S : Args) A.Add(MCPlainText(S)); return MCTextString(MCNarrate_Rich(Key, A)); }

void FMCNarrationOutput::Add(EMCNarrated Type, const FString& Text) const
{
	TArray<FMCNarrationCollector::FEntry>& All = To->Entries; int32 I = 0; while (I < All.Num() && MakeTuple(All[I].Type, All[I].Depth) < MakeTuple(Type, Depth)) ++I; if (!All.IsValidIndex(I) || All[I].Type != Type || All[I].Depth != Depth) All.Insert({ Type, Depth }, I); FMCNarrationCollector::FEntry& E = All[I]; if (E.Text != Text || E.Generation + 1 != To->Generation) E.bNarrated = false; E.Text = Text; E.Generation = To->Generation; // the same words again right after count as said
}
FString FMCNarrationCollector::Collect(bool bForce) { TArray<FString> New; for (FEntry& E : Entries) if (E.Generation == Generation && (bForce || !E.bNarrated)) { New.Add(E.Text); E.bNarrated = true; } return FString::Join(New, TEXT(". ")); }
static FString Count(int32 N) { return LexToString(N); }
void FMCNarrationOutput::ListPosition(int32 I, int32 N, const TCHAR* Key) const { if (I >= 0 && N > 1) Add(EMCNarrated::Position, MCNarrate_Text(Key, { Count(I + 1), Count(N) })); }
void FMCNarrationOutput::GridPosition(int32 I, int32 N, int32 Columns) const { if (I >= 0 && N > 1) Add(EMCNarrated::Position, MCNarrate_Text(TEXT("narrator.position.grid"), { Count(I % Columns + 1), Count(FMath::Min(Columns, N)), Count(I / Columns + 1), Count(FMath::DivideAndRoundUp(N, Columns)) })); }
void FMCNarrationOutput::GroupUsage(int32 N, const TCHAR* Key, int32 Axis) const { static const TCHAR* const Ways[] = { TEXT("any"), TEXT("horizontal"), TEXT("vertical") }; if (N > 1) Add(EMCNarrated::Usage, MCNarrate_Text(Key, { MCLang(*(FString(TEXT("narration.group_navigation.usage.direction.")) + Ways[FMath::Clamp(Axis, 0, 2)])) })); }

static FMCNarratable Thing(int32 Id, bool bFocused, bool bHovered, const FString& Title, const FString& Usage = FString(), const FString& Hint = FString()) { return { Id, bFocused, bHovered, [Title, Usage, Hint](const FMCNarrationOutput& O) { O.Add(EMCNarrated::Title, Title); if (Usage.Len()) O.Add(EMCNarrated::Usage, Usage); if (Hint.Len()) O.Add(EMCNarrated::Hint, Hint); } }; }
FMCNarratable MCNarrate_Button(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered) { return Thing(Id, bFocused, bHovered, MCNarrate_Text(TEXT("gui.narrate.button"), { Label }), MCLang(bFocused ? TEXT("narration.button.usage.focused") : TEXT("narration.button.usage.hovered")), Tooltip); }
FMCNarratable MCNarrate_Checkbox(int32 Id, const FString& Label, const FString& Tooltip, bool bSelected, bool bFocused, bool bHovered) { return Thing(Id, bFocused, bHovered, MCNarrate_Text(TEXT("gui.narrate.button"), { Label }), MCLang(*FString::Printf(TEXT("narration.checkbox.usage.%s.%s"), bFocused ? TEXT("focused") : TEXT("hovered"), bSelected ? TEXT("uncheck") : TEXT("check"))), Tooltip); }
FMCNarratable MCNarrate_Slider(int32 Id, const FString& Label, const FString& Tooltip, bool bFocused, bool bHovered, bool bCanChange) { return Thing(Id, bFocused, bHovered, MCNarrate_Text(TEXT("gui.narrate.slider"), { Label }), MCLang(!bFocused ? TEXT("narration.slider.usage.hovered") : bCanChange ? TEXT("narration.slider.usage.focused") : TEXT("narration.slider.usage.focused.keyboard_cannot_change_value")), Tooltip); }
FMCNarratable MCNarrate_Box(int32 Id, const FString& Label, const FString& Value, bool bFocused, bool bHovered) { return Thing(Id, bFocused, bHovered, MCNarrate_Text(TEXT("gui.narrate.editBox"), { Label, Value })); }
FMCNarratable MCNarrate_Message(int32 Id, const FString& Text, bool bFocused, bool bHovered) { return Thing(Id, bFocused, bHovered, Text); }

namespace
{
constexpr double Never = 1e300; struct FScreenSpeech { FString Screen; FMCNarrationCollector Said; double Next = Never, Quiet = -Never, Mx = 0, My = 0; EMCNarrationTrigger By = EMCNarrationTrigger::System; int32 Last = MIN_int32; uint64 Frame = 0; }; FScreenSpeech Speech; bool bKeys = false; // Next: when to speak, Quiet: not before that; Last: the thing that had the focus
double Now() { return FPlatformTime::Seconds() * 1000; }
void Tell(bool bAll, EMCNarrationTrigger By, const FString& Title, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation)
{
	++Speech.Said.Generation; const FMCNarrationOutput O{ &Speech.Said, 0, By }; O.Add(EMCNarrated::Title, Title); TArray<FMCNarratable> All; Widgets(All); int32 Best = -1, Rank = 0; for (int32 I = 0; I < All.Num(); ++I) // what has the focus, before what the mouse is on; what was just said, last
	{
		const FMCNarratable& W = All[I]; const bool bSaid = By != EMCNarrationTrigger::Keyboard && W.Id == Speech.Last; const int32 R = By == EMCNarrationTrigger::Mouse && !W.bHovered ? 0 : W.bFocused ? (bSaid ? 1 : 3) : W.bHovered ? 2 : 0; if (R > Rank) { Rank = R; Best = I; }
	}
	if (Best >= 0) { if (All[Best].bFocused) Speech.Last = All[Best].Id; O.ListPosition(Best, All.Num(), TEXT("narrator.position.screen")); if (All.Num() > 1 && All[Best].bFocused) O.Add(EMCNarrated::Usage, MCLang(TEXT("narration.component_list.usage"))); All[Best].Update(O.Nest()); } else if (bNavigation) O.Add(EMCNarrated::Usage, MCLang(TEXT("narrator.screen.usage"))); GMCNarrator.SaySystemNow(Speech.Said.Collect(bAll));
}
}
void MCNarrate_Input(EMCNarrationTrigger By) { constexpr double Soon = 200; if (By != EMCNarrationTrigger::System) bKeys = By == EMCNarrationTrigger::Keyboard; Speech.Next = Now() + (By == EMCNarrationTrigger::System ? 0 : Soon); Speech.By = By; Speech.Quiet = -Never; }
bool MCNarrate_LastWasKeyboard() { return bKeys; }
void MCNarrate_Screen(const FString& Screen, const FString& Title, double, TFunctionRef<void(TArray<FMCNarratable>&)> Widgets, bool bNavigation)
{
	if (!GMCNarrator.IsActive()) return; constexpr double AfterMouse = 750, AfterOpening = 2000; const double T = Now(), Mx = GMCHud.MouseX, My = GMCHud.MouseY; if (Speech.Screen != Screen || GFrameCounter > Speech.Frame + 2) { Speech = FScreenSpeech(); Speech.Screen = Screen; Speech.Mx = Mx; Speech.My = My; Tell(true, EMCNarrationTrigger::System, Title, Widgets, bNavigation); Speech.Quiet = bKeys ? Never : T + AfterOpening; } Speech.Frame = GFrameCounter;
	if (Mx != Speech.Mx || My != Speech.My) { Speech.Mx = Mx; Speech.My = My; Speech.Next = T + AfterMouse; Speech.By = EMCNarrationTrigger::Mouse; bKeys = false; } if (T > Speech.Next && T > Speech.Quiet) { Tell(false, Speech.By, Title, Widgets, bNavigation); Speech.Next = Never; }
}
