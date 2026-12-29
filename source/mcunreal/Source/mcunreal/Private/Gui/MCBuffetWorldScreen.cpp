// MCBuffetWorldScreen.cpp — the single biome customization screen. Geometry and order from CreateBuffetWorldScreen.java (CBWS),
// AbstractSelectionList.java (ASL), AbstractScrollArea.java (ASA), HeaderAndFooterLayout.java (HFL), FrameLayout.java (FL),
// EditBox.java (EB), Button.java (B), StringWidget.java (SW), Screen.java. Biome ids from Biomes.java (Bi).
#include "Gui/MCBuffetWorldScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_MouseIn
#include "Gui/MCTooltip.h" // MCLang (MCTooltip.h:28)
#include "Gui/MCWidgets.h"
#include "HAL/PlatformProcess.h"

// The biome ids in registration order, m264 world/level/biome/Biomes.java:8-75 (register("...") -> Identifier.withDefaultNamespace,
// Bi:77-79); the registry lookup of CBWS:47 has no static table here, so this is the ported set.
static const TCHAR* const GMCBuffetBiomeIds[68] = {
    TEXT("the_void"),                 // Bi:8
    TEXT("plains"),                   // Bi:9
    TEXT("sunflower_plains"),         // Bi:10
    TEXT("snowy_plains"),             // Bi:11
    TEXT("ice_spikes"),               // Bi:12
    TEXT("desert"),                   // Bi:13
    TEXT("swamp"),                    // Bi:14
    TEXT("mangrove_swamp"),           // Bi:15
    TEXT("forest"),                   // Bi:16
    TEXT("flower_forest"),            // Bi:17
    TEXT("birch_forest"),             // Bi:18
    TEXT("dappled_forest"),           // Bi:19
    TEXT("dark_forest"),              // Bi:20
    TEXT("pale_garden"),              // Bi:21
    TEXT("old_growth_birch_forest"),  // Bi:22
    TEXT("old_growth_pine_taiga"),    // Bi:23
    TEXT("old_growth_spruce_taiga"),  // Bi:24
    TEXT("taiga"),                    // Bi:25
    TEXT("snowy_taiga"),              // Bi:26
    TEXT("savanna"),                  // Bi:27
    TEXT("savanna_plateau"),          // Bi:28
    TEXT("windswept_hills"),          // Bi:29
    TEXT("windswept_gravelly_hills"), // Bi:30
    TEXT("windswept_forest"),         // Bi:31
    TEXT("windswept_savanna"),        // Bi:32
    TEXT("jungle"),                   // Bi:33
    TEXT("sparse_jungle"),            // Bi:34
    TEXT("bamboo_jungle"),            // Bi:35
    TEXT("badlands"),                 // Bi:36
    TEXT("eroded_badlands"),          // Bi:37
    TEXT("wooded_badlands"),          // Bi:38
    TEXT("meadow"),                   // Bi:39
    TEXT("cherry_grove"),             // Bi:40
    TEXT("grove"),                    // Bi:41
    TEXT("snowy_slopes"),             // Bi:42
    TEXT("frozen_peaks"),             // Bi:43
    TEXT("jagged_peaks"),             // Bi:44
    TEXT("stony_peaks"),              // Bi:45
    TEXT("river"),                    // Bi:46
    TEXT("frozen_river"),             // Bi:47
    TEXT("beach"),                    // Bi:48
    TEXT("snowy_beach"),              // Bi:49
    TEXT("stony_shore"),              // Bi:50
    TEXT("warm_ocean"),               // Bi:51
    TEXT("lukewarm_ocean"),           // Bi:52
    TEXT("deep_lukewarm_ocean"),      // Bi:53
    TEXT("ocean"),                    // Bi:54
    TEXT("deep_ocean"),               // Bi:55
    TEXT("cold_ocean"),               // Bi:56
    TEXT("deep_cold_ocean"),          // Bi:57
    TEXT("frozen_ocean"),             // Bi:58
    TEXT("deep_frozen_ocean"),        // Bi:59
    TEXT("mushroom_fields"),          // Bi:60
    TEXT("dripstone_caves"),          // Bi:61
    TEXT("lush_caves"),               // Bi:62
    TEXT("deep_dark"),                // Bi:63
    TEXT("sulfur_caves"),             // Bi:64
    TEXT("ice_caves"),                // Bi:65
    TEXT("nether_wastes"),            // Bi:66
    TEXT("warped_forest"),            // Bi:67
    TEXT("crimson_forest"),           // Bi:68
    TEXT("soul_sand_valley"),         // Bi:69
    TEXT("basalt_deltas"),            // Bi:70
    TEXT("the_end"),                  // Bi:71
    TEXT("end_highlands"),            // Bi:72
    TEXT("end_midlands"),             // Bi:73
    TEXT("small_end_islands"),        // Bi:74
    TEXT("end_barrens")               // Bi:75
};

