// MCEditWorldScreen.cpp — Q183: EditWorldScreen.java (EWS) + BackupConfirmScreen.java (BCS). Citations in EWS:/BCS: lines below.
#include "Gui/MCEditWorldScreen.h"
#include "Gui/MCGuiDraw.h" // MCGui_Width / MCGui_Split (MCGuiDraw.h:14,16): Font.width / Font.split
#include "Gui/MCTooltip.h" // MCLang (MCTooltip.h:28): en_us table, missing key -> the key itself

// StringUtil.isBlank (StringUtil.java:92-93): blank when null/empty or every character is whitespace (Character.isWhitespace: \t \n \v \f \r and space).
static bool MCWorldNameBlank(const FString& S)
{
    if (S.IsEmpty()) return true;
    for (int32 I = 0; I < S.Len(); ++I)
    {
        const TCHAR C = S[I];
        if (!(C == TEXT(' ') || (C >= 9 && C <= 13))) return false; // one non-whitespace character makes the name not blank
    }
    return true;
}

// The EWS layout centred in the screen rectangle: FrameLayout.alignInDimension offset = (int)Mth.lerp(0.5F, 0.0F, length - widgetLength)
// (FrameLayout.java:113-116); Mth.lerp(float) = start + pcent * (end - start), (int) truncates. Layout width 200 (EWS:52,70-125), height 234 (GridLayout.java:88).
FMCEditWorldPos MCEditWorldPos(int32 GuiW, int32 GuiH)
{
    FMCEditWorldPos P;
    P.LX = (int32)(0.5F * (float)(GuiW - 200));
    P.LY = (int32)(0.5F * (float)(GuiH - 234));
    return P;
}

// Constructor (EWS:65-127): the name value, the labels, the widths and the active states. Does not clear the callbacks.
void FMCEditWorldScreen::Open(const FString& InFolder, const FString& Name)
{
    Folder = InFolder;                // levelAccess (EWS:57)
    NameBox.Value = Name;             // summary.getLevelName() (EWS:61-62,73)
    NameBox.Cursor = NameBox.Highlight = Name.Len(); NameBox.DisplayPos = 0; // setValue moves the cursor to the end
    NameBox.W = 200; NameBox.H = 20;  // EditBox(font, 200, 20, narration) (EWS:72; EditBox.java:69-71); no hint is set, the narration is not drawn (EditBox.java:459-460)
    NameLabel = MCPlainText(MCLang(TEXT("selectWorld.enterName"))); // NAME_LABEL (EWS:42)
    if (NameLabel.Num()) { NameLabel[0].bHasColor = true; NameLabel[0].Color = 0xAAAAAA; } // withStyle(ChatFormatting.GRAY) (EWS:42) -> TextColor.GRAY = 11184810 = 0xAAAAAA (TextColor.java:27,101; Style.java:159-160), the run holds the RGB
    ResetIcon.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.resetIcon")));             // RESET_ICON_BUTTON (EWS:43)
    OpenFolder.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.openFolder")));           // FOLDER_BUTTON (EWS:44)
    Backup.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.backup")));                   // BACKUP_BUTTON (EWS:45)
    OpenBackupFolder.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.backupFolder")));   // BACKUP_FOLDER_BUTTON (EWS:46)
    Optimize.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.optimize")));               // OPTIMIZE_BUTTON (EWS:47)
    Save.Text = MCPlainText(MCLang(TEXT("selectWorld.edit.save")));                       // SAVE_BUTTON (EWS:51)
    Cancel.Text = MCPlainText(MCLang(TEXT("gui.cancel")));                                // GUI_CANCEL (EWS:76; CommonComponents.java:11)
    ResetIcon.W = 200; ResetIcon.H = 20;       // width(200), Button default height 20 (EWS:78-81; Button.java:12-15)
    OpenFolder.W = 200; OpenFolder.H = 20;     // (EWS:82)
    Backup.W = 200; Backup.H = 20;             // (EWS:83-88)
    OpenBackupFolder.W = 200; OpenBackupFolder.H = 20; // (EWS:89-100)
    Optimize.W = 200; Optimize.H = 20;         // (EWS:101-123)
    Save.W = 98; Save.H = 20;                  // bottom row width(98) (EWS:75)
    Cancel.W = 98; Cancel.H = 20;              // (EWS:76)
    ResetIcon.bActive = HasIcon ? HasIcon() : true; // active = the icon file exists and is a regular file (EWS:81); the screen only asks
    SyncSaveActive();                          // the responder sets the initial active from the name (EWS:73,77)
    Focused = 0;                               // setInitialFocus(nameEdit) (EWS:130-132)
}

