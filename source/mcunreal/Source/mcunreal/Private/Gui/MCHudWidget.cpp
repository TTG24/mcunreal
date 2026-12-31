#include "Gui/MCHudWidget.h"
#include "Net/MCShadow.h"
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
#include "Misc/EngineVersion.h"
#include "Net/MCConnection.h"
#include "Net/MCRecipeBook.h"
#include "Player/MCOptions.h"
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

	// this request goes through the composited window.
	FAutoConsoleCommand HudShotCommand(TEXT("MCHudShot"), TEXT("MCHudShot <name> - picture of the game window, HUD included."),
		FConsoleCommandWithArgsAndOutputDeviceDelegate::CreateLambda([](const TArray<FString>& Args, FOutputDevice&)
		{
			const FString Name = Args.Num() > 0 ? Args[0] : FString(TEXT("MCHudShot"));
			FScreenshotRequest::RequestScreenshot(Name, true, false);
			UE_LOG(LogMCUnreal, Log, TEXT("MCHudShot: RequestScreenshot %s bShowUI=1 (Slate composite path)"), *Name);
		}));

	int32 GShownFps = 0;
	void CountFrame()
	{
		static double Since = 0.0; static int32 Frames = 0; const double Now = FPlatformTime::Seconds(); ++Frames;
		if (Now - Since >= 1.0) { GShownFps = Frames; Frames = 0; Since = Now; }
	}

	FAutoConsoleCommand TestF3Lines(TEXT("mc.test.f3lines"), TEXT("Writes the lines of the F3 screen into the log"), FConsoleCommandDelegate::CreateLambda([]
	{
		const UMCConnection* C = MCSound_Connection(); if (!C) return; GMCDebugEntries.AnyAlwaysOn(); // reads the file when nothing was drawn yet
		TArray<FString> Lines; MCDebug_Plain(*C, Lines); for (const FString& T : Lines) UE_LOG(LogMCUnreal, Log, TEXT("F3LINE %s"), *T);
	}));
}

void UMCHudWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	UMCConnection* C = Connection.Get();
	if (!C || GMCBootState != EMCBootState::Playing) return;
	FrameTicks = InDeltaTime * 20.0f; // FMCHud::Tick itself runs with the game tick (AMCUnrealPlayerController::Tick)
	const APlayerController* PC = GetOwningPlayer(); GMCHud.bTab = CVarTab.GetValueOnGameThread() != 0 || (PC && !GMCChatOpen && PC->IsInputKeyDown(MCBoundKey(TEXT("key.playerlist"))));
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
	FMCGuiList L = MCGui_List(); GMCursorFrame = EMCCursor::Default;
	const bool bUnder = MCGui_AnyScreen(); if (bUnder && !MCShadow_Page()) MCShadow_Draw(L); GMCHud.Draw(L, S.GuiW, S.GuiH, *C, GMCTickPartial, FrameTicks); if (!bUnder) MCShadow_Draw(L); // what mods show: over our display, under our pages
	GMCursorApplied = GMCursorFrame;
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
	if (!GMCHud.bHidden) GMCHud.Toasts.Draw(L, S.GuiW, FPlatformTime::Seconds() * 1000.0);
	const FMCGameScreens::EKind Kind = GMCGameScreens.Kind;
	const bool bScreen = Kind != FMCGameScreens::EKind::None || GMCScr.Kind != MC_SCR_CLOSED || GMCChatOpen || GMCHud.Book.bOpen || GMCHud.Sign.bOpen || GMCHud.bAdvOpen;
	if ((GMCF3Open || GMCDebugEntries.AnyAlwaysOn()) && (!GMCHud.bHidden || bScreen) && Kind != FMCGameScreens::EKind::DebugOptions) MCDebug_Draw(L, S, *C, GShownFps);
	return L.Ops.Num() ? MCGui_Paint(L, S, OutDrawElements, LayerId) : LayerId;
}
