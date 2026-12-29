// Q141: KeyBindsScreen.java + KeyBindsList.java over ContainerObjectSelectionList/AbstractSelectionList/AbstractScrollArea.
#include "Gui/MCKeyBindsScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_MouseIn
#include "Gui/MCWidgets.h"
#include "Gui/MCTooltip.h"
#include "Player/MCOptions.h"
#include "HAL/PlatformTime.h"

// YELLOW 0xFFFF55 / WHITE 0xFFFFFF (ChatFormatting.java:22-23, colours TextColor.java).
static const int32 MCYellow = 0xFFFF55, MCWhite = 0xFFFFFF;

// KeyMapping.getTranslatedKeyMessage = key.getDisplayName (KeyMapping.java:178-180); the InputConstants.Type
// suppliers (InputConstants.java:305-321): keyboard "key.keyboard.unknown" -> translatable; a single-char SDL
// key name -> uppercased literal; otherwise translatable(name). Mouse: lang has the name -> translatable,
// else translatable("key.mouse", value) = "Button %1$s" (MCLang.generated.h:5734).
FMCRichText MCBoundKeyMessage(const FString& KeyName)
{
	FMCRichText R;
	FMCTextRun T;
	if (KeyName.StartsWith(TEXT("key.mouse.")))
	{
		const FString Value = MCLang(*KeyName);
		if (Value != KeyName) T.Text = Value; // Language.getInstance().has(name) (InputConstants.java:320)
		else
		{
			FString Label = MCLang(TEXT("key.mouse"));
			int32 Dot = INDEX_NONE;
			KeyName.FindLastChar(TEXT('.'), Dot);
			T.Text = Dot != INDEX_NONE ? Label.Replace(TEXT("%1$s"), *KeyName.Mid(Dot + 1)) : Label; // translatable("key.mouse", value) (:320)
		}
	}
	else if (KeyName == TEXT("key.keyboard.unknown")) T.Text = MCLang(TEXT("key.keyboard.unknown")); // InputConstants.java:308-310
	else
	{
		FString Suffix = KeyName.StartsWith(TEXT("key.keyboard.")) ? KeyName.Mid(13) : FString(); // only names of one character ("keypad.1" is "Keypad 1" for SDL)
		if (Suffix.Len() == 1 && (FChar::IsAlpha(Suffix[0]) || FChar::IsDigit(Suffix[0]))) T.Text = Suffix.ToUpper(); // single-char SDL name -> literal uppercased (:314-315)
		else T.Text = MCLang(*KeyName); // translatable(keyboardTranslationKey(name)) = the name itself (:316)
	}
	if (!T.Text.IsEmpty()) R.Add(T);
	return R;
}