// The responder (EWS:77): renameButton.active = !StringUtil.isBlank(newName).
void FMCEditWorldScreen::SyncSaveActive() { Save.bActive = !MCWorldNameBlank(NameBox.Value); }

// Position Idx (1..7) and its focus state. Row tops relative to the layout (EWS:78-125): reset 64, folder 89, backup 114, backup folder 139,
// optimize 164, then the bottom row 214 (EWS:74-76,124-125). Bottom row: Save at LX, Cancel at LX + 98 + 4 spacing (EWS:74-76).
void FMCEditWorldScreen::Place(FMCButton& B, int32 Idx, const FMCEditWorldPos& P) const
{
    static const int32 RowYs[7] = { 64, 89, 114, 139, 164, 214, 214 };
    B.X = P.LX + (Idx == 7 ? 102 : 0);
    B.Y = P.LY + RowYs[Idx - 1];
    B.bFocused = (Focused == Idx);
    B.bKeyboard = bKeyboard;
}

// onPress of button Idx (1..7).
void FMCEditWorldScreen::PressButton(int32 Idx)
{
    switch (Idx)
    {
    case 1: if (ResetIconAction) ResetIconAction(); ResetIcon.bActive = false; break; // EWS:78-81: the icon is deleted (the caller), button.active = false
    case 2: if (OpenFolderAction) OpenFolderAction(); break; // EWS:82
    case 3: if (BackupAction) BackupAction(); break; // EWS:83-88
    case 4: if (OpenBackupFolderAction) OpenBackupFolderAction(); break; // EWS:89-100
    case 5: if (OptimizeAction) OptimizeAction(); break; // EWS:101-123
    case 6: if (SaveAction) SaveAction(NameBox.Value.TrimStartAndEnd()); break; // onRename(getValue()), trimmed name (EWS:75,161-170)
    case 7: if (CancelAction) CancelAction(); break; // onClose -> callback(false) (EWS:76,157-159)
    default: break;
    }
}

// The active flag of button Idx (AbstractWidget.java:232-235 isActive = visible && active; all visible here).
bool FMCEditWorldScreen::BtnActive(int32 Idx) const
{
    switch (Idx)
    {
    case 1: return ResetIcon.bActive;
    case 2: return OpenFolder.bActive;
    case 3: return Backup.bActive;
    case 4: return OpenBackupFolder.bActive;
    case 5: return Optimize.bActive;
    case 6: return Save.bActive;
    case 7: return Cancel.bActive;
    default: return false;
    }
}

// extractRenderState (EWS:202-206) with the placement of repositionElements (EWS:139-143). Widgets in visitWidgets order (EWS:126).
void FMCEditWorldScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
    const FMCEditWorldPos P = MCEditWorldPos(GuiW, GuiH);
    L.MenuBackground(GuiW, GuiH, false); // extractBackground: not in-game UI (Screen.java:447,525-527); opened from the world selection with level == null, so menu_background (Screen.java:450-455,485)
    // The name label (EWS:71): StringWidget, left aligned in the 200 column (default align 0, LayoutSettings.java:65-69), height 9
    // (StringWidget.java:14-16), text at getY() + (9 - 9)/2 (StringWidget.java:64); GRAY is in the run colour.
    L.String(NameLabel, P.LX, P.LY + P.LabelY, -1);
    NameBox.X = P.LX; NameBox.Y = P.LY + P.BoxY; NameBox.bFocused = (Focused == 0); // the name box (EWS:72)
    NameBox.Draw(L, NowMs);
    FMCButton* Btns[7] = { &ResetIcon, &OpenFolder, &Backup, &OpenBackupFolder, &Optimize, &Save, &Cancel };
    for (int32 I = 0; I < 7; ++I) { Place(*Btns[I], I + 1, P); Btns[I]->Draw(L, Mx, My, NowMs); } // Button.Plain (Button.java:120-138)
    // The title last: super.extractRenderState draws the widgets first (EWS:203-205).
    const FMCRichText Title = MCPlainText(MCLang(TEXT("selectWorld.edit.title"))); // title (EWS:66)
    L.Centered(Title, GuiW / 2, 15, -1); // centeredText(font, title, width / 2, 15, -1) (EWS:205)
}

