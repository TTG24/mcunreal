// MCPauseScreen.h — the Escape pause menu: CL/gui/screens/PauseScreen.java (26.4), server game.
// GridLayout worked out to numbers (createPauseMenu PS:99-175): 2 columns (PS:49), cell padding left4 top4 right4 bottom0 (PS:101; LayoutSettings.java:88-90).
//   Rows (heights include the cell padding, GridLayout.java:38-52): row0 ReturnToGame 204x20 paddingTop 50 (PS:103-106) -> 70 high;
//   row1 Advancements + Stats 98x20 (PS:107-108,248) -> 24; row2 icon row 4x 20x20 spacing 4 = 92 wide, centred (PS:109-147) -> 24;
//   row3 Options + WorldOptions 98x20 (PS:152-153) -> 24;
//   row4 Disconnect 204x20 (PS:156-171; RowHelper wraps index 7 to row 4, GridLayout.java:209-219).
//   Columns 106 each (Divisor(204+8, 2), GridLayout.java:46-51), grid 212x166 (GridLayout.java:87-88), aligned (0.5, 0.25) in the screen (PS:173).
//   Title StringWidget at (width/2 - textWidth/2, 40) (PS:96), drawn last (added after createPauseMenu, PS:90-97).
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCFocusNav.h" // Q384: keyboard focus navigation (Screen.java:144-165, ContainerEventHandler.java:148-273)

// Click result; None = no button hit. Button order = addRenderableWidget order (PS:90-97,174).
enum class EMCPauseAction : uint8 { None, ReturnToGame, Advancements, Stats, SendFeedback, ReportBugs, Options, PlayerReporting, Disconnect, Friends, WorldOptions };

struct FMCPauseScreen
{
	FMCButton ReturnToGame, Advancements, Stats, Options, WorldOptions, Disconnect; // 204/98/98/98/98/204 wide, 20 high (PS:106,248,158)
	FMCButton Friends, PlayerReporting, ReportBugs, Feedback;                  // 20x20 icon row (PS:121,132,143); Id carries the action
	// Q384: keyboard focus nav. Nav.Items is refilled by Layout in add order (the custom-options button sits at index 7
	// when visible, PS:149-150); bKeyboardNav = the last input was a key, so the focused button draws highlighted
	// like mouse-over (AbstractWidget.java:223-230 isHighlighted); Click clears it.
	FMCFocusNav Nav;
	bool bKeyboardNav = false;
	void Layout(int32 GuiW, int32 GuiH);
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs, TFunctionRef<FString(const FString&)> Lang);
	int32 Click(double Mx, double My); // returns (int32)EMCPauseAction; Q384: no longer const, the clicked widget takes the focus (CEH:47-52)
};