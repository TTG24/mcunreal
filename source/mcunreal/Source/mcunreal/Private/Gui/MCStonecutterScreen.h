// MCStonecutterScreen.h — Q38: stonecutter screen drawing. Sources (c264 = 26.4 client, m264 = 26.4 common):
//   StonecutterScreen.java     c264/net/minecraft/client/gui/screens/inventory/  (SS)
//   AbstractContainerScreen.java same package                                     (ACS)
//   AbstractScrollArea.java    c264/net/minecraft/client/gui/components/          (ASA)
//   ScrollableLayout.java      c264/net/minecraft/client/gui/components/          (SL)
//   IconRadioButton.java       c264/net/minecraft/client/gui/components/inventory/(IRB)
//   WidgetSprites.java         c264/net/minecraft/client/gui/components/          (WS)
//   GridLayout.java            c264/net/minecraft/client/gui/layouts/             (GL)
//   StonecutterMenu.java       m264/net/minecraft/world/inventory/               (SM)
// Cites in MCStonecutterScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCStonecutterScreen
{
    int32 SelectedIndex = -1;     // menu.getSelectedRecipeIndex(), the radio button "selected" supplier (SS:101; SM:89-91)
    TArray<int32> ResultItemIds;  // one item id per recipe button: entry.recipe().optionDisplay().resolveForFirstStack(context) (SS:84-87)
    double ScrollAmount = 0;      // recipeArea scroll amount (SS:48); fresh layout per input change (SS:135-142), so it starts at 0
    bool bScrolling = false;      // AbstractScrollArea.scrolling: set by updateScrolling on a scrollbar press, cleared on release (ASA:58-60,70-73)

    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const;
    int32 Hit(int32 Left, int32 Top, int32 MouseX, int32 MouseY) const; // recipe button index sent with the container button click packet, -1 none (SS:95-97)
    bool Scroll(double Delta);     // AbstractScrollArea.mouseScrolled with Delta = scrollY (ASA:28-35)
    bool Drag(int32 Left, int32 Top, int32 MouseY, double DY); // AbstractScrollArea.mouseDragged while bScrolling (ASA:38-55)
};