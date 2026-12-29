// MCDialogActions.cpp — Q185: FMCDialogScreen::RunAction. Action press -> createAction with the input value getters
// (DialogControlSet.java:47-59; m264/server/dialog/action: StaticAction, CommandTemplate, CustomAll, ParsedTemplate),
// value getters per input type (InputControlHandlers.java:83-207), runAction + handleDialogClickEvent
// (DialogScreen.java:161-200) and Screen.defaultHandleClickEvent (Screen.java:299-358).
#include "Gui/MCDialogScreen.h"
#include "Gui/MCHudChat.h" // FMCChatRunEv

namespace
{
	// Commands.trimOptionalPrefix (Commands.java:283-285).
	FString MCDTrimPrefix(const FString& Cmd) { return Cmd.StartsWith(TEXT("/")) ? Cmd.Right(Cmd.Len() - 1) : Cmd; }

	// StringTag.escapeControlCharacters (StringTag.java:63-72); empty FString = null (no escape), hex upper case (:44,68).
	FString MCDEscapeControl(TCHAR C)
	{
		switch (C)
		{
		case TEXT('\b'): return TEXT("b");
		case TEXT('\t'): return TEXT("t");
		case TEXT('\n'): return TEXT("n");
		case TEXT('\f'): return TEXT("f");
		case TEXT('\r'): return TEXT("r");
		default: return C < TEXT(' ') ? FString::Printf(TEXT("x%02X"), (int32)C) : FString();
		}
	}

	// StringTag.escapeWithoutQuotes (StringTag.java:165-185): text input template substitution (InputControlHandlers.java:198-200).
	FString MCDEscapeWithoutQuotes(const FString& In)
	{
		FString Out;
		for (int32 i = 0; i < In.Len(); ++i)
		{
			const TCHAR C = In[i];
			if (C == TEXT('"') || C == TEXT('\'') || C == TEXT('\\')) { Out += TEXT("\\"); Out += C; }
			else
			{
				const FString E = MCDEscapeControl(C);
				if (!E.IsEmpty()) { Out += TEXT("\\"); Out += E; }
				else Out += C;
			}
		}
		return Out;
	}

	// valueToString (InputControlHandlers.java:151-154), same numbers as MCDialogLayout.cpp:34-38.
	FString MCDActValueString(float V)
	{
		const int32 IV = (int32)V; // (int)v truncates (:152)
		return IV == V ? FString::FromInt(IV) : FString::SanitizeFloat(V);
	}

	// RangeInfo.computeScaledValue (NumberRangeInput.java:57-74) via NumberRangeHandler.scaledValue ((float)sliderValue,
	// InputControlHandlers.java:135-141); same computation as the MCDialogLayout.cpp:163-173 number_range branch.
	float MCDScaledValue(const FMCMCDialogInput& In, float SliderValue)
	{
		float V = In.RangeStart + SliderValue * (In.RangeEnd - In.RangeStart); // Mth.lerp(sliderValue, start, end) (:58)
		if (!In.bHasStep) return V;
		const float Init = In.bHasRangeInitial ? In.RangeInitial : (In.RangeStart + In.RangeEnd) / 2.0F; // initialScaledValue (:81-83)
		const int32 Steps = FMath::FloorToInt((V - Init) / In.Step + 0.5F); // Math.round(deltaToInitial / step) (:66)
		float Result = Init + Steps * In.Step; // (:67)
		const float SliderPos = In.RangeStart == In.RangeEnd ? 0.5F : (Result - In.RangeStart) / (In.RangeEnd - In.RangeStart); // scaledValueToSlider (:77,90-92)
		if (SliderPos < 0.0F || SliderPos > 1.0F) // isOutOfRange (:76-79)
			Result = Init + (Steps - (Steps > 0 ? 1 : (Steps < 0 ? -1 : 0))) * In.Step; // oneStepLess = steps - sign(steps) (:72-73)
		return Result;
	}

