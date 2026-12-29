// MCAnvilScreen.h — Q26: anvil screen drawing (c264/net/minecraft/client/gui/screens/inventory/AnvilScreen.java,
// ItemCombinerScreen.java same package; menu m264/net/minecraft/world/inventory/AnvilMenu.java). Cites in MCAnvilScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCAnvilScreen
{
    static constexpr int32 MAX_NAME_LENGTH = 50; // AnvilMenu.MAX_NAME_LENGTH (m264 AnvilMenu.java:29)

    int32 Cost = 0;          // menu.getCost() (AnvilScreen.java:78; AnvilMenu.java:304-306)
    int32 PlayerLevel = 0;   // player.experienceLevel, used by mayPickup (AnvilMenu.java:70)
    bool bCreative = false;  // player.hasInfiniteMaterials() (AnvilScreen.java:82; AnvilMenu.java:70)
    bool bHasLeft = false;   // menu.getSlot(0).hasItem() (AnvilScreen.java:45,107,113)
    bool bHasRight = false;  // menu.getSlot(1).hasItem() (AnvilScreen.java:113)
    bool bHasResult = false; // menu.getSlot(2).hasItem() (AnvilScreen.java:85,113)
    bool bCanPickup = false; // menu.getSlot(2).mayPickup(player) (AnvilScreen.java:89; AnvilMenu.java:69-71)
    FString Name;            // EditBox value = AnvilMenu.itemName (AnvilScreen.java:36-43; AnvilMenu.java:279-297); EditBox widget paints it

    void Draw(FMCGuiList& L, int32 Left, int32 Top, TFunctionRef<FString(const FString& Key)> Translate) const;
    static FString ValidateName(const FString& S, bool& bOk); // AnvilMenu.validateName (AnvilMenu.java:299-302)
    static bool MayPickup(int32 Cost, int32 PlayerLevel, bool bCreative); // AnvilMenu.mayPickup (AnvilMenu.java:69-71)
};