// MCSmallScreens.h — Q39: smithing, grindstone and cartography table container screens. Sources (c264/net/minecraft/client/gui/screens/inventory/):
// SmithingScreen.java (SM), CyclingSlotBackground.java (CSB), ItemCombinerScreen.java (ICS), GrindstoneScreen.java (GS),
// CartographyTableScreen.java (CS); AbstractContainerScreen.java (ACS), SmithingMenu.java (SMN, m264/world/inventory/). Cites in MCSmallScreens.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// CyclingSlotBackground: the cycling empty-slot icon behind a smithing input slot (CSB:11-58). The tick state
// (Icons/Ticks/IconIndex) is advanced once per container tick by AdvanceIcons (SM:110-117); Draw reads it.
struct FMCCyclingSlotBackground
{
    int32 SlotIndex = 0;   // ctor arg (CSB:15,20-22): template 0, base 1, additional 2 (SM:59-61); Draw takes the offsets directly
    TArray<FString> Icons; // icon sprite ids, empty = nothing drawn (CSB:16,37)
    int32 Ticks = 0;       // Java field `tick` (CSB:17), incremented by AdvanceIcons (CSB:30)
    int32 IconIndex = 0;   // current icon in Icons (CSB:18)

    void AdvanceIcons(const TArray<FString>& NewIcons); // CSB:24-33
    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 SlotX, int32 SlotY, bool bSlotHasItem, float Partial) const; // CSB:35-53
};

// Smithing armour stand preview (SM:62,68-72): the graphics.entity state (SM:136-140) plus the equipment of
// updateArmorStandPreview (SM:150-187). Drawn by the MC_SCR_SMITHING block of MCScreenWidget.cpp (Q211).
struct FMCArmorStandPreview
{
    bool bShowBasePlate = false; // showBasePlate (SM:69); entityType = EntityTypes.ARMOR_STAND (SM:68)
    bool bShowArms = true;       // showArms (SM:70)
    float XRot = 25.0F;          // xRot (SM:71)
    float BodyRot = 210.0F;      // bodyRot (SM:72)
    FVector Translation = FVector(0.0, 1.0, 0.0); // ARMOR_STAND_TRANSLATION (SM:52,140)
    // ARMOR_STAND_ANGLE = Quaternionf().rotationXYZ(0.43633232F, 0.0F, PI) (SM:53,140): 25 deg about X applied first,
    // then 180 deg about Z. JOML rotationXYZ gives q = qz*qy*qx (X first); UE A*B applies B first, so qz*qx.
    // 0.43633232 rad = 25 deg, PI rad = 180 deg (SM:51,53); FQuat(axis, angle) takes radians.
    FQuat Angle = FQuat(FVector(0.0, 0.0, 1.0), FMath::DegreesToRadians(180.0F)) * FQuat(FVector(1.0, 0.0, 0.0), FMath::DegreesToRadians(25.0F));
    float Scale = 25.0F; // graphics.entity(..., 25.0F, ...) (SM:140); ARMOR_STAND_SCALE (SM:54)
    int32 X0 = 0, Y0 = 0, X1 = 0, Y1 = 0; // entity rect in screen coords, filled by GetArmorStandPreview (SM:136-139)
    int32 ItemId = -1;  // the slot 3 stack handed to updateArmorStandPreview (SM:77,146,158); -1 = ItemStack.EMPTY
    int32 EquipIdx = 1; // Rec.Equip index of the piece: 1 left hand (SM:181), 5 head, 4 chest, 3 legs, 2 feet (SM:163-178)

    void UpdateFromItem(int32 NewItemId); // updateArmorStandPreview (SM:150-187): clears the pieces, then the slot 3 stack
};

struct FMCSmithingScreen
{
    bool bRecipeError = false;   // menu.hasRecipeError() (SM:191,202-204; data slot SMN:50)
    bool bSlot0HasItem = false;  // slot.hasItem() gate for the template icon (CSB:37); slot 0 = template (SMN:58)
    bool bSlot1HasItem = false;  // slot 1 = base input (SMN:59)
    bool bSlot2HasItem = false;  // slot 2 = addition input (SMN:60)
    FMCCyclingSlotBackground TemplateIcon;   // SM:59, slotIndex 0, icons EMPTY_SLOT_SMITHING_TEMPLATES (SM:34-42)
    FMCCyclingSlotBackground BaseIcon;       // SM:60, slotIndex 1, icons from the template item (SM:115)
    FMCCyclingSlotBackground AdditionalIcon; // SM:61, slotIndex 2, icons from the template item (SM:116)
    int32 TitleLabelX = 44;      // titleLabelX (SM:43,66); labels are caller-side widgets (cf. MCAnvilScreen.cpp:24-26)
    int32 TitleLabelY = 15;      // titleLabelY (SM:44,67)
    FMCArmorStandPreview Preview; // armorStandPreview (SM:68-77): the piece it wears follows result slot 3

    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const;
    void ContainerTick(const TArray<FString>& BaseEmptyIcons, const TArray<FString>& AdditionEmptyIcons); // SM:110-117
    FMCArmorStandPreview GetArmorStandPreview(int32 Left, int32 Top) const; // SM:136-140 rect, SM:52-56,68-72 pose
};

struct FMCGrindstoneScreen
{
    bool bHasSlot0 = false;  // menu.getSlot(0).hasItem() (GS:24)
    bool bHasSlot1 = false;  // menu.getSlot(1).hasItem() (GS:24)
    bool bHasResult = false; // menu.getSlot(2).hasItem() (GS:24)
    int32 TitleLabelX = 8;   // ACS default titleLabelX (ACS:102); labels are caller-side widgets
    int32 TitleLabelY = 6;   // ACS default titleLabelY (ACS:103)

    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const;
};

// Map picture of extractMap: pose translate(x, y) then scale(s, s), graphics.map(state) (CS:103-107);
// returned by GetMapPictures and drawn by FMCCartographyTableScreen::Draw (GG:958-1006).
struct FMCCartographyMapPic { int32 X = 0, Y = 0; float Scale = 0.0F; };

struct FMCCartographyTableScreen
{
    bool bIsDuplication = false;    // additionalItem.is(Items.MAP) (CS:40), additional item from slot 1 (CS:39)
    bool bIsScaling = false;        // additionalItem.is(Items.PAPER) (CS:41)
    bool bIsLocking = false;        // additionalItem.is(Items.GLASS_PANE) (CS:42)
    bool bHasMapId = false;         // slot 0 map carries DataComponents.MAP_ID (CS:43-44)
    int32 MapId = -1;               // map_id component value (CS:43-44 getOrDefault(MAP_ID, null) -> slot Ext.MapId)
    bool bHasMapData = false;       // MapItem.getSavedData(mapId, level) != null (CS:48-49)
    bool bMapDataLocked = false;    // mapData.locked (CS:50)
    bool bMapNotExtendable = false; // !map.is(ItemTags.EXTENDABLE_MAPS) (CS:57)
    bool bMapScaleGe4 = false;      // mapData.scale >= 4 (CS:57)
    int32 TitleLabelX = 8;          // ACS default (ACS:102)
    int32 TitleLabelY = 4;          // ACS default 6 (ACS:103) minus 2 (CS:30)

    void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, int32 TickCount, float Partial) const;
    bool IsLocked() const; // locked flag (CS:45-66) fed to extractResultingMap (CS:66,80)
    void GetMapPictures(TArray<FMCCartographyMapPic>& Out, int32 Left, int32 Top) const; // CS:69-97, gate CS:102
};