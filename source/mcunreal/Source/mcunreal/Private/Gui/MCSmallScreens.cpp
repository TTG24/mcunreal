// MCSmallScreens.cpp — Q39. Vanilla cites (26.4 sources):
//   SmithingScreen.java         c264/net/minecraft/client/gui/screens/inventory/  (SM)
//   CyclingSlotBackground.java  same package                                      (CSB)
//   ItemCombinerScreen.java     same package                                      (ICS)
//   GrindstoneScreen.java       same package                                      (GS)
//   CartographyTableScreen.java same package                                      (CS)
//   AbstractContainerScreen.java same package                                     (ACS)
//   Screen.java                 c264/net/minecraft/client/gui/screens/            (SC)
//   GuiGraphicsExtractor.java   c264/net/minecraft/client/gui/                    (GG)
//   Font.java                   c264/net/minecraft/client/gui/                    (F)
//   StringSplitter.java         c264/net/minecraft/client/                        (SS)
//   DefaultTooltipPositioner.java, TooltipRenderUtil.java, ClientTextTooltip.java
//                               c264/.../screens/inventory/tooltip/               (DTP, TRU, CTT)
//   SmithingMenu.java           m264/net/minecraft/world/inventory/               (SMN)
//   ARGB.java, Mth.java         m264/net/minecraft/util/                          (ARGB, MTH)
#include "Gui/MCSmallScreens.h"
#include "Gui/MCScreen.h"   // GMCScr.LastGuiW/H: gui size of the last paint for the tooltip positioner clamps (MCScreen.h:126, cf. MCBeaconScreen.cpp:3).
#include "Gui/MCTooltip.h"  // MCLang en_us lookup for container.upgrade.error_tooltip (MCTooltip.h:24-27).
#include "World/MCItemModels.h" // MCItemModels::NameOf for the equippable slot of the preview item (SM:159-160).
#include "World/MCMapStore.h"      // MCMap_Find / MCMap_Pixels for the cartography map picture (CS:48-49, GG:962).
#include "Gui/MCGuiDraw.h"         // MCGui_SetPicture — the run-time map picture (MCGuiDraw.h:13).
#include "Gui/MCHud.h"             // MCHud_Text — decoration name component -> runs (MCHud.h:126, GG:991-1005).
#include "Render/MCTextureUtil.h"  // MCDecodePngToBGRA for the decoration sprite pngs (MCTextureUtil.h:53).
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// ARGB.white(alpha) = as8BitChannel(alpha) << 24 | 16777215 (ARGB:292-294); as8BitChannel(v) = Mth.floor(v * 255.0F)
// (ARGB:341-343); Mth.floor(float) = (int)Math.floor (MTH:68-70). Alpha 1.0 -> -1: opaque ARGB is negative (card rule 1).
static int32 MCSArgbWhite(float Alpha)
{
    return (int32)FMath::FloorToFloat(Alpha * 255.0F) << 24 | 16777215;
}

