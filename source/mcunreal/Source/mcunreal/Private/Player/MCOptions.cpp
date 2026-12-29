#include "Player/MCOptions.h"
#include "Render/MCUpscale.h"
#include "Thread/MeshJobPool.h"
#include "Gui/MCNarrator.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Gui/MCChat.h"         // GMCBootState
#include "Gui/MCMainMenu.h"     // GMCMenuLoading
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealEngine.h"       // FSystemResolution
#include "MCUnreal.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Net/MCProtocol.h" // Net/MCProtocol.h:11 DataVersion = 5136, the "version:" line Options.java:1835
#include "Render/MCTextureUtil.h" // Q387: MCRebuildBlockAtlas on mipmapLevels change

// percentValueLabel, Options.java:2059-2061: translatable("options.percent_value", caption, (int)(value*100))
static FString MCOptPercent(double V) { return FString::Printf(TEXT("%d%%"), (int)(V * 100.0)); }
// percentValueOrOffLabel, Options.java:2075-2077: value == 0 -> genericValueLabel(caption, OPTION_OFF)
static FString MCOptPercentOrOff(double V) { return V == 0.0 ? FString(TEXT("options.off")) : MCOptPercent(V); }
// genericValueLabel(int), Options.java:2067-2069
static FString MCOptGenericInt(double V) { return LexToString((int)V); }
// genericValueOrOffLabel, Options.java:2071-2073
static FString MCOptGenericIntOrOff(double V) { return V == 0.0 ? FString(TEXT("options.off")) : MCOptGenericInt(V); }
// boolean button label, CommonComponents OPTION_ON / OPTION_OFF as used by OptionInstance.createBoolean
static FString MCOptBool(double V) { return V != 0.0 ? FString(TEXT("options.on")) : FString(TEXT("options.off")); }
// value.caption() of a StringRepresentable enum: the stored/serializedName is the label
static FString MCOptEnumText(const TArray<FString>& Keys, double V) { const int32 I = FMath::Clamp((int)V, 0, Keys.Num() - 1); return Keys.IsValidIndex(I) ? Keys[I] : FString(); }

