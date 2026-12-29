// MCDialogLayout.cpp — Q172: FMCDialogScreen::Open + Relayout, the dialog screen layout (DialogScreen.java:59-126).
// Header/footer via HeaderAndFooterLayout (header 33, footer 33 or 5, contentMarginTop 30, HeaderAndFooterLayout.java:10-12,104-120),
// body = vertical LinearLayout spacing 10 in a ScrollableLayout (DialogScreen.java:64-81,163-292), button grid =
// packControlsIntoColumns (DialogScreen.java:206-230). Other functions are written by other cards.
#include "Gui/MCDialogScreen.h"
#include "Gui/MCHudChatShared.h" // GMCBookEvRing, FMCChatRunEv
#include "Gui/MCGuiDraw.h"          // MCGui_Split = Font.split (MCGuiDraw.h:16)
#include "Gui/MCTooltip.h"          // MCLang en_us table (MCTooltip.h:27)
#include "Generated/MCItemIcons.generated.h" // GItemNames: item wire ids in declaration order (MCItemIcons.generated.h:1742)

namespace
{
	// Component.translatable(key, args): each %s takes the next arg in order (TranslatableContents.java; same port as MCStatsScreen.cpp:13-23).
	FString MCDLangArgs(const TCHAR* Key, const TArray<FString>& Args)
	{
		FString S = MCLang(Key);
		for (const FString& A : Args)
		{
			const int32 I = S.Find(TEXT("%s"), ESearchCase::CaseSensitive);
			if (I == INDEX_NONE) break;
			S = S.Left(I) + A + S.RightChop(I + 2);
		}
		return S;
	}

	// ItemStackTemplate "id" (MCDialog.h:43) to the wire id: MCItemIcons::GItemNames holds bare jar paths in declaration order (MCItemIcons.generated.h:1742), same lookup as MCRecipeBookPanel.cpp:40-45.
	int32 MCDItemId(const FString& Name)
	{
		const FString Path = Name.StartsWith(TEXT("minecraft:")) ? Name.Mid(10) : Name;
		for (int32 i = 0; i < (int32)UE_ARRAY_COUNT(MCItemIcons::GItemNames); ++i) if (FString(MCItemIcons::GItemNames[i]) == Path) return i;
		return -1;
	}

	// valueToString (InputControlHandlers.java:151-154): (int)v == v ? Integer.toString : Float.toString; SanitizeFloat is the shortest form here.
	FString MCDSliderValueString(float V)
	{
		const int32 IV = (int32)V; // (int)v truncates (InputControlHandlers.java:152)
		return IV == V ? FString::FromInt(IV) : FString::SanitizeFloat(V);
	}

	// FocusableTextWidget size (FocusableTextWidget.java:117-129): width = maxWidth, height = split lines * 9 + padding 4 * 2.
	void MCDTextSize(int32 MaxW, const FMCRichText& Contents, int32& OutW, int32& OutH)
	{
		OutW = MaxW; // setWidth(maxWidth) (FocusableTextWidget.java:117-120)
		TArray<FMCRichText> Lines; MCGui_Split(Contents, MaxW - 8, Lines); // setMaxWidth(maxWidth - padding * 2) (FocusableTextWidget.java:101-103)
		OutH = Lines.Num() * 9 + 8;
	}
}

void FMCDialogScreen::Open(const FMCGuiList& L, int32 W, int32 H)
{
	GuiW = W; GuiH = H;
	Title = Dialog.Common.Title; // super(dialog.common().title()) (DialogScreen.java:52)
	WidthFn = L.Width;           // Relayout measures text with the painter's font (MCGuiOps.h:35)
	Relayout();                  // init() ends with repositionElements() (DialogScreen.java:90)
}