// InputConstants.getKey(event) (InputConstants.java:197-199); the registered names are InputConstants.java:355-434,559-566.
// Empty string = no registered name, the Java side keeps the selection and returns true (KeyBindsScreen.java:93-96).
FString MCInputNameFromKey(const FKey& Key)
{
	struct FPair { const FKey K; const TCHAR* Name; };
	static const FPair Table[] = {
		{ EKeys::ThumbMouseButton, TEXT("key.mouse.4") }, { EKeys::ThumbMouseButton2, TEXT("key.mouse.5") }, // the left, right and middle one come through Click
		{ EKeys::Escape, TEXT("key.keyboard.escape") },          // :392
		{ EKeys::SpaceBar, TEXT("key.keyboard.space") },         // :395
		{ EKeys::Tab, TEXT("key.keyboard.tab") },                // :394
		{ EKeys::Enter, TEXT("key.keyboard.enter") },            // :391
		{ EKeys::BackSpace, TEXT("key.keyboard.backspace") },    // :393
		{ EKeys::Delete, TEXT("key.keyboard.delete") },          // :427
		{ EKeys::Home, TEXT("key.keyboard.home") },              // :425
		{ EKeys::End, TEXT("key.keyboard.end") },                // :428
		{ EKeys::PageUp, TEXT("key.keyboard.page.up") },         // :426
		{ EKeys::PageDown, TEXT("key.keyboard.page.down") },     // :429
		{ EKeys::Left, TEXT("key.keyboard.left") },              // :431
		{ EKeys::Right, TEXT("key.keyboard.right") },            // :430
		{ EKeys::Up, TEXT("key.keyboard.up") },                  // :433
		{ EKeys::Down, TEXT("key.keyboard.down") },              // :432
		{ EKeys::Insert, TEXT("key.keyboard.insert") },          // :424
		{ EKeys::LeftShift, TEXT("key.keyboard.left.shift") },   // :560
		{ EKeys::RightShift, TEXT("key.keyboard.right.shift") }, // :564
		{ EKeys::LeftControl, TEXT("key.keyboard.left.control") },   // :559
		{ EKeys::RightControl, TEXT("key.keyboard.right.control") }, // :563
		{ EKeys::LeftAlt, TEXT("key.keyboard.left.alt") },       // :561
		{ EKeys::RightAlt, TEXT("key.keyboard.right.alt") },     // :565
		{ EKeys::LeftCommand, TEXT("key.keyboard.left.win") },   // :562; UE 5.9 maps VK_LWIN to "LeftCommand" (WindowsPlatformInput.cpp:83)
		{ EKeys::RightCommand, TEXT("key.keyboard.right.win") }, // :566; VK_RWIN -> "RightCommand" (:84)
		{ EKeys::CapsLock, TEXT("key.keyboard.caps.lock") },     // :408
		{ EKeys::ScrollLock, TEXT("key.keyboard.scroll.lock") }, // :422
		{ FKey(TEXT("PrintScreen")), TEXT("key.keyboard.print.screen") }, // :421; no EKeys::PrintScreen in UE 5.9, built by name
		{ EKeys::Pause, TEXT("key.keyboard.pause") },            // :423
		{ EKeys::NumLock, TEXT("key.keyboard.num.lock") },     // :434
		{ EKeys::Hyphen, TEXT("key.keyboard.minus") },            // :396
		{ EKeys::Equals, TEXT("key.keyboard.equal") },           // :397
		{ EKeys::LeftBracket, TEXT("key.keyboard.left.bracket") },   // :398
		{ EKeys::RightBracket, TEXT("key.keyboard.right.bracket") }, // :399
		{ EKeys::Backslash, TEXT("key.keyboard.backslash") },    // :400
		{ EKeys::Semicolon, TEXT("key.keyboard.semicolon") },    // :402
		{ EKeys::Apostrophe, TEXT("key.keyboard.apostrophe") },       // :403
		{ EKeys::Tilde, TEXT("key.keyboard.grave.accent") },     // :404
		{ EKeys::Comma, TEXT("key.keyboard.comma") },            // :405
		{ EKeys::Period, TEXT("key.keyboard.period") },          // :406
		{ EKeys::Slash, TEXT("key.keyboard.slash") },            // :407
		{ EKeys::Divide, TEXT("key.keyboard.keypad.divide") },   // :435-450
		{ EKeys::Multiply, TEXT("key.keyboard.keypad.multiply") },
		{ EKeys::Subtract, TEXT("key.keyboard.keypad.subtract") },
		{ EKeys::Add, TEXT("key.keyboard.keypad.add") },
		{ EKeys::NumPadOne, TEXT("key.keyboard.keypad.1") },
		{ EKeys::NumPadTwo, TEXT("key.keyboard.keypad.2") },
		{ EKeys::NumPadThree, TEXT("key.keyboard.keypad.3") },
		{ EKeys::NumPadFour, TEXT("key.keyboard.keypad.4") },
		{ EKeys::NumPadFive, TEXT("key.keyboard.keypad.5") },
		{ EKeys::NumPadSix, TEXT("key.keyboard.keypad.6") },
		{ EKeys::NumPadSeven, TEXT("key.keyboard.keypad.7") },
		{ EKeys::NumPadEight, TEXT("key.keyboard.keypad.8") },
		{ EKeys::NumPadNine, TEXT("key.keyboard.keypad.9") },
		{ EKeys::NumPadZero, TEXT("key.keyboard.keypad.0") },
		{ EKeys::Decimal, TEXT("key.keyboard.keypad.period") },
	};
	for (const FPair& P : Table) if (Key == P.K) return P.Name;
	const FString Name = Key.GetFName().ToString();
	if (Name.Len() == 1 && FChar::IsAlpha(Name[0])) return FString::Printf(TEXT("key.keyboard.%c"), FChar::ToLower(Name[0])); // letters, InputConstants.java:355-380
	static const TCHAR* Digits[] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"), TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
	for (int32 I = 0; I < 10; ++I) if (Name == Digits[I]) return FString::Printf(TEXT("key.keyboard.%d"), I); // :381-390
	if (Name.StartsWith(TEXT("F")) && Name.Len() > 1) // F1..: "key.keyboard.f<n>" (:409-420,455-461)
	{
		FString Num = Name.Right(Name.Len() - 1);
		if (Num.IsNumeric()) return FString::Printf(TEXT("key.keyboard.f%s"), *Num);
	}
	return FString();
}

