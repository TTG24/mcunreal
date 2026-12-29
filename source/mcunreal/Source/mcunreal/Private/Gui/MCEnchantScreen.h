// MCEnchantScreen.h — Q23: enchanting table screen (c264/net/minecraft/client/gui/screens/inventory/EnchantmentScreen.java,
// EnchantmentNames.java same package; buttons c264/.../components/inventory/EnchantmentOptionButton.java;
// menu m264/net/minecraft/world/inventory/EnchantmentMenu.java). Cites in MCEnchantScreen.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

class UTexture2D;

struct FMCEnchantScreen
{
    int32 Costs[3] = {0, 0, 0};         // EnchantmentMenu.costs (m264 EnchantmentMenu.java:44)
    int32 Clue[3] = {-1, -1, -1};       // enchantClue (EnchantmentMenu.java:45)
    int32 ClueLevel[3] = {-1, -1, -1};  // levelClue (EnchantmentMenu.java:46)
    int32 Seed = 0;                     // menu.getEnchantmentSeed() -> EnchantmentNames.initSeed (EnchantmentScreen.java:97)
    int32 Lapis = 0;                    // menu.getGoldCount() (EnchantmentMenu.java:202-205)
    int32 PlayerLevel = 0;              // player.experienceLevel (EnchantmentScreen.java:152)
    bool bCreative = false;             // player.hasInfiniteMaterials() (EnchantmentScreen.java:152)
    float Flip = 0, OFlip = 0;          // book flip animation (EnchantmentScreen.java:38-39)
    float Open = 0, OOpen = 0;          // book open animation (EnchantmentScreen.java:42-43)
    float FlipT = 0, FlipA = 0;         // book flip target/acceleration (EnchantmentScreen.java:40-41)
    int32 LastItemHash = 0;             // mirrors `last` = ItemStack.EMPTY (EnchantmentScreen.java:44); 0 = empty slot
    bool bFlipReseed = true;            // Q473 gap4: ES:36 `random = RandomSource.create()` is a fresh unique seed per screen open; the PC Tick flags the closed->MC_SCR_ENCHANT edge, Tick consumes it to reseed from the clock

    bool CanPress(int32 Button) const { return Costs[Button] > 0 && ((Lapis >= Button + 1 && PlayerLevel >= Costs[Button]) || bCreative); } // tickTooltipAndActiveState (ES:151-152); for Costs > 0 the same as EnchantmentMenu.clickMenuButton (m264 :139-150), so the button is only bright when the server takes the click
    void Tick(bool bHasItem, int32 ItemHash);
    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY) const;
    int32 ButtonAt(int32 Left, int32 Top, double MouseX, double MouseY) const;
    // Q226: the 3D book picture of extractBook (EnchantmentScreen.java:100-109, GuiBookModelRenderer.java); returns the
    // portrait texture or null. GuiScale = gui scale S, Partial = the partial tick the open/flip lerp uses (ES:101-103).
    UTexture2D* DrawBook(int32 Left, int32 Top, int32 GuiScale, float Partial) const;
    void Tooltip(int32 Button, TFunctionRef<FString(int32 EnchantId, int32 Level)> Name, TArray<FMCRichText>& Out) const;
};