void FMCDialogScreen::Resize(int32 W, int32 H)
{
	GuiW = W; GuiH = H; const TArray<FMCDlgChild> Old = MoveTemp(Children); const int32 Btn = FocusedBtn, Child = Focused; Relayout(); // makes the children again: they get back what the player did to them
	Focused = Child; FocusedBtn = Btn; if (Old.Num() != Children.Num()) return;
	for (int32 i = 0; i < Old.Num(); ++i)
	{
		const FMCDlgChild& O = Old[i]; FMCDlgChild& C = Children[i]; if (O.Kind != C.Kind) return;
		C.bChecked = O.bChecked; C.CycleIndex = O.CycleIndex; C.bPii = O.bPii;
		const FMCSlider At = C.Slider; C.Slider = O.Slider; C.Slider.X = At.X; C.Slider.Y = At.Y; C.Slider.W = At.W;
		const int32 EX = C.Edit.X, EY = C.Edit.Y, MX = C.Multi.X, MY = C.Multi.Y; if (C.Kind == FMCDlgChild::EK_EditBox) { C.Edit = O.Edit; C.Edit.X = EX; C.Edit.Y = EY; } if (C.Kind == FMCDlgChild::EK_MultiBox) { C.Multi = O.Multi; C.Multi.X = MX; C.Multi.Y = MY; }
	}
}

// The parsed events of a text: the chat parser keeps those of every text that has any, the dialog itself only holds the runs (as the book, MCBookScreen.cpp).
static TSharedPtr<TArray<FMCChatRunEv>> MCD_EvsOf(const FMCRichText& T)
{
	for (int32 I = GMCBookEvRing.Num() - 1; I >= 0; --I)
	{
		const TArray<FMCChatRunEv>& E = GMCBookEvRing[I]; bool bSame = E.Num() == T.Num() && T.Num() > 0; for (int32 K = 0; bSame && K < T.Num(); ++K) bSame = E[K].RunText == T[K].Text;
		if (bSame) return MakeShared<TArray<FMCChatRunEv>>(E);
	}
	return nullptr;
}

bool FMCDlgChild::TextUnder(int32 ScrollY, double Mx, double My, FMCChatRunEv& Out) const
{
	if (!TextEvs || bLabelOfNext || (Kind != EK_Text && !(Kind == EK_Item && bHasDesc))) return false;
	const bool bDesc = Kind == EK_Item; const FMCRichText& T = bDesc ? DescContents : Contents; const int32 TW = bDesc ? DescW : W, Mid = (bDesc ? DescX : X) + TW / 2; int32 LineY = (bDesc ? DescY : Y) - ScrollY + 4, At = 0;
	TArray<FMCRichText> Lines; MCGui_Split(T, TW - 8, Lines); FString Whole; for (const FMCChatRunEv& E : *TextEvs) Whole += E.RunText;
	for (const FMCRichText& Ln : Lines)
	{
		const FString S = MCTextString(Ln); if (const int32 F = S.IsEmpty() ? INDEX_NONE : Whole.Find(S, ESearchCase::CaseSensitive, ESearchDir::FromStart, At); F != INDEX_NONE) At = F; // the split drops the space it breaks at
		TArray<FMCChatRunEv> Evs; MCHC_RealEv(Ln, *TextEvs, Evs, At); At += S.Len();
		if (MCHC_RunUnder(Mx, My, Mid - MCGui_Width(Ln) / 2, LineY, 9, Ln, Evs, Out) >= 0) return true; LineY += 9;
	}
	return false;
}