	// FNbtTag is move-only; deep copy for the CustomAll additions (CompoundTag.copy, CustomAll.java:24).
	void MCDCloneInto(const FNbtTag& In, FNbtTag& Out);
	TUniquePtr<FNbtTag> MCDCloneTag(const FNbtTag& In)
	{
		TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>();
		MCDCloneInto(In, *T);
		return T;
	}
	void MCDCloneInto(const FNbtTag& In, FNbtTag& Out)
	{
		Out = FNbtTag();
		Out.Type = In.Type; Out.B = In.B; Out.S = In.S; Out.I = In.I; Out.L = In.L; Out.F = In.F; Out.D = In.D; Out.Str = In.Str;
		Out.ByteArray = In.ByteArray; Out.IntArray = In.IntArray; Out.LongArray = In.LongArray;
		Out.ListElementType = In.ListElementType;
		for (const TUniquePtr<FNbtTag>& E : In.List) if (E) Out.List.Add(MCDCloneTag(*E));
		for (const auto& Pair : In.Compound) if (Pair.Value) Out.Compound.Add(Pair.Key, MCDCloneTag(*Pair.Value));
	}

	// StringTemplate.fromString + substitute (StringTemplate.java:8-45,58-72) through ParsedTemplate.instantiate
	// (ParsedTemplate.java:32-35). A malformed template fails the dialog codec at decode (ParsedTemplate.java:21-30);
	// the parser kept the raw string (MCDialog.cpp:154), so a broken one falls back to it here.
	FString MCDInstantiate(const FString& Raw, const TMap<FString, FString>& Args)
	{
		TArray<FString> Segments, Variables;
		const int32 Length = Raw.Len();
		int32 Start = 0;
		int32 FirstDollar = 0;
		int32 Index = Raw.FindChar(TEXT('$'), FirstDollar) ? FirstDollar : -1; // input.indexOf(36) (:13)
		bool bBad = false;
		while (Index != -1)
		{
			if (Index != Length - 1 && Raw[Index + 1] == TEXT('(')) // (:16)
			{
				Segments.Add(Raw.Mid(Start, Index - Start)); // (:17)
				int32 ClosePos = 0;
				const int32 VarEnd = Raw.Mid(Index + 1).FindChar(TEXT(')'), ClosePos) ? ClosePos + Index + 1 : -1; // indexOf(41, index + 1) (:18)
				if (VarEnd == -1) { bBad = true; break; } // "Unterminated macro variable" (:19-21)
				const FString Var = Raw.Mid(Index + 2, VarEnd - Index - 2); // substring(index + 2, variableEnd) (:23)
				for (int32 i = 0; i < Var.Len(); ++i) // isValidVariableName (:24-27,47-56): letter/digit or '_'
					if (!FChar::IsAlpha(Var[i]) && !FChar::IsDigit(Var[i]) && Var[i] != TEXT('_')) { bBad = true; break; }
				if (bBad) break;
				Variables.Add(Var);
				Start = VarEnd + 1;
				int32 NextDollar = 0;
				Index = Raw.Mid(Start).FindChar(TEXT('$'), NextDollar) ? NextDollar + Start : -1; // (:30)
			}
			else
			{
				int32 NextDollar = 0;
				const int32 From = Index + 1;
				Index = Raw.Mid(From).FindChar(TEXT('$'), NextDollar) ? NextDollar + From : -1; // (:32)
			}
		}
		if (bBad || Start == 0) return Raw; // IllegalArgumentException at codec time (:19-27,36-38)
		if (Start != Length) Segments.Add(Raw.Mid(Start)); // trailing segment (:40-42)
		FString Out;
		for (int32 i = 0; i < Variables.Num(); ++i) // substitute (:58-65)
		{
			Out += Segments[i];
			const FString* V = Args.Find(Variables[i]);
			Out += V ? *V : FString(); // arguments.getOrDefault(k, "") (ParsedTemplate.java:33)
		}
		if (Segments.Num() > Variables.Num()) Out += Segments.Last(); // (:66-68)
		return Out;
	}

