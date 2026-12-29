// MCLoomScreen.h — Q38: loom screen drawing. Sources (c264 = 26.4 client, m264 = 26.4 common):
//   LoomScreen.java            c264/net/minecraft/client/gui/screens/inventory/  (LS)
//   AbstractContainerScreen.java same package                                     (ACS)
//   AbstractScrollArea.java    c264/net/minecraft/client/gui/components/          (ASA)
//   ScrollableLayout.java      c264/net/minecraft/client/gui/components/          (SL)
//   IconRadioButton.java       c264/net/minecraft/client/gui/components/inventory/(IRB)
//   WidgetSprites.java         c264/net/minecraft/client/gui/components/          (WS)
//   GridLayout.java            c264/net/minecraft/client/gui/layouts/             (GL)
//   LoomMenu.java              m264/net/minecraft/world/inventory/               (LM)
//   CommonColors.java          m264/net/minecraft/util/                          (CC)
// Cites in MCLoomScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCLoomScreen
{
    int32 SelectedIndex = -1;       // menu.getSelectedBannerPatternIndex(), the radio button "selected" supplier (LS:177; LM:202-204)
    TArray<FString> PatternSprites; // selectable patterns, one sprite id per button: Sheets.getBannerSprite -> "entity/banner/<asset>" on the banner_patterns atlas (LS:144-145,169; Sheets.java:24,47,132-134)
    bool bBannerFilled = false;     // menu.getBannerSlot().hasItem(): empty-slot icon only when empty (LS:102; LM:64 slot at 13,26)
    bool bDyeFilled = false;        // menu.getDyeSlot().hasItem() (LS:106; LM:70 slot at 33,26)
    bool bPatternFilled = false;    // menu.getPatternSlot().hasItem() (LS:110; LM:76 slot at 23,45)
    bool bHasMaxPatterns = false;   // banner layers().size() >= 6 -> error sprite instead of preview (LS:136-139,119-121)
    bool bShowPreview = false;      // resultBannerPatterns != null && !hasMaxPatterns && flag != null (LS:114; flag baked in init, LS:78-79)
    FString PatternSprite;          // result banner preview sprite; drawn 20x40 at (leftPos+141, topPos+8) (LS:116-118)
    double ScrollAmount = 0;        // recipeArea.getScrollAmount(), kept across pattern-list rebuilds (LS:67,156,183)
    bool bScrolling = false;        // AbstractScrollArea.scrolling: set by updateScrolling on a scrollbar press, cleared on release (ASA:58-60,70-73)

    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const;
    void DrawTooltip(FMCGuiList& L, int32 MouseX, int32 MouseY) const; // after the 3D flag
    mutable int32 HoveredPattern = -1; // set by Draw
    int32 Hit(int32 Left, int32 Top, int32 MouseX, int32 MouseY) const; // pattern button index sent with the container button click packet, -1 none (LS:174-176)
    bool Scroll(double Delta);     // AbstractScrollArea.mouseScrolled with Delta = scrollY (ASA:28-35)
    bool Drag(int32 Left, int32 Top, int32 MouseY, double DY); // AbstractScrollArea.mouseDragged while bScrolling (ASA:38-55)
};