// mouseClicked in widget order (AbstractWidget.java:122-125): the name box first (EWS:72 before the buttons), then the buttons.
bool FMCEditWorldScreen::Click(int32 Mx, int32 My)
{
    const FMCEditWorldPos P = MCEditWorldPos(GuiW, GuiH);
    if (Mx >= P.LX && My >= P.LY + P.BoxY && Mx < P.LX + 200 && My < P.LY + P.BoxY + 20) // the name box rectangle (EWS:72)
    {
        Focused = 0; bKeyboard = false; // a click focuses the box (EditBox.java:406-413) and moves the focus off the buttons
        NameBox.Click((double)Mx, false);
        return true;
    }
    FMCButton* Btns[7] = { &ResetIcon, &OpenFolder, &Backup, &OpenBackupFolder, &Optimize, &Save, &Cancel };
    for (int32 I = 0; I < 7; ++I)
    {
        FMCButton& B = *Btns[I];
        Place(B, I + 1, P);
        if (!B.Hit(Mx, My)) continue; // Hit: visible && active && inside the rectangle (MCWidgets.h:43)
        Focused = I + 1; bKeyboard = false; // a clicked widget gets the focus
        PressButton(I + 1);
        return true;
    }
    return false;
}

// keyPressed (EWS:146-154) over Screen.keyPressed (Screen.java:134-165). Vk = 41 Escape, 40 Enter, 44 Space, 88 keypad Enter, 9 Tab.
bool FMCEditWorldScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
    if (Vk == 41) { if (CancelAction) CancelAction(); return true; } // escape -> onClose -> callback(false) (Screen.java:135-138,210-212; EWS:157-159)
    if (Vk == 9 || Vk == 43) { Focused = (Focused + (bShift ? 7 : 1)) % 8; bKeyboard = true; return true; } // Tab moves the focus through the 8 widgets (Screen.java:144-162)
    if (Focused == 0)
    {
        if (Vk == 40 || Vk == 88) // isConfirmation: Enter / keypad Enter (InputWithModifiers.java:22-24; EWS:147)
        {
            if (SaveAction) SaveAction(NameBox.Value.TrimStartAndEnd()); // onRename(getValue()), trimmed name (EWS:148,161-170)
            if (CancelAction) CancelAction();                                // then onClose (EWS:149,157-159)
            return true;
        }
        const FString Old = NameBox.Value;
        NameBox.Key(Vk, bShift, bCtrl, Clipboard); // the focused box takes the key (EditBox.java:285-357)
        if (NameBox.Value != Old) SyncSaveActive(); // the responder (EWS:77)
        return true;
    }
    if (Vk == 40 || Vk == 44 || Vk == 88) // isSelection presses the focused button (AbstractButton.java:61-71; InputWithModifiers.java:18-20)
    {
        if (!BtnActive(Focused)) return false; // !isActive -> false, the key is not consumed (AbstractButton.java:62-63)
        PressButton(Focused);
        bKeyboard = true;
        return true;
    }
    return false;
}

// charTyped into the focused box (EditBox.java:369-383); the responder keeps Save's active state (EWS:77).
void FMCEditWorldScreen::Char(TCHAR C)
{
    if (Focused != 0) return;
    const FString Old = NameBox.Value;
    NameBox.Char(C);
    if (NameBox.Value != Old) SyncSaveActive();
}

