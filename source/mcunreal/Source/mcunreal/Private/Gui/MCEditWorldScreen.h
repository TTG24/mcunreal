// MCEditWorldScreen.h — Q183: CL/gui/screens/worldselection/EditWorldScreen.java (EWS) and CL/gui/screens/BackupConfirmScreen.java (BCS).
// EWS layout: LinearLayout.vertical().spacing(5) (EWS:55,70-125) over GridLayout rows (GridLayout.java:62-66,87-88), centred in the
// screen rectangle by FrameLayout.centerInRectangle (EWS:140-143; FrameLayout.java:94-116). Geometry lives in MCEditWorldPos below.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCEditBox.h"

// Row offsets of the EWS vertical layout: spacer 20, label 9, box 20, five 200x20 buttons, spacer 20, bottom row 20, spacing 5 between
// rows (EWS:70-125; rowYOffsets = previous + height + 5, GridLayout.java:62-66): 0, 25, 39, 64, 89, 114, 139, 164, 189, 214; height 234 (GridLayout.java:88).
struct FMCEditWorldPos
{
    int32 LX = 0, LY = 0;                                   // layout centred in the screen rectangle: (int)(0.5F * (float)(W - 200)), (int)(0.5F * (float)(H - 234)) (FrameLayout.java:113-116), (int) truncates
    int32 LabelY = 25, BoxY = 39, ResetY = 64, FolderY = 89, BackupY = 114, BackupFolderY = 139, OptimizeY = 164, RowY = 214; // layout-relative row tops
};
FMCEditWorldPos MCEditWorldPos(int32 GuiW, int32 GuiH);

struct FMCEditWorldScreen
{
    FString Folder;                // levelAccess folder kept for the caller (EWS:57)
    FMCEditBox NameBox;            // EWS:72: EditBox(font, 200, 20, NAME_LABEL narration), value = level name (EWS:73); no hint is set, the narration is not drawn (EditBox.java:69-71,459-460)
    FMCRichText NameLabel;         // NAME_LABEL (EWS:42): selectWorld.enterName withStyle(ChatFormatting.GRAY)
    FMCButton ResetIcon, OpenFolder, Backup, OpenBackupFolder, Optimize, Save, Cancel; // EWS:75-76,78-123; the bottom row is Save 98 + Cancel 98, spacing 4 (EWS:74-76)
    int32 GuiW = 0, GuiH = 0;      // the screen rectangle the layout is centred in (EWS:140-143)
    int32 Focused = 0;             // focused widget in renderable order: 0 = name box (setInitialFocus, EWS:130-132), 1..7 = ResetIcon..Cancel
    bool bKeyboard = false;        // last input was the keyboard: the focus highlights, not the mouse (AbstractWidget.java:223-230)
    FString Clipboard;             // passed to FMCEditBox::Key (EditBox.java:285-357)

    // One callback per action (EWS:75-123,157-170); Open does not clear them. The screen never touches a file.
    TFunction<void()> ResetIconAction;        // delete the icon file, the caller does it (EWS:78-80)
    TFunction<void()> OpenFolderAction;       // Blaze3D.openPath(levelPath(ROOT)) (EWS:82)
    TFunction<void()> BackupAction;           // makeBackupAndShowToast (EWS:83-88)
    TFunction<void()> OpenBackupFolderAction; // create the backup dir and openPath it (EWS:89-100)
    TFunction<void()> OptimizeAction;         // setScreen(BackupConfirmScreen) (EWS:101-123)
    TFunction<void(const FString&)> SaveAction; // onRename(getValue()) with the trimmed name (EWS:75,161-170)
    TFunction<void()> CancelAction;           // onClose -> callback(false) (EWS:76,157-159)
    TFunction<bool()> HasIcon;                // the icon file exists and is a regular file (EWS:81); the screen only asks

    void Open(const FString& InFolder, const FString& Name); // constructor (EWS:65-127): value, labels, widths, active states; does not clear the callbacks
    void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // extractRenderState (EWS:202-206) with the layout of repositionElements (EWS:139-143)
    bool Click(int32 Mx, int32 My);   // mouseClicked in widget order (AbstractWidget.java:122-125)
    bool Key(int32 Vk, bool bShift, bool bCtrl); // keyPressed (EWS:146-154) over Screen.keyPressed (Screen.java:134-165)
    void Char(TCHAR C);               // charTyped into the focused box (EditBox.java:369-383)
    void Wheel(double ScrollY) {}     // nothing scrollable on this screen

private:
    void SyncSaveActive(); // the responder: renameButton.active = !StringUtil.isBlank(newName) (EWS:77)
    void Place(FMCButton& B, int32 Idx, const FMCEditWorldPos& P) const; // position Idx (1..7) and its focus state
    void PressButton(int32 Idx); // onPress of button Idx (1..7)
    bool BtnActive(int32 Idx) const; // the active flag of button Idx (AbstractButton.java:62-63, AbstractWidget.java:232-235)
};

// BackupConfirmScreen (BCS): title + description (MultiLineLabel at width - 50, BCS:55,83), an erase-cache check box (BCS:57-62) and the
// three 150x20 buttons confirm / skipAndJoin / cancel (BCS:64-75); textSize = (lineCount + 1) * 9 shifts the widgets down (BCS:56).
struct FMCBackupConfirmScreen
{
    FMCRichText Title, Description, Confirmation; // constructor arguments (BCS:39-44); EditWorldScreen passes optimizeWorld.confirm.title / .description / .proceed (EWS:114-116)
    FMCRichText EraseLabel;         // selectWorld.backupEraseCache withColor(-2039584) (BCS:57)
    bool bShowCheckbox = true;      // promptForCacheErase gates addRenderableWidget (BCS:43,60-62); the box itself exists either way and its selected() is read (BCS:65,69,74)
    bool bEraseSelected = false;    // Checkbox.selected (BCS:23), toggled by onPress (Checkbox.java:74-77)
    FMCButton Confirm, Skip, Cancel; // BCS:64-75, each 150x20
    int32 GuiW = 0, GuiH = 0;
    int32 Focused = -1;             // focused widget: 0 = check box when shown, then Confirm, Skip, Cancel; none initially, the default setInitialFocus only focuses on keyboard input (Screen.java:175-183)
    bool bKeyboard = false;         // last input was the keyboard (AbstractWidget.java:223-230)

    TFunction<void()> CancelAction;           // onCancel (BCS:16,74)
    TFunction<void(bool, bool)> ProceedAction; // Listener.proceed(backup, eraseCache) (BCS:17,65,69-70,101-103)

    void Open(int32 W, int32 H, const FMCRichText& InTitle, const FMCRichText& InDesc, const FMCRichText& InConfirm, bool bPrompt); // constructor (BCS:31-45) + init labels
    void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs); // init placement (BCS:53-76) + extractRenderState (BCS:78-84)
    bool Click(int32 Mx, int32 My);   // mouseClicked in widget order (AbstractWidget.java:122-125)
    bool Key(int32 Vk, bool bShift, bool bCtrl); // keyPressed: escape cancels (BCS:87-99), Tab focus, selection presses the focused widget (AbstractButton.java:61-71)
    void Char(TCHAR C) {}             // no edit box on this screen
    void Wheel(double ScrollY) {}     // nothing scrollable on this screen

private:
    int32 ChkWidth() const; // width = min(defaultWidth, maxWidth), defaultWidth = boxSize + 4 + font.width (Checkbox.java:43-59,127)
};