	// One ValueGetter per input (registered in DialogControlSet.java:29-35): template substitution string + asTag NBT.
	void MCDInputValue(const FMCMCDialogInput& In, const FMCDlgChild& C, FString& OutTemplate, FNbtTag& OutTag)
	{
		if (In.Type == TEXT("boolean")) // BooleanHandler (InputControlHandlers.java:83-97)
		{
			OutTemplate = C.bChecked ? In.OnTrue : In.OnFalse; // asTemplateSubstitution (:87-90)
			OutTag.Type = ENbtType::Byte; OutTag.B = C.bChecked ? 1 : 0; // ByteTag.valueOf(selected) (:92-94)
		}
		else if (In.Type == TEXT("number_range")) // NumberRangeHandler (:99-156)
		{
			const float V = MCDScaledValue(In, (float)C.Slider.Value); // floatValueToSend = scaledValue((float)sliderValue) (:108-110,135-141)
			OutTemplate = MCDActValueString(V); // stringValueToSend = sliderValueToString (:104-106,131-133,143-145)
			OutTag.Type = ENbtType::Float; OutTag.F = V; // FloatTag.valueOf (:109)
		}
		else if (In.Type == TEXT("single_option")) // SingleOptionHandler (:158-167)
		{
			const FString Id = C.CycleEntries.IsValidIndex(C.CycleIndex) ? C.CycleEntries[C.CycleIndex].Id : FString(); // control.getValue().id() (:165)
			OutTemplate = Id; // ValueGetter.of: substitution = id, not escaped (:165; Action.java:44-56)
			OutTag.Type = ENbtType::String; OutTag.Str = Id; // asTag = StringTag.valueOf (Action.java:53)
		}
		else // text (TextInputHandler :169-207)
		{
			const FString& V = C.Kind == FMCDlgChild::EK_MultiBox ? C.Multi.Value : C.Edit.Value; // editBox::getValue (:185,192)
			OutTemplate = MCDEscapeWithoutQuotes(V); // StringTag.escapeWithoutQuotes (:198-200)
			OutTag.Type = ENbtType::String; OutTag.Str = V; // StringTag.valueOf (:202-204)
		}
	}

	// The child built from this input (MCDialogLayout.cpp:151 stores the Input pointer); null when the control is missing.
	const FMCDlgChild* MCDChildOf(const TArray<FMCDlgChild>& Children, const FMCMCDialogInput& In)
	{
		return Children.FindByPredicate([&In](const FMCDlgChild& C) { return C.Input == &In; });
	}
}

void FMCDialogScreen::RunClick(const FMCChatRunEv& Ev)
{
	static const TCHAR* const Types[9] = { TEXT(""), TEXT("run_command"), TEXT("suggest_command"), TEXT("open_url"), TEXT("open_file"), TEXT("show_dialog"), TEXT("custom"), TEXT("change_page"), TEXT("copy_to_clipboard") }; // FMCChatRunEv::Click
	if (Ev.Click == 0 || Ev.Click > 8) return; FMCMCDialogActionData A; A.Type = Types[Ev.Click]; A.Url = Ev.Url; A.Command = Ev.Command; A.Page = Ev.Page; A.Value = Ev.Value; A.Id = Ev.CustomId;
	A.bHasPayload = Ev.bHasPayload; if (Ev.bHasPayload) MCDCloneInto(Ev.Payload, A.Payload); if (Ev.bHasDialog) MCDCloneInto(Ev.Dialog, A.Dialog);
	RunAction(&A, Dialog.Common.AfterAction);
}