// Category registration order (KeyMapping.java:204-211); P stores the category uppercased (MCOptions.cpp:265-297).
static int32 MCCategoryOrder(const FString& Cat)
{
	static const TCHAR* Order[] = { TEXT("MOVEMENT"), TEXT("MISC"), TEXT("MULTIPLAYER"), TEXT("GAMEPLAY"), TEXT("INVENTORY"), TEXT("CREATIVE"), TEXT("SPECTATOR"), TEXT("DEBUG") };
	for (int32 I = 0; I < 8; ++I) if (Cat == Order[I]) return I;
	return 8;
}

// repositionEntries: y starts at getY() + 2 minus (int)scrollAmount, each entry adds its height (AbstractSelectionList.java:100-102,139-148).
int32 FMCKeyBindsScreen::RowTop(int32 Index) const
{
	int32 Y = ListY() + 2 - (int32)ScrollAmount;
	for (int32 I = 0; I < Index && I < Rows.Num(); ++I) Y += 20;
	return Y;
}

int32 FMCKeyBindsScreen::MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); }

// scrollerHeight, resizingScrollbar true (AbstractScrollArea.java:99-103,149): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)); (int) truncates.
int32 FMCKeyBindsScreen::ScrollerHeight() const
{
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32));
}

// scrollBarY (AbstractScrollArea.java:109-113): getY() when not scrollable, else max(getY(), (int)(scrollAmount * (height - scrollerHeight) / maxScrollAmount) + getY()).
int32 FMCKeyBindsScreen::ScrollBarY() const
{
	if (MaxScroll() == 0) return ListY();
	return FMath::Max(ListY(), (int32)(ScrollAmount * (double)(ListH() - ScrollerHeight()) / (double)MaxScroll()) + ListY());
}

void FMCKeyBindsScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); }

// updateSizeAndPosition repositions and refreshScrollAmount (AbstractSelectionList.java:178-191); the rows are rebuilt
// because refreshEntries only refreshes labels (KeyBindsList.java:55-57) while the mapping set is fixed at open.
void FMCKeyBindsScreen::Layout(int32 NewGuiW, int32 NewGuiH)
{
	GuiW = NewGuiW;
	GuiH = NewGuiH;
	BuildRows();
	SetScrollAmount(ScrollAmount); // refreshScrollAmount (AbstractSelectionList.java:190)
}

