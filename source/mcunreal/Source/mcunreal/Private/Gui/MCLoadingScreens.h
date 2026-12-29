// LevelLoadingScreen.java, ProgressScreen.java, GenericMessageScreen.java as structs with Draw and Click. ConnectScreen's drawing and
// texts already exist: MCConnect_Draw / MCConnect_CancelButton (Gui/MCDisconnectScreen.h:29-39, MCDisconnectScreen.cpp:52-57).
#pragma once

#include "HAL/PlatformTime.h"
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCTooltip.h" // MCLang, used by FMCProgressScreen::Start

// LevelLoadingScreen.Reason (LLS:193-197), in declaration order.
enum EMCLoadingReason : uint8 { MCLoadingOther = 0, MCLoadingNetherPortal, MCLoadingEndPortal };

// ChunkLoadStatusView (ChunkLoadStatusView.java:9-15): radius() plus get(x, z) per cell. Status[x * Diameter + z] holds the
// ChunkStatus id (registration order ChunkStatus.java:24-34), -1 stands for a null get() (MinecraftServer.java:388-390), which
// COLORS.getInt maps to the default 0 (LLS:37).
struct FMCChunkStatusView
{
	int32 Radius = 0;
	int32 Diameter = 1; // radius * 2 + 1 (LLS:130)
	TArray<int32> Status;
};

// COLORS (LLS:36-49) keyed by ChunkStatus id, defaultReturnValue(0) (LLS:37); ARGB.opaque = color | 0xFF000000 (ARGB.java:276-278),
// so the result is negative when opaque — never test it with >= 0.
inline int32 MCLoading_StatusColor(const int32 StatusId)
{
	static const int32 Colors[11] = { 5526612, 10066329, 6250897, 8434258, 2254370, 3159410, 2213376, 13421772, 16769184, 15884384, 16777215 }; // EMPTY..FULL (LLS:38-48)
	const int32 Rgb = StatusId >= 0 && StatusId < 11 ? Colors[StatusId] : 0; // getInt default 0 for unknown/null (LLS:37)
	return Rgb | (int32)0xFF000000;
}

// LevelLoadingScreen (LLS:26-198). Draw = extractRenderState (:89-113), DrawBackground = extractBackground (:150-167).
// The end portal effect itself (the END_PORTAL pipeline fill, GuiPipeline.java:26) is given out as bEndPortalEffect: the caller
// sets it when Reason is MCLoadingEndPortal and the painter applies the swirl; the gui painter has no end-portal pipeline
// (precedent MCWinScreen.cpp:172-175).
struct FMCLevelLoadingScreen
{
	EMCLoadingReason Reason = MCLoadingOther;
	float SmoothedProgress = 0;                                             // smoothedProgress (:32)
	bool bHasStatusView = false;                                            // loadTracker.statusView() != null (:99-107)
	FMCChunkStatusView StatusView;
	bool bHasProgress = false;                                              // loadTracker.hasProgress() = serverStage != null (LLT:89-91)
	bool bEndPortalEffect = false;                                          // set by the caller when Reason is MCLoadingEndPortal (:155)

	// tick (:80-86): smoothedProgress = smoothedProgress + (serverProgress - smoothedProgress) * 0.2F; the close check itself is
	// MCLevelLoad_IsLevelReady below (:83-85 calls onClose when it holds).
	// Called every frame: runs the game ticks (20 per second) that went by since the last call.
	double LastTickTime = 0;
	void Tick(const float ServerProgress)
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - LastTickTime > 0.5) LastTickTime = Now - 0.05;
		for (; Now - LastTickTime >= 0.05; LastTickTime += 0.05) SmoothedProgress = SmoothedProgress + (ServerProgress - SmoothedProgress) * 0.2F;
	}

	void DrawBackground(FMCGuiList& L, int32 GuiW, int32 GuiH) const;
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) const;
	bool Click(double Mx, double My) const { return false; } // no widgets on this screen (LLS:89-113 draws text and fills only)
};

// Q460: the own-world boot's LevelLoadingScreen, living in MCMainMenu.cpp and shared by the ServerStarting and Joining paints —
// Java sets the screen once in doWorldLoad (Minecraft.java:2156-2157) and the same object stays up until the player spawns.
extern FMCLevelLoadingScreen GMCBootLoadingScreen;
extern float GMCBootProgressTarget; // serverProgress stand-in: last "Preparing spawn area: N%" line / 100 (LoggingLevelLoadListener.java:62-63)
extern bool GMCBootOwnWorld;        // true while the own-world boot owns the page (set by MCMenu_StartSingleplayer, MCMainMenu.cpp)

// extractChunksForRendering (LLS:120-147) at the call site's size 2, margin 0, showCenter false (:103).
void MCLoading_DrawChunks(FMCGuiList& L, int32 XCenter, int32 YCenter, const FMCChunkStatusView& View);

// LevelLoadTracker close condition as one pure function: isLevelReady (LLT:52-54) = clientState is ClientLevelReady(readyAt) and
// Util.getMillis() >= readyAt + closeDelayMs. closeDelayMs defaults to LEVEL_LOAD_CLOSE_DELAY_MS = 500 (LLT:23, 30-36).
// bClientLevelReady is the tick result: WaitingForPlayerChunk.isReady (LLT:119-127, timeout or sections ready) ->
// ClientLevelReady(Util.getMillis()) (LLT:115-117); the states themselves are WaitingForServer -> WaitingForPlayerChunk on
// loadingPacketsReceived (LLT:130-135).
inline bool MCLevelLoad_IsLevelReady(const bool bClientLevelReady, const int64 ReadyAtMs, const int64 CloseDelayMs, const int64 NowMs)
{
	return bClientLevelReady && NowMs >= ReadyAtMs + CloseDelayMs;
}

// ProgressScreen (PS:9-70). Header/stage are the nullable components (:10-11); null is bHasHeader/bHasStage false.
struct FMCProgressScreen
{
	FMCRichText Header, Stage;
	bool bHasHeader = false, bHasStage = false;
	int32 Progress = 0;                          // progressStagePercentage (PS:45-47)
	bool bStop = false;                          // stop() (PS:49-51)
	bool bClearScreenAfterStop = false;          // ctor arg (PS:16-19)

	// progressStart (PS:35-38): header = string, stage = "menu.working"; progressStage (PS:40-43) resets the percentage to 0.
	void Start(const FMCRichText& InHeader) { bHasHeader = true; Header = InHeader; bHasStage = true; Stage = MCPlainText(MCLang(TEXT("menu.working"))); Progress = 0; }
	void Stage_(const FMCRichText& InStage) { bHasStage = true; Stage = InStage; Progress = 0; } // progressStage (PS:40-43)
	void Percent(const int32 P) { Progress = P; }                                              // progressStagePercentage (PS:45-47)
	void Stop() { bStop = true; }                                                              // stop (PS:49-51)

	// extractRenderState (PS:54-69). When stopped nothing is drawn; the caller clears the screen when bClearScreenAfterStop (PS:55-58).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, bool bInWorld) const; // bInWorld = minecraft.level != null (Screen.extractBackground)
	bool Click(double Mx, double My) const { return false; } // no widgets (PS:54-69 draws centered text only)
};

// GenericMessageScreen (GMS:8-44): the title in a FocusableTextWidget (padding 12, GMS:17, FTW:16) centred in the screen.
struct FMCGenericMessageScreen
{
	FMCRichText Title; // ctor title (GMS:11-13)

	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH) const;
	bool Click(double Mx, double My) const { return false; } // the widget consumes clicks only through clickable component events (FTW:150-160), none state here
};