// Constructor (BCS:31-45) + the init labels (BCS:53-76). Does not clear the callbacks.
void FMCBackupConfirmScreen::Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InDesc, const FMCRichText& InConfirm, bool bPrompt)
{
    GuiW = W; GuiH = H;
    Title = InTitle; Description = InDesc; Confirmation = InConfirm; // constructor arguments (BCS:39-44)
    bShowCheckbox = bPrompt; // promptForCacheErase gates addRenderableWidget (BCS:43,60-62)
    EraseLabel = MCPlainText(MCLang(TEXT("selectWorld.backupEraseCache"))); // (BCS:57)
    if (EraseLabel.Num()) { EraseLabel[0].bHasColor = true; EraseLabel[0].Color = -2039584 & 0xFFFFFF; } // withColor(-2039584) (BCS:57) = 0xFFE0E0E0, the run holds the RGB
    Confirm.Text = Confirmation;                                        // the confirmation label (BCS:65)
    Skip.Text = MCPlainText(MCLang(TEXT("selectWorld.backupJoinSkipButton"))); // SKIP_AND_JOIN (BCS:14,70)
    Cancel.Text = MCPlainText(MCLang(TEXT("gui.cancel")));              // GUI_CANCEL (BCS:74; CommonComponents.java:11)
    Confirm.W = 150; Confirm.H = 20; // bounds(..., 150, 20) (BCS:66)
    Skip.W = 150; Skip.H = 20;       // (BCS:71)
    Cancel.W = 150; Cancel.H = 20;   // (BCS:74)
    Focused = -1; // no initial focus: the default setInitialFocus only focuses on keyboard input (Screen.java:175-183)
}

// width = min(defaultWidth, maxWidth) with maxWidth defaulting to defaultWidth (Checkbox.java:43-51,127); defaultWidth = boxSize + 4 + font.width (Checkbox.java:57-59).
int32 FMCBackupConfirmScreen::ChkWidth() const { return 17 + 4 + MCGui_Width(EraseLabel); }

// init placement (BCS:53-76) + extractRenderState (BCS:78-84). Widgets in init order: the check box, confirm, skip, cancel.
void FMCBackupConfirmScreen::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
    L.MenuBackground(GuiW, GuiH, false); // same background as EditWorldScreen: not in-game UI, level == null (Screen.java:446-456,485,525-527)
    TArray<FMCRichText> Lines; MCGui_Split(Description, GuiW - 50, Lines); // MultiLineLabel.create(font, description, width - 50) (BCS:55)
    const int32 TextSize = (Lines.Num() + 1) * 9; // textSize (BCS:56)
    const int32 ChkX = GuiW / 2 - 155 + 80, ChkY = 76 + TextSize; // pos (BCS:58)
    if (bShowCheckbox)
    {
        const int32 ChkW = ChkWidth();
        const bool bChl = bKeyboard ? (Focused == 0) : (Mx >= ChkX && My >= ChkY && Mx < ChkX + ChkW && My < ChkY + 17); // isHighlighted (AbstractWidget.java:223-230)
        // SPRITES.get(selected, highlighted) (Checkbox.java:18-23,104-106), boxSize = 9 + 8 = 17 (Checkbox.java:69-71), ARGB.white (Checkbox.java:105).
        const FString ChkSprite = MCWidgetSprite(bEraseSelected, bChl, TEXT("widget/checkbox_selected"), TEXT("widget/checkbox"), TEXT("widget/checkbox_selected_highlighted"), TEXT("widget/checkbox_highlighted"));
        L.Sprite(ChkSprite, ChkX, ChkY, 17, 17, -1);
        // textX = getX() + boxSize + 4, textY = getY() + boxSize / 2 - textWidget.getHeight() / 2, int division (Checkbox.java:107-108); one line, height 9.
        L.String(EraseLabel, ChkX + 17 + 4, ChkY + 17 / 2 - 9 / 2, -1);
    }
    FMCButton B = Confirm; B.X = GuiW / 2 - 155; B.Y = 100 + TextSize; B.bFocused = (Focused == 1); B.bKeyboard = bKeyboard; B.Draw(L, Mx, My, NowMs); // bounds (BCS:64-68)
    B = Skip; B.X = GuiW / 2 - 155 + 160; B.Y = 100 + TextSize; B.bFocused = (Focused == 2); B.bKeyboard = bKeyboard; B.Draw(L, Mx, My, NowMs); // (BCS:69-72)
    B = Cancel; B.X = GuiW / 2 - 155 + 80; B.Y = 124 + TextSize; B.bFocused = (Focused == 3); B.bKeyboard = bKeyboard; B.Draw(L, Mx, My, NowMs); // (BCS:73-75)
    // The title and the description after the widgets (BCS:79-84: super.extractRenderState first).
    L.Centered(Title, GuiW / 2, 50, -1); // centeredText(font, title, width / 2, 50, -1) (BCS:82)
    int32 LineY = 70;
    for (const FMCRichText& Ln : Lines) { L.Centered(Ln, GuiW / 2, LineY, -1); LineY += 9; } // visitLines(CENTER, width / 2, 70, 9) (BCS:83; MultiLineLabel.java:53-63)
}