bool MCBiome_Exists(const FString& Id) { FString N = Id; N.RemoveFromStart(TEXT("minecraft:"), ESearchCase::CaseSensitive); for (const TCHAR* B : GMCBuffetBiomeIds) if (N.Equals(B, ESearchCase::CaseSensitive)) return true; return false; }

// Language.getInstance().has(translationKey) (CBWS:130): binary search over the UTF-8-sorted table MCLang uses (MCTooltip.cpp:71-83).
static bool GMCBuffetHasLang(const TCHAR* Key) { return MCLang_Has(Key); }

// repositionEntries (ASL:139-148): y = getFirstEntryY() - (int)scrollAmount, each entry adds its height;
// getFirstEntryY = getY() + 2 (ASL:100-102), entry height 15 (CBWS:95).
int32 FMCBuffetWorldScreen::RowTop(int32 Index) const
{
    int32 Y = ListY() + 2 - (int32)ScrollAmount;
    for (int32 I = 0; I < Index && I < Entries.Num(); ++I) Y += 15;
    return Y;
}

// scrollerHeight, resizingScrollbar true (ASA:99-103,149): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)).
int32 FMCBuffetWorldScreen::ScrollerHeight() const
{
    return FMath::Clamp((int32)((float)(ListH(GuiH) * ListH(GuiH)) / (float)FMath::Max(1, ContentHeight())), 32, FMath::Max(ListH(GuiH) - 8, 32));
}

// scrollBarY (ASA:109-113): getY() when not scrollable, else max(getY(), (int)(scrollAmount * (height - scrollerHeight) / maxScrollAmount) + getY()).
int32 FMCBuffetWorldScreen::ScrollBarY() const
{
    if (MaxScroll() == 0) return ListY();
    return FMath::Max(ListY(), (int32)(ScrollAmount * (double)(ListH(GuiH) - ScrollerHeight()) / (double)MaxScroll()) + ListY());
}

void FMCBuffetWorldScreen::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); } // ASA:66-68

// init (CBWS:58-76) with the constructor's biome choice (CBWS:48-49): the caller's possible biome, else Biomes.PLAINS.
void FMCBuffetWorldScreen::Open(const FString& InitialBiome)
{
    BiomeId = InitialBiome.IsEmpty() ? FString(TEXT("minecraft:plains")) : InitialBiome; // defaultBiome = biomes.get(PLAINS).or(first) (CBWS:48)
    Search = FMCEditBox();
    Search.W = 200; // CBWS:62
    Search.H = 15;  // SEARCH_BOX_HEIGHT (CBWS:33,62)
    Search.Hint = MCLang(TEXT("createWorld.customize.buffet.search")); // SEARCH_HINT (CBWS:31; MCLang.generated.h:3330)
    Focus = -1; // init has no setInitialFocus (CBWS:58-76)
    ScrollAmount = 0.0;
    bScrolling = false;
    Populate(); // the list constructor runs filterEntries("") (CBWS:97)
    for (int32 I = 0; I < Entries.Num(); ++I)
        if (Entries[I].Id == BiomeId) { SelectEntry(I); break; } // setSelected(first entry equal to biome) (CBWS:73)
}