// KeyBindsList.java:28-46: clone keyMappings + Arrays.sort; compareTo (KeyMapping.java:145-151) sorts by category
// registration order, then the order field (not ported; P has no orders), then the English name.
void FMCKeyBindsScreen::BuildRows()
{
	Rows.Reset();
	for (int32 I = 0; I < GMCOptions.Keys.Num(); ++I) Rows.Add(I);
	Rows.Sort([](int32 A, int32 B)
	{
		const FMCKeyMapping& KA = GMCOptions.Keys[A];
		const FMCKeyMapping& KB = GMCOptions.Keys[B];
		const int32 CA = MCCategoryOrder(KA.Category), CB = MCCategoryOrder(KB.Category);
		if (CA != CB) return CA < CB;
		return MCLang(*KA.Name) < MCLang(*KB.Name); // KeyMapping.java:147
	});
}

// extractWidgetRenderState order (AbstractSelectionList.java:216-223): background, scissor, items, disableScissor, separators, scrollbar.
void FMCKeyBindsScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	LastMx = Mx;
	LastMy = My; // graphics.mouseX()/mouseY() (AbstractScrollArea.java:122,130)
	// Title (KeyBindsScreen.java:18 TITLE): the OptionsSubScreen header StringWidget centred in the 33px header
	// (HeaderAndFooterLayout.java:33,107-110); y = (33 - 9) / 2.
	const FMCRichText Title = MCPlainText(MCLang(TEXT("controls.keybinds.title"))); // MCLang.generated.h:3430
	L.String(Title, GuiW / 2 - L.WidthOf(Title) / 2, 12, -1);
	const int32 ListBottom = ListY() + ListH();
	// extractListBackground (AbstractSelectionList.java:229-243): MENU_LIST_BACKGROUND = textures/gui/menu_list_background.png (Screen.java:66); blit(x = getX, y = getY, u = getRight, v = getBottom + scrollAmount, w = getWidth, h = getHeight, 32, 32).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), RowLeft() + 340, ListBottom + ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): Math.clamp each corner to the screen.
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)(RowLeft() + 340), 0.0, (double)GuiW), FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
	HoverNames.Empty();
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Top + 20 < ListY() || Top > ListBottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (AbstractSelectionList.java:351)
		const FMCKeyMapping& K = GMCOptions.Keys[Rows[I]];
		const bool bHeader = I == 0 || GMCOptions.Keys[Rows[I]].Category != GMCOptions.Keys[Rows[I - 1]].Category; // a new CategoryEntry per category change (KeyBindsList.java:32-37)
		if (bHeader)
		{
			// CategoryEntry.extractContent (KeyBindsList.java:77-80): FocusableTextWidget with the UNDERLINE + BOLD label (:68-73),
			// padding 4 and height 9 + 4 * 2 for one line (FocusableTextWidget.java:185,126-129), centred,
			// y = getContentBottom() - getHeight(); the text sits at widget x/y + padding (FocusableTextWidget.java:89-96).
			// backgroundFill ON_FOCUS fills black while focused (:74-77); the screen tracks no focus here.
			const FString CatKey = FString::Printf(TEXT("key.category.minecraft.%s"), *K.Category.ToLower()); // label() = translatable("key.category." + id) (KeyMapping.java:227-229)
			FMCRichText T = MCPlainText(MCLang(*CatKey));
			if (T.Num()) { T[0].bUnderlined = true; T[0].bBold = true; }
			const int32 TW = L.WidthOf(T);
			L.String(T, GuiW / 2 - (TW + 8) / 2 + 4, Top + 2 + 16 - 17 + 4, -1); // contentBottom = Top + 18; widget y = contentBottom - 17; text y = widget y + 4
		}
		else
		{
			const int32 ContentY = Top + 2;                 // getContentY = getY() + 2 (AbstractSelectionList.java:474-476)
			const int32 ResetX = ScrollBarX() - 50 - 10;    // scrollBarX() - resetButton.getWidth() - 10 (KeyBindsList.java:134)
			const int32 ButtonY = ContentY - 2;             // getContentY() - 2 (:135)
			const int32 ChangeX = ResetX - 5 - 75;          // resetButtonX - 5 - changeButton.getWidth() (:138)
			// refreshEntry (:160-184): reset active = !isDefault; a collision is another mapping with the same key
			// where at least one of the two is not default, listed comma-separated in the tooltip.
			const bool bUnbound = K.Key == TEXT("key.keyboard.unknown"); // isUnbound (KeyMapping.java:162-164)
			bool bCollision = !bUnbound;
			FString Names;
			if (!bUnbound)
			{
				for (const FMCKeyMapping& Other : GMCOptions.Keys)
				{
					if (&Other == &K || Other.Key != K.Key) continue;                       // otherKey != this.key && :166
					if (Other.Key == Other.DefaultKey && K.Key == K.DefaultKey) continue;   // (!otherKey.isDefault() || ! :166
					if (!Names.IsEmpty()) Names += TEXT(", ");                              // tooltip.append(", ") (:168)
					Names += MCLang(*Other.Name);                                           // tooltip.append(translatable(otherKey.getName())) (:172)
				}
				if (Names.IsEmpty()) bCollision = false;
			}
			FMCButton Reset; // Button.builder(translatable("controls.reset")).bounds(0, 0, 50, 20) (:102,124-127)
			Reset.X = ResetX;
			Reset.Y = ButtonY;
			Reset.W = 50;
			Reset.H = 20;
			Reset.Text = MCPlainText(MCLang(TEXT("controls.reset"))); // MCLang.generated.h:3431
			Reset.bActive = K.Key != K.DefaultKey;                    // resetButton.active = ! :161
			Reset.Draw(L, Mx, My, NowMs);
			// updateChangeButtonMessage (:186-199): collision wraps the message in yellow "[ " / " ]" around a WHITE copy;
			// the selected key wraps it in yellow "> " / " <" around a WHITE + UNDERLINE copy.
			FMCRichText Msg = MCBoundKeyMessage(K.Key);
			if (bCollision)
			{
				FMCRichText Wrapped;
				FMCTextRun Open; Open.Text = TEXT("[ "); Open.bHasColor = true; Open.Color = MCYellow; Wrapped.Add(Open);
				for (FMCTextRun& R : Msg) { R.bHasColor = true; R.Color = MCWhite; Wrapped.Add(R); }
				FMCTextRun Close; Close.Text = TEXT(" ]"); Close.bHasColor = true; Close.Color = MCYellow; Wrapped.Add(Close);
				Msg = Wrapped;
			}
			if (SelectedKey == Rows[I]) // selectedKey == this.key (:192)
			{
				FMCRichText Wrapped;
				FMCTextRun Open; Open.Text = TEXT("> "); Open.bHasColor = true; Open.Color = MCYellow; Wrapped.Add(Open);
				for (FMCTextRun& R : Msg) { R.bHasColor = true; R.Color = MCWhite; R.bUnderlined = true; Wrapped.Add(R); }
				FMCTextRun Close; Close.Text = TEXT(" <"); Close.bHasColor = true; Close.Color = MCYellow; Wrapped.Add(Close);
				Msg = Wrapped;
			}
			FMCButton Change; // Button.builder(name).bounds(0, 0, 75, 20) (:113-123)
			Change.X = ChangeX;
			Change.Y = ButtonY;
			Change.W = 75;
			Change.H = 20;
			Change.Text = Msg;
			Change.Draw(L, Mx, My, NowMs);
			// graphics.text(font, this.name, getContentX(), getContentYMiddle() - 9 / 2, -1) (:141); 9 / 2 = 4 int division.
			L.String(MCPlainText(MCLang(*K.Name)), RowLeft() + 2, ContentY + 16 / 2 - 9 / 2, -1);
			if (bCollision)
			{
				// graphics.fill(stripeLeft, getContentY() - 1, stripeLeft + 3, getContentBottom(), -256) (:142-146);
				// stripeLeft = changeButton.getX() - 6; -256 = 0xFFFF55 YELLOW.
				L.Fill(ChangeX - 6, ContentY - 1, ChangeX - 3, ContentY + 16, -256);
			}
			// The conflict tooltip sits on the change button (setTooltip, :177-178); drawn after the list like the deferred pass.
			if (bCollision && Mx >= ChangeX && My >= ButtonY && Mx < ChangeX + 75 && My < ButtonY + 20) { HoverCollisionY = ButtonY; HoverNames = Names; }
		}
	}
	L.Unclip(); // disableScissor (AbstractSelectionList.java:220)
	// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2, texture 32 wide.
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
	// extractScrollbar (AbstractScrollArea.java:115-140): scrollable -> background then scroller.
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH());   // extractBackground (:136-140)
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight()); // (:129)
	}
	// Footer (KeyBindsScreen.java:38-50): LinearLayout.horizontal().spacing(8) centred in the 33px footer
	// (HeaderAndFooterLayout.java:34,111-114): Reset Keys then Done, both 150 wide (Button default, Button.java:12-15).
	// Reset Keys is active only when some key is not default (updateResetAllButton, KeyBindsScreen.java:62-73).
	const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
	const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
	bool bCanReset = false;
	for (const FMCKeyMapping& K : GMCOptions.Keys) if (K.Key != K.DefaultKey) { bCanReset = true; break; }
	FMCButton ResetAll;
	ResetAll.X = RowX;
	ResetAll.Y = FooterY;
	ResetAll.W = 150;
	ResetAll.H = 20;
	ResetAll.Text = MCPlainText(MCLang(TEXT("controls.resetAll"))); // MCLang.generated.h:3432
	ResetAll.bActive = bCanReset;
	ResetAll.Draw(L, Mx, My, NowMs);
	FMCButton Done;
	Done.X = RowX + 158;
	Done.Y = FooterY;
	Done.W = 150;
	Done.H = 20;
	Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // GUI_DONE (CommonComponents; MCLang.generated.h:4345)
	Done.Draw(L, Mx, My, NowMs);
	// Conflict tooltip, emitted last like the deferred tooltip pass (Screen.java:118-124). It shows whenever the
	// change button is hovered (WidgetTooltipHolder.java:41-66); MenuTooltipPositioner on the widget rect (:70-78).
	if (!HoverNames.IsEmpty())
	{
		FString Line = MCLang(TEXT("controls.keybinds.duplicateKeybinds")); // "This key is also used for:\x0A%s" (MCLang.generated.h:3429)
		const int32 Ph = Line.Find(TEXT("%s"), ESearchCase::CaseSensitive);
		if (Ph != INDEX_NONE) Line = Line.Left(Ph) + HoverNames + Line.Mid(Ph + 2);
		TArray<FString> Lines; // the tooltip is multi-line: split on \n (ClientTextTooltip splits the lines)
		while (true)
		{
			const int32 Nl = Line.Find(TEXT("\n"), ESearchCase::CaseSensitive);
			if (Nl == INDEX_NONE) { Lines.Add(Line); break; }
			Lines.Add(Line.Left(Nl));
			Line = Line.Mid(Nl + 1);
		}
		const int32 TH = Lines.Num() * 10 - 2; // one line of height 10, tempHeight starts at -2 (GuiGraphicsExtractor.java:1243-1258)
		// MenuTooltipPositioner.positionTooltip (MenuTooltipPositioner.java:19-37) with xo,yo = mouse (WidgetTooltipHolder.java:55-65).
		int32 TW = 0;
		for (const FString& S : Lines) TW = FMath::Max(TW, L.WidthOf(MCPlainText(S)));
		int32 PX = Mx + 12; // result = (x + MOUSE_OFFSET_X, y) (:10,21)
		int32 PY = My;
		if (PX + TW > GuiW - 5) PX = FMath::Max(Mx - 12 - TW, 9); // right-edge overflow (MARGIN=5) (:22-24)
		PY += 3; // (:26)
		auto GetOffset = [](int32 A, int32 B, int32 C) { return FMath::RoundToInt(FMath::Lerp((float)(C - 3), 5.0f, (float)FMath::Min(FMath::Abs(A - B), C) / (float)C)); }; // (:39-42)
		const int32 LowestY = (HoverCollisionY + 20) + 3 + GetOffset(0, 0, 20); // rect.bottom() + 3 + getOffset(0, 0, rectHeight); the change button is 20 high (:28, KeyBindsList.java:117)
		if (LowestY + (TH + 3 + 3) <= GuiH - 5) PY += GetOffset(PY, HoverCollisionY, 20); // fits: push below the widget (:29-31)
		else PY -= (TH + 3 + 3 + GetOffset(PY, HoverCollisionY + 20, 20));                // otherwise flip above (:32-34)
		// TooltipRenderUtil.extractTooltipBackground: background then frame at (x-12, y-12), stretched to (w+24, h+24) (TooltipRenderUtil.java:19-28).
		L.SpriteRegion(TEXT("tooltip/background"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
		L.SpriteRegion(TEXT("tooltip/frame"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
		for (int32 I = 0; I < Lines.Num(); ++I) L.String(MCPlainText(Lines[I]), PX, PY + I * 10, -1); // lines at (x, y), colour -1 with shadow (GuiGraphicsExtractor.java:1262-1270)
	}
}

// mouseClicked (KeyBindsScreen.java:76-85): while a key is selected any click binds it to the mouse button
// (InputConstants.Type.MOUSE.getOrCreate(event.button()), names registered at InputConstants.java:347-352),
// then resetMappingAndUpdateButtons. Otherwise the widgets take the click (Screen.mouseClicked -> children).
bool FMCKeyBindsScreen::Click(double Mx, double My, int32 Button)
{
	if (SelectedKey >= 0 && SelectedKey < GMCOptions.Keys.Num())
	{
		FMCKeyMapping& K = GMCOptions.Keys[SelectedKey];
		static const TCHAR* MouseNames[] = { TEXT(""), TEXT("key.mouse.left"), TEXT("key.mouse.middle"), TEXT("key.mouse.right") };
		K.Key = Button >= 1 && Button <= 3 ? FString(MouseNames[Button]) : FString::Printf(TEXT("key.mouse.%d"), Button);
		SelectedKey = INDEX_NONE;
		if (OnChanged) OnChanged();
		return true;
	}
	// isOverScrollbar (AbstractScrollArea.java:75-77): x in [scrollBarX, scrollBarX + 6], y in [getY, getBottom).
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListY() + ListH();
	const int32 ListBottom = ListY() + ListH();
	if (My >= ListY() && My < ListBottom) for (int32 I = 0; I < Rows.Num(); ++I) // a row under the title or the buttons below takes no clicks
	{
		const int32 Top = RowTop(I);
		if (Mx < RowLeft() || My < Top || Mx >= RowLeft() + 340 || My >= Top + 20) continue; // entry rectangle (AbstractSelectionList.java:164-172)
		const bool bHeader = I == 0 || GMCOptions.Keys[Rows[I]].Category != GMCOptions.Keys[Rows[I - 1]].Category;
		if (bHeader) return true; // the category FocusableTextWidget has no click action (KeyBindsList.java:67-74)
		const FMCKeyMapping& K = GMCOptions.Keys[Rows[I]];
		const int32 ResetX = ScrollBarX() - 50 - 10;  // KeyBindsList.java:134
		const int32 ButtonY = Top + 2 - 2;            // getContentY() - 2 (:135)
		const int32 ChangeX = ResetX - 5 - 75;        // resetButtonX - 5 - changeButton.getWidth() (:138)
		if (Mx >= ChangeX && My >= ButtonY && Mx < ChangeX + 75 && My < ButtonY + 20)
		{
			// changeButton onClick (:113-116): selectedKey = key, then resetMappingAndUpdateButtons.
			MCUi_Mark(); SelectedKey = Rows[I];
			return true;
		}
		if (Mx >= ResetX && My >= ButtonY && Mx < ResetX + 50 && My < ButtonY + 20)
		{
			// resetButton onClick (:124-127): key.setKey(key.getDefaultKey()), then resetMappingAndUpdateButtons.
			FMCKeyMapping& KMut = GMCOptions.Keys[Rows[I]];
			MCUi_Mark(); KMut.Key = KMut.DefaultKey;
			if (OnChanged) OnChanged();
			return true;
		}
	}
	// Footer (KeyBindsScreen.java:39-49): Reset Keys resets every key to its default; Done closes the screen
	// (onClose); both fire OnChanged so the orchestrator saves and refreshes.
	const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
	const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
	bool bCanReset = false;
	for (const FMCKeyMapping& K : GMCOptions.Keys) if (K.Key != K.DefaultKey) { bCanReset = true; break; }
	if (bCanReset && Mx >= RowX && My >= FooterY && Mx < RowX + 150 && My < FooterY + 20)
	{
		MCUi_Mark(); for (FMCKeyMapping& K : GMCOptions.Keys) K.Key = K.DefaultKey; // KeyBindsScreen.java:40-42
		if (OnChanged) OnChanged();
		return true;
	}
	if (Mx >= RowX + 158 && My >= FooterY && Mx < RowX + 308 && My < FooterY + 20)
	{
		MCUi_Mark(); if (OnChanged) OnChanged();
		return true;
	}
	return bScrolling;
}

// keyPressed (KeyBindsScreen.java:88-108): while a key is selected, Escape sets InputConstants.UNKNOWN,
// any other registered key is bound; an unregistered key keeps the selection and returns true.
bool FMCKeyBindsScreen::KeyPressed(const FKey& Key)
{
	if (SelectedKey < 0 || SelectedKey >= GMCOptions.Keys.Num()) return false; // super.keyPressed
	FMCKeyMapping& K = GMCOptions.Keys[SelectedKey];
	if (Key == EKeys::Escape) K.Key = TEXT("key.keyboard.unknown"); // event.isEscape() -> setKey(UNKNOWN) (:90-91)
	else
	{
		const FString Name = MCInputNameFromKey(Key);
		if (Name.IsEmpty()) return true; // key.equals(InputConstants.UNKNOWN) -> return true, selection kept (:93-96)
		K.Key = Name;
	}
	SelectedKey = INDEX_NONE;
	LastKeySelection = FPlatformTime::Seconds() * 1000.0; // Util.getMillis() (:102)
	if (OnChanged) OnChanged();
	return true;
}

// mouseScrolled on the list (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate;
// scrollRate = defaultEntryHeight / 2 = 20 / 2 = 10 int division (AbstractSelectionList.java:40).
void FMCKeyBindsScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, ListY(), GuiW, ListY() + ListH())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 10.0);
}

// mouseDragged (AbstractScrollArea.java:38-55): the scroll bar drag while grabbed.
void FMCKeyBindsScreen::Drag(int32 Mx, int32 My, double dY)
{
	if (!bScrolling) return;
	const int32 ListBottom = ListY() + ListH();
	if (My < ListY()) SetScrollAmount(0.0);                       // event.y() < getY() (:40-41)
	else if (My > ListBottom) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll()); // Math.max(1, maxScrollAmount) (:45)
		const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // max / Math.max(1, height - barHeight) (:46-47)
		SetScrollAmount(ScrollAmount + dY * YDragScale);        // (:48)
	}
}