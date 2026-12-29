// MCAnvilScreen.cpp — Q26. Vanilla cites (26.4 sources):
//   AnvilScreen.java        c264/net/minecraft/client/gui/screens/inventory/  (AS)
//   ItemCombinerScreen.java same package                                      (ICS)
//   AbstractContainerScreen.java same package                                 (ACS)
//   Screen.java             c264/net/minecraft/client/gui/screens/            (SC)
//   GuiGraphicsExtractor.java c264/net/minecraft/client/gui/                  (GG)
//   AnvilMenu.java          m264/net/minecraft/world/inventory/               (AM)
//   StringUtil.java         m264/net/minecraft/util/                          (SU)
#include "Gui/MCAnvilScreen.h"

void FMCAnvilScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, TFunctionRef<FString(const FString& Key)> Translate) const
{
    // extractBackground chain (SC:120, SC:461-467). Screen.extractBackground (SC:446-459) in game draws the
    // fillGradient(0, 0, width, height, -1072689136, -804253680) (SC:502-504); it needs screen size, not in the struct.
    // ICS.extractBackground (ICS:38-42): anvil.png blit at (leftPos, topPos), u=v=0, imageWidth x imageHeight = 176x166
    // (ACS:91-92 defaults via ICS ctor) from a 256x256 texture (ICS:40; ANVIL_LOCATION AS:21).
    L.Texture(TEXT("textures/gui/container/anvil.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // extractErrorIcon (AS:112-116), called from ICS:41 with (leftPos, topPos): either input present and result empty.
    if ((bHasLeft || bHasRight) && !bHasResult) // AS:113 slot(0)/slot(1) hasItem, !getResultSlot() hasItem
        L.Sprite(TEXT("container/anvil/error"), Left + 99, Top + 45, 28, 21); // ERROR_SPRITE (AS:20), 28x21 (AS:114)
    // AS.extractBackground (AS:104-109): name field sprite 110x16 at (leftPos+59, topPos+20); enabled sprite only while
    // slot 0 has an item, matching the edit box setEditable (AS:45).
    L.Sprite(bHasLeft ? TEXT("container/anvil/text_field") : TEXT("container/anvil/text_field_disabled"), Left + 59, Top + 20, 110, 16); // AS:18-19, 106-108
    // extractLabels (AS:76-101) runs inside pose().translate(leftPos, topPos) (ACS:190-193), so the cost label goes
    // through List.OX/OY; the title and "container.inventory" labels (ACS:260-263, Inventory.java:56) are screen-frame
    // widgets with no struct field and are not in this card's Draw list.
    if (Cost <= 0) return; // AS:79 cost = menu.getCost() (AM:304-306)
    int32 Color = -8323296; // AS:80 default cost colour
    FMCRichText Line;
    bool bDrawLine = true; // `line != null` test (AS:94)
    if (Cost >= 40 && !bCreative) // AS:82 hasInfiniteMaterials
    {
        Line = MCPlainText(Translate(TEXT("container.repair.expensive"))); // TOO_EXPENSIVE_TEXT (AS:22, 83): "Too Expensive!"
        Color = -40864; // AS:84
    }
    else if (!bHasResult) // AS:85-86 slot(2) empty -> line = null
    {
        bDrawLine = false;
    }
    else
    {
        FString S = Translate(TEXT("container.repair.cost")); // AS:88 translatable("container.repair.cost", cost): "Enchantment Cost: %1$s"
        S.ReplaceInline(TEXT("%1$s"), *FString::FromInt(Cost)); // translatable argument (AS:88)
        Line = MCPlainText(S);
        if (!bCanPickup) Color = -40864; // AS:89-91 slot(2).mayPickup(player) -> ItemCombinerMenu.java:77-78 -> AM:69-71
    }
    if (bDrawLine)
    {
        const int32 Tx = 176 - 8 - L.WidthOf(Line) - 2; // imageWidth - 8 - font.width(line) - 2 (AS:95; imageWidth 176 ACS:92)
        L.OX += Left; L.OY += Top; // pose().translate(leftPos, topPos) (ACS:191)
        L.Fill(Tx - 2, 67, 176 - 8, 79, 1325400064); // graphics.fill(tx - 2, 67, imageWidth - 8, 79, 1325400064) (AS:97)
        L.String(Line, Tx, 69, Color); // graphics.text(font, line, tx, 69, color) (AS:96, 98); 5-arg overload defaults dropShadow true (GG:295-297)
        L.OX -= Left; L.OY -= Top; // pose().popMatrix() (ACS:193)
    }
}

FString FMCAnvilScreen::ValidateName(const FString& S, bool& bOk)
{
    // AnvilMenu.validateName (AM:299-302): filteredName.length() <= 50 ? filteredName : null; literal 50 = MAX_NAME_LENGTH (AM:29).
    // StringUtil.filterText, multiline=false (SU:70-86): keep chars where isAllowedChatCharacter (SU:62-64):
    // ch != 167 ('§'), ch >= 32, ch != 127 (DEL). Java iterates UTF-16 units, UE code points; astral chars pass both ways.
    FString Out;
    for (TCHAR C : S)
        if (C != 167 && C >= 32 && C != 127)
            Out.AppendChar(C);
    bOk = Out.Len() <= MAX_NAME_LENGTH; // AM:301
    return bOk ? Out : FString(); // null (AM:301) -> caller sees invalid, cf. setItemName (AM:279-297)
}

bool FMCAnvilScreen::MayPickup(int32 Cost, int32 PlayerLevel, bool bCreative)
{
    // AnvilMenu.mayPickup (AM:69-71): (hasInfiniteMaterials || experienceLevel >= cost) && cost > 0.
    return (bCreative || PlayerLevel >= Cost) && Cost > 0;
}