// com.ibm.icu.text.Collator.getInstance(Locale.getDefault()): the same ICU, from Windows' icu.dll. Without that file: Windows' own rules for the language.
static int32 GMCBuffetCollate(const FString& A, const FString& B)
{
	using FOpen = void* (*)(const char*, int32*); using FCmp = int32 (*)(const void*, const char16_t*, int32, const char16_t*, int32);
	struct FCol { void* C = nullptr; FCmp Cmp = nullptr; };
	static const FCol K = []
	{
		FCol R; void* Dll = FPlatformProcess::GetDllHandle(TEXT("icu.dll")); if (!Dll) return R; const FOpen Open = (FOpen)FPlatformProcess::GetDllExport(Dll, TEXT("ucol_open")); R.Cmp = (FCmp)FPlatformProcess::GetDllExport(Dll, TEXT("ucol_strcoll"));
		const FString Loc = FPlatformMisc::GetDefaultLocale().Replace(TEXT("-"), TEXT("_")); int32 Err = 0; if (Open && R.Cmp) R.C = Open(TCHAR_TO_ANSI(*Loc), &Err); if (Err > 0) R.C = nullptr; return R;
	}();
	return K.C ? K.Cmp(K.C, (const char16_t*)*A, A.Len(), (const char16_t*)*B, B.Len()) : FText::FromString(A).CompareTo(FText::FromString(B));
}

// filterEntries (CBWS:100-111): every biome becomes an Entry, sorted by name with the locale collator (:101,106), filtered on the lowercased name (:102,107), then replaceEntries + refreshScrollAmount (:109-110).
void FMCBuffetWorldScreen::Populate()
{
    const FString Filter = Search.Value;
    const FString LowerFilter = Filter.ToLower(); // filter.toLowerCase(Locale.ROOT) (CBWS:102)
    TArray<FMCBuffetEntry> Built;
    for (const TCHAR* Id : GMCBuffetBiomeIds)
    {
        FMCBuffetEntry E;
        E.Id = FString(TEXT("minecraft:")) + Id; // biome.key().identifier() (CBWS:128), ids are all minecraft: (Bi:78)
        const FString Key = FString::Printf(TEXT("biome.minecraft.%s"), Id); // id.toLanguageKey("biome") (CBWS:129; Identifier.java:181-183,169-171)
        E.Name = GMCBuffetHasLang(*Key) ? MCLang(*Key) : E.Id; // translatable when the key exists, else the literal id (CBWS:130-134)
        Built.Add(E);
    }
    Built.StableSort([](const FMCBuffetEntry& A, const FMCBuffetEntry& B) { return GMCBuffetCollate(A.Name, B.Name) < 0; }); // sorted by name (CBWS:106)
    Entries.Reset();
    for (const FMCBuffetEntry& E : Built)
        if (Filter.IsEmpty() || E.Name.ToLower().Contains(LowerFilter)) Entries.Add(E); // filter (CBWS:107)
    SelectedIndex = -1; // replaceEntries -> clearEntries -> selected = null (CBWS:109; ASL:80-83)
    LastSearch = Filter;
    SetScrollAmount(ScrollAmount); // refreshScrollAmount (CBWS:110; ASA:79-81)
}

// setSelected (CBWS:113-120): the biome follows the selection; updateButtonValidity (CBWS:84-86) reads SelectedIndex in Draw/Click.
void FMCBuffetWorldScreen::SelectEntry(int32 Index)
{
    SelectedIndex = Index;
    if (Index >= 0 && Index < Entries.Num()) BiomeId = Entries[Index].Id; // biome = selected.biome (CBWS:115-117)
}

// The search box responder (CBWS:65): a changed value repopulates the list through filterEntries.
// setFocused handoff (EditBox.java:558-569): input events arrive between frames, so Key/Char/Click sync the flag.
void FMCBuffetWorldScreen::SyncFocus()
{
    Search.bFocused = Focus == 0;
}

