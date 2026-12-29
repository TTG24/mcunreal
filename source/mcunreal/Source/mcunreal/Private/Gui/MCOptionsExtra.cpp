// Q194: LanguageSelectScreen, CreditsAndAttributionScreen, TelemetryInfoScreen, FontOptionsScreen.
#include "Gui/MCOptionsExtra.h"
#include "Misc/Paths.h"
#include "Gui/MCTooltip.h"
#include "Net/MCServerPacks.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h"
#include "Net/MCFriendsService.h"
#include "Player/MCOptions.h"
#include "HAL/PlatformApplicationMisc.h"

// Math.round (java.lang.Math): floor(x + 0.5), halves up. Used for the layout Y offsets (AbstractLayout.java:83).
static int32 MCRoundHalf(double X) { return FMath::FloorToInt(X + 0.5); }

// ---------------------------------------------------------------- LanguageSelectScreen

void FMCLanguageScreen::Open()
{
	Languages.Reset(); // the packs may have changed
	{
		for (const FMCLanguageRow& R : MCLang_All()) { FMCLanguageInfo Def; Def.Code = R.Code; Def.Region = R.Region; Def.Name = R.Name; Languages.Add(Def); } // LanguageSelectScreen.java:104-117
	}
	const FString* Stored = GMCOptions.Strings.Find(TEXT("lang")); // options.languageCode (LanguageSelectScreen.java:96; stored as GMCOptions.Strings["lang"], MCOptions.cpp:341)
	SelectedCode = Stored ? *Stored : FString(TEXT("en_us"));
	int32 Found = INDEX_NONE;
	for (int32 I = 0; I < Languages.Num(); ++I) if (Languages[I].Code == SelectedCode) { Found = I; break; }
	if (Found == INDEX_NONE) SelectedCode.Empty(); // no matching entry: nothing is selected (LanguageSelectScreen.java:107-117)
	Search = FMCEditBox(); Search.W = 200; Search.H = 15; Search.Width = [](const FString& S) { return MCGui_Width(MCPlainText(S)); };
	bListFocused = false; bCenter = true;
	Search.bFocused = true; // setInitialFocus focuses the search box (LanguageSelectScreen.java:54-60)
	ScrollAmount = 0.0;
	bScrolling = false;
	bPendingClose = false;
	bPendingFontScreen = false;
	CenterScrollOnSelected();
}

// filterEntries (LanguageSelectScreen.java:120-130): empty filter, or the lower-cased name or region contains the lower-cased filter (Locale.ROOT).
TArray<int32> FMCLanguageScreen::FilteredIndices() const
{
	TArray<int32> Out;
	const FString Filter = Search.Value.ToLower();
	for (int32 I = 0; I < Languages.Num(); ++I)
	{
		if (Search.Value.IsEmpty() || Languages[I].Name.ToLower().Contains(Filter) || Languages[I].Region.ToLower().Contains(Filter)) Out.Add(I);
	}
	return Out;
}

// onDone (LanguageSelectScreen.java:92-99): a selection that differs from the current language is stored as options.languageCode;
// reloadResourcePacks has no state here.
void FMCLanguageScreen::ApplySelection()
{
	if (SelectedCode.IsEmpty()) return;
	if (SelectedCode != GMCOptions.Strings.FindRef(TEXT("lang"))) { GMCOptions.Strings.Add(TEXT("lang"), SelectedCode); GMCOptions.Save(FPaths::ProjectSavedDir() / TEXT("options.txt")); MCLang_Select(SelectedCode); GMCServerPacks.ApplyPackSounds(); } // languageManager.setSelected + reloadResourcePacks + options.save
}

// centerScrollOn (AbstractSelectionList.java:266-279): y = sum of the entry heights before the entry + entry height / 2,
// setScrollAmount(y - height / 2.0). All entries are 18 high (LanguageSelectScreen.java:106).
void FMCLanguageScreen::CenterScrollOnSelected()
{
	const TArray<int32> Idx = FilteredIndices();
	int32 Sel = INDEX_NONE;
	for (int32 I = 0; I < Idx.Num(); ++I) if (Languages[Idx[I]].Code == SelectedCode) { Sel = I; break; }
	if (Sel == INDEX_NONE) return;
	SetScrollAmount(Sel * 18.0 + 9.0 - ListH() / 2.0);
}

// contentHeight (AbstractSelectionList.java:194-202): sum of the entry heights + 4; every entry is 18 high.
int32 FMCLanguageScreen::ContentHeight() const { return FilteredIndices().Num() * 18 + 4; }

// maxScrollAmount (AbstractScrollArea.java:83-85).
int32 FMCLanguageScreen::MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); }

// scrollerHeight, resizing scrollbar (AbstractScrollArea.java:99-103): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)); (int) truncates.
int32 FMCLanguageScreen::ScrollerHeight() const
{
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32));
}

// scrollBarY (AbstractScrollArea.java:109-113): max(getY(), (int)scrollAmount * (height - scrollerHeight) / maxScrollAmount + getY()) — the cast binds to scrollAmount only, then int arithmetic.
int32 FMCLanguageScreen::ScrollBarY() const
{
	if (MaxScroll() == 0) return ListY();
	return FMath::Max(ListY(), (int32)ScrollAmount * (ListH() - ScrollerHeight()) / MaxScroll() + ListY());
}

// setScrollAmount clamps to 0..maxScrollAmount (AbstractScrollArea.java:66-68).
void FMCLanguageScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); }

// repositionEntries (AbstractSelectionList.java:139-148): y starts at getFirstEntryY() = getY() + 2 minus (int)scrollAmount, each entry adds its height 18.
int32 FMCLanguageScreen::EntryTop(int32 FilteredIndex) const { return ListY() + 2 - (int32)ScrollAmount + FilteredIndex * 18; }

void FMCLanguageScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	MyGuiW = GuiW;
	MyGuiH = GuiH;
	if (bCenter) { bCenter = false; CenterScrollOnSelected(); } // the list is built with the real size (LanguageSelectScreen.java:104-117); Open does not know it
	else SetScrollAmount(ScrollAmount);
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground of a non-in-game screen (Screen.java:446-456)
	// Header: LinearLayout.vertical spacing 4 in the 36-high header frame (LanguageSelectScreen.java:39-51); the frame centres the layout (AbstractLayout.java:76,83)
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("options.language.title"))); // :33,42
	const int32 TitleW = L.WidthOf(TitleText);
	const int32 LLW = FMath::Max(TitleW, 200);                             // layout width = widest child (StringWidget vs the 200-wide EditBox)
	const int32 LLX = (int32)(0.5 * (GuiW - LLW));                         // (int)Mth.lerp (AbstractLayout.java:76)
	const int32 LLY = MCRoundHalf(0.5 * (36 - (9 + 4 + 15)));              // Math.round(0.5 * (headerHeight - layoutHeight)), layout height 9 + 4 spacing + 15 = 28 (:43,50)
	L.String(TitleText, LLX + (int32)(0.5 * (LLW - TitleW)), LLY, -1);
	// EditBox (LanguageSelectScreen.java:43-44): 200x15, centred in the layout below the title
	const int32 BoxX = LLX + (int32)(0.5 * (LLW - 200));
	const int32 BoxY = LLY + 9 + 4; // title height + spacing
	LastSearchX = BoxX;
	LastSearchY = BoxY;
	Search.X = BoxX; Search.Y = BoxY; Search.Draw(L, NowMs);
	const int32 TextX = BoxX + 4; // (:515)
	const int32 TextY = BoxY + (15 - 8) / 2;
	if (Search.Value.IsEmpty() && !(Search.bFocused && Search.bCanChangeValue)) // the hint draws when the value is empty and the box is not in edit mode (EditBox.java:459)
	{
		FMCRichText Hint; // SEARCH_HINT with SEARCH_HINT_STYLE = GRAY + ITALIC (LanguageSelectScreen.java:26; EditBox.java:39)
		FMCTextRun R;
		R.Text = MCLang(TEXT("gui.language.search"));
		R.bHasColor = true;
		R.bItalic = true;
		R.Color = -5592406 & 0xFFFFFF; // ChatFormatting.GRAY
		Hint.Add(R);
		L.String(Hint, TextX, TextY, -1);
	}
	// The list (LanguageSelectScreen.java:104-118): y = headerHeight 36, height = GuiH - 36 - 53, row width 220 + 50 = 270 (:144-147)
	const int32 ListBottom = 36 + ListH();
	const TArray<int32> Idx = FilteredIndices();
	// extractListBackground (AbstractSelectionList.java:229-243): blit(x = getX, y = getY, u = getRight, v = getBottom + scrollAmount, w = getWidth, h = getHeight, 32, 32)
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, 36, RowLeft() + 270, ListBottom + ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): corners clamped to the screen
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp(36.0, 0.0, (double)GuiH), FMath::Clamp((double)(RowLeft() + 270), 0.0, (double)GuiW), FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
	for (int32 I = 0; I < Idx.Num(); ++I)
	{
		const int32 Top = EntryTop(I);
		if (Top + 18 < 36 || Top > ListBottom) continue; // extractListItems overlap test (AbstractSelectionList.java:351)
		const FMCLanguageInfo& Info = Languages[Idx[I]];
		const bool bSelected = !SelectedCode.IsEmpty() && Info.Code == SelectedCode;
		const bool bHovered = My >= 36 && My < ListBottom && Mx >= RowLeft() && My >= Top && Mx < RowLeft() + 270 && My < Top + 18; // isMouseOver (AbstractSelectionList.java:448-450); the input-type check has no state here
		if (bSelected || bHovered)
		{
			// extractItem/extractSelection (AbstractSelectionList.java:357-377): selected outline -1 when the list is focused else -8355712, hovered -8355712, black inside
			const int32 Outline = bSelected ? (bListFocused ? -1 : -8355712) : -8355712;
			L.Fill(RowLeft(), Top, RowLeft() + 270, Top + 18, Outline);
			L.Fill(RowLeft() + 1, Top + 1, RowLeft() + 269, Top + 17, -16777216);
		}
		// Entry.extractContent (LanguageSelectScreen.java:158-161): centeredText at list width / 2, y = getContentYMiddle - 9 / 2 = Top + 2 + (18 - 4) / 2 - 4
		FMCRichText Label; // LanguageInfo.toComponent: name + " (" + region + ")" (LanguageInfo.java:18-20)
		FMCTextRun R;
		R.Text = Info.Name + TEXT(" (") + Info.Region + TEXT(")");
		Label.Add(R);
		L.Centered(Label, GuiW / 2.0, Top + 5, -1);
	}
	L.Unclip(); // disableScissor (AbstractSelectionList.java:220)
	// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, 34, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
	// extractScrollbar (AbstractScrollArea.java:115-140)
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), 36, 6, ListH());
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight());
	}
	// Footer (LanguageSelectScreen.java:72-81): vertical LinearLayout spacing 8 in the 53-high footer frame (FooterHeight :25,35)
	FMCRichText Warn; // WARNING_LABEL withColor(-4539718) (:24)
	FMCTextRun WR;
	WR.Text = MCLang(TEXT("options.languageAccuracyWarning")).Replace(TEXT("%%"), TEXT("%")); // TranslatableContents turns %% into %
	WR.bHasColor = true;
	WR.Color = -4539718 & 0xFFFFFF; // 0xBABABA
	Warn.Add(WR);
	const int32 WarnW = L.WidthOf(Warn);
	const int32 FLLW = FMath::Max(WarnW, 308);                    // warning width vs the two 150-wide buttons + 8 spacing (:76-80)
	const int32 FLLX = (int32)(0.5 * (GuiW - FLLW));
	const int32 FLLY = GuiH - 53 + MCRoundHalf(0.5 * (53 - (9 + 8 + 20))); // footer frame at height - 53 (HeaderAndFooterLayout.java:114), layout centred (AbstractLayout.java:83)
	L.String(Warn, FLLX + (int32)(0.5 * (FLLW - WarnW)), FLLY, -1);
	const int32 BtnY = FLLY + 9 + 8; // warning height + spacing
	const int32 RowX = FLLX + (int32)(0.5 * (FLLW - 308));
	LastFontX = RowX;
	LastFontY = BtnY;
	LastDoneX = RowX + 158; // 150 button width + 8 spacing
	LastDoneY = BtnY;
	FMCButton FontBtn; // options.font -> FontOptionsScreen (:77-79); vanilla button width 150 (Button.java:13)
	FontBtn.X = RowX;
	FontBtn.Y = BtnY;
	FontBtn.W = 150;
	FontBtn.H = 20;
	FontBtn.Text = MCPlainText(MCLang(TEXT("options.font")));
	FontBtn.Draw(L, Mx, My, NowMs);
	FMCButton DoneBtn; // GUI_DONE -> onDone (:80)
	DoneBtn.X = RowX + 158;
	DoneBtn.Y = BtnY;
	DoneBtn.W = 150;
	DoneBtn.H = 20;
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
	DoneBtn.Draw(L, Mx, My, NowMs);
}

bool FMCLanguageScreen::Click(int32 Mx, int32 My, bool bDoubleClick)
{
	// visitWidgets order: header, contents, footer (HeaderAndFooterLayout.java:90-94)
	if (Mx >= LastSearchX && My >= LastSearchY && Mx < LastSearchX + 200 && My < LastSearchY + 15)
	{
		Search.bFocused = true; Search.Click(Mx, false); // EditBox.onClick (:406-413)
		bListFocused = false;
		return true;
	}
	Search.bFocused = false;
	const int32 ListBottom = 36 + ListH();
	// the scroll-bar grab comes first (AbstractContainerWidget.mouseClicked -> AbstractScrollArea.java:70-77)
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= 36 && My < ListBottom;
	const TArray<int32> Idx = FilteredIndices();
	if (My >= 36 && My < ListBottom) for (int32 I = 0; I < Idx.Num(); ++I) // getEntryAtPosition (AbstractSelectionList.java:164-172), only inside the list: rows that are scrolled under the title or the buttons took the click on Done
	{
		const int32 Top = EntryTop(I);
		if (Mx < RowLeft() || My < Top || Mx >= RowLeft() + 270 || My >= Top + 18) continue;
		SelectedCode = Languages[Idx[I]].Code; // Entry.mouseClicked select() (LanguageSelectScreen.java:175-186,188-190)
		bListFocused = true;
		if (bDoubleClick)                       // doubleClick -> onDone (:178-180)
		{
			ApplySelection();
			bPendingClose = true;
		}
		return true;
	}
	if (Mx >= LastFontX && My >= LastFontY && Mx < LastFontX + 150 && My < LastFontY + 20) // options.font button (:77-79)
	{
		bPendingFontScreen = true;
		return true;
	}
	if (Mx >= LastDoneX && My >= LastDoneY && Mx < LastDoneX + 150 && My < LastDoneY + 20) // Done button (:80)
	{
		ApplySelection();
		bPendingClose = true;
		return true;
	}
	return bScrolling;
}

