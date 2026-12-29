// MCOptimizeWorldScreen.h — Q225: OptimizeWorldScreen.java (CL/gui/screens/worldselection). Pure drawing page over a
// state struct the caller fills from the WorldUpgrader (getStatus/getConverted/getSkipped/getTotalChunks/levels/
// dimensionProgress/getTotalProgress, WorldUpgrader.java:180-206); no world file touched here.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"

// One upgrader dimension: levels() entry + dimensionProgress(dimension) (WorldUpgrader.java:180-186). Id is the
// ResourceKey<Level> identifier, e.g. "minecraft:overworld" (Level.java:95-97).
struct FMCOptimizeDimension
{
	FString Id;
	float Progress = 0.0f;
};

// Everything extractRenderState (OptimizeWorldScreen.java:136-163) reads from the upgrader, filled by the caller.
struct FMCOptimizeWorldState
{
	FMCRichText Title;              // super(Component.translatable("optimizeWorld.title", levelName)) (OptimizeWorldScreen.java:98)
	FMCRichText Status;             // upgrader.getStatus() (:143; WorldUpgrader.java:204-206)
	int32 TotalChunks = 0;          // upgrader.getTotalChunks() (:144; WorldUpgrader.java:192-194)
	int32 Converted = 0;            // upgrader.getConverted() (:146; WorldUpgrader.java:196-198)
	int32 Skipped = 0;              // upgrader.getSkipped() (:147; WorldUpgrader.java:200-202)
	float TotalProgress = 0.0f;     // upgrader.getTotalProgress() (:159; WorldUpgrader.java:188-190)
	TArray<FMCOptimizeDimension> Dimensions; // upgrader.levels() + dimensionProgress (:151-152), in levels() order
};

// OptimizeWorldScreen: title, status line, black-bordered progress bar split into coloured per-dimension parts,
// converted/skipped/total counters, counter and percentage lines, and the cancel button (init :104-110,
// extractRenderState :136-163). shouldCloseOnEsc is false (:120-122), so escape never closes the page.
struct FMCOptimizeWorldScreen
{
	int32 GuiW = 0, GuiH = 0;
	FMCOptimizeWorldState State;    // filled by the caller each frame from the WorldUpgrader
	FMCRichText CancelText;         // CommonComponents.GUI_CANCEL = translatable("gui.cancel") (:106; CommonComponents.java:11)
	FMCButton CancelButton;         // bounds(width / 2 - 100, height / 4 + 150, 200, 20) (:109)
	TFunction<void(bool)> OnCancel; // :107-108

	void Open(int32 W, int32 H);    // size + default cancel label gui.cancel (:106); keeps OnCancel
	void Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs) const;
	bool Click(int32 Mx, int32 My); // mouseClicked over the cancel button (AbstractWidget.java:122-125)
};