void FMCDialogScreen::RunAction(const FMCMCDialogActionData* Action, EMCMCDialogAction AfterAction)
{
	// Screen after the action (DialogScreen.java:162-167): NONE stays (setScreen(this)), CLOSE -> previousScreen,
	//
	auto GoToScreen = [this, AfterAction]()
	{
		if (AfterAction == EMCMCDialogAction::Close) { if (LeaveToPrevious) LeaveToPrevious(); }
		else if (AfterAction == EMCMCDialogAction::WaitForResponse) { if (OpenWaiting) OpenWaiting(); }
	};
	// valueGetters keyed by input key (DialogControlSet.java:23,30-32), substituted through asTemplateSubstitution (Action.java:26-28).
	auto MakeSubs = [this](TMap<FString, FString>& Out)
	{
		for (const FMCMCDialogInput& In : Dialog.Common.Inputs)
		{
			const FMCDlgChild* C = MCDChildOf(Children, In);
			if (!C) continue;
			FString Tmpl; FNbtTag Tag;
			MCDInputValue(In, *C, Tmpl, Tag);
			Out.Add(In.Key, MoveTemp(Tmpl));
		}
	};

	if (Action->Type == TEXT("dynamic/run_command")) // CommandTemplate.java:20-23
	{
		TMap<FString, FString> Subs;
		MakeSubs(Subs);
		const FString Cmd = MCDInstantiate(Action->Command, Subs); // template.instantiate (ParsedTemplate.java:32-35)
		if (RunCommand) RunCommand(MCDTrimPrefix(Cmd)); GoToScreen(); // the sender then shows activeScreen (sendUnattendedCommand); ClickEvent.RunCommand -> runCommand(trimOptionalPrefix(command), screen) (DialogScreen.java:177-188)
		return;
	}
	if (Action->Type == TEXT("dynamic/custom")) // CustomAll.java:23-27
	{
		FNbtTag Tag;
		if (Action->bHasPayload) MCDCloneInto(Action->Payload, Tag); // additions.copy or a new CompoundTag (:24)
		if (Tag.Type != ENbtType::Compound) Tag.Type = ENbtType::Compound;
		for (const FMCMCDialogInput& In : Dialog.Common.Inputs)
		{
			const FMCDlgChild* C = MCDChildOf(Children, In);
			if (!C) continue;
			FString Tmpl; FNbtTag VTag;
			MCDInputValue(In, *C, Tmpl, VTag);
			TUniquePtr<FNbtTag> VPtr = MakeUnique<FNbtTag>();
			*VPtr = MoveTemp(VTag);
			Tag.Compound.Add(In.Key, MoveTemp(VPtr)); // parameters.forEach -> tag.put(key, value.asTag()) (:25)
		}
		if (SendCustom) SendCustom(Action->Id, &Tag); // ClickEvent.Custom(id, Optional.of(tag)) (:26) -> sendCustomAction (DialogScreen.java:194)
		GoToScreen(); // gui.setScreen(activeScreen) (DialogScreen.java:195)
		return;
	}
	// Static actions pass their ClickEvent through unchanged (StaticAction.java:31-33); handleDialogClickEvent (DialogScreen.java:175-200).
	if (Action->Type == TEXT("run_command")) { if (RunCommand) RunCommand(MCDTrimPrefix(Action->Command)); GoToScreen(); } // runCommand(trimmed, activeScreen) (:177-188)
	else if (Action->Type == TEXT("show_dialog")) { if (OpenDialog) OpenDialog(Action->Dialog); } // connectionAccess.openDialog(dialog, activeScreen) (:190-191)
	else if (Action->Type == TEXT("custom")) // ClickEvent.Custom (ClickEvent.java:86-98)
	{
		if (SendCustom) SendCustom(Action->Id, Action->bHasPayload ? &Action->Payload : nullptr); // sendCustomAction (DialogScreen.java:194)
		GoToScreen(); // gui.setScreen(activeScreen) (:195)
	}
	else if (Action->Type == TEXT("open_url")) { if (OpenUrl) OpenUrl(Action->Url); } // clickUrlAction, shouldActivateScreen false (Screen.java:301-314; ClickEvent.java:126)
	// change_page has no case in defaultHandleClickEvent (Screen.java:299-354): it logs an error (default, :350-353)
	// and setScreen(activeScreen) follows (yield true, :355-357); ClickEvent.ChangePage carries the page (ClickEvent.java:64-73).
	else if (Action->Type == TEXT("change_page")) { GoToScreen(); }
	else if (Action->Type == TEXT("copy_to_clipboard")) { if (Copy) Copy(Action->Value); GoToScreen(); } // setClipboard (Screen.java:336-348; ClickEvent.java:78)
	else { GoToScreen(); } // suggest_command: Screen.insertText is a no-op (Screen.java:266-267,319-334), setScreen(activeScreen) (:355-357)
}