// mouseDragged (AbstractScrollArea.java:38-55): the scroll bar drag while grabbed.
void FMCLanguageScreen::Drag(int32 Mx, int32 My, double dY)
{
	const int32 ListBottom = 36 + ListH();
	if (!bScrolling) return;
	if (My < 36) SetScrollAmount(0.0);                        // event.y() < getY() (:40-41)
	else if (My > ListBottom) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, MaxScroll()); // Math.max(1, maxScrollAmount) (:45)
		SetScrollAmount(ScrollAmount + dY * (Max / (double)FMath::Max(1, ListH() - ScrollerHeight()))); // (:46-48)
	}
}

// onRelease (AbstractScrollArea.java:58-60).
void FMCLanguageScreen::Release() { bScrolling = false; }

// mouseScrolled (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate; scrollRate = defaultEntryHeight / 2 = 18 / 2 = 9 (LanguageSelectScreen.java:106; AbstractSelectionList.java:40).
void FMCLanguageScreen::Wheel(double ScrollY)
{
	if (!MCGui_MouseIn(0, 36, MyGuiW, 36 + ListH())) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 9.0);
}

void FMCLanguageScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 27) { bPendingClose = true; return; } // escape -> onClose (OptionsSubScreen.java:69-75): setScreen(lastScreen), no apply
	if (Vk == 13 || (Vk == 32 && bListFocused))      // Enter always; Space while the list is focused: Entry.keyPressed isSelection (LanguageSelectScreen.java:164-172)
	{
		ApplySelection();
		bPendingClose = true;
		return;
	}
	if (Search.bFocused && Vk != 38 && Vk != 40 && Vk != 32) { FString Clip; if (Vk == 118) FPlatformApplicationMisc::ClipboardPaste(Clip); const FString Had = Clip; Search.Key(Vk, bShift, bCtrl, Clip); if (Vk != 118 && Clip != Had) FPlatformApplicationMisc::ClipboardCopy(*Clip); return; } // the keys of the search box (EditBox value change -> filterEntries, LanguageSelectScreen.java:45-49)
	if (Vk == 38 || Vk == 40) // up / down move the selection (AbstractSelectionList.nextEntry :316-346, moveSelection)
	{
		const TArray<int32> Idx = FilteredIndices();
		if (Idx.Num() == 0) return;
		int32 Cur = INDEX_NONE;
		for (int32 I = 0; I < Idx.Num(); ++I) if (Languages[Idx[I]].Code == SelectedCode) { Cur = I; break; }
		int32 Next = Cur == INDEX_NONE ? (Vk == 40 ? 0 : Idx.Num() - 1) : Cur + (Vk == 40 ? 1 : -1); // null selection: first / last (:332-334)
		Next = FMath::Clamp(Next, 0, Idx.Num() - 1);
		SelectedCode = Languages[Idx[Next]].Code;
		bListFocused = true; Search.bFocused = false;
		// scrollToEntry (AbstractSelectionList.java:254-264) keeps the entry visible
		const int32 Top = EntryTop(Next);
		if (Top < 36) SetScrollAmount(ScrollAmount + (Top - 36));
		else if (Top + 18 > 36 + ListH()) SetScrollAmount(ScrollAmount - (Top + 18 - (36 + ListH())));
	}
}

// Typed characters go into the search EditBox (maxLength 32, EditBox.java:42); the responder re-filters the list (LanguageSelectScreen.java:45-49).
void FMCLanguageScreen::Char(TCHAR C)
{
	Search.Char(C);
}

bool FMCLanguageScreen::Back() { return true; } // escape/Done close to lastScreen (OptionsSubScreen.java:69-75; LanguageSelectScreen.java:101)

// ---------------------------------------------------------------- CreditsAndAttributionScreen

void FMCCreditsAndAttributionScreen::Open()
{
	Title = MCPlainText(MCLang(TEXT("credits_and_attribution.screen.title"))); // :13
	bPendingClose = false;
	bPendingCredits = false;
	PendingLink.Empty();
}

void FMCCreditsAndAttributionScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	MyGuiW = GuiW;
	MyGuiH = GuiH;
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground (Screen.java:446-456)
	// Header: the title StringWidget in the default 33-high header frame (CreditsAndAttributionScreen.java:35-37; HeaderAndFooterLayout.java:11)
	const int32 TitleW = L.WidthOf(Title);
	L.String(Title, (int32)(0.5 * (GuiW - TitleW)), MCRoundHalf(0.5 * (33 - 9)), -1); // centred in the frame (AbstractLayout.java:76,83), StringWidget height 9
	// Contents: LinearLayout.vertical spacing 8 with the three buttons (CreditsAndAttributionScreen.java:20-25); the contents frame is at
	// min(headerHeight + 30, height - footerHeight - contentHeight) (HeaderAndFooterLayout.java:117-119), content height 3 * 20 + 2 * 8 = 76
	const int32 ContentY = FMath::Min(33 + 30, GuiH - 33 - 76);
	const int32 BtnX = (int32)(0.5 * (GuiW - 210)); // BUTTON_WIDTH 210 (:12), centred (AbstractLayout.java:76)
	FMCButton CreditsBtn; // CREDITS_BUTTON (:14,30): opens the credits screen
	CreditsBtn.X = BtnX;
	CreditsBtn.Y = ContentY;
	CreditsBtn.W = 210;
	CreditsBtn.H = 20;
	CreditsBtn.Text = MCPlainText(MCLang(TEXT("credits_and_attribution.button.credits")));
	CreditsBtn.Draw(L, Mx, My, NowMs);
	FMCButton AttributionBtn; // ATTRIBUTION_BUTTON (:15,31): ConfirmLinkScreen CommonLinks.ATTRIBUTION
	AttributionBtn.X = BtnX;
	AttributionBtn.Y = ContentY + 28; // 20 + 8 spacing
	AttributionBtn.W = 210;
	AttributionBtn.H = 20;
	AttributionBtn.Text = MCPlainText(MCLang(TEXT("credits_and_attribution.button.attribution")));
	AttributionBtn.Draw(L, Mx, My, NowMs);
	FMCButton LicensesBtn; // LICENSES_BUTTON (:16,32): ConfirmLinkScreen CommonLinks.LICENSES
	LicensesBtn.X = BtnX;
	LicensesBtn.Y = ContentY + 56; // 2 * (20 + 8)
	LicensesBtn.W = 210;
	LicensesBtn.H = 20;
	LicensesBtn.Text = MCPlainText(MCLang(TEXT("credits_and_attribution.button.licenses")));
	LicensesBtn.Draw(L, Mx, My, NowMs);
	if (MC_PUBLIC && GuiH - 33 - (ContentY + 76) >= 28) // NVIDIA's licence wants its name in the credits. Words only, no logo
	{
		const FMCRichText Nv[2] = { MCPlainText(TEXT("Upscaling and Ray Reconstruction: NVIDIA RTX (DLSS), beta")), MCPlainText(TEXT("NVIDIA and NVIDIA RTX are trademarks of NVIDIA Corporation")) }; for (int32 i = 0; i < 2; ++i) L.String(Nv[i], (int32)(0.5 * (GuiW - L.WidthOf(Nv[i]))), ContentY + 84 + i * 10, (int32)0xFFA0A0A0);
	}
	// Footer: the Done button, 200 wide, in the default 33-high footer frame (:33)
	const int32 DoneY = GuiH - 33 + MCRoundHalf(0.5 * (33 - 20)); // footer frame at height - 33 (HeaderAndFooterLayout.java:114), layout centred (AbstractLayout.java:83)
	FMCButton DoneBtn;
	DoneBtn.X = (int32)(0.5 * (GuiW - 200));
	DoneBtn.Y = DoneY;
	DoneBtn.W = 200;
	DoneBtn.H = 20;
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
	DoneBtn.Draw(L, Mx, My, NowMs);
}

