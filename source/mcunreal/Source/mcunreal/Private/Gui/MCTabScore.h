// MCTabScore.h — Q43: score column of the player list, which MCTabList.cpp leaves out.
// Source: c264 client/gui/components/PlayerTabOverlay.java (PT): extractTablistScore (:270-284), extractTablistHearts (:286-336),
// HealthState (:351-385), maxScoreWidth (:118, :140) and widthForScore (:161-170).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// PlayerTabOverlay.HealthState (:351-385): per-player health state in the healthStates map (:65), keyed by profile UUID.
struct FMCTabHealth
{
	int32 LastValue = 0;       // :355 (Java int)
	int32 DisplayedValue = 0;  // :356
	int32 LastUpdateTick = 0;  // :357 (Java long; gui ticks are int, Hud.java:1233)
	int32 BlinkUntilTick = 0;  // :358 (Java long)

	// HealthState(value) (:360-364): displayedValue = lastValue = value.
	void Init(int32 Value) { DisplayedValue = Value; LastValue = Value; }

	// update(value, tick) (:365-376).
	void Update(int32 Value, int32 Tick)
	{
		if (Value != LastValue) // :366
		{
			const int32 BlinkDuration = Value < LastValue ? 20 : 10; // :367 DECREASE_BLINK_DURATION (:353) : INCREASE_BLINK_DURATION (:354)
			BlinkUntilTick = Tick + BlinkDuration; // :368
			LastValue = Value; // :369
			LastUpdateTick = Tick; // :370
		}
		if (Tick - LastUpdateTick > 20) DisplayedValue = Value; // :373-375, DISPLAY_UPDATE_DELAY (:352)
	}

	// isBlinking(tick) (:382-384); blinkUntilTick > tick makes the difference positive, so % behaves as Java's long %.
	bool IsBlinking(int32 Tick) const { return BlinkUntilTick > Tick && (BlinkUntilTick - Tick) % 6 >= 3; } // :383
};

// extractContents score widths: spacerWidth = font.width(" ") (:116) and each player's font.width(formattedScore) (:137)
// feed maxScoreWidth (:140, non-HEARTS only), widthForScore (:161-170) is 90 for HEARTS, else maxScoreWidth, else 0 with no objective.
void MCTabScore_Width(bool bHasObjective, bool bRenderTypeHearts, int32 SpacerWidth, const TArray<int32>& PlayerScoreWidths, int32& OutMaxScoreWidth, int32& OutWidthForScore);

// extractTablistScore (:270-284) + extractTablistHearts (:286-336) for one row, called from extractContents (:227-233)
// when displayObjective != null, gameMode != SPECTATOR and right - left > 5. Left/Right = xo + maxNameWidth + 1 and left + widthForScore (:228-229).
// HealthStates = the overlay's healthStates map (:65), PlayerId = profile.id() (:231), GuiTicks = hud.getGuiTicks() (Hud.java:1233).
void MCTabScore_Draw(FMCGuiList& L, int32 Yo, int32 Left, int32 Right, int32 Score, const FMCRichText& FormattedScore, bool bHasFormattedScore, int32 ScoreWidth, bool bRenderTypeHearts, const FGuid& PlayerId, TMap<FGuid, FMCTabHealth>& HealthStates, int32 GuiTicks);