// Font.split(input, maxWidth) (F:149-151) -> StringSplitter.splitLines for one plain part with Style.EMPTY
// (SS:190-194, loop SS:212-229, remainder SS:231-237). LineBreakFinder (SS:358-402) accumulates per-char width
// and on width > maxWidth breaks at the last space (codepoint 32) or, when none, at the offending char (SS:399);
// the newline/space at the break is consumed by the next line (SS:218-221). Per-char width through the list's
// font.width function (int32); vanilla uses a float per codepoint (SS:393) — identical sums for the en_us ASCII of this tooltip.
static TArray<FMCRichText> MCSplitText(const FMCGuiList& InList, const FString& Text, int32 MaxWidth)
{
    TArray<FMCRichText> Lines;
    const float MaxW = FMath::Max((float)MaxWidth, 1.0F); // maxWidth = Math.max(maxWidth, 1.0F) (SS:370)
    bool bForceNewLine = false;                           // SS:207,220
    int32 Start = 0;
    const int32 Size = Text.Len();
    while (Start < Size)
    {
        float Width = 0.0F;                   // finder.width (SS:364,378)
        int32 LastSpace = -1;                 // finder.lastSpace (SS:365,379)
        bool bHadNonZeroWidthChar = false;    // SS:363,377
        int32 LineBreak = -1;                 // finder.lineBreak (SS:360,374)
        int32 BreakCodepoint = -1;            // finder.lineBreakCodepoint (SS:362,376)
        for (int32 I = Start; I < Size; ++I)
        {
            const int32 Cp = Text[I];
            if (Cp == 10) { LineBreak = I; BreakCodepoint = 10; break; } // case 10: lineBreakFound(pos, 10) stops the scan (SS:387-388)
            if (Cp == 32) LastSpace = I;                                  // case 32 records lastSpace, then falls through to default (SS:389-392)
            const float CharWidth = (float)InList.WidthOf(MCPlainText(FString::Chr((TCHAR)Cp))); // widthProvider.getWidth(codepoint, style) (SS:393)
            Width += CharWidth;                                            // SS:394
            if (!bHadNonZeroWidthChar || !(Width > MaxW)) { bHadNonZeroWidthChar |= CharWidth != 0.0F; continue; } // SS:395-397
            if (LastSpace != -1) { LineBreak = LastSpace; BreakCodepoint = 32; } // lineBreakFound(lastSpace, 32) (SS:399)
            else { LineBreak = I; BreakCodepoint = Cp; }                         // lineBreakFound(adjustedPosition, codepoint) (SS:399)
            break;
        }
        if (LineBreak == -1) break; // findNextLineBreak found none (SS:214,335-355)
        // Line = [Start, LineBreak); an empty split is not emitted (SS:221,267,303-306).
        if (LineBreak > Start) Lines.Add(MCPlainText(Text.Mid(Start, LineBreak - Start)));
        bForceNewLine = (BreakCodepoint == 10); // isNewLine (SS:218-220)
        Start = (BreakCodepoint == 10 || BreakCodepoint == 32) ? LineBreak + 1 : LineBreak; // skipNextChar (SS:219,221)
    }
    const FString Remainder = Text.Mid(Start);
    if (!Remainder.IsEmpty()) Lines.Add(MCPlainText(Remainder)); // getRemainder emits the rest (SS:231-232,325-329)
    else if (bForceNewLine) Lines.Add(MCPlainText(FString()));   // a trailing newline emits one empty line (SS:233-237)
    return Lines;
}

void FMCCyclingSlotBackground::AdvanceIcons(const TArray<FString>& NewIcons)
{
    if (Icons != NewIcons) // CSB:25
    {
        Icons = NewIcons;  // CSB:26
        IconIndex = 0;     // CSB:27
    }
    // CSB:30: short-circuit && — Ticks increments only while the icon list is non-empty.
    if (!Icons.IsEmpty() && ++Ticks % 30 == 0) // ++this.tick % 30 == 0; ICON_CHANGE_TICK_RATE 30 (CSB:12,30)
        IconIndex = (IconIndex + 1) % Icons.Num(); // CSB:31
}

void FMCCyclingSlotBackground::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 SlotX, int32 SlotY, bool bSlotHasItem, float Partial) const
{
    if (Icons.IsEmpty() || bSlotHasItem) return; // CSB:37: !icons.isEmpty() && !slot.hasItem()
    const bool bShouldTransition = Icons.Num() > 1 && Ticks >= 30; // CSB:38 shouldTransition
    // getIconTransitionTransparency (CSB:55-58): min(tick % 30 + partialTicks, 4) / 4; ICON_TRANSITION_TICK_DURATION 4 (CSB:14,56-57).
    const float AlphaProgress = bShouldTransition ? FMath::Min((float)(Ticks % 30) + Partial, 4.0F) / 4.0F : 1.0F; // CSB:39,56-57
    if (AlphaProgress < 1.0F) // CSB:40
    {
        const int32 PreviousIconIndex = ((IconIndex - 1) % Icons.Num() + Icons.Num()) % Icons.Num(); // Math.floorMod(IconIndex - 1, icons.size()) (CSB:41)
        // extractIcon: blitSprite(TEXTURED, icon, left + slot.x, top + slot.y, 16, 16, ARGB.white(1 - alphaProgress))
        // (CSB:42,49-53); ICON_SIZE 16 (CSB:13).
        L.Sprite(Icons[PreviousIconIndex], Left + SlotX, Top + SlotY, 16, 16, MCSArgbWhite(1.0F - AlphaProgress));
    }
    L.Sprite(Icons[IconIndex], Left + SlotX, Top + SlotY, 16, 16, MCSArgbWhite(AlphaProgress)); // current icon (CSB:45)
}