// mouseClicked in widget order (AbstractWidget.java:122-125): the check box, then confirm, skip, cancel.
bool FMCBackupConfirmScreen::Click(int32 Mx, int32 My)
{
    TArray<FMCRichText> Lines; MCGui_Split(Description, GuiW - 50, Lines); // the same split as init (BCS:55)
    const int32 TextSize = (Lines.Num() + 1) * 9; // (BCS:56)
    const int32 ChkX = GuiW / 2 - 155 + 80, ChkY = 76 + TextSize; // pos (BCS:58)
    if (bShowCheckbox)
    {
        const int32 ChkW = ChkWidth();
        if (Mx >= ChkX && My >= ChkY && Mx < ChkX + ChkW && My < ChkY + 17) // the widget rectangle; the check box is never set inactive
        {
            bEraseSelected = !bEraseSelected; // onPress toggles selected (Checkbox.java:74-77)
            return true;
        }
    }
    FMCButton* Btns[3] = { &Confirm, &Skip, &Cancel };
    const int32 Bx[3] = { GuiW / 2 - 155, GuiW / 2 - 155 + 160, GuiW / 2 - 155 + 80 }; // bounds x (BCS:66,70,74)
    const int32 By[3] = { 100 + TextSize, 100 + TextSize, 124 + TextSize };             // bounds y (BCS:66,70,74)
    for (int32 I = 0; I < 3; ++I)
    {
        FMCButton B = *Btns[I]; B.X = Bx[I]; B.Y = By[I];
        if (!B.Hit(Mx, My)) continue; // Hit: visible && active && inside the rectangle (MCWidgets.h:43)
        if (I == 0) { if (ProceedAction) ProceedAction(true, bEraseSelected); }       // proceed(true, eraseCache.selected()) (BCS:65)
        else if (I == 1) { if (ProceedAction) ProceedAction(false, bEraseSelected); } // proceed(false, eraseCache.selected()) (BCS:69-70)
        else { if (CancelAction) CancelAction(); }                                    // onCancel.run() (BCS:74)
        return true;
    }
    return false;
}

// keyPressed (BCS:92-99): escape cancels; shouldCloseOnEsc is false so Screen does not close the screen itself (BCS:87-89). Tab focus, then the selection keys.
bool FMCBackupConfirmScreen::Key(int32 Vk, bool bShift, bool bCtrl)
{
    if (Vk == 41) { if (CancelAction) CancelAction(); return true; } // isEscape -> onCancel.run() (BCS:92-96; InputWithModifiers.java:26-28)
    const int32 Count = bShowCheckbox ? 4 : 3; // check box, confirm, skip, cancel
    if (Vk == 9 || Vk == 43) { Focused = Focused < 0 ? (bShift ? Count - 1 : 0) : (Focused + (bShift ? Count - 1 : 1)) % Count; bKeyboard = true; return true; } // Tab focus navigation (Screen.java:144-162)
    if (Vk == 40 || Vk == 44 || Vk == 88) // isSelection presses the focused widget (AbstractButton.java:61-71; InputWithModifiers.java:18-20)
    {
        if (Focused < 0) return false;
        if (bShowCheckbox && Focused == 0) { bEraseSelected = !bEraseSelected; bKeyboard = true; return true; } // Checkbox.onPress toggles (Checkbox.java:74-77)
        const int32 BIdx = bShowCheckbox ? Focused - 1 : Focused; // 0 confirm, 1 skip, 2 cancel
        if (BIdx == 0) { if (ProceedAction) ProceedAction(true, bEraseSelected); }       // (BCS:65)
        else if (BIdx == 1) { if (ProceedAction) ProceedAction(false, bEraseSelected); } // (BCS:69-70)
        else { if (CancelAction) CancelAction(); }                                    // (BCS:74)
        bKeyboard = true;
        return true;
    }
    return false;
}