// The biome list: background, scissor, rows, separators, scrollbar (ASL:216-223 order).
void FMCBuffetWorldScreen::DrawList(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
    const int32 ListBottom = ListY() + ListH(GuiH);
    const int32 RowL = RowLeft(GuiW);
    // extractListBackground (ASL:229-243): level == null -> menu_list_background; blit(x = getX() = 0, y = getY() = 40,
    // u = getRight(), v = getBottom() + scrollAmount, w = getWidth(), h = getHeight(), 32, 32); the list spans the screen width (ASL:40).
    L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), GuiW, ListBottom + ScrollAmount, GuiW, ListH(GuiH), 32, 32);
    // enableScissor (ASL:245-252): Math.clamp each corner to the screen.
    L.Clip(0.0, FMath::Clamp((double)ListY(), 0.0, (double)GuiH), (double)GuiW, FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
    for (int32 I = 0; I < Entries.Num(); ++I)
    {
        const int32 Top = RowTop(I);
        if (Top + 15 < ListY() || Top > ListBottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (ASL:349-355)
        const bool bSelected = SelectedIndex == I;
        const bool bHover = Mx >= RowL && My >= Top && Mx < RowL + 220 && My < Top + 15; // the entry rectangle (ASL:164-172,448-450)
        if (bSelected || bHover)
        {
            // extractItem (ASL:357-368): selected -> outline isFocused() ? -1 : -8355712; hovered (mouse input) -> -8355712.
            // A row focused through Tab is the list's focused entry (ASL:301-314,441-443), so its outline is -1.
            const int32 Outline = bSelected ? ((Focus >= 1 && Focus - 1 == I) ? -1 : -8355712) : -8355712;
            // extractSelection (ASL:370-377): the outline fill, then the inner -16777216 one pixel in.
            L.Fill(RowL, Top, RowL + 220, Top + 15, Outline);
            L.Fill(RowL + 1, Top + 1, RowL + 219, Top + 14, -16777216);
        }
        // extractContent (CBWS:142-145): the name at (getContentX() + 5, getContentY() + 2), colour -1; content = row + 2 (ASL:470-476).
        L.String(MCPlainText(Entries[I].Name), RowL + 7, Top + 4, -1);
    }
    L.Unclip(); // disableScissor (ASL:220)
    // extractListSeparators (ASL:225-227 -> Screen.java:512-519): header at top - 2, footer at bottom, height 2, texture 32x2;
    // level == null -> the non-inworld separators (Screen.java:64-66).
    L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
    L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
    // extractScrollbar (ASA:115-140): scrollable -> background then scroller.
    if (MaxScroll() > 0)
    {
        L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(GuiW), ListY(), 6, ListH(GuiH));
        L.Sprite(TEXT("widget/scroller"), ScrollBarX(GuiW), ScrollBarY(), 6, ScrollerHeight());
    }
}

