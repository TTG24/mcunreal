// DisconnectedScreen.java: title + reason widgets over a vertical LinearLayout, centred in the screen (DS:21,44-66,70-72); ConnectScreen status text and cancel button.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCWidgets.h"
#include "Gui/MCTooltip.h"

// Resolved DisconnectedScreen layout (DisconnectedScreen.init + repositionElements): vertical LinearLayout, padding 10 cells for
// title/reason (DS:44-46), padding 2 for the button (DS:47), button width 200 height 20 (DS:58-60), whole layout centred in the screen rectangle (DS:71; FrameLayout.centerInRectangle FL:94-95).
struct FMCDisconnectLayout
{
	int32 LX = 0, LY = 0;                 // layout top-left after centring
	int32 TitleX = 0, TitleY = 0;         // StringWidget, width = font.width(title), height 9 (SW:15)
	int32 ReasonX = 0, ReasonY = 0, ReasonW = 0; // MultiLineTextWidget, maxWidth GuiW - 50, centred (DS:46)
	TArray<FMCRichText> ReasonLines;          // reason split at width - 50 (DS:46; MultiLineLabel.java:75)
	TArray<FMCButton> Extras;              // report buttons between reason and back, width 200 (DS:48-55)
	FMCButton Back;                       // gui.toMenu button, width 200 (DS:14,58)
};

struct FMCDisconnectScreen
{
	FMCRichText Title, Reason; // title and reason components passed to the ctor (DisconnectedScreen.java:23,35-40)
	FString BackKey = TEXT("gui.toMenu"); // buttonText ctor arg (DS:20,27,32 TO_SERVER_LIST); gui.toTitle is the !allowsMultiplayer variant (DS:15,60)
	bool bBackToServerList = false; // Q458: serverData != null at the disconnect -> the back button lands on JoinMultiplayerScreen(title) (CCPLI.java:378-380); own world -> TitleScreen (:379)
	bool bLeaving = false;          // Q458: disconnectFromWorld is running, the leave screen (Minecraft.java:2219-2223) is the open screen
	bool bLeavingLocal = false;     // Q458: isLocalServer (:2213) — own bundled world shows the GenericMessageScreen menu.savingLevel (:2236), a remote server the ProgressScreen (:2244)
	int32 LeaveFrames = 0;          // Q458: frames drawn since the leave began; the target screen comes after at least one
	FString BugReportLink; // details.bugReportLink() (DisconnectionDetails.java:8); present -> gui.report_to_server button (DS:48-52)
	FString ReportDir;     // details.report() parent path (DisconnectionDetails.java:8); present -> gui.open_report_dir button (DS:53-55)
	double ReconfigSince = -1; // >= 0: this is the ServerReconfigScreen, open since that time in ms (title and a Disconnect button that works after 600 ticks; Escape does nothing)
	mutable FMCDisconnectLayout Cache; // last layout from Draw, so Click can hit-test the button without the screen size
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs) const;
	bool Click(double Mx, double My) const; // true when the back button (DS:58) was hit; the caller sets the parent/title screen (DS:58-60)
	int32 ClickId(double Mx, double My) const; // 0 back, 1 report-to-server, 2 open report dir, -1 none (DS:48-58 button order)
};

// ConnectScreen cancel button: CommonComponents.GUI_CANCEL, bounds (width/2 - 100, height/4 + 120 + 12, 200, 20) (ConnectScreen.java:219,233).
inline FMCButton MCConnect_CancelButton(int32 GuiW, int32 GuiH)
{
	FMCButton B;
	B.X = GuiW / 2 - 100; B.Y = GuiH / 4 + 120 + 12; B.W = 200; B.H = 20;
	B.Text = MCPlainText(MCLang(TEXT("gui.cancel")));
	return B;
}

// ConnectScreen: status text centred at (width/2, height/2 - 50) colour -1 (ConnectScreen.java:245) plus the cancel button;
// StatusKey is the translatable status ("connect.connecting" CS:47, "connect.transferring" CS:79, or LevelLoadingScreen's "multiplayer.downloadingTerrain" LLS:27, which sits at the same centred spot, LLS:106,109).
void MCConnect_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, const FString& StatusKey, double NowMs);