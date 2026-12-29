// MCMachineScreens.cpp — Q40. Vanilla cites (26.4 sources):
//   AbstractContainerScreen.java c264/net/minecraft/client/gui/screens/inventory/ (ACS; extractBackground chain,
//     xo = (width - imageWidth) / 2, yo = (height - imageHeight) / 2 at ACS:118-119,187-188; default image 176x166 ACS:92-93)
//   CrafterScreen.java, HopperScreen.java, DispenserScreen.java, ShulkerBoxScreen.java, AbstractFurnaceScreen.java,
//   FurnaceScreen.java, BlastFurnaceScreen.java, SmokerScreen.java, BrewingStandScreen.java same package
//   CrafterSlotWidget.java, SlotWidget.java c264/net/minecraft/client/gui/components/inventory/
//   CrafterMenu.java, AbstractFurnaceMenu.java, BrewingStandMenu.java m264/net/minecraft/world/inventory/
//   Mth.java m264/net/minecraft/util/
//   blit(TEXTURED, path, x, y, u, v, w, h, 256, 256) -> L.Texture; blitSprite(id, sw, sh, u, v, x, y, w, h) -> L.SpriteRegion;
//   blitSprite(id, x, y, w, h) -> L.Sprite (MCGuiOps.h:33-35).
#include "Gui/MCMachineScreens.h"

void FMCDispenserScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // DispenserScreen.extractBackground (DispenserScreen.java:24-29): dispenser.png at (xo, yo), u=v=0, imageWidth x imageHeight
    // = 176x166 (3-arg super, ACS:92-93) from a 256x256 texture (CONTAINER_LOCATION DispenserScreen.java:11).
    L.Texture(TEXT("textures/gui/container/dispenser.png"), Left, Top, 0, 0, 176, 166, 256, 256);
}

void FMCShulkerBoxScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // ShulkerBoxScreen.extractBackground (ShulkerBoxScreen.java:18-23): shulker_box.png at (xo, yo), 0,0, imageWidth x imageHeight
    // = 176x167 (4-arg super, ShulkerBoxScreen.java:14) from 256x256 (CONTAINER_TEXTURE ShulkerBoxScreen.java:11).
    L.Texture(TEXT("textures/gui/container/shulker_box.png"), Left, Top, 0, 0, 176, 167, 256, 256);
}

void FMCHopperScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // HopperScreen.extractBackground (HopperScreen.java:19-24): hopper.png at (xo, yo), 0,0, imageWidth x imageHeight
    // = 176x133 (4-arg super, HopperScreen.java:14) from 256x256 (HOPPER_LOCATION HopperScreen.java:11).
    L.Texture(TEXT("textures/gui/container/hopper.png"), Left, Top, 0, 0, 176, 133, 256, 256);
}

void FMCCrafterScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // CrafterScreen.extractBackground (CrafterScreen.java:111-116): crafter.png at (xo, yo), 0,0, 176x166 (default super,
    // ACS:92-93) from 256x256 (CONTAINER_LOCATION CrafterScreen.java:25).
    L.Texture(TEXT("textures/gui/container/crafter.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // extractRenderState order (CrafterScreen.java:92-95): super draws the slot widgets (disabled-slot overlays), then extractRedstone.
    // Disabled crafter slots: CrafterSlotWidget.extractWidgetRenderState (CrafterSlotWidget.java:24-31) blits container/crafter/disabled_slot
    // (CrafterSlotWidget.java:14) at widget (getX, getY) sized 18x18 (SlotWidget.java:27-28,43: slot.x + leftPos - 1, slot.y + topPos - 1).
    // Slot grid: slot = x + y * 3 at (26 + x * 18, 17 + y * 18) (CrafterMenu.java:44-47); disabled when containerData[slot] == 1 (CrafterMenu.java:63).
    for (int32 I = 0; I < 9; ++I)
    {
        if (!Data.IsValidIndex(I) || Data[I] != 1) continue;
        int32 SlotX = 26 + (I % 3) * 18; // 26 + x * 18 (CrafterMenu.java:46), x = I % 3 from slot = x + y * 3
        int32 SlotY = 17 + (I / 3) * 18; // 17 + y * 18 (CrafterMenu.java:46), y = I / 3, Java int division truncates
        L.Sprite(TEXT("container/crafter/disabled_slot"), Left + SlotX - 1, Top + SlotY - 1, 18, 18); // blitSprite(sprite, x, y, w, h) (CrafterSlotWidget.java:27)
    }
    // extractRedstone (CrafterScreen.java:97-108): sprite 16x16 at (width / 2 + 9, height / 2 - 48), screen frame.
    // width / 2 = leftPos + 88 and height / 2 = topPos + 83 since imageWidth 176 and imageHeight 166 are even (ACS:92-93,118-119).
    const bool bPowered = Data.IsValidIndex(9) && Data[9] == 1; // menu.isPowered() = containerData.get(9) == 1 (CrafterScreen.java:101; CrafterMenu.java:66-68)
    L.Sprite(bPowered ? TEXT("container/crafter/powered_redstone") : TEXT("container/crafter/unpowered_redstone"), Left + 97, Top + 35, 16, 16); // sprites CrafterScreen.java:23-24, blit at 16x16 (CrafterScreen.java:107)
}

void FMCBrewingStandScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // BrewingStandScreen.extractBackground (BrewingStandScreen.java:35-60): brewing_stand.png at (xo, yo), 0,0, 176x166
    // (default super, ACS:92-93) from 256x256 (BREWING_STAND_LOCATION BrewingStandScreen.java:16).
    L.Texture(TEXT("textures/gui/container/brewing_stand.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // Fuel bar (BrewingStandScreen.java:40-45): fuelLength = totalFuel > 0 ? clamp(positiveCeilDiv(18 * fuel, totalFuel), 0, 18) : 0.
    // Mth.positiveCeilDiv(input, divisor) = -Math.floorDiv(-input, divisor) (Mth.java:687-689) = (input + divisor - 1) / divisor for input >= 0,
    // Java int division truncates; fuel counts are non-negative.
    int32 FuelLength = TotalFuel > 0 ? FMath::Clamp((18 * Fuel + TotalFuel - 1) / TotalFuel, 0, 18) : 0;
    if (FuelLength > 0) // BrewingStandScreen.java:43
        L.SpriteRegion(TEXT("container/brewing_stand/fuel_length"), 18, 4, 0, 0, Left + 60, Top + 44, FuelLength, 4); // sprite 18x4 (BrewingStandScreen.java:13,44)
    // Brew arrow + bubbles (BrewingStandScreen.java:47-59).
    if (BrewingTicks > 0 && TotalBrewingTicks > 0)
    {
        // length = (int)(28.0F * (1.0F - (float)tickCount / totalTickCount)) (BrewingStandScreen.java:50); float division, (int) truncates toward zero.
        int32 Length = (int32)(28.0f * (1.0f - (float)BrewingTicks / (float)TotalBrewingTicks));
        if (Length > 0) // BrewingStandScreen.java:51
            L.SpriteRegion(TEXT("container/brewing_stand/brew_progress"), 9, 28, 0, 0, Left + 97, Top + 16, 9, Length); // sprite 9x28 (BrewingStandScreen.java:14,52)
        // length = BUBBLELENGTHS[tickCount / 2 % 7] (BrewingStandScreen.java:55); Java int / truncates, then %.
        static const int32 BubbleLengths[7] = { 29, 24, 20, 16, 11, 6, 0 }; // BUBBLELENGTHS (BrewingStandScreen.java:17)
        Length = BubbleLengths[BrewingTicks / 2 % 7];
        if (Length > 0) // BrewingStandScreen.java:56
            L.SpriteRegion(TEXT("container/brewing_stand/bubbles"), 12, 29, 0, 29 - Length, Left + 63, Top + 14 + 29 - Length, 12, Length); // sprite 12x29, v = 29 - length (BrewingStandScreen.java:15,57)
    }
}

void FMCAbstractFurnaceScreen::Draw(FMCGuiList& L, int32 Left, int32 Top) const
{
    // AbstractFurnaceScreen.extractBackground (AbstractFurnaceScreen.java:48-64), called with xo = leftPos, yo = topPos (AFS:50-51).
    // Texture/lit/burn sprite ids are constructor parameters per subclass: furnace (FurnaceScreen.java:14-16),
    // blast furnace (BlastFurnaceScreen.java:14-16), smoker (SmokerScreen.java:14-16); image 176x166 (default super, ACS:92-93), 256x256 texture (AFS:52).
    L.Texture(Texture, Left, Top, 0, 0, 176, 166, 256, 256);
    // Lit flame (AFS:53-59): only when menu.isLit() = data.get(0) > 0 (AbstractFurnaceMenu.java:164-166).
    if (DataLitTicks > 0)
    {
        // getLitProgress (AbstractFurnaceMenu.java:155-162): litDuration = data.get(1), 0 -> 200; clamp(data.get(0) / litDuration, 0, 1), float division.
        int32 LitDuration = DataLitDuration;
        if (LitDuration == 0) LitDuration = 200;
        const float LitProgress = FMath::Clamp((float)DataLitTicks / (float)LitDuration, 0.0f, 1.0f);
        const int32 LitSpriteHeight = 14; // AFS:54
        const int32 LitProgressHeight = FMath::CeilToInt(LitProgress * 13.0f) + 1; // Mth.ceil(getLitProgress() * 13.0F) + 1 (AFS:55); Mth.ceil = (int)Math.ceil (Mth.java:88-90)
        L.SpriteRegion(LitSprite, LitSpriteHeight, LitSpriteHeight, 0, LitSpriteHeight - LitProgressHeight, Left + 56, Top + 36 + LitSpriteHeight - LitProgressHeight, LitSpriteHeight, LitProgressHeight); // blitSprite(litProgressSprite, 14, 14, 0, 14 - h, xo + 56, yo + 36 + 14 - h, 14, h) (AFS:56-58)
    }
    // Burn arrow (AFS:61-63), drawn unconditionally.
    // getBurnProgress (AbstractFurnaceMenu.java:149-153): total != 0 && current != 0 ? clamp(current / total, 0, 1) : 0, float division.
    float BurnProgress = 0.0f;
    if (DataBurnTotal != 0 && DataBurnCurrent != 0) BurnProgress = FMath::Clamp((float)DataBurnCurrent / (float)DataBurnTotal, 0.0f, 1.0f);
    const int32 BurnSpriteWidth = 24; // AFS:61
    const int32 BurnProgressWidth = FMath::CeilToInt(BurnProgress * 24.0f); // Mth.ceil(getBurnProgress() * 24.0F) (AFS:62)
    L.SpriteRegion(BurnSprite, BurnSpriteWidth, 16, 0, 0, Left + 79, Top + 34, BurnProgressWidth, 16); // blitSprite(burnProgressSprite, 24, 16, 0, 0, xo + 79, yo + 34, w, 16) (AFS:63)
}