FMCOptions::FMCOptions()
{
	// Add(key, caption, type, default, min, max, text, [enumKeys]); order here is the options.txt write order.
	auto Add = [this](const TCHAR* InKey, const TCHAR* InCaption, FMCOption::EType InType, double InDefault, double InMin, double InMax,
		TFunction<FString(double)> InText, TArray<FString> InEnumKeys = TArray<FString>()) {
		FMCOption O; O.Key = InKey; O.Caption = InCaption; O.Type = InType; O.Default = InDefault; O.Value = InDefault;
		O.Min = InMin; O.Max = InMax; O.EnumKeys = MoveTemp(InEnumKeys); O.Text = MoveTemp(InText);
		List.Add(MoveTemp(O));
	};

	// --- processDumpedOptions, Options.java:1548-1589, in that order ---
	Add(TEXT("ao"), TEXT("options.ao"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :242 createBoolean("options.ao", true)
	Add(TEXT("biomeBlendRadius"), TEXT("options.biomeBlendRadius"), FMCOption::Int, 2.0, 0.0, 7.0,
		[](double V) { return FString::Printf(TEXT("options.biomeBlendRadius.%d"), (int)(V * 2.0 + 1.0)); }); // :475-478 dist = value*2+1
	Add(TEXT("chunkSectionFadeInTime"), TEXT("options.chunkFade"), FMCOption::Float, 0.75, 0.0, 2.0,
		[](double V) { return V <= 0.0 ? FString(TEXT("options.chunkFade.none")) : FString::Printf(TEXT("options.chunkFade.seconds %.2f"), V); }); // :247-257, IntRange(0,40)/20 stored
	Add(TEXT("cutoutLeaves"), TEXT("options.cutoutLeaves"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :221-226 true
	Add(TEXT("enableVsync"), TEXT("options.vsync"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :527-529 true
	Add(TEXT("entityDistanceScaling"), TEXT("options.entityDistanceScaling"), FMCOption::Float, 1.0, 0.5, 5.0, MCOptPercent); // :112-120 IntRange(2,20)/4, Codec.doubleRange(0.5,5.0)
	Add(TEXT("entityShadows"), TEXT("options.entityShadows"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :530-532 true
	Add(TEXT("forceUnicodeFont"), TEXT("options.forceUnicodeFont"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :533 false
	Add(TEXT("japaneseGlyphVariants"), TEXT("options.japaneseGlyphVariants"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :534-539 default = Locale language "ja" (:1302-1304), false outside Japan
	// fov: slider double -1..1, Codec.DOUBLE.xmap (int)(value*40+70) stored (:808-822); label switch on the int fov (:811-816)
	Add(TEXT("fov"), TEXT("options.fov"), FMCOption::Float, 0.0, -1.0, 1.0,
		[](double V) {
			const int32 FOV = (int)(V * 40.0 + 70.0);
			if (FOV == 70) return FString(TEXT("options.fov.min"));
			if (FOV == 110) return FString(TEXT("options.fov.max"));
			return LexToString(FOV);
		});
	Add(TEXT("fovEffectScale"), TEXT("options.fovEffectScale"), FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercentOrOff); // :853-861 Codec.doubleRange(0.0,1.0)
	Add(TEXT("darknessEffectScale"), TEXT("options.darknessEffectScale"), FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercentOrOff); // :863-870 UnitDouble 0..1
	Add(TEXT("glintSpeed"), TEXT("options.glintSpeed"), FMCOption::Float, 0.5, 0.0, 1.0, MCOptPercentOrOff); // :872-879
	Add(TEXT("glintStrength"), TEXT("options.glintStrength"), FMCOption::Float, 0.75, 0.0, 1.0, MCOptPercentOrOff); // :881-888
	// preferredGraphicsBackend: StringRepresentable names default/opengl/vulkan (:135-152, PreferredGraphicsApi.java:11-13), label = value.caption()
	// Unreal draws with DirectX 12 (the default) or Vulkan; it has no OpenGL on Windows, so that choice of Java is not offered and an "opengl" in the file means the default
	Add(TEXT("preferredGraphicsBackend"), TEXT("options.graphicsApi"), FMCOption::Enum, 0.0, 0.0, 1.0,
		[](double V) { return FString(V != 0.0 ? TEXT("Vulkan") : TEXT("DirectX 12")); },
		TArray<FString>{ TEXT("default"), TEXT("vulkan") });
	Add(TEXT("preferDXGIPresent"), TEXT("options.preferDXGIPresent.experimental"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :155-164 false
	// graphicsPreset: names fast/fancy/fabulous/custom (:166-174, GraphicsPreset.java:12-15), default FANCY; label genericValueLabel(translatable(value.getKey())) (:169)
	// Our own fifth value: ULTRA FABULOUS (2026-12-27). options.txt has the names, so "custom" of an old file stays Custom although its number is 4 now
	// and a sixth: Potato, less than FAST (2026-12-27). On the button it comes first (MCOptionCycle); its number is 5 so that those of the others stay what they were
	Add(TEXT("graphicsPreset"), TEXT("options.graphics.preset"), FMCOption::Enum, 1.0, 0.0, 5.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.graphics.fast"), TEXT("options.graphics.fancy"), TEXT("options.graphics.fabulous"), TEXT("Ultra!"), TEXT("options.graphics.custom"), TEXT("Potato") }, V); },
		TArray<FString>{ TEXT("fast"), TEXT("fancy"), TEXT("fabulous"), TEXT("ultra_fabulous"), TEXT("custom"), TEXT("potato") });
	// prioritizeChunkUpdates: LEGACY_CODEC stores the int id 0..2 (:261-274), label value.caption() = translatable key
	Add(TEXT("prioritizeChunkUpdates"), TEXT("options.prioritizeChunkUpdates"), FMCOption::Int, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.prioritizeChunkUpdates.none"), TEXT("options.prioritizeChunkUpdates.byPlayer"), TEXT("options.prioritizeChunkUpdates.nearby") }, V); });
	Add(TEXT("fullscreen"), TEXT("options.fullscreen"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :595-600 false
	Add(TEXT("exclusiveFullscreen"), TEXT("options.exclusiveFullscreen"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :603-608 false
	Add(TEXT("macFullscreenMenuVisibility"), TEXT("options.macFullscreenMenuVisibility"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :610-615 false
	// gamma: (int)(value*100) label, 0/50/100 are min/default/max (:898-916)
	Add(TEXT("gamma"), TEXT("options.gamma"), FMCOption::Float, 0.5, 0.0, 1.0,
		[](double V) {
			const int32 P = (int)(V * 100.0);
			if (P == 0) return FString(TEXT("options.gamma.min"));
			if (P == 50) return FString(TEXT("options.gamma.default"));
			if (P == 100) return FString(TEXT("options.gamma.max"));
			return LexToString(P);
		});
	// guiScale: 0 = auto label, max ClampingLazyMaxIntRange 2147483646 (:917-929)
	Add(TEXT("guiScale"), TEXT("options.guiScale"), FMCOption::Int, 0.0, 0.0, 2147483646.0,
		[](double V) { return V == 0.0 ? FString(TEXT("options.guiScale.auto")) : MCOptGenericInt(V); });
	// debugGuiScale: same options.txt key space but process name debugGuiScale, min -1 (:930-943)
	Add(TEXT("debugGuiScale"), TEXT("options.guiScale"), FMCOption::Int, 0.0, -1.0, 2147483646.0,
		[](double V) {
			if (V == -1.0) return FString(TEXT("options.debugGuiScale.unchanged"));
			if (V == 0.0) return FString(TEXT("options.guiScale.auto"));
			return MCOptGenericInt(V);
		});
	// maxAnisotropyBit: IntRange(1,3) default 2, label 0 -> off else translatable("options.multiplier", 1<<value) (:431-438)
	Add(TEXT("maxAnisotropyBit"), TEXT("options.maxAnisotropy"), FMCOption::Int, 2.0, 1.0, 3.0,
		[](double V) { return V == 0.0 ? FString(TEXT("options.off")) : FString::Printf(TEXT("options.multiplier %d"), 1 << (int)V); });
	// textureFiltering: LEGACY_CODEC int 0..2 (:447-458), label value.caption()
	Add(TEXT("textureFiltering"), TEXT("options.textureFiltering"), FMCOption::Int, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.textureFiltering.none"), TEXT("options.textureFiltering.rgss"), TEXT("options.textureFiltering.anisotropic") }, V); });
	// framerateLimit: stored int 10..260 via IntRange(1,26)*10, default 120 (:121-132); label 260 -> max else options.framerate
	Add(TEXT("maxFps"), TEXT("options.framerateLimit"), FMCOption::Int, 120.0, 10.0, 260.0,
		[](double V) { return V == 260.0 ? FString(TEXT("options.framerateLimit.max")) : FString::Printf(TEXT("options.framerate %d"), (int)V); });
	Add(TEXT("improvedFog"), TEXT("options.improvedFog"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :232-234 true
	Add(TEXT("improvedTransparency"), TEXT("options.improvedTransparency"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :236-241 false
	// inactivityFpsLimit: names minimized/afk, default AFK (:177-189, InactivityFpsLimit.java:8-9), label value.caption()
	Add(TEXT("inactivityFpsLimit"), TEXT("options.inactivityFpsLimit"), FMCOption::Enum, 1.0, 0.0, 1.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.inactivityFpsLimit.minimized"), TEXT("options.inactivityFpsLimit.afk") }, V); },
		TArray<FString>{ TEXT("minimized"), TEXT("afk") });
	// mipmapLevels: IntRange(0,4) default 4, label 0 -> off (:422-429)
	Add(TEXT("mipmapLevels"), TEXT("options.mipmapLevels"), FMCOption::Int, 4.0, 0.0, 4.0, MCOptGenericIntOrOff);
	// narrator: LEGACY_CODEC int, OFF/ALL/CHAT/SYSTEM (:952-959, NarratorStatus.java:10-13), label value.getName(), or "not available" where nothing can speak
	Add(TEXT("narrator"), TEXT("options.narrator"), FMCOption::Int, 0.0, 0.0, 3.0,
		[](double V) { return !GMCNarrator.IsActive() ? FString(TEXT("options.narrator.notavailable")) : MCOptEnumText(TArray<FString>{ TEXT("options.narrator.off"), TEXT("options.narrator.all"), TEXT("options.narrator.chat"), TEXT("options.narrator.system") }, V); });
	// particles: LEGACY_CODEC int, ALL/DECREASED/MINIMAL (:944-951, ParticleStatus.java:10-12)
	Add(TEXT("particles"), TEXT("options.particles"), FMCOption::Int, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.particles.all"), TEXT("options.particles.decreased"), TEXT("options.particles.minimal") }, V); });
	Add(TEXT("reducedDebugInfo"), TEXT("options.reducedDebugInfo"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :551-553 false
	// renderClouds: StringRepresentable names false/fast/true (CloudStatus.java:8-12,25-27), default FANCY (:190-199), label value.caption()
	Add(TEXT("renderClouds"), TEXT("options.renderClouds"), FMCOption::Enum, 2.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.off"), TEXT("options.clouds.fast"), TEXT("options.clouds.fancy") }, V); },
		TArray<FString>{ TEXT("false"), TEXT("fast"), TEXT("true") });
	// cloudRange: IntRange(2,128) default 128 (:200-210), label options.chunks
	Add(TEXT("cloudRange"), TEXT("options.renderCloudsDistance"), FMCOption::Int, 128.0, 2.0, 128.0,
		[](double V) { return FString::Printf(TEXT("options.chunks %d"), (int)V); });
	// renderDistance: IntRange(2, largeDistances?32:16) default 12 (:1514-1522); maxMemory >= 1e9 is true on any normal JVM so 32
	Add(TEXT("renderDistance"), TEXT("options.renderDistance"), FMCOption::Int, 12.0, 2.0, 128.0, // more than 32: own worlds only, asked for by the user on 2026-12-26 (World/MCFarChunks.cpp)
		[](double V) { return FString::Printf(TEXT("options.chunks %d"), (int)V); });
	// Not in Java, asked for by the user on 2026-12-26: how many threads build chunks, 0 = automatic (Thread/MeshJobPool.cpp)
	Add(TEXT("workerThreads"), TEXT("Worker Threads"), FMCOption::Int, 0.0, 0.0, (double)GMCMeshJobPoolMaxThreads(),
		[](double V) { return V < 1.0 ? FString::Printf(TEXT("Auto (%d)"), GMCMeshJobPoolAutoThreads()) : FString::FromInt((int32)V); });
	// Not in Java, asked for by the user on 2026-12-27: Render/MCPrepareShaders.cpp
	Add(TEXT("precompileShaders"), TEXT("Precompile Shaders"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	// Not in Java, asked for by the user on 2026-12-26: off = the slider ends at 32 as in Java, on = at 128 (own worlds only, World/MCFarChunks.cpp)
	Add(TEXT("extendedRenderDistance"), TEXT("Extended Distance"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	// Not in Java, asked for by the user on 2026-12-28: our own small renderer instead of Unreal's (MCTerrainGpu/MCPlain.h). No preset touches it
	Add(TEXT("performanceMode"), TEXT("Performance Mode"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	// Not in Java, asked for by the user on 2026-12-26: the realistic look (Render/MCLook.cpp). The preset Fabulous sets it, Fast and Fancy switch it off
	Add(TEXT("fabulousLook"), TEXT("Realistic Light"), FMCOption::Int, 0.0, 0.0, 3.0, [](double V) { static const TCHAR* const N[] = { TEXT("OFF"), TEXT("Low"), TEXT("Medium"), TEXT("High") }; return FString(N[FMath::Clamp((int32)V, 0, 3)]); });
	Add(TEXT("fabulousClouds"), TEXT("Cloud Style"), FMCOption::Int, 0.0, 0.0, 2.0, [](double V) { static const TCHAR* const N[] = { TEXT("Blocks"), TEXT("Soft"), TEXT("Volumetric") }; return FString(N[FMath::Clamp((int32)V, 0, 2)]); });
	Add(TEXT("fabulousScale"), TEXT("Resolution"), FMCOption::Int, 0.0, 0.0, 3.0, [](double V) { static const TCHAR* const N[] = { TEXT("100%"), TEXT("77%"), TEXT("67%"), TEXT("50%") }; return FString(N[FMath::Clamp((int32)V, 0, 3)]); });
	Add(TEXT("fabulousSoftShadows"), TEXT("Soft Shadows"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("fabulousParallax"), TEXT("3D Textures"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	// Not in Java, asked for by the user on 2026-12-27: light by ray tracing on top of the Fabulous Look (MCUltra.h). The preset Ultra Fabulous sets the first one; the others are the player's own and no preset touches them
	Add(TEXT("ultraLook"), TEXT("Ray Tracing"), FMCOption::Int, 0.0, 0.0, 3.0, [](double V) { static const TCHAR* const N[] = { TEXT("OFF"), TEXT("Low"), TEXT("Medium"), TEXT("High") }; return FString(N[FMath::Clamp((int32)V, 0, 3)]); });
	Add(TEXT("ultraPath"), TEXT("Path Tracing"), FMCOption::Int, 0.0, 0.0, 2.0, [](double V) { static const TCHAR* const N[] = { TEXT("OFF"), TEXT("ON"), TEXT("Photo") }; return FString(N[FMath::Clamp((int32)V, 0, 2)]); });
	Add(TEXT("ultraWind"), TEXT("Waving Plants"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraWet"), TEXT("Wet & Snowy Ground"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraLens"), TEXT("Lens Effects"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraAurora"), TEXT("Night Sky"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraTracks"), TEXT("Living World"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraFog"), TEXT("Ground Fog"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraWaves"), TEXT("Ocean Waves"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraParticles"), TEXT("Extra Particles"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraFine"), TEXT("Fine Textures"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraGlare"), TEXT("Sun Glare"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraFocus"), TEXT("Spyglass Blur"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraBlur"), TEXT("Motion Blur"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraBounces"), TEXT("Light Bounces"), FMCOption::Int, 0.0, 0.0, 8.0, [](double V) { return V < 0.5 ? FString(TEXT("Auto")) : FString::FromInt((int32)V); });
	Add(TEXT("ultraRange"), TEXT("Ray Distance"), FMCOption::Int, 24.0, 8.0, 32.0, [](double V) { return FString::Printf(TEXT("options.chunks %d"), (int32)V); });
	// asked for on 2026-12-27 with the user's fourteen pictures
	Add(TEXT("ultraPace"), TEXT("Hold FPS"), FMCOption::Int, 2.0, 0.0, 4.0, [](double V) { static const TCHAR* const N[] = { TEXT("OFF"), TEXT("60"), TEXT("90"), TEXT("120"), TEXT("144") }; return FString(N[FMath::Clamp((int32)V, 0, 4)]); });
	Add(TEXT("ultraRays"), TEXT("Rays per Pixel"), FMCOption::Int, 1.0, 1.0, 8.0, MCOptGenericInt);
	Add(TEXT("ultraSkins"), TEXT("Detailed Mobs & Players"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraOres"), TEXT("Glowing Ores"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraWeather"), TEXT("Weather on Players & Mobs"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraHang"), TEXT("Swinging Lanterns & Signs"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	// asked for on the night of 2026-12-27
	Add(TEXT("ultraHeld"), TEXT("Held Light"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraSand"), TEXT("Sandstorms"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraPiles"), TEXT("Snow Drifts & Leaves"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraBiome"), TEXT("Biome Details"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraMoon"), TEXT("Moonlight by Phase"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraFur"), TEXT("Fur"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraSound"), TEXT("Echoes & Muffled Sound"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraEnter"), TEXT("World Arrival"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraHdr"), TEXT("HDR Display"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraSteps"), TEXT("Rain Splashes"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("ultraColor"), TEXT("Colors"), FMCOption::Int, 0.0, 0.0, 7.0, [](double V) { static const TCHAR* const N[] = { TEXT("Natural"), TEXT("Vivid"), TEXT("Cinematic"), TEXT("Golden"), TEXT("Frost"), TEXT("Dream"), TEXT("Noir"), TEXT("Horror") }; return FString(N[FMath::Clamp((int32)V, 0, 7)]); });
	// Not in Java, asked for by the user on 2026-12-27: Render/MCUpscale.cpp
	Add(TEXT("upscaler"), TEXT("Upscaler"), FMCOption::Int, 0.0, 0.0, 2.0, [](double V) { return FString(V > 1.5 ? TEXT("NVIDIA DLSS (Beta)") : V > 0.5 ? TEXT("Intel XeSS") : TEXT("Unreal TSR")); });
	Add(TEXT("ultraReconstruct"), TEXT("Ray Reconstruction (Beta)"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	Add(TEXT("frameGeneration"), TEXT("Frame Generation"), FMCOption::Int, 0.0, 0.0, 5.0, [](double V) { return MCUpscale_FrameLabel(V); });
	// Not in Java, asked for by the user on 2026-12-26: how much of the graphics memory the game may take, in percent (World/MCWorldManager.cpp TickGraphicsMemory)
	Add(TEXT("vramLimit"), TEXT("Memory Limit"), FMCOption::Int, 80.0, 50.0, 95.0, [](double V) { return FString::Printf(TEXT("%d%%"), (int32)V); });
	// simulationDistance: IntRange(5, 32) default 12 (:1523-1530); DEBUG_ALLOW_LOW_SIM_DISTANCE 2 not the normal build
	Add(TEXT("simulationDistance"), TEXT("options.simulationDistance"), FMCOption::Int, 12.0, 5.0, 32.0,
		[](double V) { return FString::Printf(TEXT("options.chunks %d"), (int)V); });
	Add(TEXT("screenEffectScale"), TEXT("options.screenEffectScale"), FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercentOrOff); // :844-851
	// soundDevice: String, "" default (:961-986); label "" -> options.audioDevice.default else the device name without "OpenAL Soft on "
	Add(TEXT("soundDevice"), TEXT("options.audioDevice"), FMCOption::String, 0.0, 0.0, 0.0,
		[](double) { FString D = GMCOptions.Strings.FindRef(TEXT("soundDevice")); D.RemoveFromStart(TEXT("OpenAL Soft on "), ESearchCase::CaseSensitive); return D.IsEmpty() ? FString(TEXT("options.audioDevice.default")) : D; });
	Add(TEXT("vignette"), TEXT("options.vignette"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :228-230 true
	// weatherRadius: IntRange(3,10) default 10 (:212-219), label options.blocks
	Add(TEXT("weatherRadius"), TEXT("options.weatherRadius"), FMCOption::Int, 10.0, 3.0, 10.0,
		[](double V) { return FString::Printf(TEXT("options.blocks %d"), (int)V); });

	// --- processOptions, Options.java:1594-1666, in that order (after processDumpedOptions :1593) ---
	Add(TEXT("autoJump"), TEXT("options.autoJump"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :517 false
	Add(TEXT("rotateWithMinecart"), TEXT("options.rotateWithMinecart"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :519-521 false
	Add(TEXT("operatorItemsTab"), TEXT("options.operatorItemsTab"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :522 false
	Add(TEXT("autoSuggestions"), TEXT("options.autoSuggestCommands"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :523 true
	Add(TEXT("chatColors"), TEXT("options.chat.color"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :524 true
	Add(TEXT("chatLinks"), TEXT("options.chat.links"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :525 true
	Add(TEXT("chatLinksPrompt"), TEXT("options.chat.links.prompt"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :526 true
	Add(TEXT("discrete_mouse_scroll"), TEXT("options.discrete_mouse_scroll"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :542 false
	Add(TEXT("invertXMouse"), TEXT("options.invertMouseX"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :540 false
	Add(TEXT("invertYMouse"), TEXT("options.invertMouseY"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :541 false
	Add(TEXT("realmsNotifications"), TEXT("options.realmsNotifications.button"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :544-546 true
	Add(TEXT("showSubtitles"), TEXT("options.showSubtitles"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :573-575 false
	Add(TEXT("directionalAudio"), TEXT("options.directionalAudio"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :578-584 false
	Add(TEXT("bobView"), TEXT("options.viewBobbing"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :616 createBoolean("options.viewBobbing", true)
	// toggleCrouch/Sprint/Attack/Use: label KEY_TOGGLE / KEY_HOLD (:617-630)
	auto AddToggle = [&Add](const TCHAR* InKey, const TCHAR* InCaption) {
		Add(InKey, InCaption, FMCOption::Bool, 0.0, 0.0, 1.0,
			[](double V) { return V != 0.0 ? FString(TEXT("options.key.toggle")) : FString(TEXT("options.key.hold")); });
	};
	AddToggle(TEXT("toggleCrouch"), TEXT("key.sneak")); // :619-621 false
	AddToggle(TEXT("toggleSprint"), TEXT("key.sprint")); // :622-624 false
	AddToggle(TEXT("toggleAttack"), TEXT("key.attack")); // :625-627 false
	AddToggle(TEXT("toggleUse"), TEXT("key.use")); // :628-630 false
	// sprintWindow: IntRange(0,10) default 7 (:632-641), label 0 -> options.off else options.value
	Add(TEXT("sprintWindow"), TEXT("options.sprintWindow"), FMCOption::Int, 7.0, 0.0, 10.0,
		[](double V) { return V == 0.0 ? FString(TEXT("options.off")) : FString::Printf(TEXT("options.value %d"), (int)V); });
	Add(TEXT("darkMojangStudiosBackground"), TEXT("options.darkMojangStudiosBackgroundColor"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :91-93 false
	Add(TEXT("hideLightningFlashes"), TEXT("options.hideLightningFlashes"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :95-97 false
	Add(TEXT("hideSplashTexts"), TEXT("options.hideSplashTexts"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :99-101 false
	// sensitivity: UnitDouble 0..1 default 0.5 (:102-108); label 0 -> min, 1 -> max, else percentValueLabel(2.0*value)
	Add(TEXT("mouseSensitivity"), TEXT("options.sensitivity"), FMCOption::Float, 0.5, 0.0, 1.0,
		[](double V) {
			if (V == 0.0) return FString(TEXT("options.sensitivity.min"));
			if (V == 1.0) return FString(TEXT("options.sensitivity.max"));
			return MCOptPercent(2.0 * V);
		});
	Add(TEXT("damageTiltStrength"), TEXT("options.damageTiltStrength"), FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercentOrOff); // :890-897
	Add(TEXT("highContrast"), TEXT("options.accessibility.high_contrast"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :328-340 false
	Add(TEXT("highContrastBlockOutline"), TEXT("options.accessibility.high_contrast_block_outline"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :342-344 false
	Add(TEXT("narratorHotkey"), TEXT("options.accessibility.narrator_hotkey"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :345-353 true
	// Not in Java, asked for by the user on 2026-12-27: both off, they are on the page Accessibility
	Add(TEXT("scrollSettings"), TEXT("Scroll to Change Settings"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // MCOptions_WheelCycles
	Add(TEXT("perspectiveWhileTyping"), TEXT("Change View in Chat"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // MCUnrealPlayerController.cpp MCTogglePerspective
	// resourcePacks / incompatibleResourcePacks: List<String> saved as GSON json (:1621-1622), empty list -> "[]"
	Add(TEXT("resourcePacks"), TEXT(""), FMCOption::String, 0.0, 0.0, 0.0, [](double) { return FString(TEXT("[]")); });
	Add(TEXT("incompatibleResourcePacks"), TEXT(""), FMCOption::String, 0.0, 0.0, 0.0, [](double) { return FString(TEXT("[]")); });
	Add(TEXT("lastServer"), TEXT(""), FMCOption::String, 0.0, 0.0, 0.0, [](double) { return FString(); }); // :1623 lastMpIp default "" (:806)
	Add(TEXT("lang"), TEXT(""), FMCOption::String, 0.0, 0.0, 0.0, [](double) { return FString(TEXT("en_us")); }); // :960 languageCode = "en_us", :1624
	// chatVisibility: LEGACY_CODEC int id (:277-289, ChatVisiblity.java:10-12), label value.caption()
	Add(TEXT("chatVisibility"), TEXT("options.chat.visibility"), FMCOption::Int, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.chat.visibility.full"), TEXT("options.chat.visibility.system"), TEXT("options.chat.visibility.hidden") }, V); });
	// chatOpacity: percentValueLabel(value*0.9+0.1) (:290-297)
	Add(TEXT("chatOpacity"), TEXT("options.chat.opacity"), FMCOption::Float, 1.0, 0.0, 1.0,
		[](double V) { return MCOptPercent(V * 0.9 + 0.1); });
	Add(TEXT("chatLineSpacing"), TEXT("options.chat.line_spacing"), FMCOption::Float, 0.0, 0.0, 1.0, MCOptPercent); // :298-300
	Add(TEXT("textBackgroundOpacity"), TEXT("options.accessibility.text_background_opacity"), FMCOption::Float, 0.5, 0.0, 1.0, MCOptPercent); // :311-318
	// backgroundForChatOnly: label chat / everywhere translatable (:585-594), default true
	Add(TEXT("backgroundForChatOnly"), TEXT("options.accessibility.text_background"), FMCOption::Bool, 1.0, 0.0, 1.0,
		[](double V) { return V != 0.0 ? FString(TEXT("options.accessibility.text_background.chat")) : FString(TEXT("options.accessibility.text_background.everywhere")); });
	Add(TEXT("hideServerAddress"), TEXT(""), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // plain field :355, :1630
	Add(TEXT("advancedItemTooltips"), TEXT(""), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // plain field :356, :1631
	Add(TEXT("pauseOnLostFocus"), TEXT(""), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // plain field :357, :1632
	Add(TEXT("overrideWidth"), TEXT(""), FMCOption::Int, 0.0, 0.0, 65535.0, MCOptGenericInt); // plain field :367, :1633
	Add(TEXT("overrideHeight"), TEXT(""), FMCOption::Int, 0.0, 0.0, 65535.0, MCOptGenericInt); // plain field :368, :1634
	// chatWidth/chatHeight: pixelValueLabel(caption, ChatComponent.getWidth/getHeight) (:377-400); floor(pct*280+40) / floor(pct*160+20) (ChatComponent.java:400-409)
	Add(TEXT("chatHeightFocused"), TEXT("options.chat.height.focused"), FMCOption::Float, 1.0, 0.0, 1.0,
		[](double V) { return FString::Printf(TEXT("options.pixel_value %d"), (int)(V * 160.0 + 20.0)); }); // :393-400
	Add(TEXT("chatDelay"), TEXT("options.chat.delay_instant"), FMCOption::Float, 0.0, 0.0, 6.0,
		[](double V) { return V <= 0.0 ? FString(TEXT("options.chat.delay_none")) : FString::Printf(TEXT("options.chat.delay %.1f"), V); }); // :401-411 IntRange(0,60)/10
	// chatHeightUnfocused default ChatComponent.defaultUnfocusedPct() = 70.0/(getHeight(1.0)-20) = 70/160 (:385-392, ChatComponent.java:412-416)
	Add(TEXT("chatHeightUnfocused"), TEXT("options.chat.height.unfocused"), FMCOption::Float, 70.0 / 160.0, 0.0, 1.0,
		[](double V) { return FString::Printf(TEXT("options.pixel_value %d"), (int)(V * 160.0 + 20.0)); });
	// chatScale: 0 -> optionStatus off label else percentValueLabel(value) (:369-376)
	Add(TEXT("chatScale"), TEXT("options.chat.scale"), FMCOption::Float, 1.0, 0.0, 1.0,
		[](double V) { return V == 0.0 ? FString(TEXT("options.off")) : MCOptPercent(V); });
	Add(TEXT("chatWidth"), TEXT("options.chat.width"), FMCOption::Float, 1.0, 0.0, 1.0,
		[](double V) { return FString::Printf(TEXT("options.pixel_value %d"), (int)(V * 280.0 + 40.0)); }); // :377-384
	// notificationDisplayTime: stored double 0.5..10 via IntRange(5,100)/10 (:413-421), label options.multiplier value
	Add(TEXT("notificationDisplayTime"), TEXT("options.notifications.display_time"), FMCOption::Float, 1.0, 0.5, 10.0,
		[](double V) { return FString::Printf(TEXT("options.multiplier %.1f"), V); });
	Add(TEXT("useNativeTransport"), TEXT(""), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // plain field :464, :1641
	// mainHand: StringRepresentable left/right (:359-366, HumanoidArm.java:11-14,38-40), default RIGHT, label value.caption()
	Add(TEXT("mainHand"), TEXT("options.mainHand"), FMCOption::Enum, 1.0, 0.0, 1.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.mainHand.left"), TEXT("options.mainHand.right") }, V); },
		TArray<FString>{ TEXT("left"), TEXT("right") });
	// attackIndicator: LEGACY_CODEC int, OFF(0)/CROSSHAIR(1)/HOTBAR(2) default CROSSHAIR (:465-472, AttackIndicatorStatus.java:10-12)
	Add(TEXT("attackIndicator"), TEXT("options.attackIndicator"), FMCOption::Int, 1.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.off"), TEXT("options.attack.crosshair"), TEXT("options.attack.hotbar") }, V); });
	// tutorialStep: plain enum saved via getName (:473, :1644, TutorialSteps.java:6-11), default MOVEMENT
	Add(TEXT("tutorialStep"), TEXT(""), FMCOption::String, 0.0, 0.0, 5.0, [](double) { return FString(TEXT("movement")); },
		TArray<FString>{ TEXT("movement"), TEXT("find_tree"), TEXT("punch_tree"), TEXT("open_inventory"), TEXT("craft_planks"), TEXT("none") });
	// mouseWheelSensitivity: stored log-mapped double, logMouse(v) = 10^(v/100) (:482-490, :1230-1232): -200..100 -> 0.01..10, default logMouse(0) = 1
	// label: Component.literal(String.format("%.2f", value)) (:485)
	Add(TEXT("mouseWheelSensitivity"), TEXT("options.mouseWheelSensitivity"), FMCOption::Float, 1.0, 0.01, 10.0,
		[](double V) { return FString::Printf(TEXT("%.2f"), V); });
	Add(TEXT("allowCursorChanges"), TEXT("options.allowCursorChanges"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :492-499 true
	Add(TEXT("quitShortcuts"), TEXT("options.quitShortcuts"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :501-508 true
	Add(TEXT("ctrlClickEmulatesRightClick"), TEXT("options.ctrlClickEmulatesRightClick"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :510-515 false
	Add(TEXT("glDebugVerbosity"), TEXT(""), FMCOption::Int, 1.0, 0.0, 3.0, MCOptGenericInt); // plain field :516, :1649
	Add(TEXT("skipMultiplayerWarning"), TEXT(""), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // plain field :642, :1650
	Add(TEXT("hideMatchedNames"), TEXT("options.hideMatchedNames"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :644-646 true
	Add(TEXT("joinedFirstServer"), TEXT(""), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // plain field :474, :1652
	Add(TEXT("syncChunkWrites"), TEXT(""), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // plain field :1005, :1653; default Util.getPlatform()==OS.WINDOWS (:1531)
	Add(TEXT("showAutosaveIndicator"), TEXT("options.autosaveIndicator"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :647 true
	Add(TEXT("allowServerListing"), TEXT("options.allowServerListing"), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // :548-550 true
	Add(TEXT("inGameNotification"), TEXT("options.inGameNotification"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :555-557 false
	// sharePresence: StringRepresentable none/limited/all (:558-568, PresenceSharing.java:11-13), default ALL, label value.getTranslation()
	Add(TEXT("sharePresence"), TEXT("options.sharePresence"), FMCOption::Enum, 2.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.sharePresence.none"), TEXT("options.sharePresence.limited"), TEXT("options.sharePresence.all") }, V); },
		TArray<FString>{ TEXT("none"), TEXT("limited"), TEXT("all") });
	Add(TEXT("onlyShowSecureChat"), TEXT("options.onlyShowSecureChat"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :649-651 false
	Add(TEXT("saveChatDrafts"), TEXT("options.chat.drafts"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :653-655 false
	Add(TEXT("panoramaScrollSpeed"), TEXT("options.accessibility.panorama_speed"), FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercent); // :319-326, process name :1660
	Add(TEXT("telemetryOptInExtra"), TEXT("options.telemetry.button"), FMCOption::Bool, 0.0, 0.0, 1.0, MCOptBool); // :827-842 false
	Add(TEXT("onboardAccessibility"), TEXT(""), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // plain field :987, :1662
	// menuBackgroundBlurriness: IntRange(0,10) default 5 (:302-310), label genericValueOrOffLabel
	Add(TEXT("menuBackgroundBlurriness"), TEXT("options.accessibility.menu_background_blurriness"), FMCOption::Int, 5.0, 0.0, 10.0, MCOptGenericIntOrOff);
	Add(TEXT("startedCleanly"), TEXT(""), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool); // plain field :1006, :1664
	// musicToast: StringRepresentable never/pause/pause_and_toast, default NEVER (:997-1004, MusicToastDisplayState.java:8-10)
	Add(TEXT("musicToast"), TEXT("options.musicToast"), FMCOption::Enum, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.musicToast.never"), TEXT("options.musicToast.pauseMenu"), TEXT("options.musicToast.pauseMenuAndToast") }, V); },
		TArray<FString>{ TEXT("never"), TEXT("pause"), TEXT("pause_and_toast") });
	// musicFrequency: StringRepresentable DEFAULT/FREQUENT/CONSTANT (:989-996, MusicManager.java:157-159,190), default DEFAULT
	Add(TEXT("musicFrequency"), TEXT("options.music_frequency"), FMCOption::Enum, 0.0, 0.0, 2.0,
		[](double V) { return MCOptEnumText(TArray<FString>{ TEXT("options.music_frequency.default"), TEXT("options.music_frequency.frequent"), TEXT("options.music_frequency.constant") }, V); },
		TArray<FString>{ TEXT("DEFAULT"), TEXT("FREQUENT"), TEXT("CONSTANT") });

	KeysLineAfter = List.Num(); // the key_ lines are written after this point, soundCategory_ and modelPart_ after them (:1668-1691)

	// --- key mappings in keyMappings array order (Options.java:762-802); defaults from the KeyMapping fields (:656-735) ---
	// Name = KeyMapping name, Category = KeyMapping.Category, DefaultKey = InputConstants key name (InputConstants.java:346-433,559-560)
	auto AddKey = [this](const TCHAR* InName, const TCHAR* InCategory, const TCHAR* InDefault) {
		FMCKeyMapping K; K.Name = InName; K.Category = InCategory; K.DefaultKey = InDefault; K.Key = InDefault;
		Keys.Add(MoveTemp(K));
	};
	AddKey(TEXT("key.attack"), TEXT("GAMEPLAY"), TEXT("key.mouse.left")); // :668-670
	AddKey(TEXT("key.use"), TEXT("GAMEPLAY"), TEXT("key.mouse.right")); // :667
	AddKey(TEXT("key.forward"), TEXT("MOVEMENT"), TEXT("key.keyboard.w")); // keyUp :656, 26 = w
	AddKey(TEXT("key.left"), TEXT("MOVEMENT"), TEXT("key.keyboard.a")); // keyLeft :657, 4 = a
	AddKey(TEXT("key.back"), TEXT("MOVEMENT"), TEXT("key.keyboard.s")); // keyDown :658, 22 = s
	AddKey(TEXT("key.right"), TEXT("MOVEMENT"), TEXT("key.keyboard.d")); // keyRight :659, 7 = d
	AddKey(TEXT("key.jump"), TEXT("MOVEMENT"), TEXT("key.keyboard.space")); // keyJump :660, 44 = space
	AddKey(TEXT("key.sneak"), TEXT("MOVEMENT"), TEXT("key.keyboard.left.shift")); // keyShift :661, 225 (InputConstants.java:560)
	AddKey(TEXT("key.sprint"), TEXT("MOVEMENT"), TEXT("key.keyboard.left.control")); // keySprint :662, 224 = left.control (InputConstants.java:559)
	AddKey(TEXT("key.drop"), TEXT("INVENTORY"), TEXT("key.keyboard.q")); // :665, 20 = q
	AddKey(TEXT("key.inventory"), TEXT("INVENTORY"), TEXT("key.keyboard.e")); // :663, 8 = e
	AddKey(TEXT("key.chat"), TEXT("MULTIPLAYER"), TEXT("key.keyboard.t")); // :672, 23 = t
	AddKey(TEXT("key.playerlist"), TEXT("MULTIPLAYER"), TEXT("key.keyboard.tab")); // :673, 43 = tab
	AddKey(TEXT("key.pickItem"), TEXT("GAMEPLAY"), TEXT("key.mouse.middle")); // :671, MOUSE 2 (InputConstants.java:349)
	AddKey(TEXT("key.command"), TEXT("MULTIPLAYER"), TEXT("key.keyboard.slash")); // :674, 56 = slash (InputConstants.java:407)
	AddKey(TEXT("key.friends"), TEXT("MULTIPLAYER"), TEXT("key.keyboard.o")); // :675, 18 = o
	AddKey(TEXT("key.otherPlayers"), TEXT("MULTIPLAYER"), TEXT("key.keyboard.p")); // :676, 19 = p
	AddKey(TEXT("key.toggleGui"), TEXT("MISC"), TEXT("key.keyboard.f1")); // :683, 58 = f1
	AddKey(TEXT("key.toggleSpectatorShaderEffects"), TEXT("MISC"), TEXT("key.keyboard.f4")); // :684, 61 = f4
	AddKey(TEXT("key.screenshot"), TEXT("MISC"), TEXT("key.keyboard.f2")); // :677, 59 = f2
	AddKey(TEXT("key.togglePerspective"), TEXT("MISC"), TEXT("key.keyboard.f5")); // :678, 62 = f5
	AddKey(TEXT("key.smoothCamera"), TEXT("MISC"), TEXT("key.keyboard.unknown")); // :679, InputConstants.UNKNOWN (:346)
	AddKey(TEXT("key.fullscreen"), TEXT("MISC"), TEXT("key.keyboard.f11")); // :680, 68 = f11
	AddKey(TEXT("key.spectatorOutlines"), TEXT("SPECTATOR"), TEXT("key.keyboard.unknown")); // :698
	AddKey(TEXT("key.spectatorHotbar"), TEXT("SPECTATOR"), TEXT("key.mouse.middle")); // :699, MOUSE 2
	AddKey(TEXT("key.swapOffhand"), TEXT("INVENTORY"), TEXT("key.keyboard.f")); // :664, 9 = f
	AddKey(TEXT("key.repeatRecipeOrTrade"), TEXT("INVENTORY"), TEXT("key.keyboard.r")); // :666, 21 = r
	AddKey(TEXT("key.saveToolbarActivator"), TEXT("CREATIVE"), TEXT("key.keyboard.c")); // :696, 6 = c
	AddKey(TEXT("key.loadToolbarActivator"), TEXT("CREATIVE"), TEXT("key.keyboard.x")); // :697, 27 = x
	AddKey(TEXT("key.advancements"), TEXT("MISC"), TEXT("key.keyboard.l")); // :681, 15 = l
	AddKey(TEXT("key.quickActions"), TEXT("MISC"), TEXT("key.keyboard.g")); // :682, 10 = g
	AddKey(TEXT("key.debug.overlay"), TEXT("DEBUG"), TEXT("key.keyboard.f3")); // :700, 60 = f3
	AddKey(TEXT("key.debug.modifier"), TEXT("DEBUG"), TEXT("key.keyboard.f3")); // :701, 60 = f3
	for (int32 Slot = 1; Slot <= 9; ++Slot) // keyHotbarSlots :685-695, 30..38 = keyboard.1..9
	{
		AddKey(*FString::Printf(TEXT("key.hotbar.%d"), Slot), TEXT("INVENTORY"), *FString::Printf(TEXT("key.keyboard.%d"), Slot));
	}
	// debugKeys in Stream.of order (:736-761)
	AddKey(TEXT("key.debug.reloadChunk"), TEXT("DEBUG"), TEXT("key.keyboard.a")); // :703, 4 = a
	AddKey(TEXT("key.debug.showHitboxes"), TEXT("DEBUG"), TEXT("key.keyboard.b")); // :704, 5 = b
	AddKey(TEXT("key.debug.clearChat"), TEXT("DEBUG"), TEXT("key.keyboard.d")); // :705, 7 = d
	AddKey(TEXT("key.debug.crash"), TEXT("DEBUG"), TEXT("key.keyboard.c")); // :702, 6 = c
	AddKey(TEXT("key.debug.showChunkBorders"), TEXT("DEBUG"), TEXT("key.keyboard.g")); // :706, 10 = g
	AddKey(TEXT("key.debug.showAdvancedTooltips"), TEXT("DEBUG"), TEXT("key.keyboard.h")); // :707-709, 11 = h
	AddKey(TEXT("key.debug.copyRecreateCommand"), TEXT("DEBUG"), TEXT("key.keyboard.i")); // :710-712, 12 = i
	AddKey(TEXT("key.debug.spectate"), TEXT("DEBUG"), TEXT("key.keyboard.n")); // :713, 17 = n
	AddKey(TEXT("key.debug.switchGameMode"), TEXT("DEBUG"), TEXT("key.keyboard.f4")); // :714, 61 = f4
	AddKey(TEXT("key.debug.debugOptions"), TEXT("DEBUG"), TEXT("key.keyboard.f6")); // :715, 63 = f6
	AddKey(TEXT("key.debug.focusPause"), TEXT("DEBUG"), TEXT("key.keyboard.p")); // :716, 19 = p
	AddKey(TEXT("key.debug.dumpDynamicTextures"), TEXT("DEBUG"), TEXT("key.keyboard.s")); // :717-719, 22 = s
	AddKey(TEXT("key.debug.reloadResourcePacks"), TEXT("DEBUG"), TEXT("key.keyboard.t")); // :720-722, 23 = t
	AddKey(TEXT("key.debug.profiling"), TEXT("DEBUG"), TEXT("key.keyboard.l")); // :723, 15 = l
	AddKey(TEXT("key.debug.copyLocation"), TEXT("DEBUG"), TEXT("key.keyboard.c")); // :724, 6 = c
	AddKey(TEXT("key.debug.dumpVersion"), TEXT("DEBUG"), TEXT("key.keyboard.v")); // :725, 25 = v
	AddKey(TEXT("key.debug.profilingChart"), TEXT("DEBUG"), TEXT("key.keyboard.1")); // :726, 30 = 1
	AddKey(TEXT("key.debug.fpsCharts"), TEXT("DEBUG"), TEXT("key.keyboard.2")); // :727, 31 = 2
	AddKey(TEXT("key.debug.networkCharts"), TEXT("DEBUG"), TEXT("key.keyboard.3")); // :728, 32 = 3
	AddKey(TEXT("key.debug.lightmapTexture"), TEXT("DEBUG"), TEXT("key.keyboard.4")); // :729, 33 = 4
	AddKey(TEXT("key.debug.improvedTransparency"), TEXT("DEBUG"), TEXT("key.keyboard.x")); // keyDebugSwitchTranslucencyMode :730-732, 27 = x
	AddKey(TEXT("key.debug.environmentAttributeOptions"), TEXT("DEBUG"), TEXT("key.keyboard.5")); // :733-735, 34 = 5

	// --- soundCategory_<name> in SoundSource order (Options.java:569-571, :1681-1683; SoundSource.java:4-14) ---
	// createSoundSliderOptionInstance (:1354-1367): UnitDouble 0..1 default 1.0, label percentValueOrOffLabel
	const TCHAR* SoundNames[] = { TEXT("master"), TEXT("music"), TEXT("record"), TEXT("weather"), TEXT("block"), TEXT("hostile"), TEXT("neutral"), TEXT("player"), TEXT("ambient"), TEXT("voice"), TEXT("ui") };
	for (int32 Si = 0; Si < 11; ++Si)
	{
		Add(*FString::Printf(TEXT("soundCategory_%s"), SoundNames[Si]), *FString::Printf(TEXT("soundCategory.%s"), SoundNames[Si]),
			FMCOption::Float, 1.0, 0.0, 1.0, MCOptPercentOrOff);
	}
	// --- modelPart_<id> in PlayerModelPart order (Options.java:1685-1691; PlayerModelPart.java:8-14), all enabled by default (:358) ---
	const TCHAR* PartNames[] = { TEXT("cape"), TEXT("jacket"), TEXT("left_sleeve"), TEXT("right_sleeve"), TEXT("left_pants_leg"), TEXT("right_pants_leg"), TEXT("hat") };
	for (int32 Pi = 0; Pi < 7; ++Pi)
	{
		Add(*FString::Printf(TEXT("modelPart_%s"), PartNames[Pi]), *FString::Printf(TEXT("options.modelPart.%s"), PartNames[Pi]), FMCOption::Bool, 1.0, 0.0, 1.0, MCOptBool);
	}
	// String-typed options get their default raw value (:960 lang, :806 lastMpIp, :1621-1622 packs, TutorialSteps default)
	Strings.Add(TEXT("lang"), TEXT("en_us"));
	Strings.Add(TEXT("lastServer"), TEXT(""));
	Strings.Add(TEXT("resourcePacks"), TEXT("[]"));
	Strings.Add(TEXT("incompatibleResourcePacks"), TEXT("[]"));
	Strings.Add(TEXT("soundDevice"), TEXT(""));
	Strings.Add(TEXT("tutorialStep"), TEXT("movement"));
}

FMCOption* FMCOptions::Find(const FString& Key)
{
	for (FMCOption& O : List) { if (O.Key == Key) return &O; }
	return nullptr;
}

FMCKeyMapping* FMCOptions::FindKey(const FString& Name)
{
	for (FMCKeyMapping& K : Keys) { if (K.Name == Name) return &K; }
	return nullptr;
}

bool MCOptions_WheelCycles() { return GMCOptions.Get(TEXT("scrollSettings")) != 0.0; }

double FMCOptions::Get(const FString& Key) const
{
	const FMCOption* O = const_cast<FMCOptions*>(this)->Find(Key);
	return O != nullptr ? O->Value : 0.0;
}

int32 MCModelPartsMask() // Options.buildPlayerInformation :1911-1915; masks PlayerModelPart.java:8-14
{
	static const TCHAR* PartOpt[7] = { TEXT("modelPart_cape"), TEXT("modelPart_jacket"), TEXT("modelPart_left_sleeve"), TEXT("modelPart_right_sleeve"), TEXT("modelPart_left_pants_leg"), TEXT("modelPart_right_pants_leg"), TEXT("modelPart_hat") };
	int32 Parts = 0;
	for (int32 Pi = 0; Pi < 7; ++Pi) if (GMCOptions.Get(PartOpt[Pi]) != 0.0) Parts |= 1 << Pi;
	return Parts;
}

// Q377: GraphicsPreset.java:110-117 set(): the option is only written when its value differs; the write then fires the
// option's own onSet (OptionInstance.java:157-160), suppressed for the custom callbacks while a preset is applied.
static void MCGPSet(const TCHAR* Key, double V)
{
	if (FMCOption* O = GMCOptions.Find(Key); O != nullptr && O->Value != V) GMCOptions.Set(Key, V);
}
// Q377: the graphicsPreset onSet callback (Options.java:166-174, this::applyGraphicsPreset :1063-1067) -> value.apply(minecraft),
// CL/GraphicsPreset.java:34-108. Enum ids: graphicsPreset fast=0 fancy=1 fabulous=2 ultra_fabulous=3 (our own) custom=4 (MCOptions.cpp:58-60);
// renderClouds false=0 fast=1 true=2 (CloudStatus.java:8-10); particles ALL=0 DECREASED=1 MINIMAL=2 (ParticleStatus.java:10-12);
// prioritizeChunkUpdates NONE=0 PLAYER_AFFECTED=1 NEARBY=2 (PrioritizeChunkUpdates.java:10-12); textureFiltering NONE=0 RGSS=1 ANISOTROPIC=2 (TextureFilteringMethod.java:10-12).
static void MCGraphicsPresetApply()
{
	const FMCOption* Preset = GMCOptions.Find(TEXT("graphicsPreset"));
	if (Preset == nullptr) return;
	const int32 Which = (int32)Preset->Value;
	GMCOptions.bApplyingGraphicsPreset = true; // Options.java:1064
	switch (Which)
	{
	case 0: // FAST, GraphicsPreset.java:38-58, stripped further because the user asked for the bare minimum on 2026-12-26 ("Java:" = the original value). Mipmaps stay: without them the picture flickers and the card reads more
		MCGPSet(TEXT("fabulousLook"), 0.0); MCGPSet(TEXT("ultraLook"), 0.0); // our own
		MCGPSet(TEXT("biomeBlendRadius"), 0.0); // Java: 1.0
		MCGPSet(TEXT("renderDistance"), 8.0);          // :41
		MCGPSet(TEXT("prioritizeChunkUpdates"), 0.0);  // :42 PrioritizeChunkUpdates.NONE
		MCGPSet(TEXT("simulationDistance"), 6.0);      // :43
		MCGPSet(TEXT("ao"), 0.0);                      // :44 false
		MCGPSet(TEXT("renderClouds"), 0.0); // Java: 1.0
		MCGPSet(TEXT("particles"), 2.0); // Java: 1.0
		MCGPSet(TEXT("mipmapLevels"), 2.0);            // :47
		MCGPSet(TEXT("entityShadows"), 0.0);           // :48 false
		MCGPSet(TEXT("entityDistanceScaling"), 0.5); // Java: 0.75
		MCGPSet(TEXT("menuBackgroundBlurriness"), 0.0); // Java: 2.0
		MCGPSet(TEXT("cloudRange"), 32.0);             // :51
		MCGPSet(TEXT("cutoutLeaves"), 0.0);            // :52 false
		MCGPSet(TEXT("improvedFog"), 0.0);             // :53 false
		MCGPSet(TEXT("improvedTransparency"), 0.0);    // :54 false
		MCGPSet(TEXT("weatherRadius"), 3.0); // Java: 5.0
		MCGPSet(TEXT("maxAnisotropyBit"), 1.0);        // :56
		MCGPSet(TEXT("textureFiltering"), 0.0);        // :57 TextureFilteringMethod.NONE
		break;
	case 5: // POTATO, our own: everything the game can do without. Blocks, mobs, light, sounds and all rules stay
		MCGPSet(TEXT("fabulousLook"), 0.0); MCGPSet(TEXT("ultraLook"), 0.0); // what the other presets do not set is left alone here and asked for where it counts (MCOptions_Potato): so nothing stays off afterwards
		MCGPSet(TEXT("biomeBlendRadius"), 0.0); MCGPSet(TEXT("renderDistance"), 5.0); MCGPSet(TEXT("simulationDistance"), 5.0); MCGPSet(TEXT("prioritizeChunkUpdates"), 0.0);
		MCGPSet(TEXT("ao"), 0.0); MCGPSet(TEXT("renderClouds"), 0.0); MCGPSet(TEXT("cloudRange"), 2.0); MCGPSet(TEXT("particles"), 2.0); MCGPSet(TEXT("weatherRadius"), 3.0);
		MCGPSet(TEXT("mipmapLevels"), 1.0); MCGPSet(TEXT("maxAnisotropyBit"), 1.0); MCGPSet(TEXT("textureFiltering"), 0.0); MCGPSet(TEXT("entityShadows"), 0.0); MCGPSet(TEXT("entityDistanceScaling"), 0.5); MCGPSet(TEXT("menuBackgroundBlurriness"), 0.0);
		MCGPSet(TEXT("cutoutLeaves"), 0.0); MCGPSet(TEXT("improvedFog"), 0.0); MCGPSet(TEXT("improvedTransparency"), 0.0);
		break;
	case 1: // FANCY, GraphicsPreset.java:60-80
		MCGPSet(TEXT("fabulousLook"), 0.0); MCGPSet(TEXT("ultraLook"), 0.0); // our own
		MCGPSet(TEXT("biomeBlendRadius"), 2.0);        // :62
		MCGPSet(TEXT("renderDistance"), 16.0);         // :63
		MCGPSet(TEXT("prioritizeChunkUpdates"), 1.0);  // :64 PrioritizeChunkUpdates.PLAYER_AFFECTED
		MCGPSet(TEXT("simulationDistance"), 12.0);     // :65
		MCGPSet(TEXT("ao"), 1.0);                      // :66 true
		MCGPSet(TEXT("renderClouds"), 2.0);            // :67 CloudStatus.FANCY
		MCGPSet(TEXT("particles"), 0.0);               // :68 ParticleStatus.ALL
		MCGPSet(TEXT("mipmapLevels"), 4.0);            // :69
		MCGPSet(TEXT("entityShadows"), 1.0);           // :70 true
		MCGPSet(TEXT("entityDistanceScaling"), 1.0);  // :71
		MCGPSet(TEXT("menuBackgroundBlurriness"), 5.0);// :72
		MCGPSet(TEXT("cloudRange"), 64.0);             // :73
		MCGPSet(TEXT("cutoutLeaves"), 1.0);            // :74 true
		MCGPSet(TEXT("improvedFog"), 1.0);             // :75 true
		MCGPSet(TEXT("improvedTransparency"), 0.0);    // :76 false
		MCGPSet(TEXT("weatherRadius"), 10.0);          // :77
		MCGPSet(TEXT("maxAnisotropyBit"), 1.0);        // :78
		MCGPSet(TEXT("textureFiltering"), 1.0);        // :79 TextureFilteringMethod.RGSS
		break;
	case 2: // FABULOUS, GraphicsPreset.java:82-106
	case 3: // ULTRA FABULOUS, our own: the same with ray traced light
		MCGPSet(TEXT("fabulousLook"), 2.0); MCGPSet(TEXT("ultraLook"), Which == 3 ? 3.0 : 0.0); // our own: the realistic look, balanced
		MCGPSet(TEXT("biomeBlendRadius"), 2.0);        // :84
		MCGPSet(TEXT("renderDistance"), 32.0);         // :85
		MCGPSet(TEXT("prioritizeChunkUpdates"), 1.0);  // :86 PrioritizeChunkUpdates.PLAYER_AFFECTED
		MCGPSet(TEXT("simulationDistance"), 12.0);     // :87
		MCGPSet(TEXT("ao"), 1.0);                      // :88 true
		MCGPSet(TEXT("renderClouds"), 2.0);            // :89 CloudStatus.FANCY
		MCGPSet(TEXT("particles"), 0.0);               // :90 ParticleStatus.ALL
		MCGPSet(TEXT("mipmapLevels"), 4.0);            // :91
		MCGPSet(TEXT("entityShadows"), 1.0);           // :92 true
		MCGPSet(TEXT("entityDistanceScaling"), 1.25);  // :93
		MCGPSet(TEXT("menuBackgroundBlurriness"), 5.0);// :94
		MCGPSet(TEXT("cloudRange"), 128.0);            // :95
		MCGPSet(TEXT("cutoutLeaves"), 1.0);            // :96 true
		MCGPSet(TEXT("improvedFog"), 1.0);             // :97 true
		MCGPSet(TEXT("improvedTransparency"), 1.0);    // :98 true
		MCGPSet(TEXT("weatherRadius"), 10.0);          // :99
		MCGPSet(TEXT("maxAnisotropyBit"), 2.0);        // :100
		// :101-105 anisotropyHasKnownIssues (GpuDevice hints) has no P counterpart — no GpuDevice port; UE anisotropy
		// has no known issues, so the else branch ANISOTROPIC applies.
		MCGPSet(TEXT("textureFiltering"), 2.0);        // :104 TextureFilteringMethod.ANISOTROPIC
		break;
	default: break; // CUSTOM: the switch (GraphicsPreset.java:37-107) has no case, apply() does nothing
	}
	GMCOptions.bApplyingGraphicsPreset = false; // Options.java:1066
}
// Q377: the 18 options whose onSet calls setGraphicsPresetToCustom (Options.java:1433-1440), with their callback lines:
// entityDistanceScaling :119, renderClouds :198, cloudRange :208, weatherRadius :218, cutoutLeaves :224, improvedFog :233,
// improvedTransparency :239, ao :244, prioritizeChunkUpdates :273, menuBackgroundBlurriness :309, mipmapLevels :428,
// maxAnisotropyBit :440, textureFiltering :460, biomeBlendRadius :480, entityShadows :531, particles :950,
// renderDistance :1521, simulationDistance :1529.
static bool MCGPTriggersCustom(const FString& Key)
{
	static const TCHAR* Keys[] = { TEXT("entityDistanceScaling"), TEXT("renderClouds"), TEXT("cloudRange"), TEXT("weatherRadius"),
		TEXT("cutoutLeaves"), TEXT("improvedFog"), TEXT("improvedTransparency"), TEXT("ao"), TEXT("prioritizeChunkUpdates"),
		TEXT("menuBackgroundBlurriness"), TEXT("mipmapLevels"), TEXT("maxAnisotropyBit"), TEXT("textureFiltering"),
		TEXT("biomeBlendRadius"), TEXT("entityShadows"), TEXT("particles"), TEXT("renderDistance"), TEXT("simulationDistance") };
	for (int32 I = 0; I < 18; ++I) if (Key == Keys[I]) return true;
	return false;
}

// options.improvedTransparency: Java's transmittance in depth slices (OitStage) is Unreal's AVBOIT (r.AVBOIT.Support is on by default).
static void MCOptions_ApplyTransparency()
{
	if (IConsoleVariable* N = IConsoleManager::Get().FindConsoleVariable(TEXT("r.AVBOIT.NonNanite"))) if (N->GetInt() != 1) N->Set(1, ECVF_SetByGameSetting); // off by default, and every mesh here is an ordinary one
	if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.OIT.Method"))) { const int32 Want = GMCOptions.Get(TEXT("improvedTransparency")) > 0.0 ? 1 : 0; if (V->GetInt() != Want) V->Set(Want, ECVF_SetByGameSetting); }
}

void FMCOptions::Set(const FString& Key, double V)
{
	FMCOption* O = Find(Key);
	if (O == nullptr) { return; }
	if (O->Type == FMCOption::Float || O->Type == FMCOption::Int || O->Type == FMCOption::Enum) { V = FMath::Clamp(V, O->Min, O->Max); } // codec clamps to its range
	if (O->Type == FMCOption::Int) { V = FMath::FloorToDouble(V); }
	const double OldValue = O->Value;
	O->Value = V;
	if (O->Value == OldValue) return; // OptionInstance.set (:157-160): onValueUpdate fires only when the value changed
	if (Key == TEXT("extendedRenderDistance")) if (FMCOption* R = Find(TEXT("renderDistance"))) { R->Max = V > 0.5 ? 128.0 : 32.0; if (R->Value > R->Max) Set(TEXT("renderDistance"), R->Max); }
	if (Key == TEXT("improvedTransparency")) MCOptions_ApplyTransparency();
	if (Key == TEXT("mipmapLevels")) MCRebuildBlockAtlas(); // Q387 card: the slider rebuilds the block atlas with the new CPU mip chain (no-op before the atlas loads)
	if (Key == TEXT("graphicsPreset")) MCGraphicsPresetApply(); // graphicsPreset onSet (Options.java:173) -> applyGraphicsPreset (:1063-1067)
	else if (!bApplyingGraphicsPreset && MCGPTriggersCustom(Key)) Set(TEXT("graphicsPreset"), 4.0); // setGraphicsPresetToCustom (:1433-1440), guarded by isApplyingGraphicsPreset (:1434); GraphicsPreset.CUSTOM, here 4
}

FIntVector MCOptions_FullscreenMode() // VideoMode.read (VideoMode.java:63-76)
{
	const FString S = GMCOptions.Strings.FindRef(TEXT("fullscreenResolution")); const auto N = [&S](const TCHAR* K) { const FString Q = FString::Printf(TEXT("\"%s\":"), K); const int32 At = S.Find(Q, ESearchCase::CaseSensitive); return At == INDEX_NONE ? 0 : FMath::RoundToInt32(FCString::Atod(*S.Mid(At + Q.Len()))); };
	const FIntVector M(N(TEXT("width")), N(TEXT("height")), N(TEXT("refresh_rate"))); return M.X > 0 && M.Y > 0 ? M : FIntVector::ZeroValue;
}

// What Minecraft.<init> (:452-470) and Window (:251, :749) do with the options once, after the first load: startedCleanly, overrideWidth / overrideHeight, quitShortcuts.
// Not without a window and not in automated runs, whose options.txt must stay as it is.
static void MCOptions_Startup(const FString& File)
{
	static bool bDone = false; if (bDone) return; bDone = true;
	if (FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen")) || FParse::Param(FCommandLine::Get(), TEXT("mcnoinput")) || !GEngine || !GEngine->GameViewport) return;
	const bool bWasClean = GMCOptions.Get(TEXT("startedCleanly")) != 0.0; GMCOptions.Set(TEXT("startedCleanly"), 0.0);
	if (!bWasClean) { GMCOptions.Set(TEXT("fullscreen"), 0.0); UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: the last start did not finish, fullscreen is turned off")); }
	GMCOptions.Save(File);
	const int32 W = (int32)GMCOptions.Get(TEXT("overrideWidth")), H = (int32)GMCOptions.Get(TEXT("overrideHeight"));
	if (W > 0 && H > 0 && GMCOptions.Get(TEXT("fullscreen")) == 0.0) FSystemResolution::RequestResolutionChange(W, H, EWindowMode::Windowed);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([File](float) // onGameLoadFinished (:792-804): the first screen is there
	{
		static int32 Ticks = 0; if (++Ticks < 4 || (GMCBootState != EMCBootState::Playing && GMCMenuLoading.Active())) return true;
		GMCOptions.Set(TEXT("startedCleanly"), 1.0); GMCOptions.Save(File); return false;
	}), 0.5f);
#if PLATFORM_WINDOWS
	GEngine->GameViewport->OnWindowCloseRequested().BindLambda([] // Window.onQuitRequested: with quitShortcuts off, Alt + F4 does not close the game (InputQuirks.java:19-22)
	{
		return GMCOptions.Get(TEXT("quitShortcuts")) != 0.0 || !((::GetAsyncKeyState(VK_MENU) & 0x8000) && (::GetAsyncKeyState(VK_F4) & 0x8000));
	});
#endif
}

void FMCOptions::Load(const FString& File)
{
	ON_SCOPE_EXIT { if (this == &GMCOptions) MCOptions_Startup(File); };
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *File)) { return; } // load() returns early when the file does not exist, Options.java:1696-1698
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, /*bTrimWhitespace=*/false);
	for (const FString& Line : Lines)
	{
		const FString S = Line.TrimEnd();
		int32 Colon = INDEX_NONE;
		if (!S.FindChar(TEXT(':'), Colon)) { continue; } // OPTION_SPLITTER needs a ':' pair or the line is skipped, Options.java:1705-1709
		const FString Key = S.Left(Colon);
		const FString Raw = S.Mid(Colon + 1), Val = Raw.Len() > 1 && Raw.StartsWith(TEXT("\"")) && Raw.EndsWith(TEXT("\"")) && !Raw.Contains(TEXT("\\")) ? Raw.Mid(1, Raw.Len() - 2) : Raw; // Java writes the names of an option's values as JSON, in quotes; both are read
		if (Key.StartsWith(TEXT("key_"))) // key mappings: "key_" + name, Options.java:1668-1679
		{
			if (FMCKeyMapping* K = FindKey(Key.Mid(4)))
			{
				K->Key = Val; // InputConstants.getKey (:201-215): a name nobody knows unbinds the key (Options.java:1671-1677)
				if (Val != TEXT("key.keyboard.unknown") && !MCBoundKeyKnown(Val)) { UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: unknown key name %s for %s, unbinding"), *Val, *K->Name); K->Key = TEXT("key.keyboard.unknown"); }
			}
			continue;
		}
		if (Key == TEXT("fullscreenResolution")) { Strings.Add(Key, Val); continue; } // the video mode as JSON (:1804)
		FMCOption* O = Find(Key);
		if (O == nullptr) { continue; }
		switch (O->Type)
		{
		case FMCOption::Bool: O->Value = Val == TEXT("true") ? 1.0 : 0.0; break; // isTrue, Options.java:1764-1767,1814-1816
		case FMCOption::Int: { int32 N = 0; if (LexTryParseString(N, *Val)) { O->Value = (double)N; } } break; // Integer.parseInt, keep current on failure :1750-1761
		case FMCOption::Float:
			if (Val == TEXT("true")) { O->Value = 1.0; }
			else if (Val == TEXT("false")) { O->Value = 0.0; }
			else { double F = 0.0; if (LexTryParseString(F, *Val)) { O->Value = F; } } // Float.parseFloat, keep current on failure :1789-1794
			break;
		case FMCOption::Enum:
		{
			int32 Idx = O->EnumKeys.IndexOfByKey(Val);
			if (Idx != INDEX_NONE) { O->Value = (double)Idx; } // StringRepresentable codec parse, :1742-1745
			break;
		}
		case FMCOption::String: Strings.Add(Key, Val); break; // firstNonNull(getValue(name), current), :1770-1772
		}
	}
	for (FMCOption& O : List) if (O.Type == FMCOption::Int && (O.Key.StartsWith(TEXT("ultra")) || O.Key.StartsWith(TEXT("fabulous")) || O.Key == TEXT("vramLimit"))) O.Value = FMath::Clamp(O.Value, O.Min, O.Max); // our own: a number out of range means the nearest one
	if (FMCOption* W = Find(TEXT("workerThreads")); W && (W->Value < 0.0 || W->Value > W->Max)) W->Value = 0.0; // the file comes from a computer with more threads: automatic again
	if (FMCOption* E = Find(TEXT("extendedRenderDistance"))) if (FMCOption* R = Find(TEXT("renderDistance"))) { if (R->Value > 32.0) E->Value = 1.0; R->Max = E->Value > 0.5 ? 128.0 : 32.0; R->Value = FMath::Clamp(R->Value, R->Min, R->Max); } // a file from before the switch existed: more than 32 turns it on
	MCOptions_ApplyTransparency();
}

void FMCOptions::Save(const FString& File) const
{
	FString Out;
	Out += FString::Printf(TEXT("version:%d\n"), MC264::DataVersion); // "version:" + dataVersion, Options.java:1835; DataVersion from Net/MCProtocol.h:11
	// List[0,KeysLineAfter): the processDumpedOptions + processOptions options, in write order (:1592-1666)
	for (int32 I = 0; I < KeysLineAfter && List.IsValidIndex(I); ++I)
	{
		const FMCOption& O = List[I];
		Out += O.Key + TEXT(":");
		switch (O.Type)
		{
		case FMCOption::Bool: Out += O.Value != 0.0 ? TEXT("true") : TEXT("false"); break; // writer.println(boolean), :1862-1866
		case FMCOption::Int: Out += LexToString((int32)O.Value); break; // writer.println(int), :1855-1859
		case FMCOption::Float: Out += FString::Printf(TEXT("%g"), O.Value); break; // writer.println(float), :1876-1880
		case FMCOption::Enum:
		{
			const int32 Idx = FMath::Clamp((int)O.Value, 0, O.EnumKeys.Num() - 1);
			Out += O.EnumKeys.IsValidIndex(Idx) ? O.EnumKeys[Idx] : FString(); // StringRepresentable serialized name, codec encodeStart :1844-1852
			break;
		}
		case FMCOption::String: Out += Strings.FindRef(O.Key); break; // writer.println(value), :1869-1873
		}
		Out += TEXT("\n");
	}
	// key_<name> lines after the options (:1668-1679)
	for (const FMCKeyMapping& K : Keys) { Out += FString::Printf(TEXT("key_%s:%s\n"), *K.Name, *K.Key); }
	// soundCategory_ (:1681-1683) and modelPart_ (:1685-1691) lines last; every remaining entry is Float or Bool
	for (int32 I = KeysLineAfter; I < List.Num(); ++I)
	{
		const FMCOption& O = List[I];
		Out += O.Key + TEXT(":");
		if (O.Type == FMCOption::Float) { Out += FString::Printf(TEXT("%g"), O.Value); }
		else { Out += O.Value != 0.0 ? TEXT("true") : TEXT("false"); }
		Out += TEXT("\n");
	}
	if (const FString Mode = Strings.FindRef(TEXT("fullscreenResolution")); !Mode.IsEmpty()) Out += TEXT("fullscreenResolution:") + Mode + TEXT("\n"); // :1890-1893
	const FString New = File + TEXT(".new"); // whole or not at all: a write cut short left a file whose missing lines came back as defaults
	if (FFileHelper::SaveStringToFile(Out, *New) && IFileManager::Get().Move(*File, *New, true, true)) return;
	IFileManager::Get().Delete(*New, false, true, true); if (!FFileHelper::SaveStringToFile(Out, *File)) UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: %s could not be written"), *File);
}

FMCOptions GMCOptions;
bool MCOptions_Potato() { return (int32)GMCOptions.Get(TEXT("graphicsPreset")) == 5; }
