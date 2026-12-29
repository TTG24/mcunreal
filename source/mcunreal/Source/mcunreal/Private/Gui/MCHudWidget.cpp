#include "Gui/MCHudWidget.h"
#include "Render/MCUpscale.h"
#include "Net/MCProtocol.h"
#include "Gui/MCServerDebug.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCChat.h"
#include "Gui/MCDebugOptionsScreen.h" // GMCDebugEntries
#include "Gui/MCDebugText.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCScreen.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"
#include "Gui/MCHudState.h"
#include "Gui/MCMainMenu.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "Misc/EngineVersion.h" // Q268: FEngineVersion::Current for the F3 Java line
#include "Net/MCConnection.h"
#include "Net/MCRecipeBook.h" // Q339: FMCRecipeBook::TakeToasts drains the recipe-unlock toasts into GMCHud.Toasts
#include "Player/MCOptions.h" // GMCOptions.Get(TEXT("reducedDebugInfo"))
#include "Player/MCPhysics.h"
#include "RHI.h"
#include "UnrealClient.h"
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"
#include "mcunreal.h"
#include "Net/MCServerPacks.h" // GMCServerPacks.ServerKey
#include "Sound/MCSoundLoops.h" // MCSound_Connection

namespace
{
	TAutoConsoleVariable<int32> CVarTab(TEXT("mc.hud.tab"), 0, TEXT("1: show the player list as if Tab were held"));

	// "Screenshot SHOWUI" and "HighResShot" leave the HUD out; this request goes through the composited window.
	FAutoConsoleCommand HudShotCommand(TEXT("MCHudShot"), TEXT("MCHudShot <name> - picture of the game window, HUD included."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, FOutputDevice&)
		{
			const FString Name = Args.Num() > 0 ? Args[0] : FString(TEXT("MCHudShot"));
			FScreenshotRequest::RequestScreenshot(Name, true, false);
			UE_LOG(LogMCUnreal, Log, TEXT("MCHudShot: RequestScreenshot %s bShowUI=1 (Slate composite path)"), *Name);
		}));

	int32 GShownFps = 0;
	void CountFrame() // Minecraft.java: the frames of the last whole second, counted whether F3 is open or not
	{
		static double Since = 0.0; static int32 Frames = 0; const double Now = FPlatformTime::Seconds(); ++Frames;
		if (Now - Since >= 1.0) { GShownFps = Frames; Frames = 0; Since = Now; }
	}

	void DebugText(const FMCGuiScale& S, const UMCConnection& C, TArray<FString>& Left, TArray<FString>& Right)
	{
		FMCDebugInput In; In.VersionName = In.LaunchedVersion = MC_VERSION_NAME; In.Brand = TEXT("vanilla"); In.bHasServer = In.bIsLocalServer = GMCServerPacks.ServerKey == MCOwnWorldKey(); /* the own world */ In.Fps = GShownFps; In.bIntegratedServer = GMCServerDebug.Fresh(); In.SmoothedTickTimeMs = GMCServerDebug.TickMs; In.bSprinting = GMCServerDebug.bSprinting; In.bOverlayVisible = GMCF3Open; In.bConnected = In.bHasLevel = true;
		if (const IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))) In.FramerateLimit = V->GetInt() > 0 ? V->GetInt() / MCUpscale_FrameFactor() : 260;
		// Q268: DebugEntryFps.java:23,31 — activeVideoMode.refreshRateLabel(), an integer when the rate is whole (VideoMode.java:101-104); UE's monitor rate is int32.
		In.RefreshRate = FString::FromInt(FPlatformMisc::GetMaxRefreshRate());
		const FPlatformMemoryStats M = FPlatformMemory::GetStats(); In.MemUsed = (int64)M.UsedPhysical; In.MemTotal = (int64)M.PeakUsedPhysical; In.MemMax = (int64)M.TotalPhysical;
		// Alloc rate: DebugEntryMemory.AllocationRateCalculator (:56-92) — sample at most every 500ms (:66-68 returns lastRate inside the
		// interval), rate = Math.round(delta used * 1000 / delta ms) (:72-74), not over a garbage collection (:71).
		static int32 GcCount = 0, RateLastGc = -1; static const FDelegateHandle GcCounter = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([] { ++GcCount; });
		static double RateLastTime = 0.0; static int64 RateLastHeap = -1, RateLast = 0;
		const double RateTimeMs = FPlatformTime::Seconds() * 1000.0; // System.currentTimeMillis (:65)
		if (RateTimeMs - RateLastTime >= 500.0) // UPDATE_INTERVAL_MS (:57, :66)
		{
			if (RateLastTime != 0.0 && GcCount == RateLastGc) RateLast = (int64)FMath::FloorToDouble((double)(In.MemUsed - RateLastHeap) * (1000.0 / (RateTimeMs - RateLastTime)) + 0.5); // :72-74, Math.round = floor(x + 0.5)
			RateLastTime = RateTimeMs; // :77
			RateLastHeap = In.MemUsed; RateLastGc = GcCount; // :78-79
		}
		In.AllocRateBytesPerSec = RateLast; // :38 bytesAllocatedPerSecond(used), shown as MiB/s
		In.JavaVersion = FEngineVersion::Current().ToString(EVersionComponent::Patch); // :213 System.getProperty("java.version") — the card shows the engine version
		In.ServerBrand = C.ServerBrand; In.AvgSentPackets = C.GetAverageSentPackets(); In.AvgReceivedPackets = C.GetAverageReceivedPackets(); // DebugEntryTps.java:27-28 (connection averages), :50 (quoted serverBrand)
		const FVector P = GMCPlayer.Pos; In.bHasCameraEntity = true; In.CamX = (float)P.X; In.CamY = (float)P.Y; In.CamZ = (float)P.Z;
		In.FeetX = FMath::FloorToInt32(P.X); In.FeetY = FMath::FloorToInt32(P.Y); In.FeetZ = FMath::FloorToInt32(P.Z); In.Yaw = GMCPlayer.YRot; In.Pitch = GMCPlayer.XRot;
		static const int32 Dirs[] = { 3, 4, 2, 5 }; In.Direction = Dirs[FMath::FloorToInt32(GMCPlayer.YRot / 90.0 + 0.5) & 3]; // Direction.fromYRot
		In.Dimension = FMCEnvironment::Get().DimensionType(); In.CpuInfo = FPlatformMisc::GetCPUBrand().TrimStartAndEnd(); In.GpuName = GRHIAdapterName; In.GpuBackend = GDynamicRHI ? GDynamicRHI->GetName() : TEXT("");
		In.GpuMemory = MCGraphicsMemoryLine(); In.WindowWidth = In.ScreenWidth = S.FbW; In.WindowHeight = In.ScreenHeight = S.FbH; In.bReducedDebugInfo = GMCHud.bReducedDebug || GMCOptions.Get(TEXT("reducedDebugInfo")) != 0.0; // showOnlyReducedInfo (Minecraft.java:2891-2893): server flag OR the option
		MCDebug_Lines(In, Left, Right);
	}

	void DebugScreen(FMCGuiList& L, const FMCGuiScale& S, const UMCConnection& C) { TArray<FString> Left, Right; DebugText(S, C, Left, Right); MCDebug_Draw(L, S.GuiW, Left, Right); }

	FAutoConsoleCommand TestF3Lines(TEXT("mc.test.f3lines"), TEXT("Writes the lines of the F3 screen into the log"), FConsoleCommandDelegate::CreateLambda([]
	{
		const UMCConnection* C = MCSound_Connection(); if (!C) return; GMCDebugEntries.AnyAlwaysOn(); // reads the file when nothing was drawn yet
		TArray<FString> Side[2]; DebugText(FMCGuiScale(), *C, Side[0], Side[1]);
		for (int32 i = 0; i < 2; ++i) for (FString T : Side[i]) { for (TCHAR& H : T) if (H < 32) H = H == 0x0E ? TEXT('#') : TEXT('|'); UE_LOG(LogMCUnreal, Log, TEXT("F3LINE %d %s"), i, *T); }
	}));
}

void UMCHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UMCConnection* C = Connection.Get();
	if (!C || GMCBootState != EMCBootState::Playing) return;
	FrameTicks = InDeltaTime * 20.0f; // FMCHud::Tick itself runs with the game tick (AMCUnrealPlayerController::Tick)
	const APlayerController* PC = GetOwningPlayer(); GMCHud.bTab = CVarTab.GetValueOnGameThread() != 0 || (PC && !GMCChatOpen && PC->IsInputKeyDown(MCBoundKey(TEXT("key.playerlist")))); // Q365b: keyPlayerList (Options.java:673, default tab); an unknown binding never matches
	// Q339 gap 1: ClientPacketListener.java:1653-1655 → RecipeToast.addOrUpdate (RecipeToast.java:72-83):
	// drain the buffered FLAG_NOTIFICATION unlocks into the toast manager. AddOrUpdateRecipeToast keeps
	// Java's singleton: ONE recipe toast cycles its recipeItems and each add restarts its timer (:20,36-39,49-51).
	TArray<FMCToast> MCBookToasts;
	FMCRecipeBook::TakeToasts(MCBookToasts);
	for (const FMCToast& MCBookToast : MCBookToasts)
		for (const TPair<int32, int32>& MCBookEntry : MCBookToast.RecipeItems)
			GMCHud.Toasts.AddOrUpdateRecipeToast(MCBookEntry.Key, MCBookEntry.Value);
}