bool FMCCreditsAndAttributionScreen::Click(int32 Mx, int32 My)
{
	// visitWidgets order: header, contents, footer (HeaderAndFooterLayout.java:90-94); the title is a StringWidget, not a widget
	const int32 ContentY = FMath::Min(33 + 30, MyGuiH - 33 - 76);
	const int32 BtnX = (int32)(0.5 * (MyGuiW - 210));
	if (Mx >= BtnX && My >= ContentY && Mx < BtnX + 210 && My < ContentY + 20) // credits button (:30)
	{
		bPendingCredits = true;
		return true;
	}
	if (Mx >= BtnX && My >= ContentY + 28 && Mx < BtnX + 210 && My < ContentY + 48) // attribution button (:31)
	{
		PendingLink = TEXT("https://aka.ms/MinecraftJavaAttribution"); // CommonLinks.ATTRIBUTION (CommonLinks.java:12)
		return true;
	}
	if (Mx >= BtnX && My >= ContentY + 56 && Mx < BtnX + 210 && My < ContentY + 76) // licenses button (:32)
	{
		PendingLink = TEXT("https://aka.ms/MinecraftJavaLicenses"); // CommonLinks.LICENSES (CommonLinks.java:13)
		return true;
	}
	const int32 DoneY = MyGuiH - 33 + MCRoundHalf(0.5 * (33 - 20));
	if (Mx >= (MyGuiW - 200) / 2 && My >= DoneY && Mx < (MyGuiW - 200) / 2 + 200 && My < DoneY + 20) // Done button (:33,48-50)
	{
		bPendingClose = true;
		return true;
	}
	return false;
}

void FMCCreditsAndAttributionScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 27) bPendingClose = true; // escape -> onClose -> setScreen(lastScreen) (:48-50)
}

bool FMCCreditsAndAttributionScreen::Back() { return true; }

// ---------------------------------------------------------------- FontOptionsScreen

void FMCFontOptionsScreen::Open()
{
	List.Rows.Reset();
	FMCOptionsList::FRow Row; // addSmall(forceUnicodeFont, japaneseGlyphVariants) (FontOptionsScreen.java:9-20): one small row, two options
	Row.Left = TEXT("forceUnicodeFont");
	Row.Right = TEXT("japaneseGlyphVariants");
	List.Rows.Add(Row);
	bPendingClose = false;
}

void FMCFontOptionsScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	MyGuiW = GuiW;
	MyGuiH = GuiH;
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground (Screen.java:446-456)
	// Header: the title StringWidget in the default 33-high header frame (FontOptionsScreen.java:14; OptionsSubScreen.java:36-38)
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("options.font.title")));
	const int32 TitleW = L.WidthOf(TitleText);
	L.String(TitleText, (int32)(0.5 * (GuiW - TitleW)), MCRoundHalf(0.5 * (33 - 9)), -1);
	// Contents: the OptionsList (OptionsSubScreen.java:41), laid out at header 33 / footer 33 (HeaderAndFooterLayout.java:11,22)
	List.Layout(GuiW, GuiH);
	List.Draw(L, Mx, My, NowMs);
	// Footer: the Done button, 200 wide (OptionsSubScreen.java:51-53)
	const int32 DoneY = GuiH - 33 + MCRoundHalf(0.5 * (33 - 20));
	FMCButton DoneBtn;
	DoneBtn.X = (int32)(0.5 * (GuiW - 200));
	DoneBtn.Y = DoneY;
	DoneBtn.W = 200;
	DoneBtn.H = 20;
	DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
	DoneBtn.Draw(L, Mx, My, NowMs);
}

bool FMCFontOptionsScreen::Click(int32 Mx, int32 My)
{
	// visitWidgets order: header, contents, footer (HeaderAndFooterLayout.java:90-94); the title is a StringWidget, not a widget
	if (List.Click(Mx, My, false)) return true; // no shift key state here; the list handles the scroll bar and the option widgets
	const int32 DoneY = MyGuiH - 33 + MCRoundHalf(0.5 * (33 - 20));
	if (Mx >= (MyGuiW - 200) / 2 && My >= DoneY && Mx < (MyGuiW - 200) / 2 + 200 && My < DoneY + 20) // Done button (OptionsSubScreen.java:51-53,69-75)
	{
		bPendingClose = true;
		return true;
	}
	return false;
}

void FMCFontOptionsScreen::Drag(int32 Mx, int32 My, double dY) { List.Drag(Mx, My, dY); }
void FMCFontOptionsScreen::Release() { List.Release(); }
void FMCFontOptionsScreen::Wheel(double ScrollY) { List.Wheel(ScrollY); }

void FMCFontOptionsScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 27) bPendingClose = true; // escape -> onClose -> setScreen(lastScreen) (OptionsSubScreen.java:69-75)
}

bool FMCFontOptionsScreen::Back() { return true; }

// ---------------------------------------------------------------- TelemetryInfoScreen

// Component.translatable(key, args) fills the %s of the translation with the argument; every pattern used here has one %s.
static FString MCTelemetryFormat(const TCHAR* PatternKey, const FString& Arg)
{
	FString S = MCLang(PatternKey);
	S = S.Replace(TEXT("%s"), *Arg);
	return S;
}

// addHeader (TelemetryEventWidget.java:149-153): MultiLineTextWidget maxWidth containerWidth - 64, centered; the cell is alignHorizontallyCenter with paddingHorizontal 32
// (AbstractLayout.java:73-78: x = (int)(32 + 0.5 * (available - widgetWidth - 64))); the lines are centered at widgetX + width / 2 (MultiLineTextWidget.java:62-64).
static int32 MCTelemetryHeaderRow(TArray<FMCTelemetryRow>& Out, int32 Y, const FMCRichText& Text, int32 ContainerWidth)
{
	TArray<FMCRichText> Lines;
	MCGui_Split(Text, ContainerWidth - 64, Lines); // setMaxWidth(width - 64) (TelemetryEventWidget.java:151)
	int32 Widest = 0;
	for (const FMCRichText& Line : Lines) Widest = FMath::Max(Widest, MCGui_Width(Line)); // the widget width is the widest line (MultiLineTextWidget.java:46-49)
	FMCTelemetryRow Row;
	Row.Y = Y;
	Row.H = Lines.Num() * 9; // getHeight = lineCount * 9 (MultiLineTextWidget.java:51-54)
	Row.bCentered = true;
	Row.X = (int32)(32 + 0.5 * (ContainerWidth - Widest - 64)) + Widest / 2; // cell x + midX (int division)
	Row.Lines = Lines;
	Out.Add(Row);
	return Y + Row.H;
}