void FMCBuffetWorldScreen::Draw(FMCGuiList& L, int32 NewGuiW, int32 NewGuiH, int32 Mx, int32 My, double NowMs)
{
    GuiW = NewGuiW;
    GuiH = NewGuiH; SetScrollAmount(ScrollAmount); // refreshScrollAmount
    L.MenuBackground(GuiW, GuiH, false); // Screen.extractBackground: level == null -> menu_background (Screen.java:446-456,480-500)
    // Header (CBWS:59-62): a vertical LinearLayout spacing 3 (SPACING, CBWS:32,59) added to the header frame, whose children
    // align 0.5/0.5 (HFL:33): content height 9 + 3 + 15 = 27 in the 40px frame -> y = (int)(0.5 * (40 - 27)) = 6 (FL:113-116).
    // The cells align horizontally centred (CBWS:60) over the 200-wide column; the LinearLayout itself is centred in the frame.
    const FMCRichText Title = MCPlainText(MCLang(TEXT("createWorld.customize.buffet.title"))); // CBWS:43; MCLang.generated.h:3331
    const int32 BoxX = (int32)(0.5 * (GuiW - 200)); // alignInDimension(0.5F, screenW, 200) (FL:113-116)
    L.String(Title, BoxX + (200 - L.WidthOf(Title)) / 2, 6, -1); // StringWidget centred in the column, height 9 (SW:15; CBWS:60-61)
    Search.X = BoxX;
    Search.Y = 6 + 9 + 3; // below the title: height 9 + spacing 3 (CBWS:59,62)
    Search.W = 200;
    Search.H = 15;
    Search.bFocused = Focus == 0;
    Search.Draw(L, NowMs);
    DrawList(L, Mx, My, NowMs);
    // Footer (CBWS:67-72): horizontal LinearLayout spacing 8 holding Done then Cancel, 150x20 (B:12-15), centred in the
    // 33px footer frame (HFL:34,111-114; FL:113-116).
    const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
    const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
    FMCButton Done;
    Done.X = RowX;
    Done.Y = FooterY;
    Done.W = 150;
    Done.H = 20;
    Done.Text = MCPlainText(MCLang(TEXT("gui.done"))); // GUI_DONE (CBWS:68; MCLang.generated.h:4345)
    Done.bActive = SelectedIndex != -1; // updateButtonValidity (CBWS:84-86)
    Done.bFocused = Focus == Entries.Num() + 1;
    Done.bKeyboard = Done.bFocused; // keyboard focus highlights the sprite (AW:223-230 via FMCButton::Draw)
    Done.Draw(L, Mx, My, NowMs);
    FMCButton Cancel;
    Cancel.X = RowX + 158; // 150 + spacing 8 (CBWS:67)
    Cancel.Y = FooterY;
    Cancel.W = 150;
    Cancel.H = 20;
    Cancel.Text = MCPlainText(MCLang(TEXT("gui.cancel"))); // GUI_CANCEL (CBWS:72; MCLang.generated.h:4308)
    Cancel.bFocused = Focus == Entries.Num() + 2;
    Cancel.bKeyboard = Cancel.bFocused;
    Cancel.Draw(L, Mx, My, NowMs);
}

// Screen mouseClicked visits the widgets in add order (CBWS:74): the search box first, then the list, then the footer.
bool FMCBuffetWorldScreen::Click(double Mx, double My)
{
    if (Mx >= Search.X && My >= Search.Y && Mx < Search.X + Search.W && My < Search.Y + Search.H)
    {
        Focus = 0;
        SyncFocus();
        Search.Click(Mx, false); // EB:406-413; bFocused must be set first (MCCreateWorldScreen.cpp:501-508 precedent)
        return true;
    }
    if (My >= ListY() && My < ListY() + ListH(GuiH)) // rows scrolled under the header or footer take no clicks (the scissor, ASL:245-252)
    {
        const int32 RowL = RowLeft(GuiW);
        for (int32 I = 0; I < Entries.Num(); ++I)
        {
            const int32 Top = RowTop(I);
            if (Mx < RowL || My < Top || Mx >= RowL + 220 || My >= Top + 15) continue; // the entry rectangle (ASL:164-172,448-450)
            Focus = I + 1; // the clicked entry takes the focus
            SyncFocus();
            SelectEntry(I); // mouseClicked left -> setSelected(this) (CBWS:147-155)
            return true;
        }
    }
    // Footer (CBWS:67-72): Done fires only while active — an inactive widget does not consume the click (AW:122-125,
    // MCKeyBindsScreen.cpp:390 precedent); Cancel fires onClose (CBWS:72).
    const int32 FooterY = GuiH - 33 + (33 - 20) / 2;
    const int32 RowX = GuiW / 2 - (150 + 8 + 150) / 2;
    if (SelectedIndex != -1 && Mx >= RowX && My >= FooterY && Mx < RowX + 150 && My < FooterY + 20)
    {
        MCUi_Mark(); if (OnDone) OnDone(BiomeId); // applySettings.accept(biome) then onClose (CBWS:68-71)
        return true;
    }
    if (Mx >= RowX + 158 && My >= FooterY && Mx < RowX + 308 && My < FooterY + 20)
    {
        MCUi_Mark(); if (OnCancel) OnCancel();
        return true;
    }
    // isOverScrollbar (ASA:75-77): x in [scrollBarX, scrollBarX + 6], y in [getY, getBottom).
    bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX(GuiW) && Mx <= ScrollBarX(GuiW) + 6 && My >= ListY() && My < ListY() + ListH(GuiH);
    return bScrolling;
}