int32 UMCHudWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	UMCConnection* C = Connection.Get();
	if (!C || GMCBootState != EMCBootState::Playing || !MCGui_Load()) return LayerId;
	const FMCGuiScale S = MCGui_Scale(FVector2D(MCGui_WindowSize(OutDrawElements)), FVector2D(MCGui_WindowSize(OutDrawElements)));
	FVector2D Mouse; GMCHud.MouseX = GMCHud.MouseY = -1;
	if (MCGui_MousePx(Mouse)) { GMCHud.MouseX = Mouse.X / S.PerPx; GMCHud.MouseY = Mouse.Y / S.PerPx; }
	// The test cursor (mc.inv.cursorx/y, GUI pixels; negative = off) moves the chat's mouse as it does the container screens'.
	static IConsoleVariable* const TestX = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursorx")); static IConsoleVariable* const TestY = IConsoleManager::Get().FindConsoleVariable(TEXT("mc.inv.cursory"));
	if (TestX && TestY && TestX->GetFloat() >= 0.f && TestY->GetFloat() >= 0.f) { GMCHud.MouseX = TestX->GetFloat(); GMCHud.MouseY = TestY->GetFloat(); }
	FMCGuiList L = MCGui_List(); GMCursorFrame = EMCCursor::Default; // Q455: GuiGraphicsExtractor.java:105 — the frame's pendingCursor starts at DEFAULT when the GUI list is filled
	GMCHud.Draw(L, S.GuiW, S.GuiH, *C, GMCTickPartial, FrameTicks);
	// Q330: trim overlays on the hotbar icons, inserted right after each item op so they sit under the
	// durability/count decorations like vanilla (Hud.java:582-589 item then itemDecorations). Positions and the
	// offhand side from FMCHud::Hotbar (MCHud.cpp:1192-1195): slots 36+i at (C-90+i*20+2, H-19), offhand 45 at
	// (MainArm == 0 ? C+101 : C-117, H-19); the pop pose the icon got (MCHud.cpp:1185-1188) is copied so the
	// overlay scales with it.
	{
		const int32 HW = S.GuiW / 2, HH = S.GuiH; // HW = the hotbar's C = W/2 (MCHud.cpp:1180)
		const bool bOffRight = GMCHud.MainArm == 0; // MCHud.cpp:1192
		const int32 N0 = L.Ops.Num();
		for (int32 k = 0; k < N0; ++k)
		{
			const FMCGuiOp O = L.Ops[k]; // by value: the insert below can reallocate the array
			if (O.Kind != FMCGuiOp::EKind::Item || O.Y != HH - 19) continue;
			int32 Idx = -1;
			for (int32 i = 0; i < 9; ++i) if (O.X == HW - 90 + i * 20 + 2) { Idx = 36 + i; break; } // MCHud.cpp:1194
			if (Idx < 0 && O.X == (bOffRight ? HW + 101 : HW - 117)) Idx = 45; // MCHud.cpp:1195
			if (Idx < 0) continue;
			const FMCHudState::FSlot& HS = GMCHudState.Inventory[Idx];
			if (HS.Ext.TrimMaterial.IsEmpty()) continue;
			L.OX = O.OX; L.OY = O.OY; L.Scale = O.Scale; L.ScaleY = O.ScaleY;
			const int32 N1 = L.Ops.Num();
			MCItemTrim_Draw(L, HS.ItemId, HS.Ext.TrimMaterial, O.X, O.Y);
			L.Restore();
			if (L.Ops.Num() > N1) { FMCGuiOp T = L.Ops.Last(); L.Ops.RemoveAt(L.Ops.Num() - 1); L.Ops.Insert(T, k + 1); } // right after the item op
		}
	}
	GMCursorApplied = GMCursorFrame; // Q455: Gui.java:252 — the frame's last request is applied when the Gui render ends
	return MCGui_Paint(L, S, OutDrawElements, LayerId);
}

FCursorReply UMCHudWidget::NativeOnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent)
{
	return MCGui_CursorReply();
}

int32 UMCHudTopWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	CountFrame();
	UMCConnection* C = Connection.Get();
	if (!C || GMCBootState != EMCBootState::Playing || !MCGui_Load()) return LayerId;
	const FMCGuiScale S = MCGui_Scale(FVector2D(MCGui_WindowSize(OutDrawElements)), FVector2D(MCGui_WindowSize(OutDrawElements)));
	FMCGuiList L = MCGui_List();
	if (!GMCHud.bHidden) GMCHud.Toasts.Draw(L, S.GuiW, FPlatformTime::Seconds() * 1000.0); // ToastManager.java:83: toasts render only while the HUD is not hidden (F1, Hud.java:207-211); the tick keeps running while hidden (Gui.java:132, MCHud.cpp:1607)
	// DebugScreenOverlay.showDebugScreen (:389-393): the overlay is on or an entry is always on, and the HUD is not hidden unless a screen is open; not over its own options screen (Gui.java:242)
	const FMCGameScreens::EKind Kind = GMCGameScreens.Kind;
	const bool bScreen = Kind != FMCGameScreens::EKind::None || GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || GMCHud.bBookOpen || GMCHud.bSignOpen || GMCHud.bAdvOpen;
	if ((GMCF3Open || GMCDebugEntries.AnyAlwaysOn()) && (!GMCHud.bHidden || bScreen) && Kind != FMCGameScreens::EKind::DebugOptions) DebugScreen(L, S, *C);
	return L.Ops.Num() ? MCGui_Paint(L, S, OutDrawElements, LayerId) : LayerId;
}