// addLine (TelemetryEventWidget.java:140-147): MultiLineTextWidget maxWidth containerWidth in a left-aligned cell (the default, TelemetryEventWidget.java:136);
// the cell height adds paddingBottom (AbstractLayout.java:65-67).
static int32 MCTelemetryLineRow(TArray<FMCTelemetryRow>& Out, int32 Y, const FMCRichText& Text, int32 ContainerWidth, int32 PaddingBottom)
{
	TArray<FMCRichText> Lines;
	MCGui_Split(Text, ContainerWidth, Lines); // setMaxWidth(width) (TelemetryEventWidget.java:145)
	FMCTelemetryRow Row;
	Row.Y = Y;
	Row.H = Lines.Num() * 9 + PaddingBottom;
	Row.X = 0;
	Row.Lines = Lines;
	Out.Add(Row);
	return Y + Row.H;
}

void FMCTelemetryInfoScreen::Open()
{
	bExtraTelemetryAvailable = GMCSocial.ExtraTelemetryAvailable(); // Minecraft.extraTelemetryAvailable: the account's OPTIONAL_TELEMETRY_AVAILABLE (TelemetryInfoScreen.java:28)
	const FMCOption* Opt = GMCOptions.Find(TEXT("telemetryOptInExtra")); // the check box starts selected(options.telemetryOptInExtra()) (:65; MCOptions.cpp:243)
	bOptInExtra = bExtraTelemetryAvailable && Opt && Opt->Value != 0.0; // Minecraft.telemetryOptInExtra (:2396)
	ScrollAmount = 0.0; // savedScroll starts at 0 (:37)
	bScrolling = false;
	bPendingClose = false;
	bPendingOpenDataFolder = false;
	PendingLink.Empty();
}

// contentHeight = innerHeight + totalInnerPadding 8 (AbstractTextAreaWidget.java:89-91,109-111); the container width is width - 8 (TelemetryEventWidget.java:121-123).
int32 FMCTelemetryInfoScreen::EventContentHeight() const
{
	TArray<FMCTelemetryRow> Rows;
	BuildEventRows(Rows, EventWidgetW() - 8);
	int32 H = 0;
	for (const FMCTelemetryRow& Row : Rows) H += Row.H;
	return H + 8;
}

// maxScrollAmount (AbstractScrollArea.java:83-85).
int32 FMCTelemetryInfoScreen::EventMaxScroll() const { return FMath::Max(0, EventContentHeight() - EventWidgetH()); }

// scrollerHeight, resizing scrollbar (AbstractScrollArea.java:99-103): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)); (int) truncates.
int32 FMCTelemetryInfoScreen::EventScrollerHeight() const
{
	return FMath::Clamp((int32)((float)(EventWidgetH() * EventWidgetH()) / (float)EventContentHeight()), 32, FMath::Max(EventWidgetH() - 8, 32));
}

// scrollBarY (AbstractScrollArea.java:109-113): max(getY(), (int)scrollAmount * (height - scrollerHeight) / maxScrollAmount + getY()), int arithmetic.
int32 FMCTelemetryInfoScreen::EventScrollBarY() const
{
	if (EventMaxScroll() == 0) return EventWidgetY();
	return FMath::Max(EventWidgetY(), (int32)ScrollAmount * (EventWidgetH() - EventScrollerHeight()) / EventMaxScroll() + EventWidgetY());
}

// setScrollAmount clamps to 0..maxScrollAmount (AbstractScrollArea.java:66-68).
void FMCTelemetryInfoScreen::SetEventScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)EventMaxScroll()); }