void FMCSmithingScreen::ContainerTick(const TArray<FString>& BaseEmptyIcons, const TArray<FString>& AdditionEmptyIcons)
{
    // SmithingScreen.containerTick (SM:110-117): super.containerTick (SM:112) lands on the empty ACS.containerTick (ACS:688-689);
    // the template icon list is constant, the base/addition lists come from the template item (SM:113-116), empty when slot 0
    // holds no SmithingTemplateItem (SM:119-122).
    static const TArray<FString> EmptySlotSmithingTemplates = { // EMPTY_SLOT_SMITHING_TEMPLATES (SM:40-42)
        TEXT("container/slot/smithing_template_armor_trim"),       // SM:34
        TEXT("container/slot/smithing_template_netherite_upgrade") // SM:35-37
    };
    TemplateIcon.AdvanceIcons(EmptySlotSmithingTemplates); // SM:114
    BaseIcon.AdvanceIcons(BaseEmptyIcons);                 // SM:115 SmithingTemplateItem.getBaseSlotEmptyIcons, or List.of()
    AdditionalIcon.AdvanceIcons(AdditionEmptyIcons);       // SM:116 getAdditionalSlotEmptyIcons, or List.of()
}

FMCArmorStandPreview FMCSmithingScreen::GetArmorStandPreview(int32 Left, int32 Top) const
{
    FMCArmorStandPreview P; // defaults carry SM:52-54,68-72 (entityType ARMOR_STAND, showBasePlate false, showArms true, xRot 25, bodyRot 210).
    P.X0 = Left + 121; P.Y0 = Top + 20; P.X1 = Left + 161; P.Y1 = Top + 80; // SM:136-139; ARMOR_STAND_LEFT/TOP/RIGHT/BOTTOM (SM:55-58).
    return P; // graphics.entity(state, 25.0F, translation, angle, null, x0, y0, x1, y1) (SM:140) — drawn by the MC_SCR_SMITHING block (Q211).
}

void FMCArmorStandPreview::UpdateFromItem(int32 NewItemId)
{
    // updateArmorStandPreview (SM:150-187): clears every piece first (SM:151-157). One stack field stands in for
    // leftHandItemStack/headEquipment/headItem/chestEquipment/legsEquipment/feetEquipment because the project draws
    // from a single FMCEntityRecord (MCHumanoidGear.cpp:101-107 Gear_Armor, :175+ Gear_CustomHead), like the mount
    // portrait record (MCScreenWidget.cpp:1247-1260).
    ItemId = NewItemId;
    EquipIdx = 1; // SM:181 case null/default: leftHandItemStack = itemStack.copy(), the armor stand's left hand
    if (ItemId <= 0) return; // SM:158 !itemStack.isEmpty()
    FString N = MCItemModels::NameOf(ItemId);
    N.RemoveFromStart(TEXT("minecraft:")); // IdOf accepts both forms (MCItemModels.h:16); compare on the plain name
    // Equippable.slot() (SM:159-160) by item name — the project precedent MCEquipSlotOf (MCCreativeClicks.cpp:32-35).
    // Equippables outside the switch (shield OFF_HAND, wolf/horse/nautilus armor BODY, saddle SADDLE) and a null
    // component (SM:160) hit case null/default -> left hand (SM:179-184), already set above.
    if (N.EndsWith(TEXT("_helmet")) || N.EndsWith(TEXT("_skull")) || N.EndsWith(TEXT("_head")) || N == TEXT("carved_pumpkin"))
        EquipIdx = 5; // SM:163-168 HEAD. HumanoidArmorLayer.shouldRender (HumanoidArmorLayer.java:36-43: assetId present +
                       // slot match) splits armor (headEquipment) from head items (headItem via updateForTopItem); the
                       // project's Gear_CustomHead makes the same split from Equip[5] (MCHumanoidGear.cpp:175+)
    else if (N.EndsWith(TEXT("_chestplate")) || N == TEXT("elytra")) EquipIdx = 4; // SM:170-172 CHEST -> chestEquipment
    else if (N.EndsWith(TEXT("_leggings"))) EquipIdx = 3;  // SM:173-175 LEGS -> legsEquipment
    else if (N.EndsWith(TEXT("_boots"))) EquipIdx = 2;     // SM:176-178 FEET -> feetEquipment
}

void FMCSmithingScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const
{
    (void)TickCount; // feeds the cycling icons only through ContainerTick (SM:110-117 advances their state per container tick);
                     // Draw reads the Ticks/IconIndex fields. Screen.extractBackground (SC:446-459) in game draws the
                     // fillGradient(0, 0, width, height, -1072689136, -804253680) (SC:502-504) — needs screen size, left to the
                     // caller as in MCAnvilScreen.cpp:13-14.
    // ICS.extractBackground (ICS:38-42): menuResource blit at (leftPos, topPos), u=v=0, imageWidth x imageHeight
    // = 176x166 (ICS ctor -> ACS 3-arg defaults ACS:91-92) from a 256x256 texture (ICS:40; SM:65 smithing.png).
    L.Texture(TEXT("textures/gui/container/smithing.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // extractErrorIcon (ICS:41 -> SM:189-194) with (xo, yo) = (leftPos, topPos): ERROR_SPRITE (SM:33), 28x21 at (xo+65, yo+46)
    // (ERROR_ICON_X/Y/W/H SM:45-48,192), only when the recipe has an error (SM:191; SM:202-204 menu.hasRecipeError()).
    if (bRecipeError)
        L.Sprite(TEXT("container/smithing/error"), Left + 65, Top + 46, 28, 21);
    // SM:133-135: templateIcon, baseIcon, additionalIcon in that order; slot offsets from SmithingMenu.createInputSlotDefinitions:
    // slot 0 (8,48), slot 1 (26,48), slot 2 (44,48) (SMN:58-60); the hasItem gate is CSB:37 (fields bSlotNHasItem).
    TemplateIcon.Draw(L, Left, Top, 8, 48, bSlot0HasItem, Partial);
    BaseIcon.Draw(L, Left, Top, 26, 48, bSlot1HasItem, Partial);
    AdditionalIcon.Draw(L, Left, Top, 44, 48, bSlot2HasItem, Partial);
    // SM:136-140: graphics.entity(armorStandPreview, 25.0F, (0,1,0), rotationXYZ quaternion, null, Left+121, Top+20,
    // Left+161, Top+80) — returned by GetArmorStandPreview, drawn by the MC_SCR_SMITHING block (Q211), not here.
    // SM:124-128 extractRenderState: super draws the labels inside pose translate(leftPos, topPos) and the slots/carried
    // item (ACS:181-195, ACS:261-262) — caller-side, cf. MCAnvilScreen.cpp:24-26; the empty-slot tooltips (SM:87,95-108)
    // go through SlotWidget.defaultTooltipWithCustomEmpty, also caller-side. extractErrorTooltip (SM:127,196-200) comes
    // last here, like the deferred tooltip pass (MCBeaconScreen.cpp:109-110).
    const int32 Xm = MouseX - Left, Ym = MouseY - Top; // isHovering subtracts leftPos/topPos first (ACS:528-531)
    if (bRecipeError && Xm >= 64 && Xm < 94 && Ym >= 45 && Ym < 68) // isHovering(65,46,28,21): left-1=64, left+w+1=94, top-1=45, top+h+1=68 (ACS:532; SM:197)
    {
        // setTooltipForNextFrame(font, font.split(ERROR_TOOLTIP, 115), mouseX, mouseY) (SM:198) -> GG:1180-1190 with
        // DefaultTooltipPositioner.INSTANCE. ERROR_TOOLTIP = translatable("container.upgrade.error_tooltip") (SM:39),
        // en_us "Item can't be upgraded this way"; TOOLTIP_WIDTH 115 (SM:49).
        const FString TipText = MCLang(TEXT("container.upgrade.error_tooltip"));
        const TArray<FMCRichText> Lines = MCSplitText(L, TipText, 115); // font.split(ERROR_TOOLTIP, 115) (SM:198; F:149-151)
        int32 TW = 0, TH = -2; // w = max line width, h = sum(line heights) - 2 (GG:1245-1258); line height 10 (CTT:20-21)
        for (const FMCRichText& Line : Lines) { TW = FMath::Max(TW, L.WidthOf(Line)); TH += 10; }
        const int32 GuiW = GMCScr.LastGuiW, GuiH = GMCScr.LastGuiH; // guiWidth()/guiHeight() fed to the positioner (GG:1259; MCScreen.h:126)
        int32 PX = MouseX + 12, PY = MouseY - 12; // result = (x, y).add(12, -12) (DTP:14)
        if (PX + TW > GuiW) PX = FMath::Max(PX - 24 - TW, 4);       // right overflow (DTP:20-21)
        const int32 PaddedHeight = TH + 3;                          // paddedHeight = tooltipHeight + 3 (DTP:24)
        if (PY + PaddedHeight > GuiH) PY = GuiH - PaddedHeight;     // bottom overflow (DTP:25-26)
        // TooltipRenderUtil.extractTooltipBackground: background then frame at (x-12, y-12) stretched to (w+24, h+24)
        // (TRU:22-27; called at GG:1263); sprites are 100x100 regions (cf. MCBeaconScreen.cpp:145-146).
        L.SpriteRegion(TEXT("tooltip/background"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
        L.SpriteRegion(TEXT("tooltip/frame"), 100, 100, 0, 0, PX - 12, PY - 12, TW + 24, TH + 24);
        // Text lines at (x, localY), localY += line height (GG:1266-1269); colour -1 with shadow true (CTT:25-27).
        int32 LY = PY;
        for (const FMCRichText& Line : Lines) { L.String(Line, PX, LY, -1); LY += 10; }
    }
}

void FMCGrindstoneScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const
{
    (void)MouseX; (void)MouseY; (void)TickCount; (void)Partial; // GS.extractBackground (GS:19-27) reads no mouse, tick or partial state.
    // Screen.extractBackground (SC:446-459) in game draws fillGradient(0, 0, width, height, -1072689136, -804253680)
    // (SC:502-504) — needs screen size, caller-side (cf. MCAnvilScreen.cpp:13-14).
    // GS:21-22: xo = (width - imageWidth) / 2, yo = (height - imageHeight) / 2 — exactly leftPos/topPos (ACS:118-119).
    // GRINDSTONE_LOCATION blit at (xo, yo), u=v=0, imageWidth x imageHeight = 176x166 (GS ctor -> ACS defaults ACS:91-92),
    // 256x256 texture (GS:12,23).
    L.Texture(TEXT("textures/gui/container/grindstone.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    if ((bHasSlot0 || bHasSlot1) && !bHasResult) // GS:24: (slot(0).hasItem() || slot(1).hasItem()) && !slot(2).hasItem()
        L.Sprite(TEXT("container/grindstone/error"), Left + 92, Top + 31, 28, 21); // ERROR_SPRITE (GS:11), 28x21 at (xo+92, yo+31) (GS:25)
}

bool FMCCartographyTableScreen::IsLocked() const
{
    // CS:45-66: locked = mapData.locked (CS:50-51), or isScaling on a map that is not extendable or has scale >= 4 (CS:57-58);
    // both need mapId != null (CS:47) and mapData != null (CS:48-49).
    if (!bHasMapId || !bHasMapData) return false;
    return bMapDataLocked || (bIsScaling && (bMapNotExtendable || bMapScaleGe4));
}

void FMCCartographyTableScreen::GetMapPictures(TArray<FMCCartographyMapPic>& Out, int32 Left, int32 Top) const
{
    // extractResultingMap (CS:69-97) picks the layout; extractMap only emits a picture when id != null && data != null
    // (CS:102) with pose translate(x, y) then scale(s, s) (CS:103-105) — returned here, drawn by FMCCartographyTableScreen::Draw.
    if (!bHasMapId || !bHasMapData) return;
    if (bIsScaling && !IsLocked()) { Out.Add({ Left + 85, Top + 31, 0.226F }); }                                   // CS:80-82
    else if (bIsDuplication) { Out.Add({ Left + 86, Top + 16, 0.34F }); Out.Add({ Left + 70, Top + 32, 0.34F }); } // CS:83-88, two pictures
    else if (bIsLocking) { Out.Add({ Left + 71, Top + 17, 0.45F }); }                                              // CS:89-91
    else { Out.Add({ Left + 71, Top + 17, 0.45F }); }                                                              // CS:93-95
}

void FMCCartographyTableScreen::Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const
{
    (void)MouseX; (void)MouseY; (void)TickCount; (void)Partial; // CS.extractBackground (CS:34-67) reads no mouse, tick or partial state.
    // Screen.extractBackground (SC:446-459) in game draws fillGradient(0, 0, width, height, -1072689136, -804253680)
    // (SC:502-504) — needs screen size, caller-side (cf. MCAnvilScreen.cpp:13-14).
    // CS:36-38: BG_LOCATION blit at (xo, yo) = (leftPos, topPos), u=v=0, 176x166 (CS ctor -> ACS defaults ACS:91-92), 256x256.
    L.Texture(TEXT("textures/gui/container/cartography_table.png"), Left, Top, 0, 0, 176, 166, 256, 256);
    // CS:39-44: additional item flags (fields bIsDuplication/bIsScaling/bIsLocking) and mapId presence (bHasMapId).
    bool bLocked = false; // CS:45 locked = false; CS:47 mapId != null gate
    if (bHasMapId)
    {
        if (bHasMapData) // CS:48-49 mapData != null
        {
            if (bMapDataLocked) // CS:50 mapData.locked
            {
                bLocked = true; // CS:51
                if (bIsScaling || bIsLocking) // CS:52
                    L.Sprite(TEXT("container/cartography_table/error"), Left + 35, Top + 31, 28, 21); // ERROR_SPRITE (CS:20), 28x21 (CS:53)
            }
            if (bIsScaling && (bMapNotExtendable || bMapScaleGe4)) // CS:57: !map.is(ItemTags.EXTENDABLE_MAPS) || mapData.scale >= 4
            {
                bLocked = true; // CS:58
                L.Sprite(TEXT("container/cartography_table/error"), Left + 35, Top + 31, 28, 21); // CS:59 (same spot as CS:53; both can fire)
            }
        }
    }
    // extractResultingMap (CS:66, 69-97) with xo = leftPos, yo = topPos (CS:78-79); the map pictures themselves are
    // drawn at the end of this function via extractMap (CS:99-110) -> graphics.map(state) (GG:958-1007).
    if (bIsScaling && !bLocked) // CS:80
    {
        L.Sprite(TEXT("container/cartography_table/scaled_map"), Left + 67, Top + 13, 66, 66); // SCALED_MAP_SPRITE (CS:21,81), 66x66
    }
    else if (bIsDuplication) // CS:83
    {
        L.Sprite(TEXT("container/cartography_table/duplicated_map"), Left + 67 + 16, Top + 13, 50, 66); // CS:84 (DUPLICATED_MAP_SPRITE CS:22)
        // graphics.nextStratum() between the two sprites (CS:86): layer switch for the painter; FMCGuiList has no stratum op.
        L.Sprite(TEXT("container/cartography_table/duplicated_map"), Left + 67, Top + 13 + 16, 50, 66); // CS:87
    }
    else if (bIsLocking) // CS:89
    {
        L.Sprite(TEXT("container/cartography_table/map"), Left + 67, Top + 13, 66, 66); // MAP_SPRITE (CS:23,90), 66x66
    }
    else // CS:93-95
    {
        L.Sprite(TEXT("container/cartography_table/map"), Left + 67, Top + 13, 66, 66); // MAP_SPRITE (CS:94), 66x66
    }
    // extractMap (CS:99-110): mapId != null && mapData != null -> pose translate(x, y) scale(s, s), then
    // graphics.map(state) (GG:958-1007): 128x128 map texture blitted at (0,0) (GG:962), then per renderOnFrame
    // decoration (GG:965) an 8x8 sprite quad rotated rot*22.5° (GG:966-990) and, when named, the name text (GG:991-1005).
    TArray<FMCCartographyMapPic> Pics;
    GetMapPictures(Pics, Left, Top); // CS:69-97 layout, gate CS:102 (id != null && data != null)
    if (bHasMapId && MapId >= 0 && bHasMapData)
    {
        const FMCMap* Map = MCMap_Find(MapId); // CS:48-49 MapItem.getSavedData(mapId, level) != null
        if (Map)
        {
            // Bake the renderOnFrame decorations into a 128x128 picture keyed by map id; re-bake when a packet bumps Revision.
            static int32 GMCartoBakedId = -1; static int32 GMCartoBakedRev = -1;
            if (MapId != GMCartoBakedId || Map->Revision != GMCartoBakedRev)
            {
                TArray<FColor> Px; MCMap_Pixels(*Map, Px); // 128x128 row-major, index x + y*128 (MCMapStore.h:24,42)
                // One png per decoration type under map/decorations/ — same key as the world/hand port (MCHand.cpp:239-240).
                static TMap<FString, TPair<int32, TArray<uint8>>> GMCartoDecoSprites; // Key = width, Value = BGRA pixels
                for (const FMCMapDecoration& D : Map->Decorations)
                {
                    if (!D.bRenderOnFrame) continue; // GG:965 (the GUI gate, not MapRenderer's world showOnlyFrame)
                    TPair<int32, TArray<uint8>>* Spr = GMCartoDecoSprites.Find(D.Sprite);
                    if (!Spr)
                    {
                        TArray<uint8> Png, BGRA; int32 SW = 0, SH = 0;
                        if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/map/decorations") / D.Sprite + TEXT(".png"))) || !MCDecodePngToBGRA(Png, SW, SH, BGRA)) continue; // GG:972 atlasSprite != null
                        Spr = &GMCartoDecoSprites.Add(D.Sprite, { SW, MoveTemp(BGRA) });
                    }
                    const int32 SW = Spr->Key, SH = Spr->Value.Num() / (SW * 4);
                    const double Cx = D.X / 2.0 + 64.0, Cy = D.Y / 2.0 + 64.0;                   // GG:967 translate(x/2+64, y/2+64)
                    const float Ra = UE_DOUBLE_PI / 180.0F * D.Rot * 360.0F / 16.0F;              // GG:968 rotate(rot*360/16 degrees)
                    const float Cs = FMath::Cos(Ra), Sn = FMath::Sin(Ra);
                    for (int32 sv = 0; sv < SH; ++sv)
                        for (int32 su = 0; su < SW; ++su)
                        {
                            const uint8* S4 = Spr->Value.GetData() + (sv * SW + su) * 4; // full sprite rect u0..u1/v0..v1 (GG:982-985)
                            // GG:969-970: scale(4,4) then translate(-0.125, 0.125): unit quad -> (4u-0.5, 4v+0.5).
                            const float Xl = 4.0F * ((su + 0.5F) / SW) - 0.5F, Yl = 4.0F * ((sv + 0.5F) / SH) + 0.5F;
                            const int32 Tx = (int32)FMath::FloorToFloat(Cx + Cs * Xl - Sn * Yl + 0.5F), Ty = (int32)FMath::FloorToFloat(Cy + Sn * Xl + Cs * Yl + 0.5F);
                            if (Tx < 0 || Tx >= 128 || Ty < 0 || Ty >= 128) continue;
                            const float A = S4[3] / 255.0F; // alpha blend the sprite onto the map pixels
                            FColor& Dst = Px[Ty * 128 + Tx]; // index x + y*128 (MCMapStore.h:24)
                            Dst.B = (uint8)(Dst.B * (1.0F - A) + S4[0] * A); Dst.G = (uint8)(Dst.G * (1.0F - A) + S4[1] * A); Dst.R = (uint8)(Dst.R * (1.0F - A) + S4[2] * A); Dst.A = 255;
                        }
                }
                MCGui_SetPicture(FString::Printf(TEXT("mccartomap_%d"), MapId), 128, 128, Px); // MCGuiDraw.h:13; re-calling updates the texture in place (MCGuiDraw.cpp:484-489)
                GMCartoBakedId = MapId; GMCartoBakedRev = Map->Revision;
            }
            const FString PicName = FString::Printf(TEXT("mccartomap_%d"), MapId);
            for (const FMCCartographyMapPic& Pic : Pics)
                {
                if (bIsDuplication && !(bIsScaling && !bLocked) && &Pic == &Pics[1]) L.Sprite(TEXT("container/cartography_table/duplicated_map"), Left + 67, Top + 13 + 16, 50, 66); // CS:87, over the first picture
                L.Texture(PicName, Pic.X, Pic.Y, 0, 0, 128.0 * Pic.Scale, 128.0 * Pic.Scale, 128, 128); FMCGuiOp& O = L.Ops.Last(); O.UW = O.VH = 128; // GG:962 the whole 128x128, pose-scaled by s (CS:103-105)
            }
            // Name text (GG:991-1005): scale = clamp(25/font.width, 0, 6/9) (GG:993-994), pose translate(cx - width*scale/2,
            // cy + 4) scale(scale) (GG:996-997), text at (0,0) colour -1, dropShadow false (GG:998-1003).
            for (const FMCCartographyMapPic& Pic : Pics)
            {
                L.OX = Pic.X; L.OY = Pic.Y; L.Scale = Pic.Scale; L.ScaleY = 0; // the extractMap pose (CS:103-105)
                for (const FMCMapDecoration& D : Map->Decorations)
                {
                    if (!D.bRenderOnFrame || !D.bHasName) continue; // GG:965, GG:991
                    const FMCRichText T = MCHud_Text(D.Name); // decoration.name component -> runs (MCHud.h:126)
                    const double Wd = L.WidthOf(T);              // font.width(name) (GG:993)
                    const float Sc = Wd > 0.0 ? FMath::Clamp(25.0F / (float)Wd, 0.0F, 6.0F / 9.0F) : 6.0F / 9.0F; // GG:994, width 0 -> 25/0 = +inf clamps
                    L.String(T, D.X / 2.0 + 64.0 - Wd * Sc / 2.0, D.Y / 2.0 + 64.0 + 4.0, -1, false); // GG:996, GG:1001
                }
            }
            L.Restore(); // GG:1004 popMatrix
        }
    }
    if (bIsLocking && !(bIsScaling && !bLocked) && !bIsDuplication) L.Sprite(TEXT("container/cartography_table/locked"), Left + 118, Top + 60, 10, 14); // LOCKED_SPRITE after the picture (CS:92)
}