// F3 debug screen text: port of DebugScreenOverlay (CL/gui/components/DebugScreenOverlay.java) and the entries the default profile shows (CL/gui/components/debug/*).
// Default profile (DebugScreenEntries.java:129-147): 3d_crosshair (noop), fps, game_version, memory, player_position, player_section_position,
// simple_performance_impactors, system_specs, tps; plus the Help group while the overlay is visible (DebugScreenOverlay.java:174-192).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// Every value the default entries read. MCDebug_Lines encodes the layout into the two string arrays:
// group start "\x01<Title>\x02<Accent decimal, -1 = none>", fact "\x02<Name>\x03<Value>", plain line = raw text;
// inside a fact value "\x04<text>\x05" marks a white DebugFact.value() run (DebugFacts.java:5), "\x07<text>\x08<RRGGBB hex>\x05" marks a
// coloured text run (DebugEntryLookingAt.java:112,114 colours the boolean state properties), the rest is plain text().
struct FMCDebugInput
{
	// DebugEntryVersion.java:19-23: "Minecraft " + version name + " (" + launched version + "/" + brand + ")"
	FString VersionName, LaunchedVersion, Brand = TEXT("minecraft"); // ClientBrandRetriever.getClientModName()
	// DebugEntryFps.java:24-31: "%d fps T: %s%s @%sHz"
	int32 Fps = 0;
	int32 FramerateLimit = 260; // 260 prints as "inf" (DebugEntryFps.java:27)
	int32 PresentMode = 0; // 0 null, 1 immediate, 2 mailbox, 3 fifo, 4 fifo relaxed (DebugEntryFps.java:37-44)
	FString RefreshRate = TEXT("0"); // activeMode == null ? "0" : refreshRateLabel (DebugEntryFps.java:29)
	// DebugEntryTps.java:26-49: MISC group facts "Server" and "Packets", only when connected and level != null
	bool bConnected = false, bHasLevel = false;
	FString ServerBrand; // connectionListener.serverBrand()
	bool bIntegratedServer = false, bStepping = false, bFrozen = false, bSprinting = false;
	float SmoothedTickTimeMs = 0, MillisPerTick = 20.0F; // server.getCurrentSmoothedTickTime(), tickRateManager.millisecondsPerTick(), "%.1f"
	float AvgSentPackets = 0, AvgReceivedPackets = 0; // connection averages, "%.0f"
	// DebugEntryMemory.java:24-38: MEMORY group facts Used / Alloc rate / Allocated
	int64 MemUsed = 0, MemTotal = 0, MemMax = 1; // Runtime.getRuntime() used = total - free
	int64 AllocRateBytesPerSec = 0; // AllocationRateCalculator.bytesAllocatedPerSecond, shown as MiB/s
	// DebugEntryPosition.java:31-70 and DebugEntrySectionPosition.java:19-24: POSITION group
	bool bHasCameraEntity = false;
	float CamX = 0, CamY = 0, CamZ = 0; // entity position, "%.3f" / "%.5f" / "%.3f"
	int32 FeetX = 0, FeetY = 0, FeetZ = 0; // cameraEntity.blockPosition()
	float Yaw = 0, Pitch = 0; // entity.getYRot()/getXRot(), wrapped with Mth.wrapDegrees
	int32 Direction = 2; // Direction ordinal: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east (CM/core/Direction.java:32-37)
	FString Dimension = TEXT("minecraft:overworld"); // level.dimension().identifier()
	int32 ForcedChunks = 0; // force-loaded chunk count, fact hidden when empty (DebugEntryPosition.java:66-67)
	// DebugEntrySimplePerformanceImpactors.java:17-42: PERFORMANCE_IMPACTORS group
	bool bImprovedTransparency = false;
	int32 CloudStatus = 2; // 0 off, 1 fast, 2 fancy (CM/client/CloudStatus.java:8-10)
	int32 BiomeBlendRadius = 1;
	int32 Filtering = 0; // 0 none, 1 fxaa, 2 anisotropic (CM/client/TextureFilteringMethod.java:10-12)
	int32 MaxAnisotropy = 0; // options.maxAnisotropyValue(), only shown for anisotropic
	bool bMultiDrawIndirect = false;
	// DebugEntrySystemSpecs.java:44-66: SYSTEM_SPECS group
	FString JavaVersion, CpuInfo = TEXT("<unknown>"), GpuVendor, GpuName, GpuTypeSuffix, GpuBackend, GpuMemory, GpuDriverFirstLine; // GpuTypeSuffix = typeName: " (iGPU)"/" (dGPU)"/" (vGPU)"/" (software)"/"" (DebugEntrySystemSpecs.java:73-80)
	int32 WindowWidth = 0, WindowHeight = 0, ScreenWidth = 0, ScreenHeight = 0;
	float PixelDensity = 1.0F; // window.getPixelDensity(), "%.2f"
	bool bDXGI = false; // Windows only: windowSurface().isDXGI() (DebugEntrySystemSpecs.java:57-58)
	// Help group (DebugScreenOverlay.java:174-192) and its keybinds; defaults from Options.java:701,715,726-735 (HID codes per InputConstants.java:380-413)
	bool bOverlayVisible = true;
	FString KeyModifier = TEXT("F3"); // keyDebugModifier = 60
	FString KeyProfilerChart = TEXT("1"), KeyFpsCharts = TEXT("2"), KeyNetworkCharts = TEXT("3"), KeyLightmap = TEXT("4"), KeyEnvAttributes = TEXT("5"), KeyDebugOptions = TEXT("F6"); // 30,31,32,33,34,63
	bool bHasServer = false, bIsLocalServer = false; // getSingleplayerServer() != null, isLocalServer()
	bool bProfilerChart = false, bFpsCharts = false, bNetworkCharts = false, bLightmapVisible = false; // render*Chart flags; lightmap = LIGHTMAP_TEXTURE enabled (DebugScreenOverlay.java:317-319)
	bool bRestrictedFeatures = true, bReducedDebugInfo = false; // canUseRestrictedDebugFeatures(), showOnlyReducedInfo()
};

void MCDebug_Lines(const FMCDebugInput& In, TArray<FString>& Left, TArray<FString>& Right); // fills the two columns in vanilla's order and column assignment
void MCDebug_Draw(FMCGuiList& L, int32 GuiW, const TArray<FString>& Left, const TArray<FString>& Right); // grey backdrop per group, colours and no shadow as in DebugGroupContents.extract