// buildContent (TelemetryEventWidget.java:51-66): values() in registration order (TelemetryEventType.java:46-92), stable-sorted by isOptIn (:53-54, Comparator.comparing on Boolean),
// so the required events come first in registration order, then the opt-in ones; addEventType (:104-113) per event, a 9-high spacer between events (:60-62).
void FMCTelemetryInfoScreen::BuildEventRows(TArray<FMCTelemetryRow>& Out, int32 ContainerWidth) const
{
	// GLOBAL_PROPERTIES (TelemetryEventType.java:29-40)
	static const TCHAR* GlobalProps[] = { TEXT("user_id"), TEXT("client_id"), TEXT("minecraft_session_id"), TEXT("game_version"), TEXT("operating_system"), TEXT("platform"), TEXT("client_modded"), TEXT("launcher_name"), TEXT("event_timestamp_utc"), TEXT("opt_in") };
	// WORLD_SESSION_PROPERTIES = global + world_session_id, server_modded, server_type, server_session_id (:41-45)
	static const TCHAR* WorldProps[] = { TEXT("user_id"), TEXT("client_id"), TEXT("minecraft_session_id"), TEXT("game_version"), TEXT("operating_system"), TEXT("platform"), TEXT("client_modded"), TEXT("launcher_name"), TEXT("event_timestamp_utc"), TEXT("opt_in"), TEXT("world_session_id"), TEXT("server_modded"), TEXT("server_type"), TEXT("server_session_id") };
	// the per-event extras after defineAll (:46-92)
	static const TCHAR* BackendProps[] = { TEXT("backend_name"), TEXT("backend_failure_message"), TEXT("backend_failure_reason"), TEXT("backend_failure_missing_capabilities") };
	static const TCHAR* WorldLoadedProps[] = { TEXT("game_mode"), TEXT("realms_map_content") };
	static const TCHAR* WorldUnloadedProps[] = { TEXT("seconds_since_load"), TEXT("ticks_since_load") };
	static const TCHAR* PerfProps[] = { TEXT("frame_rate_samples"), TEXT("render_time_samples"), TEXT("used_memory_samples"), TEXT("number_of_samples"), TEXT("render_distance"), TEXT("dedicated_memory_kb") };
	static const TCHAR* WorldLoadProps[] = { TEXT("world_load_time_ms"), TEXT("new_world") };
	static const TCHAR* AdvProps[] = { TEXT("advancement_id"), TEXT("advancement_game_time") };
	static const TCHAR* LoadTimeProps[] = { TEXT("load_time_total_time_ms"), TEXT("load_time_pre_window_ms"), TEXT("load_time_bootstrap_ms"), TEXT("load_time_loading_overlay_ms") };
	struct FEvent { const TCHAR* Id; bool bOptIn; const TCHAR** Base; int32 NumBase; const TCHAR** Extra; int32 NumExtra; };
	const FEvent Events[] = {
		{ TEXT("graphics_capabilities"), false, GlobalProps, 10, BackendProps, 4 },      // :46-52
		{ TEXT("world_loaded"), false, WorldProps, 14, WorldLoadedProps, 2 },             // :53-57
		{ TEXT("world_unloaded"), false, WorldProps, 14, WorldUnloadedProps, 2 },         // :74-78
		{ TEXT("performance_metrics"), true, WorldProps, 14, PerfProps, 6 },              // :58-67
		{ TEXT("world_load_times"), true, WorldProps, 14, WorldLoadProps, 2 },            // :68-73
		{ TEXT("advancement_made"), true, WorldProps, 14, AdvProps, 2 },                  // :79-84
		{ TEXT("game_load_times"), true, GlobalProps, 10, LoadTimeProps, 4 },             // :85-92
	};
	int32 Y = 0;
	for (int32 E = 0; E < 7; ++E)
	{
		const FEvent& Ev = Events[E];
		const bool bDisabled = Ev.bOptIn && !bOptInExtra; // isDisabled = eventType.isOptIn() && !hasOptedIn (TelemetryEventWidget.java:58)
		// The title header: translatable(pattern, title()) grayed out when disabled (:104-108); title() = "telemetry.event.<id>.title" (TelemetryEventType.java:146-156)
		const TCHAR* Pattern = Ev.bOptIn ? (bDisabled ? TEXT("telemetry.event.optional.disabled") : TEXT("telemetry.event.optional")) : TEXT("telemetry.event.required"); // :27-29,105-107
		const FString TitleKey = FString::Printf(TEXT("telemetry.event.%s.title"), Ev.Id);
		FMCRichText TitleText;
		FMCTextRun TR;
		TR.Text = MCTelemetryFormat(Pattern, MCLang(*TitleKey));
		TR.bHasColor = bDisabled;
		TR.Color = -5592406 & 0xFFFFFF; // ChatFormatting.GRAY, grayOutIfDisabled (:100-102)
		TitleText.Add(TR);
		Y = MCTelemetryHeaderRow(Out, Y, TitleText, ContainerWidth);
		// The description header: description().withStyle(GRAY) (:109)
		const FString DescKey = FString::Printf(TEXT("telemetry.event.%s.description"), Ev.Id);
		FMCRichText DescText;
		FMCTextRun DR;
		DR.Text = MCLang(*DescKey);
		DR.bHasColor = true;
		DR.Color = -5592406 & 0xFFFFFF;
		DescText.Add(DR);
		Y = MCTelemetryHeaderRow(Out, Y, DescText, ContainerWidth);
		// addSpacer(9 / 2) = 4 (Java int division) (:110)
		{
			FMCTelemetryRow Spacer;
			Spacer.Y = Y;
			Spacer.H = 4;
			Out.Add(Spacer);
			Y += 4;
		}
		// The PROPERTY_TITLE line: UNDERLINE, grayed when disabled, paddingBottom 2 (:30,111)
		FMCRichText PropTitle;
		FMCTextRun PR;
		PR.Text = MCLang(TEXT("telemetry_info.property_title"));
		PR.bUnderlined = true;
		PR.bHasColor = bDisabled;
		PR.Color = -5592406 & 0xFFFFFF;
		PropTitle.Add(PR);
		Y = MCTelemetryLineRow(Out, Y, PropTitle, ContainerWidth, 2);
		// One line per property: title() = "telemetry.property.<id>.title", grayed when disabled (:115-119; TelemetryProperty.java:122-124)
		for (int32 P = 0; P < Ev.NumBase + Ev.NumExtra; ++P)
		{
			const TCHAR* Pid = P < Ev.NumBase ? Ev.Base[P] : Ev.Extra[P - Ev.NumBase];
			const FString PropKey = FString::Printf(TEXT("telemetry.property.%s.title"), Pid);
			FMCRichText PropLine;
			FMCTextRun LR;
			LR.Text = MCLang(*PropKey);
			LR.bHasColor = bDisabled;
			LR.Color = -5592406 & 0xFFFFFF;
			PropLine.Add(LR);
			Y = MCTelemetryLineRow(Out, Y, PropLine, ContainerWidth, 0);
		}
		// A 9-high spacer between the events (:60-62)
		if (E < 6)
		{
			FMCTelemetryRow Spacer;
			Spacer.Y = Y;
			Spacer.H = 9;
			Out.Add(Spacer);
			Y += 9;
		}
	}
}

