// MCMachineScreens.h — Q40: container screens (c264/net/minecraft/client/gui/screens/inventory/: CrafterScreen.java,
// HopperScreen.java, DispenserScreen.java, ShulkerBoxScreen.java, AbstractFurnaceScreen.java + Furnace/BlastFurnace/SmokerScreen,
// BrewingStandScreen.java; menus m264/net/minecraft/world/inventory/). Cites in MCMachineScreens.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCDispenserScreen
{
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // DispenserScreen.extractBackground
};

struct FMCShulkerBoxScreen
{
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // ShulkerBoxScreen.extractBackground
};

struct FMCHopperScreen
{
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // HopperScreen.extractBackground
};

struct FMCCrafterScreen
{
    TArray<int32> Data; // menu.containerData: 0-8 slot states (1 = disabled), 9 powered flag (CrafterMenu.java:52,63,67)
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // CrafterScreen.extractBackground + extractRedstone + disabled slot widgets
};

struct FMCBrewingStandScreen
{
    int32 Fuel = 0;            // menu.getFuel() = brewingStandData.get(1) (BrewingStandMenu.java:118-120)
    int32 TotalFuel = 0;       // menu.getTotalFuel() = brewingStandData.get(3) (BrewingStandMenu.java:122-124)
    int32 BrewingTicks = 0;    // menu.getBrewingTicks() = brewingStandData.get(0) (BrewingStandMenu.java:126-128)
    int32 TotalBrewingTicks = 0; // menu.getTotalBrewingTicks() = brewingStandData.get(2) (BrewingStandMenu.java:130-132)
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // BrewingStandScreen.extractBackground
};

struct FMCAbstractFurnaceScreen
{
    FString Texture;    // constructor texture identifier: container/furnace.png, container/blast_furnace.png or container/smoker.png (FurnaceScreen.java:16 etc.)
    FString LitSprite;  // constructor litProgressSprite: container/furnace/lit_progress, container/blast_furnace/lit_progress or container/smoker/lit_progress (FurnaceScreen.java:14 etc.)
    FString BurnSprite; // constructor burnProgressSprite: container/furnace/burn_progress, container/blast_furnace/burn_progress or container/smoker/burn_progress (FurnaceScreen.java:15 etc.)
    int32 DataLitTicks = 0;     // menu data.get(0), > 0 means lit (AbstractFurnaceMenu.java:155-162,164-166)
    int32 DataLitDuration = 0;  // menu data.get(1), 0 treated as 200 (AbstractFurnaceMenu.java:155-162)
    int32 DataBurnCurrent = 0;  // menu data.get(2) (AbstractFurnaceMenu.java:149-153)
    int32 DataBurnTotal = 0;    // menu data.get(3) (AbstractFurnaceMenu.java:149-153)
    void Draw(FMCGuiList& L, int32 Left, int32 Top) const; // AbstractFurnaceScreen.extractBackground
};