void FMCDialogScreen::Relayout()
{
	// runAction press for one ActionButton: present action -> RunAction, empty -> setScreen(afterAction target) (DialogControlSet.java:56-59, DialogScreen.java:161-173).
	auto MakePress = [this](const FMCMCActionButton& B)
	{
		const bool bHas = B.bHasAction;
		const FMCMCDialogActionData* Act = &B.Action; // pointer into Dialog, valid until the next Relayout rebuilds the lambdas
		const EMCMCDialogAction After = Dialog.Common.AfterAction;
		return [this, bHas, Act, After]()
		{
			if (bHas) { RunAction(Act, After); return; }
			if (After == EMCMCDialogAction::Close) { if (LeaveToPrevious) LeaveToPrevious(); }       // CLOSE -> previousScreen (DialogScreen.java:164,171)
			else if (After == EMCMCDialogAction::WaitForResponse && OpenWaiting) OpenWaiting();       // WAIT_FOR_RESPONSE -> new WaitingForResponseScreen (:165)
			// NONE -> setScreen(this): the dialog stays (DialogScreen.java:163)
		};
	};
	auto AddButton = [&](TArray<FMCButton>& OutBtns, TArray<TFunction<void()>>& OutActs, TArray<FMCRichText>& OutTips, const FMCMCActionButton& B)
	{
		FMCButton Btn; Btn.Text = B.Label; Btn.W = B.Width; Btn.H = 20; // label/width from CommonButtonData (default 150), height 20 (Button.java:12-15)
		OutBtns.Add(MoveTemp(Btn)); OutActs.Add(MakePress(B));
		OutTips.Add(B.bHasTooltip ? B.Tooltip : FMCRichText()); // tooltip optional (CommonButtonData.java:13; DialogControlSet.java:40-42)
	};

	// ---- footer: SimpleDialogScreen mainActions (SimpleDialogScreen.java:19-25) / ButtonListDialogScreen exit (ButtonListDialogScreen.java:30-35)
	FooterButtons.Empty(); FooterActions.Empty(); FooterTooltips.Empty();
	const bool bList = Dialog.Type == TEXT("server_links") || Dialog.Type == TEXT("dialog_list") || Dialog.Type == TEXT("multi_action");
	int32 FooterH = 33; // DEFAULT_HEADER_AND_FOOTER_HEIGHT (HeaderAndFooterLayout.java:11)
	if (bList)
	{
		FooterH = Dialog.bHasExitAction ? 33 : 5; // setFooterHeight(5) when no exit action (ButtonListDialogScreen.java:34)
		if (Dialog.bHasExitAction) AddButton(FooterButtons, FooterActions, FooterTooltips, Dialog.ExitAction);
	}
	else if (Dialog.Type == TEXT("notice")) AddButton(FooterButtons, FooterActions, FooterTooltips, Dialog.Action);           // mainActions = [action] (NoticeDialog.java:30-32)
	else if (Dialog.Type == TEXT("confirmation")) { AddButton(FooterButtons, FooterActions, FooterTooltips, Dialog.YesButton); AddButton(FooterButtons, FooterActions, FooterTooltips, Dialog.NoButton); } // mainActions = [yes, no] (ConfirmationDialog.java:30-32)

	// Footer row: horizontal LinearLayout spacing 8 (SimpleDialogScreen.java:19), centred in the footer frame (align 0.5, HeaderAndFooterLayout.java:34).
	int32 RowW = 0;
	for (const FMCButton& B : FooterButtons) RowW += B.W;
	RowW += 8 * FMath::Max(0, FooterButtons.Num() - 1);
	const int32 RowX = (int32)(0.5f * (float)(FMath::Max(GuiW, RowW) - RowW));                                        // (int)Mth.lerp(0.5F, 0, len - wid) (AbstractLayout.java:73-77)
	const int32 RowY = GuiH - FooterH + FMath::RoundToInt(0.5f * (float)(FooterH - 20));                              // footerFrame setY (HeaderAndFooterLayout.java:114), row middle (AbstractLayout.java:80-84); buttons only exist with the 33-high footer
	FooterY = FooterButtons.Num() ? RowY : GuiH - FooterH;
	int32 FX = RowX;
	for (FMCButton& B : FooterButtons) { B.X = FX; B.Y = RowY; FX += B.W + 8; }                                      // column offsets with spacing 8 (GridLayout.java:56-60)

	// ---- header: title row = StringWidget + warning button, horizontal spacing 10 (DialogScreen.java:111-117)
	TitleW = WidthFn ? WidthFn(Title) : 0; // StringWidget width = font.width(message) (StringWidget.java:14-16)
	const int32 HRowW = TitleW + 10 + 20;                                            // spacing 10 + ImageButton 20x20 (DialogScreen.java:112,129-133)
	const int32 HRowX = (int32)(0.5f * (float)(FMath::Max(GuiW, HRowW) - HRowW));    // header frame align 0.5 (HeaderAndFooterLayout.java:33)
	const int32 HRowY = FMath::RoundToInt(0.5f * (float)(33 - 20));                  // header height 33 (HeaderAndFooterLayout.java:11), row middle
	TitleX = HRowX;
	TitleY = HRowY + FMath::RoundToInt(0.5f * (float)(20 - 9));                      // StringWidget height 9 (StringWidget.java:15), vertically middle (DialogScreen.java:113)
	WarnX = HRowX + TitleW + 10;
	WarnY = HRowY;                                                                    // 20-high button fills the row (DialogScreen.java:132)
	if (WarnX < 0 || WarnY < 0 || WarnX > GuiW - 20 || WarnY > GuiH - 20)            // makeSureWarningButtonIsInBounds (DialogScreen.java:119-126)
	{
		WarnX = FMath::Max(0, GuiW - 40);
		WarnY = FMath::Min(5, GuiH);
	}

	// ---- body children: body elements (DialogScreen.java:68-73), then inputs (:75-77), then the button grid for ButtonListDialogScreen (:20-26)
	Children.Empty();
	const TFunction<int32(const FMCRichText&)> WidthOf = [this](const FMCRichText& T) -> int32 { return WidthFn ? WidthFn(T) : 0; };
	for (const FMCMCDialogBody& B : Dialog.Common.Body)
	{
		FMCDlgChild C;
		if (B.Type == TEXT("item")) // ItemHandler (DialogBodyHandlers.java:60-86)
		{
			C.Kind = FMCDlgChild::EK_Item;
			C.ItemId = MCDItemId(B.ItemId); C.ItemCount = B.ItemCount; C.bItemDecorations = B.bShowDecorations; C.bItemTooltip = B.bShowTooltip; // ItemBody (MCDialog.h:43-50; "show_tooltip" default true ItemBody.java:17)
			C.W = B.Width; C.H = B.Height;                                        // ItemDisplayWidget width/height, default 16 (ItemBody.java:18-19; DialogBodyHandlers.java:67-69,81-83)
			if (B.bHasDescription)
			{
				C.TextEvs = MCD_EvsOf(B.Description); C.bHasDesc = true; C.DescContents = B.Description; C.DescW = B.DescriptionWidth; // description PlainMessage (ItemBody.java:15; MCDialog.h:47-48)
				int32 DescH = 0;
				MCDTextSize(C.DescW, B.Description, C.DescW, DescH);             // FocusableTextWidget maxWidth = description width (DialogBodyHandlers.java:72-76)
				const int32 RowH = FMath::Max(B.Height, DescH);                  // horizontal row height (DialogBodyHandlers.java:65-66)
				C.H = RowH;
				C.W = B.Width + 2 + C.DescW;                                     // horizontal spacing 2 (DialogBodyHandlers.java:65)
				C.ItemYOff = FMath::RoundToInt(0.5f * (float)(RowH - B.Height)); // alignVerticallyMiddle (DialogBodyHandlers.java:66; AbstractLayout.java:80-84)
				C.DescX = B.Width + 2;                                           // item column + spacing 2 (GridLayout.java:56-60); absolute once placed
				C.DescY = FMath::RoundToInt(0.5f * (float)(RowH - DescH));       // vertically middle in the row (DialogBodyHandlers.java:66)
			}
		}
		else if (B.Type == TEXT("plain_message")) // PlainMessageHandler (DialogBodyHandlers.java:88-98)
		{
			C.Kind = FMCDlgChild::EK_Text; C.Contents = B.Contents; C.TextEvs = MCD_EvsOf(B.Contents);
			MCDTextSize(B.MessageWidth, B.Contents, C.W, C.H);                   // maxWidth = message width default 200 (PlainMessage.java:11,15)
		}
		else continue;                                                            // unrecognized body: createBodyElement returns null (DialogBodyHandlers.java:36-43)
		Children.Add(MoveTemp(C));
	}

	for (const FMCMCDialogInput& In : Dialog.Common.Inputs) // controlSet.addInput (DialogScreen.java:75-77; DialogControlSet.java:29-35)
	{
		FMCDlgChild C; C.Input = &In; // value getters read this input (DialogControlSet.java:29-35)
		if (In.Type == TEXT("boolean")) // BooleanHandler (InputControlHandlers.java:83-97)
		{
			C.Kind = FMCDlgChild::EK_Checkbox; C.bChecked = In.bInitial; C.CheckLabel = In.Label; // selected(input.initial()) (:86)
			const int32 LabelW = WidthOf(In.Label);
			C.W = 17 + 4 + LabelW;                               // getBoxSize 9 + 8, spacing 4, font.width(label) (Checkbox.java:57-59,69-71)
			TArray<FMCRichText> Lines; MCGui_Split(In.Label, C.W, Lines); // the label text widget wraps at the checkbox width (Checkbox.java:45; MultiLineTextWidget.java:52-54)
			C.H = FMath::Max(17, FMath::Min(2, Lines.Num()) * 9); // max(boxSize 17, textWidget height = lines * 9 capped by setMaxRows(2)) (Checkbox.java:36,53-55,69-71; MultiLineLabel.java:79-80)
		}
		else if (In.Type == TEXT("number_range")) // NumberRangeHandler (InputControlHandlers.java:99-156)
		{
			C.Kind = FMCDlgChild::EK_Slider; C.W = In.Width; C.H = 20; // SliderImpl(0, 0, input.width(), 20, ...) (:118)
			const float InitScaled = In.bHasRangeInitial ? In.RangeInitial : (In.RangeStart + In.RangeEnd) / 2.0F; // initialScaledValue (NumberRangeInput.java:81-83)
			float SV = In.RangeStart == In.RangeEnd ? 0.5F : (InitScaled - In.RangeStart) / (In.RangeEnd - In.RangeStart); // scaledValueToSlider, float division (:90-92)
			float V = In.RangeStart + SV * (In.RangeEnd - In.RangeStart); // computeScaledValue valueInRange = Mth.lerp (:57-58)
			if (In.bHasStep)
			{
				const int32 Steps = FMath::FloorToInt((V - InitScaled) / In.Step + 0.5F); // Math.round(deltaToInitial / step) (:64-66)
				V = InitScaled + Steps * In.Step;                                     // (:67)
				const float SliderPos = In.RangeStart == In.RangeEnd ? 0.5F : (V - In.RangeStart) / (In.RangeEnd - In.RangeStart);
				if (SliderPos < 0.0F || SliderPos > 1.0F)                             // isOutOfRange (:76-79)
					V = InitScaled + (Steps - (Steps > 0 ? 1 : (Steps < 0 ? -1 : 0))) * In.Step; // oneStepLess = steps - sign(steps) (:72-73)
			}
			C.Slider.Value = SV;                                                      // AbstractSliderButton value 0..1 (ASB:27)
			C.Slider.Text = MCPlainText(MCDLangArgs(*In.LabelFormat, { MCTextString(In.Label), MCDSliderValueString(V) })); // computeMessage = computeLabel(labelFormat, label, value) (:147-149; NumberRangeInput.java:30-32)
		}
		else if (In.Type == TEXT("single_option")) // SingleOptionHandler (InputControlHandlers.java:158-167)
		{
			C.Kind = FMCDlgChild::EK_Cycle; C.W = In.Width; C.H = 20;                   // create(0, 0, input.width(), 20, input.label()) (:164)
			C.CycleEntries = In.Entries; C.CycleLabel = In.Label;
			C.bCycleValueOnly = !In.bLabelVisible;                                   // displayState VALUE when !labelVisible (:163)
			for (int32 i = 0; i < In.Entries.Num(); ++i) if (In.Entries[i].bInitial) { C.CycleIndex = i; break; } // initial().orElse(entries.getFirst()) (:160)
		}
		else if (In.Type == TEXT("text")) // TextInputHandler (InputControlHandlers.java:169-207)
		{
			if (In.bLabelVisible) // CommonLayouts.labeledElement: StringWidget label above the control, spacing 4 (:196; CommonLayouts.java:18-23)
			{
				FMCDlgChild Lab; Lab.Kind = FMCDlgChild::EK_Text; Lab.bLabelOfNext = true; Lab.Contents = In.Label;
				Lab.W = WidthOf(In.Label); Lab.H = 9;                               // StringWidget width = font.width, height 9 (CommonLayouts.java:20; StringWidget.java:15)
				Children.Add(MoveTemp(Lab));
			}
			C.Kind = In.bHasMultiline ? FMCDlgChild::EK_MultiBox : FMCDlgChild::EK_EditBox;
			if (In.bHasMultiline) // MultiLineEditBox branch (:174-186)
			{
				C.Multi.Value = In.Initial; C.Multi.W = In.Width; C.Multi.MaxLength = In.MaxLength; // setValue(input.initial()) (:183), setCharacterLimit (:181)
				const int32 LineCount = In.bHasMaxLines ? In.MaxLines : 4;          // maxLines().orElse(4) (:177)
				C.Multi.H = In.bHasMultilineHeight ? In.MultilineHeight : FMath::Min(9 * LineCount + 8, 512); // computedHeight (:176-179)
				C.Multi.LineLimit = In.bHasMaxLines ? In.MaxLines : MAX_int32;      // setLineLimit only when present (:182)
			}
			else
			{
				C.Edit.Value = In.Initial; C.Edit.W = In.Width; C.Edit.H = 20; C.Edit.MaxLength = In.MaxLength; // :188-190
			}
			C.W = In.Width; C.H = In.bHasMultiline ? C.Multi.H : 20;              // the control fills the body row (:180, :188)
		}
		else continue;                                                            // unrecognized input: createHandler warns and skips (InputControlHandlers.java:56-59)
		Children.Add(MoveTemp(C));
	}

	if (bList) // ButtonListDialogScreen.populateBodyElements adds the packed button grid as a body child (ButtonListDialogScreen.java:20-26)
	{
		FMCDlgChild C; C.Kind = FMCDlgChild::EK_Buttons; C.Columns = Dialog.Columns;
		if (Dialog.Type == TEXT("multi_action")) // createListActions = dialog.actions() (MultiButtonDialogScreen.java:14-16)
			for (const FMCMCActionButton& Act : Dialog.Actions) AddButton(C.Buttons, C.ButtonActions, C.ButtonTooltips, Act);
		else if (Dialog.Type == TEXT("dialog_list")) // createListActions maps the sub dialogs (DialogListDialogScreen.java:20-29)
			for (int32 i = 0; i < Dialog.Dialogs.Num(); ++i)
			{
				const FMCMCServerDialog& Sub = Dialog.Dialogs[i];
				FMCButton Btn; Btn.Text = Sub.Common.bHasExternalTitle ? Sub.Common.ExternalTitle : Sub.Common.Title; // computeExternalTitle (DialogListDialogScreen.java:26; CommonDialogData.java:40-42)
				Btn.W = Dialog.ButtonWidth; Btn.H = 20;                                        // data.buttonWidth() (DialogListDialogScreen.java:26)
				C.Buttons.Add(MoveTemp(Btn));
				C.ButtonTooltips.Add(FMCRichText());                                                                  // CommonButtonData(title, width) carries no tooltip (DialogListDialogScreen.java:26)
				C.ButtonActions.Add([this, i]() { if (Dialog.Dialogs.IsValidIndex(i)) { FMCMCServerDialog Sub = MoveTemp(Dialog.Dialogs[i]); Dialog = MoveTemp(Sub); ScrollAmount = 0; Focused = -1; FocusedBtn = -1; Relayout(); } }); // openDialog(holder, activeScreen) (DialogScreen.java:190-192); holder tags are discarded at parse (MCDialog.cpp:326), so swap in place via a local moved-out copy (no self-referencing assign; FNbtTag holds TMap/TArray of TUniquePtr, move-only, so the swap must move, not copy)
			}
		else // server_links: connectionAccess.serverLinks().entries() as ActionButtons (ServerLinksDialogScreen.java:19-25), host fills ServerLinks
			for (const FMCMCActionButton& Act : ServerLinks)
			{
				FMCButton Btn; Btn.Text = Act.Label; Btn.W = Dialog.ButtonWidth; Btn.H = 20; // entry.displayName() with data.buttonWidth() (ServerLinksDialogScreen.java:24)
				C.Buttons.Add(MoveTemp(Btn)); C.ButtonActions.Add(MakePress(Act)); C.ButtonTooltips.Add(FMCRichText()); // CommonButtonData(entry.displayName(), buttonWidth) carries no tooltip (ServerLinksDialogScreen.java:24); action = StaticAction(OpenUrl(entry.link()))
			}

		// packControlsIntoColumns (DialogScreen.java:206-230): GridLayout columnSpacing/rowSpacing 2, buttons h 20.
		const int32 Cnt = C.Buttons.Num();
		const int32 Cols = FMath::Max(1, Dialog.Columns);
		const int32 FullRows = Cnt / Cols;                          // count / columns, int division (DialogScreen.java:211)
		const int32 FullCount = FullRows * Cols;                    // (:212)
		const bool bRem = Cnt != FullCount;                         // partial last row (DialogScreen.java:218)
		TArray<int32> ColW; ColW.SetNumZeroed(Cols);
		if (Cnt > 0)
			for (int32 i = 0; i < FullCount; ++i) ColW[i % Cols] = FMath::Max(ColW[i % Cols], C.Buttons[i].W); // maxColumnWidths (GridLayout.java:46-51)
		int32 LastRowW = 0;
		if (bRem)
		{
			int32 Sum = 0;
			for (int32 i = FullCount; i < Cnt; ++i) { Sum += C.Buttons[i].W; LastRowW += C.Buttons[i].W + 2; }
			LastRowW -= 2;                                          // horizontal LinearLayout spacing 2 (DialogScreen.java:219)
			const int32 ChildW = LastRowW - 2 * (Cols - 1);         // child width minus (occupiedColumns - 1) * columnSpacing (GridLayout.java:46)
			const int32 Base = ChildW / Cols, Mod = ChildW % Cols;  // Divisor(ChildW, Cols) (GridLayout.java:47; Divisor.java:14-23)
			int32 Rem = 0;
			for (int32 c = 0; c < Cols; ++c)                        // Divisor.nextInt spreads the remainder (Divisor.java:31-45)
			{
				int32 Share = Base; Rem += Mod;
				if (Rem >= Cols) { Rem -= Cols; Share++; }
				ColW[c] = FMath::Max(ColW[c], Share);
			}
		}
		TArray<int32> ColXOff; ColXOff.SetNum(Cols);
		ColXOff[0] = 0;
		for (int32 c = 1; c < Cols; ++c) ColXOff[c] = ColXOff[c - 1] + ColW[c - 1] + 2; // columnXOffsets (GridLayout.java:54-60)
		for (int32 i = 0; i < FullCount; ++i)                       // full-row buttons at (i / columns, i % columns) (DialogScreen.java:214-216)
		{
			const int32 Col = i % Cols;
			C.Buttons[i].X = ColXOff[Col] + (int32)(0.5f * (float)(ColW[Col] - C.Buttons[i].W)); // alignHorizontallyCenter (DialogScreen.java:208; AbstractLayout.java:73-77)
			C.Buttons[i].Y = (i / Cols) * 22;                        // rowYOffsets: every row is 20 high + 2 spacing (GridLayout.java:62-66,84)
		}
		if (bRem)
		{
			int32 AvailW = 2 * (Cols - 1);
			for (int32 c = 0; c < Cols; ++c) AvailW += ColW[c];      // availableWidth over the occupied columns (GridLayout.java:69-75)
			int32 BX = (int32)(0.5f * (float)(AvailW - LastRowW));  // the last row layout centred in the grid (GridLayout.java:76)
			const int32 BY = FullRows * 22;                          // rowYOffsets[lastFullRow] (GridLayout.java:64-66)
			for (int32 j = FullCount; j < Cnt; ++j) { C.Buttons[j].X = BX; C.Buttons[j].Y = BY; BX += C.Buttons[j].W + 2; } // lastRow spacing 2 (DialogScreen.java:219-224)
		}
		const int32 MaxCol = bRem ? Cols - 1 : (FullCount > 0 ? (FullCount - 1) % Cols : 0);  // maxColumn over the children (GridLayout.java:30-33)
		const int32 MaxRow = bRem ? FullRows : (FullCount > 0 ? FullRows - 1 : 0);            // maxRow (GridLayout.java:30-33)
		C.W = Cnt > 0 ? ColXOff[MaxCol] + ColW[MaxCol] : 0;         // grid width (GridLayout.java:87)
		C.H = Cnt > 0 ? MaxRow * 22 + 20 : 0;                       // rowYOffsets[maxRow] + maxRowHeights[maxRow] (GridLayout.java:88)
		Children.Add(MoveTemp(C));
	}

	// ---- scroll container (ScrollableLayout.java:91-103, 258-272): body width + 2 * (spacing 4 + scrollbar width 6) reserve.
	BodyW = 0;
	for (const FMCDlgChild& C : Children) BodyW = FMath::Max(BodyW, C.W);              // container width = max content width (ScrollableLayout.java:93,99)
	BodyH = 0;
	for (int32 i = 0; i < Children.Num(); ++i) BodyH += Children[i].H + (i ? (Children[i - 1].bLabelOfNext ? 4 : 10) : 0); // vertical LinearLayout spacing 10 (DialogScreen.java:64)
	const int32 ContentH = GuiH - 33 - FooterH;                    // getContentHeight = height - header - footer (HeaderAndFooterLayout.java:85-87)
	ContW = BodyW + 20;                                            // ReserveStrategy.BOTH: 2 * (scrollbarSpacing 4 + SCROLLBAR_WIDTH 6) (ScrollableLayout.java:22,34,95-99; AbstractScrollArea.java:12)
	ContH = FMath::Min(BodyH, ContentH);                           // setMaxHeight clamps the container to min(content, maxHeight) (ScrollableLayout.java:68-72)
	ContX = (int32)(0.5f * (float)(FMath::Max(GuiW, ContW) - ContW)); // contents frame min width = screen width, child align 0.5 (HeaderAndFooterLayout.java:115-116; FrameLayout.java:52-65)
	ContY = FMath::Min(33 + 30, GuiH - FooterH - ContH);           // contentMarginTop 30 (HeaderAndFooterLayout.java:12,117-119)
	ScrollAmount = FMath::Clamp(ScrollAmount, 0.0, (double)FMath::Max(0, BodyH - ContH)); // refreshScrollAmount clamps to maxScrollAmount (ScrollableLayout.java:102; AbstractScrollArea.java:66-68,83-85)

	// ---- place the body children: content x = container x + scrollbar reserve 10 (ScrollableLayout.java:258-261).
	// Placed unscrolled; the verticalOffset -(int)scrollAmount (ScrollableLayout.java:263-266, yAlignment 0) is applied
	// by Draw/Click because Wheel changes ScrollAmount without a Relayout (Relayout would reset typed text).
	const int32 BodyX = ContX + 10;
	int32 Y = ContY;
	for (int32 i = 0; i < Children.Num(); ++i)
	{
		FMCDlgChild& C = Children[i];
		int32 BlockW = C.W; // a label and its box are centred as one block
		if (C.bLabelOfNext && Children.IsValidIndex(i + 1)) BlockW = FMath::Max(BlockW, Children[i + 1].W);
		else if (i > 0 && Children[i - 1].bLabelOfNext) BlockW = FMath::Max(BlockW, Children[i - 1].W);
		C.X = BodyX + (int32)(0.5f * (float)(BodyW - BlockW));        // alignHorizontallyCenter in the single column (DialogScreen.java:65; AbstractLayout.java:73-77)
		C.Y = Y;
		if (C.bHasDesc) { C.DescX += C.X; C.DescY += C.Y; }        // description offsets become absolute (DialogBodyHandlers.java:65-77)
		for (FMCButton& B : C.Buttons) { B.X += C.X; B.Y += C.Y; } // grid buttons follow their child
		if (C.Kind == FMCDlgChild::EK_EditBox) { C.Edit.X = C.X; C.Edit.Y = C.Y; C.Edit.Width = [WidthFn = WidthFn](const FString& S) { return WidthFn ? WidthFn(MCPlainText(S)) : 0; }; } // EditBox at the child position, width = input.width (:188-190)
		if (C.Kind == FMCDlgChild::EK_MultiBox) { C.Multi.X = C.X; C.Multi.Y = C.Y; C.Multi.Width = [WidthFn = WidthFn](const FString& S) { return WidthFn ? WidthFn(MCPlainText(S)) : 0; }; } // MultiLineEditBox at the child position (:174-186)
		if (C.Kind == FMCDlgChild::EK_Slider) { C.Slider.X = C.X; C.Slider.Y = C.Y; } // SliderImpl(0, 0, width, 20, ...) positioned by the LinearLayout (:118)
		Y += C.H + (C.bLabelOfNext ? 4 : 10);                                             // rowYOffsets: child height + rowSpacing 10 (GridLayout.java:64-66)
	}
}