void FMCTelemetryInfoScreen::Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	MyGuiW = GuiW;
	MyGuiH = GuiH;
	L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground of a non-in-game screen (Screen.java:446-456)
	// Header: LinearLayout.vertical spacing 4 in the 81-high header frame (TelemetryInfoScreen.java:31,52-58; header height 16 + 9 * 5 + 20 = 81)
	const FMCRichText TitleText = MCPlainText(MCLang(TEXT("telemetry_info.screen.title"))); // TITLE (:21,54)
	const int32 TitleW = L.WidthOf(TitleText);
	FMCRichText DescText; // DESCRIPTION withColor(-4539718) (:22,55)
	FMCTextRun DR;
	DR.Text = MCLang(TEXT("telemetry_info.screen.description"));
	DR.bHasColor = true;
	DR.Color = -4539718 & 0xFFFFFF; // 0xBABABA
	DescText.Add(DR);
	TArray<FMCRichText> DescLines;
	MCGui_Split(DescText, GuiW - 16, DescLines); // setMaxWidth(width - 16) (:90-92), centered (:55)
	int32 DescW = 0;
	for (const FMCRichText& Line : DescLines) DescW = FMath::Max(DescW, L.WidthOf(Line));
	const int32 DescH = DescLines.Num() * 9;
	const int32 LLW = FMath::Max(FMath::Max(TitleW, DescW), 308); // widest child: the title, the description, or the two 150-wide buttons + 8 spacing (:56-58)
	const int32 LLX = (int32)(0.5 * (GuiW - LLW));                // the frame centers the layout (AbstractLayout.java:76)
	const int32 LLH = 9 + 4 + DescH + 4 + 20;                     // title + spacing + description + spacing + buttons
	const int32 LLY = LLH >= 81 ? 0 : MCRoundHalf(0.5 * (81 - LLH)); // Math.round(0.5 * (frameHeight - layoutHeight)), the frame is at least 81 high (AbstractLayout.java:83; HeaderAndFooterLayout.java:107-110)
	L.String(TitleText, LLX + (int32)(0.5 * (LLW - TitleW)), LLY, -1);
	const int32 DescX = LLX + (int32)(0.5 * (LLW - DescW)); // the description cell is centered (TelemetryInfoScreen.java:53)
	const int32 DescY = LLY + 9 + 4;
	for (int32 I = 0; I < DescLines.Num(); ++I) L.Centered(DescLines[I], (double)(DescX + DescW / 2), DescY + I * 9, -1); // centered at widgetX + width / 2, int division (MultiLineTextWidget.java:62-64)
	// The privacy and feedback buttons, 150 wide with 8 spacing (:56-58)
	const int32 BtnY = LLY + 9 + 4 + DescH + 4;
	const int32 RowX = LLX + (int32)(0.5 * (LLW - 308));
	LastPrivX = RowX;
	LastPrivY = BtnY;
	LastFeedX = RowX + 158; // 150 button width + 8 spacing
	LastFeedY = BtnY;
	FMCButton PrivBtn; // BUTTON_PRIVACY_STATEMENT -> openPrivacyStatementLink (:23,57,114-116)
	PrivBtn.X = RowX;
	PrivBtn.Y = BtnY;
	PrivBtn.W = 150;
	PrivBtn.H = 20;
	PrivBtn.Text = MCPlainText(MCLang(TEXT("telemetry_info.button.privacy_statement")));
	PrivBtn.Draw(L, Mx, My, NowMs);
	FMCButton FeedBtn; // BUTTON_GIVE_FEEDBACK -> openFeedbackLink (:24,58,118-120)
	FeedBtn.X = RowX + 158;
	FeedBtn.Y = BtnY;
	FeedBtn.W = 150;
	FeedBtn.H = 20;
	FeedBtn.Text = MCPlainText(MCLang(TEXT("telemetry_info.button.give_feedback")));
	FeedBtn.Draw(L, Mx, My, NowMs);
	// Contents: the event widget at (20, 81), width GuiW - 40, height layout.getContentHeight() (:74-75); the contents frame is at
	// min(headerHeight + 30, height - footerHeight - contentHeight) = 81 here (HeaderAndFooterLayout.java:115-119), the widget centred (FrameLayout.java:14,62-65)
	const int32 WX = EventWidgetX();
	const int32 WY = EventWidgetY();
	const int32 WW = EventWidgetW();
	const int32 WH = EventWidgetH();
	// extractBackground -> extractBorder: BACKGROUND_SPRITES.get(isActive, isHighlighted) (AbstractTextAreaWidget.java:63-67,113-120); isMouseOver includes the scroll-bar width (:94-101)
	const bool bEventHovered = Mx >= WX && My >= WY && Mx < WX + WW + 6 && My < WY + WH;
	const FString BoxSprite = MCWidgetSprite(true, bEventHovered, TEXT("widget/text_field"), TEXT("widget/text_field"), TEXT("widget/text_field_highlighted"), TEXT("widget/text_field_highlighted")); // (:12-14; WidgetSprites.java:5,18-24)
	L.Sprite(BoxSprite, WX, WY, WW, WH);
	L.Clip(WX + 1, WY + 1, WX + WW - 1, WY + WH - 1); // enableScissor (AbstractTextAreaWidget.java:69)
	// extractContents: translate(getInnerLeft, getInnerTop) = (WX + 4, WY + 4) (TelemetryEventWidget.java:86-93; AbstractTextAreaWidget.java:130-136),
	// under the pose translate(0, -scrollAmount) (AbstractTextAreaWidget.java:70-72)
	TArray<FMCTelemetryRow> Rows;
	BuildEventRows(Rows, WW - 8); // containerWidth = width - totalInnerPadding 8 (TelemetryEventWidget.java:52,121-123)
	for (const FMCTelemetryRow& Row : Rows)
	{
		const double RowY = (double)(WY + 4) + Row.Y - ScrollAmount;
		for (int32 I = 0; I < Row.Lines.Num(); ++I)
		{
			const double LineY = RowY + I * 9; // lineHeight 9 (MultiLineTextWidget.java:61)
			if (Row.bCentered) L.Centered(Row.Lines[I], (double)(WX + 4 + Row.X), LineY, -1);
			else L.String(Row.Lines[I], (double)(WX + 4 + Row.X), LineY, -1);
		}
	}
	L.Unclip(); // disableScissor (AbstractTextAreaWidget.java:74)
	// extractScrollbar: the background and the scroller, only while scrollable (AbstractScrollArea.java:115-134); scrollBarX = getRight (AbstractTextAreaWidget.java:104-106)
	if (EventMaxScroll() > 0)
	{
		const int32 SBX = WX + WW;
		L.Sprite(TEXT("widget/scroller_background"), SBX, WY, 6, WH);
		L.Sprite(TEXT("widget/scroller"), SBX, EventScrollBarY(), 6, EventScrollerHeight());
	}
	// Footer: LinearLayout.vertical spacing 4 (:59-73); the footer frame is at height - footerHeight (HeaderAndFooterLayout.java:111-114),
	// footerHeight 33 + Checkbox.getBoxSize 17 = 50 when extra telemetry is available (TelemetryInfoScreen.java:31-33; Checkbox.java:69-71)
	const int32 FH = FooterHeight();
	int32 LLF, LLFX, LLFY, ChkH;
	if (bExtraTelemetryAvailable)
	{
		FMCRichText ChkLabel; // CHECKBOX_OPT_IN withColor(-2039584) (:26)
		FMCTextRun CR;
		CR.Text = MCLang(TEXT("telemetry_info.opt_in.description"));
		CR.bHasColor = true;
		CR.Color = -2039584 & 0xFFFFFF; // 0xE0E0E0
		ChkLabel.Add(CR);
		const int32 ChkW = FMath::Min(17 + 4 + L.WidthOf(ChkLabel), GuiW - 40); // getDefaultWidth + maxWidth (Checkbox.java:43-59; TelemetryInfoScreen.java:64)
		TArray<FMCRichText> ChkLines;
		MCGui_Split(ChkLabel, ChkW, ChkLines); // the text widget takes the adjusted width (Checkbox.java:45)
		if (ChkLines.Num() > 2) ChkLines.SetNum(2); // setMaxRows(2) (:36)
		ChkH = FMath::Max(17, ChkLines.Num() * 9); // getAdjustedHeight = max(boxSize, textHeight) (:38,53-55)
		LLF = FMath::Max(ChkW, 308);               // the checkbox or the two 150-wide buttons + 8 spacing (:71-73)
		LLFX = (int32)(0.5 * (GuiW - LLF));
		const int32 LLFh = ChkH + 4 + 20;          // checkbox + spacing + buttons
		LLFY = GuiH - FH + (LLFh >= FH ? 0 : MCRoundHalf(0.5 * (FH - LLFh))); // the layout is centered in the frame (AbstractLayout.java:83)
		const int32 ChkX = LLFX + (int32)(0.5 * (LLF - ChkW)); // the checkbox cell is centered (:60)
		LastChkX = ChkX;
		LastChkY = LLFY;
		LastChkW = ChkW;
		LastChkH = ChkH;
		const bool bChkHovered = Mx >= ChkX && My >= LLFY && Mx < ChkX + ChkW && My < LLFY + ChkH;
		// SPRITES.get(selected, highlighted) (Checkbox.java:18-23,104-106; WidgetSprites.java:18-24)
		const FString ChkSprite = MCWidgetSprite(bOptInExtra, bChkHovered, TEXT("widget/checkbox_selected"), TEXT("widget/checkbox"), TEXT("widget/checkbox_selected_highlighted"), TEXT("widget/checkbox_highlighted"));
		L.Sprite(ChkSprite, ChkX, LLFY, 17, 17); // the box, ARGB.white (Checkbox.java:104-106)
		const int32 TextX = ChkX + 21;   // getX + boxSize + 4 (:107)
		const int32 ChkTextH = ChkLines.Num() * 9;        // textWidget.getHeight() = lineCount * 9 (MultiLineTextWidget.java:52-54)
		const int32 TextY = LLFY + 17 / 2 - ChkTextH / 2; // getY + boxSize / 2 - textHeight / 2 (Checkbox.java:108), int division
		for (int32 I = 0; I < ChkLines.Num(); ++I) L.String(ChkLines[I], TextX, TextY + I * 9, -1);
		const int32 FBtnY = LLFY + ChkH + 4; // checkbox height + spacing (:59,71)
		const int32 FRowX = LLFX + (int32)(0.5 * (LLF - 308));
		LastViewX = FRowX;
		LastViewY = FBtnY;
		LastDoneX = FRowX + 158;
		LastDoneY = FBtnY;
		FMCButton ViewBtn; // BUTTON_VIEW_DATA -> openDataFolder (:25,72,122-124)
		ViewBtn.X = FRowX;
		ViewBtn.Y = FBtnY;
		ViewBtn.W = 150;
		ViewBtn.H = 20;
		ViewBtn.Text = MCPlainText(MCLang(TEXT("telemetry_info.button.show_data")));
		ViewBtn.Draw(L, Mx, My, NowMs);
		FMCButton DoneBtn; // GUI_DONE -> onClose (:73)
		DoneBtn.X = FRowX + 158;
		DoneBtn.Y = FBtnY;
		DoneBtn.W = 150;
		DoneBtn.H = 20;
		DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
		DoneBtn.Draw(L, Mx, My, NowMs);
	}
	else
	{
		LLF = 308; // only the two 150-wide buttons + 8 spacing (:71-73)
		LLFX = (int32)(0.5 * (GuiW - LLF));
		LLFY = GuiH - FH + MCRoundHalf(0.5 * (33 - 20)); // the 20-high layout centered in the 33-high frame
		LastViewX = LLFX;
		LastViewY = LLFY;
		LastDoneX = LLFX + 158;
		LastDoneY = LLFY;
		FMCButton ViewBtn;
		ViewBtn.X = LLFX;
		ViewBtn.Y = LLFY;
		ViewBtn.W = 150;
		ViewBtn.H = 20;
		ViewBtn.Text = MCPlainText(MCLang(TEXT("telemetry_info.button.show_data")));
		ViewBtn.Draw(L, Mx, My, NowMs);
		FMCButton DoneBtn;
		DoneBtn.X = LLFX + 158;
		DoneBtn.Y = LLFY;
		DoneBtn.W = 150;
		DoneBtn.H = 20;
		DoneBtn.Text = MCPlainText(MCLang(TEXT("gui.done")));
		DoneBtn.Draw(L, Mx, My, NowMs);
	}
}