// keyPressed: Escape closes (onClose CBWS:53-55); Tab cycles the focus (no initial focus, CBWS:58-76); Enter (40) /
// Space (44) / keypad Enter (88) press the focused widget — the search box confirms through its responder (CBWS:65),
// a row has no press action (CBWS:122-156), Done needs a selection (CBWS:84-86); every other key goes to the search box.
bool FMCBuffetWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl, FString& Clip)
{
    if (Vk == 41) // Escape
    {
        if (OnCancel) OnCancel();
        return true;
    }
    const int32 Count = Entries.Num() + 3; // search + one focus stop per row + Done + Cancel
    if (Vk == 9 || Vk == 43) // Tab
    {
        // nextFocusPath from no focus (Screen.java:152-161): forward -> the first widget (-1 + 1 = 0, the search box),
        // backward -> the last (Cancel); otherwise plain +-1 with wrap.
        Focus = bShift ? (Focus <= 0 ? Count - 1 : Focus - 1) : (Focus + 1) % Count;
        SyncFocus();
        if (Focus >= 1 && Focus <= Entries.Num())
        {
            SelectEntry(Focus - 1); // setFocused -> setSelected (ASL:301-314)
            // setSelected scrolls when keyboard input or the entry is clipped (ASL:52-56): scrollToEntry (ASL:254-264).
            const int32 Top = RowTop(Focus - 1);
            const int32 Up = Top - ListY() - 2, Down = ListY() + ListH(GuiH) - Top - 15 - 2;
            if (Up < 0) SetScrollAmount(ScrollAmount + Up);
            if (Down < 0) SetScrollAmount(ScrollAmount - Down);
        }
        return true;
    }
    SyncFocus(); // the focused edit box needs its bFocused flag before Key routes to it (EditBox.java:286-288)
    const bool bPress = Vk == 40 || Vk == 44 || Vk == 88;
    if (bPress)
    {
        if (Focus == 0)
        {
            Search.Key(Vk, bShift, bCtrl, Clip);
            if (Search.Value != LastSearch) Populate(); // the responder (CBWS:65)
            return true;
        }
        if (Focus >= 1 && Focus <= Entries.Num()) return true; // Entry has no press action (CBWS:122-156)
        if (Focus == Entries.Num() + 1)
        {
            if (SelectedIndex != -1 && OnDone) OnDone(BiomeId); // Done active only with a selection (CBWS:84-86)
            return true;
        }
        if (Focus == Entries.Num() + 2)
        {
            if (OnCancel) OnCancel();
            return true;
        }
    }
    if (Focus == 0)
    {
        Search.Key(Vk, bShift, bCtrl, Clip); // EB:285-357
        if (Search.Value != LastSearch) Populate(); // the responder (CBWS:65)
    }
    return true;
}

void FMCBuffetWorldScreen::Char(TCHAR C)
{
    SyncFocus(); // charTyped needs the focused box's bFocused flag (EditBox.java:370)
    if (Focus == 0)
    {
        Search.Char(C); // EB:369-383
        if (Search.Value != LastSearch) Populate(); // the responder repopulates the list (CBWS:65)
    }
    // rows have no text input (CBWS:122-156)
}

// mouseScrolled on the list (ASA:28-35): scrollAmount - scrollY * scrollRate; scrollRate = defaultEntryHeight / 2
// = 15 / 2 = 7 int division (ASL:40, ASA:148-150).
void FMCBuffetWorldScreen::Wheel(double ScrollY)
{
    if (!MCGui_MouseIn(0, ListY(), GuiW, ListY() + ListH(GuiH))) return; // the wheel turns the list only while the mouse is over it (ContainerEventHandler.java:79-81)
    if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 7.0);
}