bool FMCTelemetryInfoScreen::Click(int32 Mx, int32 My)
{
	// visitWidgets order: header, contents, footer (HeaderAndFooterLayout.java:90-94); the title and description are not clickable widgets
	if (Mx >= LastPrivX && My >= LastPrivY && Mx < LastPrivX + 150 && My < LastPrivY + 20) // the privacy button (:57)
	{
		PendingLink = TEXT("http://go.microsoft.com/fwlink/?LinkId=521839"); // CommonLinks.PRIVACY_STATEMENT (CommonLinks.java:11; TelemetryInfoScreen.java:114-116)
		return true;
	}
	if (Mx >= LastFeedX && My >= LastFeedY && Mx < LastFeedX + 150 && My < LastFeedY + 20) // the feedback button (:58)
	{
		PendingLink = MC_PUBLIC ? TEXT("https://mcunreal.sommnas.org/feedback") : TEXT("https://aka.ms/javafeedback?ref=game"); // CommonLinks.RELEASE_FEEDBACK (CommonLinks.java:17; TelemetryInfoScreen.java:118-120)
		return true;
	}
	// The event widget takes only the scroll-bar click: updateScrolling (AbstractTextAreaWidget.java:42-45 -> AbstractScrollArea.java:70-77), scrollBarX = getRight (AbstractTextAreaWidget.java:104-106)
	const int32 WX = EventWidgetX();
	const int32 WY = EventWidgetY();
	const int32 WW = EventWidgetW();
	const int32 WH = EventWidgetH();
	bScrolling = EventMaxScroll() > 0 && Mx >= WX + WW && Mx <= WX + WW + 6 && My >= WY && My < WY + WH;
	if (bScrolling) return true;
	if (bExtraTelemetryAvailable && Mx >= LastChkX && My >= LastChkY && Mx < LastChkX + LastChkW && My < LastChkY + LastChkH) // the check box (:61-68)
	{
		bOptInExtra = !bOptInExtra; GMCOptions.Set(TEXT("telemetryOptInExtra"), bOptInExtra ? 1.0 : 0.0); // Checkbox.onPress; built with the option itself, so it is written back (Checkbox.java:147-167). Nothing is ever sent here
		SetEventScrollAmount(ScrollAmount);                  // onOptInChanged -> refreshScrollAmount (TelemetryEventWidget.java:41-44)
		return true;
	}
	if (Mx >= LastViewX && My >= LastViewY && Mx < LastViewX + 150 && My < LastViewY + 20) // the show-data button (:72)
	{
		bPendingOpenDataFolder = true; // openDataFolder -> Blaze3D.openPath(getLogDirectory()) (:122-124); no path state here
		return true;
	}
	if (Mx >= LastDoneX && My >= LastDoneY && Mx < LastDoneX + 150 && My < LastDoneY + 20) // Done (:73)
	{
		bPendingClose = true; // onClose -> setScreen(lastScreen) (:126-129)
		return true;
	}
	return false;
}

// mouseDragged (AbstractScrollArea.java:38-55): the scroll-bar drag while grabbed.
void FMCTelemetryInfoScreen::Drag(int32 Mx, int32 My, double dY)
{
	if (!bScrolling) return;
	const int32 WY = EventWidgetY();
	const int32 WH = EventWidgetH();
	if (My < WY) SetEventScrollAmount(0.0);                             // event.y() < getY() (:40-41)
	else if (My > WY + WH) SetEventScrollAmount((double)EventMaxScroll()); // event.y() > getBottom() (:42-43)
	else
	{
		const double Max = (double)FMath::Max(1, EventMaxScroll()); // Math.max(1, maxScrollAmount) (:45)
		SetEventScrollAmount(ScrollAmount + dY * (Max / (double)FMath::Max(1, WH - EventScrollerHeight()))); // (:46-48)
	}
}

// onRelease (AbstractScrollArea.java:58-60).
void FMCTelemetryInfoScreen::Release() { bScrolling = false; }

// mouseScrolled (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate; scrollRate 9 from defaultSettings(9) (TelemetryEventWidget.java:36).
void FMCTelemetryInfoScreen::Wheel(double ScrollY)
{
	if (EventMaxScroll() > 0 && MCGui_MouseIn(EventWidgetX(), EventWidgetY(), EventWidgetX() + EventWidgetW() + 6, EventWidgetY() + EventWidgetH())) SetEventScrollAmount(ScrollAmount - ScrollY * 9.0); // AbstractTextAreaWidget.isMouseOver: with the bar right of it
}

void FMCTelemetryInfoScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
	if (Vk == 27) { bPendingClose = true; return; } // escape -> onClose -> setScreen(lastScreen) (:126-129)
	if (Vk == 38 || Vk == 40) SetEventScrollAmount(ScrollAmount + (Vk == 40 ? 9 : -9)); // up / down scroll by scrollRate 9 (AbstractTextAreaWidget.java:48-60)
}

bool FMCTelemetryInfoScreen::Back() { return true; } // escape/Done close to lastScreen (TelemetryInfoScreen.java:126-129)