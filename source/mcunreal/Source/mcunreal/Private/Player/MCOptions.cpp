#include "Player/MCOptions.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Gui/MCChat.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Net/MCProtocol.h"
#include "Render/MCTextureUtil.h"
#include "Render/MCUpscale.h"
#include "Thread/MeshJobPool.h"
#include "UnrealEngine.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

// How a value is written: "*40+70" counts it first; "70:text" for this number; "=%d" for all others; or one text for each number, with "|" between them. "!" is worked out below.
struct FRow { const TCHAR *Key, *Caption; FMCOption::EType Type; double Default, Min = 0, Max = 1; const TCHAR *Says = TEXT("options.off|options.on"), *Names = TEXT(""); };
static const FRow Rows[] = {
	{ TEXT("ao"), TEXT("options.ao"), FMCOption::Bool, 1 },
	{ TEXT("biomeBlendRadius"), TEXT("options.biomeBlendRadius"), FMCOption::Int, 2, 0, 7, TEXT("*2+1 =options.biomeBlendRadius.%d") },
	{ TEXT("chunkSectionFadeInTime"), TEXT("options.chunkFade"), FMCOption::Float, 0.75, 0, 2, TEXT("0:options.chunkFade.none;=options.chunkFade.seconds %.2f") },
	{ TEXT("cutoutLeaves"), TEXT("options.cutoutLeaves"), FMCOption::Bool, 1 },
	{ TEXT("enableVsync"), TEXT("options.vsync"), FMCOption::Bool, 1 },
	{ TEXT("entityDistanceScaling"), TEXT("options.entityDistanceScaling"), FMCOption::Float, 1, 0.5, 5, TEXT("*100 =%d%") },
	{ TEXT("entityShadows"), TEXT("options.entityShadows"), FMCOption::Bool, 1 },
	{ TEXT("forceUnicodeFont"), TEXT("options.forceUnicodeFont"), FMCOption::Bool, 0 },
	{ TEXT("japaneseGlyphVariants"), TEXT("options.japaneseGlyphVariants"), FMCOption::Bool, 0 },
	{ TEXT("fov"), TEXT("options.fov"), FMCOption::Float, 0, -1, 1, TEXT("*40+70 70:options.fov.min;110:options.fov.max;=%d") },
	{ TEXT("fovEffectScale"), TEXT("options.fovEffectScale"), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("darknessEffectScale"), TEXT("options.darknessEffectScale"), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("glintSpeed"), TEXT("options.glintSpeed"), FMCOption::Float, 0.5, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("glintStrength"), TEXT("options.glintStrength"), FMCOption::Float, 0.75, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("preferredGraphicsBackend"), TEXT("options.graphicsApi"), FMCOption::Enum, 0, 0, 1, TEXT("DirectX 12|Vulkan"), TEXT("default|vulkan") },
	{ TEXT("preferDXGIPresent"), TEXT("options.preferDXGIPresent.experimental"), FMCOption::Bool, 0 },
	{ TEXT("graphicsPreset"), TEXT("options.graphics.preset"), FMCOption::Enum, 1, 0, 5, TEXT("options.graphics.fast|options.graphics.fancy|options.graphics.fabulous|Ultra!|options.graphics.custom|Potato"), TEXT("fast|fancy|fabulous|ultra_fabulous|custom|potato") },
	{ TEXT("prioritizeChunkUpdates"), TEXT("options.prioritizeChunkUpdates"), FMCOption::Int, 0, 0, 2, TEXT("options.prioritizeChunkUpdates.none|options.prioritizeChunkUpdates.byPlayer|options.prioritizeChunkUpdates.nearby") },
	{ TEXT("fullscreen"), TEXT("options.fullscreen"), FMCOption::Bool, 0 },
	{ TEXT("exclusiveFullscreen"), TEXT("options.exclusiveFullscreen"), FMCOption::Bool, 0 },
	{ TEXT("macFullscreenMenuVisibility"), TEXT("options.macFullscreenMenuVisibility"), FMCOption::Bool, 0 },
	{ TEXT("gamma"), TEXT("options.gamma"), FMCOption::Float, 0.5, 0, 1, TEXT("*100 0:options.gamma.min;50:options.gamma.default;100:options.gamma.max;=%d") },
	{ TEXT("guiScale"), TEXT("options.guiScale"), FMCOption::Int, 0, 0, 2147483646, TEXT("0:options.guiScale.auto;=%d") },
	{ TEXT("debugGuiScale"), TEXT("options.guiScale"), FMCOption::Int, 0, -1, 2147483646, TEXT("-1:options.debugGuiScale.unchanged;0:options.guiScale.auto;=%d") },
	{ TEXT("maxAnisotropyBit"), TEXT("options.maxAnisotropy"), FMCOption::Int, 2, 1, 3, TEXT("!") },
	{ TEXT("textureFiltering"), TEXT("options.textureFiltering"), FMCOption::Int, 0, 0, 2, TEXT("options.textureFiltering.none|options.textureFiltering.rgss|options.textureFiltering.anisotropic") },
	{ TEXT("maxFps"), TEXT("options.framerateLimit"), FMCOption::Int, 120, 10, 260, TEXT("260:options.framerateLimit.max;=options.framerate %d") },
	{ TEXT("improvedFog"), TEXT("options.improvedFog"), FMCOption::Bool, 1 },
	{ TEXT("improvedTransparency"), TEXT("options.improvedTransparency"), FMCOption::Bool, 0 },
	{ TEXT("inactivityFpsLimit"), TEXT("options.inactivityFpsLimit"), FMCOption::Enum, 1, 0, 1, TEXT("options.inactivityFpsLimit.minimized|options.inactivityFpsLimit.afk"), TEXT("minimized|afk") },
	{ TEXT("mipmapLevels"), TEXT("options.mipmapLevels"), FMCOption::Int, 4, 0, 4, TEXT("0:options.off;=%d") },
	{ TEXT("narrator"), TEXT("options.narrator"), FMCOption::Int, 0, 0, 3, TEXT("!") },
	{ TEXT("particles"), TEXT("options.particles"), FMCOption::Int, 0, 0, 2, TEXT("options.particles.all|options.particles.decreased|options.particles.minimal") },
	{ TEXT("reducedDebugInfo"), TEXT("options.reducedDebugInfo"), FMCOption::Bool, 0 },
	{ TEXT("renderClouds"), TEXT("options.renderClouds"), FMCOption::Enum, 2, 0, 2, TEXT("options.off|options.clouds.fast|options.clouds.fancy"), TEXT("false|fast|true") },
	{ TEXT("cloudRange"), TEXT("options.renderCloudsDistance"), FMCOption::Int, 128, 2, 128, TEXT("=options.chunks %d") },
	{ TEXT("renderDistance"), TEXT("options.renderDistance"), FMCOption::Int, 12, 2, 128, TEXT("=options.chunks %d") },
	{ TEXT("workerThreads"), TEXT("Worker Threads"), FMCOption::Int, 0, 0, (double)GMCMeshJobPoolMaxThreads(), TEXT("!") },
	{ TEXT("precompileShaders"), TEXT("Precompile Shaders"), FMCOption::Bool, 1 },
	{ TEXT("extendedRenderDistance"), TEXT("Extended Distance"), FMCOption::Bool, 0 },
	{ TEXT("simpleFarLand"), TEXT("Simple Far Land"), FMCOption::Bool, 1 },
	{ TEXT("performanceMode"), TEXT("Performance Mode"), FMCOption::Bool, 0 },
	{ TEXT("fabulousLook"), TEXT("Realistic Light"), FMCOption::Int, 0, 0, 3, TEXT("OFF|Low|Medium|High") },
	{ TEXT("fabulousClouds"), TEXT("Cloud Style"), FMCOption::Int, 0, 0, 2, TEXT("Blocks|Soft|Volumetric") },
	{ TEXT("fabulousScale"), TEXT("Resolution"), FMCOption::Int, 0, 0, 3, TEXT("100%|77%|67%|50%") },
	{ TEXT("fabulousSoftShadows"), TEXT("Soft Shadows"), FMCOption::Bool, 0 },
	{ TEXT("fabulousParallax"), TEXT("3D Textures"), FMCOption::Bool, 1 },
	{ TEXT("ultraLook"), TEXT("Ray Tracing"), FMCOption::Int, 0, 0, 3, TEXT("OFF|Low|Medium|High") },
	{ TEXT("ultraPath"), TEXT("Path Tracing"), FMCOption::Int, 0, 0, 2, TEXT("OFF|ON|Photo") },
	{ TEXT("ultraWind"), TEXT("Waving Plants"), FMCOption::Bool, 1 },
	{ TEXT("ultraWet"), TEXT("Wet & Snowy Ground"), FMCOption::Bool, 1 },
	{ TEXT("ultraLens"), TEXT("Lens Effects"), FMCOption::Bool, 1 },
	{ TEXT("ultraAurora"), TEXT("Night Sky"), FMCOption::Bool, 1 },
	{ TEXT("ultraTracks"), TEXT("Living World"), FMCOption::Bool, 1 },
	{ TEXT("ultraFog"), TEXT("Ground Fog"), FMCOption::Bool, 1 },
	{ TEXT("ultraWaves"), TEXT("Ocean Waves"), FMCOption::Bool, 1 },
	{ TEXT("ultraParticles"), TEXT("Extra Particles"), FMCOption::Bool, 1 },
	{ TEXT("ultraFine"), TEXT("Fine Textures"), FMCOption::Bool, 1 },
	{ TEXT("ultraGlare"), TEXT("Sun Glare"), FMCOption::Bool, 1 },
	{ TEXT("ultraFocus"), TEXT("Spyglass Blur"), FMCOption::Bool, 1 },
	{ TEXT("ultraBlur"), TEXT("Motion Blur"), FMCOption::Bool, 0 },
	{ TEXT("ultraBounces"), TEXT("Light Bounces"), FMCOption::Int, 0, 0, 8, TEXT("0:Auto;=%d") },
	{ TEXT("ultraRange"), TEXT("Ray Distance"), FMCOption::Int, 24, 8, 32, TEXT("=options.chunks %d") },
	{ TEXT("ultraPace"), TEXT("Hold FPS"), FMCOption::Int, 2, 0, 4, TEXT("OFF|60|90|120|144") },
	{ TEXT("ultraRays"), TEXT("Rays per Pixel"), FMCOption::Int, 1, 1, 8, TEXT("=%d") },
	{ TEXT("ultraSkins"), TEXT("Detailed Mobs & Players"), FMCOption::Bool, 0 },
	{ TEXT("ultraOres"), TEXT("Glowing Ores"), FMCOption::Bool, 0 },
	{ TEXT("ultraWeather"), TEXT("Weather on Players & Mobs"), FMCOption::Bool, 1 },
	{ TEXT("ultraHang"), TEXT("Swinging Lanterns & Signs"), FMCOption::Bool, 1 },
	{ TEXT("ultraHeld"), TEXT("Held Light"), FMCOption::Bool, 1 },
	{ TEXT("ultraSand"), TEXT("Sandstorms"), FMCOption::Bool, 1 },
	{ TEXT("ultraRain"), TEXT("Real Rain & Snow"), FMCOption::Bool, 1 },
	{ TEXT("ultraPiles"), TEXT("Snow Drifts & Leaves"), FMCOption::Bool, 1 },
	{ TEXT("ultraBiome"), TEXT("Biome Details"), FMCOption::Bool, 1 },
	{ TEXT("ultraMoon"), TEXT("Moonlight by Phase"), FMCOption::Bool, 1 },
	{ TEXT("ultraFur"), TEXT("Fur"), FMCOption::Bool, 1 },
	{ TEXT("skinLayers3d"), TEXT("3D Skin Layers"), FMCOption::Bool, 0 },
	{ TEXT("ultraSound"), TEXT("Echoes & Muffled Sound"), FMCOption::Bool, 1 },
	{ TEXT("ultraEnter"), TEXT("World Arrival"), FMCOption::Bool, 1 },
	{ TEXT("ultraHdr"), TEXT("HDR Display"), FMCOption::Bool, 0 },
	{ TEXT("ultraSteps"), TEXT("Rain Splashes"), FMCOption::Bool, 1 },
	{ TEXT("ultraColor"), TEXT("Colors"), FMCOption::Int, 0, 0, 7, TEXT("Natural|Vivid|Cinematic|Golden|Frost|Dream|Noir|Horror") },
	{ TEXT("upscaler"), TEXT("Upscaler"), FMCOption::Int, 0, 0, 2, TEXT("Unreal TSR|Intel XeSS|NVIDIA DLSS (Beta)") },
	{ TEXT("ultraReconstruct"), TEXT("Ray Reconstruction (Beta)"), FMCOption::Bool, 1 },
	{ TEXT("frameGeneration"), TEXT("Frame Generation"), FMCOption::Int, 0, 0, 5, TEXT("!") },
	{ TEXT("vramLimit"), TEXT("Memory Limit"), FMCOption::Int, 80, 50, 95, TEXT("=%d%") },
	{ TEXT("simulationDistance"), TEXT("options.simulationDistance"), FMCOption::Int, 12, 5, 32, TEXT("=options.chunks %d") },
	{ TEXT("screenEffectScale"), TEXT("options.screenEffectScale"), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("soundDevice"), TEXT("options.audioDevice"), FMCOption::String, 0, 0, 0, TEXT("") },
	{ TEXT("vignette"), TEXT("options.vignette"), FMCOption::Bool, 1 },
	{ TEXT("weatherRadius"), TEXT("options.weatherRadius"), FMCOption::Int, 10, 3, 10, TEXT("=options.blocks %d") },
	{ TEXT("autoJump"), TEXT("options.autoJump"), FMCOption::Bool, 0 },
	{ TEXT("rotateWithMinecart"), TEXT("options.rotateWithMinecart"), FMCOption::Bool, 0 },
	{ TEXT("operatorItemsTab"), TEXT("options.operatorItemsTab"), FMCOption::Bool, 0 },
	{ TEXT("autoSuggestions"), TEXT("options.autoSuggestCommands"), FMCOption::Bool, 1 },
	{ TEXT("chatColors"), TEXT("options.chat.color"), FMCOption::Bool, 1 },
	{ TEXT("chatLinks"), TEXT("options.chat.links"), FMCOption::Bool, 1 },
	{ TEXT("chatLinksPrompt"), TEXT("options.chat.links.prompt"), FMCOption::Bool, 1 },
	{ TEXT("discrete_mouse_scroll"), TEXT("options.discrete_mouse_scroll"), FMCOption::Bool, 0 },
	{ TEXT("invertXMouse"), TEXT("options.invertMouseX"), FMCOption::Bool, 0 },
	{ TEXT("invertYMouse"), TEXT("options.invertMouseY"), FMCOption::Bool, 0 },
	{ TEXT("realmsNotifications"), TEXT("options.realmsNotifications.button"), FMCOption::Bool, 1 },
	{ TEXT("showSubtitles"), TEXT("options.showSubtitles"), FMCOption::Bool, 0 },
	{ TEXT("directionalAudio"), TEXT("options.directionalAudio"), FMCOption::Bool, 0 },
	{ TEXT("bobView"), TEXT("options.viewBobbing"), FMCOption::Bool, 1 },
	{ TEXT("toggleCrouch"), TEXT("key.sneak"), FMCOption::Bool, 0, 0, 1, TEXT("options.key.hold|options.key.toggle") },
	{ TEXT("toggleSprint"), TEXT("key.sprint"), FMCOption::Bool, 0, 0, 1, TEXT("options.key.hold|options.key.toggle") },
	{ TEXT("toggleAttack"), TEXT("key.attack"), FMCOption::Bool, 0, 0, 1, TEXT("options.key.hold|options.key.toggle") },
	{ TEXT("toggleUse"), TEXT("key.use"), FMCOption::Bool, 0, 0, 1, TEXT("options.key.hold|options.key.toggle") },
	{ TEXT("sprintWindow"), TEXT("options.sprintWindow"), FMCOption::Int, 7, 0, 10, TEXT("0:options.off;=options.value %d") },
	{ TEXT("darkMojangStudiosBackground"), TEXT("options.darkMojangStudiosBackgroundColor"), FMCOption::Bool, 0 },
	{ TEXT("hideLightningFlashes"), TEXT("options.hideLightningFlashes"), FMCOption::Bool, 0 },
	{ TEXT("hideSplashTexts"), TEXT("options.hideSplashTexts"), FMCOption::Bool, 0 },
	{ TEXT("mouseSensitivity"), TEXT("options.sensitivity"), FMCOption::Float, 0.5, 0, 1, TEXT("*200 0:options.sensitivity.min;200:options.sensitivity.max;=%d%") },
	{ TEXT("damageTiltStrength"), TEXT("options.damageTiltStrength"), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("highContrast"), TEXT("options.accessibility.high_contrast"), FMCOption::Bool, 0 },
	{ TEXT("highContrastBlockOutline"), TEXT("options.accessibility.high_contrast_block_outline"), FMCOption::Bool, 0 },
	{ TEXT("narratorHotkey"), TEXT("options.accessibility.narrator_hotkey"), FMCOption::Bool, 1 },
	{ TEXT("scrollSettings"), TEXT("Scroll to Change Settings"), FMCOption::Bool, 0 },
	{ TEXT("zoomToggle"), TEXT("Zoom Mode"), FMCOption::Bool, 0, 0, 1, TEXT("options.key.hold|options.key.toggle") },
	{ TEXT("zoomLevel"), TEXT("Starting Zoom"), FMCOption::Int, 4, 2, 10, TEXT("=%dx") },
	{ TEXT("zoomRemember"), TEXT("Remember Last Zoom"), FMCOption::Bool, 0 },
	{ TEXT("zoomSmooth"), TEXT("Smooth Zoom"), FMCOption::Bool, 1 },
	{ TEXT("zoomLast"), TEXT("Last Zoom"), FMCOption::Float, 0, 0, 40 }, // on no page: Player/MCZoom.cpp keeps it here
	{ TEXT("perspectiveWhileTyping"), TEXT("Change View in Chat"), FMCOption::Bool, 0 },
	{ TEXT("resourcePacks"), TEXT(""), FMCOption::String, 0, 0, 0, TEXT("") },
	{ TEXT("incompatibleResourcePacks"), TEXT(""), FMCOption::String, 0, 0, 0, TEXT("") },
	{ TEXT("lastServer"), TEXT(""), FMCOption::String, 0, 0, 0, TEXT("") },
	{ TEXT("lang"), TEXT(""), FMCOption::String, 0, 0, 0, TEXT("") },
	{ TEXT("chatVisibility"), TEXT("options.chat.visibility"), FMCOption::Int, 0, 0, 2, TEXT("options.chat.visibility.full|options.chat.visibility.system|options.chat.visibility.hidden") },
	{ TEXT("chatOpacity"), TEXT("options.chat.opacity"), FMCOption::Float, 1, 0, 1, TEXT("*90+10 =%d%") },
	{ TEXT("chatLineSpacing"), TEXT("options.chat.line_spacing"), FMCOption::Float, 0, 0, 1, TEXT("*100 =%d%") },
	{ TEXT("textBackgroundOpacity"), TEXT("options.accessibility.text_background_opacity"), FMCOption::Float, 0.5, 0, 1, TEXT("*100 =%d%") },
	{ TEXT("backgroundForChatOnly"), TEXT("options.accessibility.text_background"), FMCOption::Bool, 1, 0, 1, TEXT("options.accessibility.text_background.everywhere|options.accessibility.text_background.chat") },
	{ TEXT("hideServerAddress"), TEXT(""), FMCOption::Bool, 0 },
	{ TEXT("advancedItemTooltips"), TEXT(""), FMCOption::Bool, 0 },
	{ TEXT("pauseOnLostFocus"), TEXT(""), FMCOption::Bool, 1 },
	{ TEXT("overrideWidth"), TEXT(""), FMCOption::Int, 0, 0, 65535, TEXT("=%d") },
	{ TEXT("overrideHeight"), TEXT(""), FMCOption::Int, 0, 0, 65535, TEXT("=%d") },
	{ TEXT("chatHeightFocused"), TEXT("options.chat.height.focused"), FMCOption::Float, 1, 0, 1, TEXT("*160+20 =options.pixel_value %d") },
	{ TEXT("chatDelay"), TEXT("options.chat.delay_instant"), FMCOption::Float, 0, 0, 6, TEXT("0:options.chat.delay_none;=options.chat.delay %.1f") },
	{ TEXT("chatHeightUnfocused"), TEXT("options.chat.height.unfocused"), FMCOption::Float, 70 / 160.0, 0, 1, TEXT("*160+20 =options.pixel_value %d") },
	{ TEXT("chatScale"), TEXT("options.chat.scale"), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") },
	{ TEXT("chatWidth"), TEXT("options.chat.width"), FMCOption::Float, 1, 0, 1, TEXT("*280+40 =options.pixel_value %d") },
	{ TEXT("notificationDisplayTime"), TEXT("options.notifications.display_time"), FMCOption::Float, 1, 0.5, 10, TEXT("=options.multiplier %.1f") },
	{ TEXT("useNativeTransport"), TEXT(""), FMCOption::Bool, 1 },
	{ TEXT("mainHand"), TEXT("options.mainHand"), FMCOption::Enum, 1, 0, 1, TEXT("options.mainHand.left|options.mainHand.right"), TEXT("left|right") },
	{ TEXT("attackIndicator"), TEXT("options.attackIndicator"), FMCOption::Int, 1, 0, 2, TEXT("options.off|options.attack.crosshair|options.attack.hotbar") },
	{ TEXT("tutorialStep"), TEXT(""), FMCOption::String, 0, 0, 5, TEXT(""), TEXT("movement|find_tree|punch_tree|open_inventory|craft_planks|none") },
	{ TEXT("mouseWheelSensitivity"), TEXT("options.mouseWheelSensitivity"), FMCOption::Float, 1, 0.01, 10, TEXT("=%.2f") },
	{ TEXT("allowCursorChanges"), TEXT("options.allowCursorChanges"), FMCOption::Bool, 1 },
	{ TEXT("quitShortcuts"), TEXT("options.quitShortcuts"), FMCOption::Bool, 1 },
	{ TEXT("ctrlClickEmulatesRightClick"), TEXT("options.ctrlClickEmulatesRightClick"), FMCOption::Bool, 0 },
	{ TEXT("glDebugVerbosity"), TEXT(""), FMCOption::Int, 1, 0, 3, TEXT("=%d") },
	{ TEXT("skipMultiplayerWarning"), TEXT(""), FMCOption::Bool, 0 },
	{ TEXT("hideMatchedNames"), TEXT("options.hideMatchedNames"), FMCOption::Bool, 1 },
	{ TEXT("joinedFirstServer"), TEXT(""), FMCOption::Bool, 0 },
	{ TEXT("syncChunkWrites"), TEXT(""), FMCOption::Bool, 1 },
	{ TEXT("showAutosaveIndicator"), TEXT("options.autosaveIndicator"), FMCOption::Bool, 1 },
	{ TEXT("allowServerListing"), TEXT("options.allowServerListing"), FMCOption::Bool, 1 },
	{ TEXT("inGameNotification"), TEXT("options.inGameNotification"), FMCOption::Bool, 0 },
	{ TEXT("sharePresence"), TEXT("options.sharePresence"), FMCOption::Enum, 2, 0, 2, TEXT("options.sharePresence.none|options.sharePresence.limited|options.sharePresence.all"), TEXT("none|limited|all") },
	{ TEXT("onlyShowSecureChat"), TEXT("options.onlyShowSecureChat"), FMCOption::Bool, 0 },
	{ TEXT("saveChatDrafts"), TEXT("options.chat.drafts"), FMCOption::Bool, 0 },
	{ TEXT("panoramaScrollSpeed"), TEXT("options.accessibility.panorama_speed"), FMCOption::Float, 1, 0, 1, TEXT("*100 =%d%") },
	{ TEXT("telemetryOptInExtra"), TEXT("options.telemetry.button"), FMCOption::Bool, 0 },
	{ TEXT("onboardAccessibility"), TEXT(""), FMCOption::Bool, 1 },
	{ TEXT("menuBackgroundBlurriness"), TEXT("options.accessibility.menu_background_blurriness"), FMCOption::Int, 5, 0, 10, TEXT("0:options.off;=%d") },
	{ TEXT("startedCleanly"), TEXT(""), FMCOption::Bool, 1 },
	{ TEXT("musicToast"), TEXT("options.musicToast"), FMCOption::Enum, 0, 0, 2, TEXT("options.musicToast.never|options.musicToast.pauseMenu|options.musicToast.pauseMenuAndToast"), TEXT("never|pause|pause_and_toast") },
	{ TEXT("musicFrequency"), TEXT("options.music_frequency"), FMCOption::Enum, 0, 0, 2, TEXT("options.music_frequency.default|options.music_frequency.frequent|options.music_frequency.constant"), TEXT("DEFAULT|FREQUENT|CONSTANT") },
};
struct FKeyRow { const TCHAR *Action, *Group, *Key; };
static const FKeyRow KeyRows[] = {
	{ TEXT("attack"), TEXT("GAMEPLAY"), TEXT("key.mouse.left") }, { TEXT("use"), TEXT("GAMEPLAY"), TEXT("key.mouse.right") }, { TEXT("forward"), TEXT("MOVEMENT"), TEXT("w") }, { TEXT("left"), TEXT("MOVEMENT"), TEXT("a") },
	{ TEXT("back"), TEXT("MOVEMENT"), TEXT("s") }, { TEXT("right"), TEXT("MOVEMENT"), TEXT("d") }, { TEXT("jump"), TEXT("MOVEMENT"), TEXT("space") }, { TEXT("sneak"), TEXT("MOVEMENT"), TEXT("left.shift") },
	{ TEXT("sprint"), TEXT("MOVEMENT"), TEXT("left.control") }, { TEXT("drop"), TEXT("INVENTORY"), TEXT("q") }, { TEXT("inventory"), TEXT("INVENTORY"), TEXT("e") }, { TEXT("chat"), TEXT("MULTIPLAYER"), TEXT("t") },
	{ TEXT("playerlist"), TEXT("MULTIPLAYER"), TEXT("tab") }, { TEXT("pickItem"), TEXT("GAMEPLAY"), TEXT("key.mouse.middle") }, { TEXT("command"), TEXT("MULTIPLAYER"), TEXT("slash") },
	{ TEXT("friends"), TEXT("MULTIPLAYER"), TEXT("o") }, { TEXT("otherPlayers"), TEXT("MULTIPLAYER"), TEXT("p") }, { TEXT("toggleGui"), TEXT("MISC"), TEXT("f1") }, { TEXT("toggleSpectatorShaderEffects"), TEXT("MISC"), TEXT("f4") },
	{ TEXT("screenshot"), TEXT("MISC"), TEXT("f2") }, { TEXT("togglePerspective"), TEXT("MISC"), TEXT("f5") }, { TEXT("smoothCamera"), TEXT("MISC"), TEXT("unknown") }, { TEXT("zoom"), TEXT("MISC"), TEXT("c") }, { TEXT("fullscreen"), TEXT("MISC"), TEXT("f11") },
	{ TEXT("spectatorOutlines"), TEXT("SPECTATOR"), TEXT("unknown") }, { TEXT("spectatorHotbar"), TEXT("SPECTATOR"), TEXT("key.mouse.middle") }, { TEXT("swapOffhand"), TEXT("INVENTORY"), TEXT("f") },
	{ TEXT("repeatRecipeOrTrade"), TEXT("INVENTORY"), TEXT("r") }, { TEXT("saveToolbarActivator"), TEXT("CREATIVE"), TEXT("c") }, { TEXT("loadToolbarActivator"), TEXT("CREATIVE"), TEXT("x") },
	{ TEXT("advancements"), TEXT("MISC"), TEXT("l") }, { TEXT("quickActions"), TEXT("MISC"), TEXT("g") }, { TEXT("debug.overlay"), TEXT("DEBUG"), TEXT("f3") }, { TEXT("debug.modifier"), TEXT("DEBUG"), TEXT("f3") },
};
static const FKeyRow DebugKeys[] = { // with F3 held
	{ TEXT("debug.reloadChunk"), TEXT("DEBUG"), TEXT("a") }, { TEXT("debug.showHitboxes"), TEXT("DEBUG"), TEXT("b") }, { TEXT("debug.clearChat"), TEXT("DEBUG"), TEXT("d") }, { TEXT("debug.crash"), TEXT("DEBUG"), TEXT("c") },
	{ TEXT("debug.showChunkBorders"), TEXT("DEBUG"), TEXT("g") }, { TEXT("debug.showAdvancedTooltips"), TEXT("DEBUG"), TEXT("h") }, { TEXT("debug.copyRecreateCommand"), TEXT("DEBUG"), TEXT("i") },
	{ TEXT("debug.spectate"), TEXT("DEBUG"), TEXT("n") }, { TEXT("debug.switchGameMode"), TEXT("DEBUG"), TEXT("f4") }, { TEXT("debug.debugOptions"), TEXT("DEBUG"), TEXT("f6") },
	{ TEXT("debug.focusPause"), TEXT("DEBUG"), TEXT("p") }, { TEXT("debug.dumpDynamicTextures"), TEXT("DEBUG"), TEXT("s") }, { TEXT("debug.reloadResourcePacks"), TEXT("DEBUG"), TEXT("t") },
	{ TEXT("debug.profiling"), TEXT("DEBUG"), TEXT("l") }, { TEXT("debug.copyLocation"), TEXT("DEBUG"), TEXT("c") }, { TEXT("debug.dumpVersion"), TEXT("DEBUG"), TEXT("v") },
	{ TEXT("debug.profilingChart"), TEXT("DEBUG"), TEXT("1") }, { TEXT("debug.fpsCharts"), TEXT("DEBUG"), TEXT("2") }, { TEXT("debug.networkCharts"), TEXT("DEBUG"), TEXT("3") },
	{ TEXT("debug.lightmapTexture"), TEXT("DEBUG"), TEXT("4") }, { TEXT("debug.improvedTransparency"), TEXT("DEBUG"), TEXT("x") }, { TEXT("debug.environmentAttributeOptions"), TEXT("DEBUG"), TEXT("5") },
};

// ---- the words on the buttons ----
static FString Pattern(const FString& P, double V) // "%d" or "%.2f" becomes the number
{
	int32 At = P.Find(TEXT("%")); if (At < 0) return P; if (P[At + 1] == 'd') return P.Left(At) + LexToString((int32)V) + P.Mid(At + 2); const int32 Digits = P[At + 2] - '0'; return P.Left(At) + FString::Printf(TEXT("%.*f"), Digits, V) + P.Mid(At + 4);
}
FString FMCOption::Text(double V) const
{
	if (Key == TEXT("maxAnisotropyBit")) return V == 0 ? FString(TEXT("options.off")) : FString::Printf(TEXT("options.multiplier %d"), 1 << (int32)V); if (Key == TEXT("frameGeneration")) return MCUpscale_FrameLabel(V); if (Key == TEXT("workerThreads")) return V < 1 ? FString::Printf(TEXT("Auto (%d)"), GMCMeshJobPoolAutoThreads()) : LexToString((int32)V);
	if (Type == String) { FString Now = GMCOptions.Strings.FindRef(Key); if (Key != TEXT("soundDevice")) return Now; Now.RemoveFromStart(TEXT("OpenAL Soft on "), ESearchCase::CaseSensitive); return Now.IsEmpty() ? FString(TEXT("options.audioDevice.default")) : Now; }
	FString How = Says; if (Key == TEXT("narrator")) { if (!GMCNarrator.IsActive()) return TEXT("options.narrator.notavailable"); How = TEXT("options.narrator.off|options.narrator.all|options.narrator.chat|options.narrator.system"); }
	if (How.Contains(TEXT("|"))) { TArray<FString> All; How.ParseIntoArray(All, TEXT("|")); return All[FMath::Clamp((int32)V, 0, All.Num() - 1)]; }
	if (How.StartsWith(TEXT("*"))) { FString Sum, Plus; How.Mid(1).Split(TEXT(" "), &Sum, &How); FString Times = Sum; Sum.Split(TEXT("+"), &Times, &Plus); V = V * FCString::Atod(*Times) + FCString::Atod(*Plus); } TArray<FString> Parts; How.ParseIntoArray(Parts, TEXT(";")); for (const FString& P : Parts) { if (P[0] == '=') return Pattern(P.Mid(1), V); FString N, Words; if (P.Split(TEXT(":"), &N, &Words) && FCString::Atoi(*N) == (int32)V) return Words; } return LexToString((int32)V);
}

// ---- the list ----
FMCOptions::FMCOptions()
{
	auto Add = [this](const FRow& R) { FMCOption O; O.Key = R.Key; O.Caption = R.Caption; O.Type = R.Type; O.Value = O.Default = R.Default; O.Min = R.Min; O.Max = R.Max; O.Says = R.Says; FString(R.Names).ParseIntoArray(O.EnumKeys, TEXT("|")); Index.Add(O.Key, List.Num()); List.Add(MoveTemp(O)); }; for (const FRow& R : Rows) Add(R); KeysAfter = List.Num();
	for (const TCHAR* S : { TEXT("master"), TEXT("music"), TEXT("record"), TEXT("weather"), TEXT("block"), TEXT("hostile"), TEXT("neutral"), TEXT("player"), TEXT("ambient"), TEXT("voice"), TEXT("ui") }) Add({ *(FString(TEXT("soundCategory_")) + S), *(FString(TEXT("soundCategory.")) + S), FMCOption::Float, 1, 0, 1, TEXT("*100 0:options.off;=%d%") });
	for (const TCHAR* P : { TEXT("cape"), TEXT("jacket"), TEXT("left_sleeve"), TEXT("right_sleeve"), TEXT("left_pants_leg"), TEXT("right_pants_leg"), TEXT("hat") }) Add({ *(FString(TEXT("modelPart_")) + P), *(FString(TEXT("options.modelPart.")) + P), FMCOption::Bool, 1 });
	auto Bind = [this](const FKeyRow& K) { FMCKeyMapping M; M.Name = FString(TEXT("key.")) + K.Action; M.Category = K.Group; M.Key = M.DefaultKey = FString(K.Key).StartsWith(TEXT("key.")) ? FString(K.Key) : FString(TEXT("key.keyboard.")) + K.Key; if (M.Name == TEXT("key.zoom")) M.Title = TEXT("Zoom"); Keys.Add(MoveTemp(M)); }; for (const FKeyRow& K : KeyRows) Bind(K); for (int32 I = 1; I <= 9; ++I) Bind({ *FString::Printf(TEXT("hotbar.%d"), I), TEXT("INVENTORY"), *LexToString(I) }); for (const FKeyRow& K : DebugKeys) Bind(K);
	Strings = { { TEXT("lang"), TEXT("en_us") }, { TEXT("lastServer"), TEXT("") }, { TEXT("resourcePacks"), TEXT("[]") }, { TEXT("incompatibleResourcePacks"), TEXT("[]") }, { TEXT("soundDevice"), TEXT("") }, { TEXT("tutorialStep"), TEXT("movement") } };
}
FMCOptions GMCOptions;
FMCOption* FMCOptions::Find(FStringView Key) { const int32* I = Index.FindByHash(GetTypeHash(Key), Key); return I ? &List[*I] : nullptr; }
FMCKeyMapping* FMCOptions::FindKey(FStringView Name) { return Keys.FindByPredicate([Name](const FMCKeyMapping& K) { return Name.Equals(K.Name); }); }
double FMCOptions::Get(FStringView Key) const { const int32* I = Index.FindByHash(GetTypeHash(Key), Key); return I ? List[*I].Value : 0; }
bool MCOptions_WheelCycles() { return GMCOptions.Get(TEXT("scrollSettings")) != 0; }
bool MCOptions_Potato() { return (int32)GMCOptions.Get(TEXT("graphicsPreset")) == 5; }
int32 MCModelPartsMask() { static const TCHAR* const Parts[] = { TEXT("modelPart_cape"), TEXT("modelPart_jacket"), TEXT("modelPart_left_sleeve"), TEXT("modelPart_right_sleeve"), TEXT("modelPart_left_pants_leg"), TEXT("modelPart_right_pants_leg"), TEXT("modelPart_hat") }; int32 Mask = 0; for (int32 I = 0; I < UE_ARRAY_COUNT(Parts); ++I) Mask |= (GMCOptions.Get(Parts[I]) != 0) << I; return Mask; }

// ---- the presets: one choice that sets many others ----
struct FPresetRow { const TCHAR* Key; double Fast, Fancy, Fabulous, Potato; };
static const FPresetRow Presets[] = {
	{ TEXT("fabulousLook"), 0, 0, 2, 0 }, { TEXT("ultraLook"), 0, 0, 0, 0 }, { TEXT("biomeBlendRadius"), 0, 2, 2, 0 }, { TEXT("renderDistance"), 8, 16, 32, 5 }, { TEXT("simulationDistance"), 6, 12, 12, 5 }, { TEXT("prioritizeChunkUpdates"), 0, 1, 1, 0 }, { TEXT("ao"), 0, 1, 1, 0 },
	{ TEXT("renderClouds"), 0, 2, 2, 0 }, { TEXT("cloudRange"), 32, 64, 128, 2 }, { TEXT("particles"), 2, 0, 0, 2 }, { TEXT("weatherRadius"), 3, 10, 10, 3 }, { TEXT("mipmapLevels"), 2, 4, 4, 1 }, { TEXT("maxAnisotropyBit"), 1, 1, 2, 1 }, { TEXT("textureFiltering"), 0, 1, 2, 0 },
	{ TEXT("entityShadows"), 0, 1, 1, 0 }, { TEXT("entityDistanceScaling"), 0.5, 1, 1.25, 0.5 }, { TEXT("menuBackgroundBlurriness"), 0, 5, 5, 0 }, { TEXT("cutoutLeaves"), 0, 1, 1, 0 }, { TEXT("improvedFog"), 0, 1, 1, 0 }, { TEXT("improvedTransparency"), 0, 0, 1, 0 } };
void FMCOptions::Take(int32 Preset)
{
	enum { Fast, Fancy, Fabulous, Ultra, Custom, Potato }; if (Preset == Custom) return; TGuardValue<bool> Many(bPreset, true); for (const FPresetRow& R : Presets) Set(R.Key, Preset == Fast ? R.Fast : Preset == Fancy ? R.Fancy : Preset == Potato ? R.Potato : R.Fabulous); if (Preset == Ultra) Set(TEXT("ultraLook"), 3);
}
static void ShowTransparency() // glass and water sorted exactly, or not
{
	auto Put = [](const TCHAR* Name, int32 V) { if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name); C && C->GetInt() != V) C->Set(V, ECVF_SetByGameSetting); }; Put(TEXT("r.AVBOIT.NonNanite"), 1); Put(TEXT("r.OIT.Method"), GMCOptions.Get(TEXT("improvedTransparency")) > 0);
}
static void ShowDistance(FMCOptions& O, bool bFar) { if (FMCOption* R = O.Find(TEXT("renderDistance"))) { R->Max = bFar ? 128 : 32; if (R->Value > R->Max) O.Set(TEXT("renderDistance"), R->Max); } }
void FMCOptions::Set(FStringView Key, double V)
{
	FMCOption* O = Find(Key); if (!O) return; if (O->Type != FMCOption::Bool && O->Type != FMCOption::String) V = FMath::Clamp(V, O->Min, O->Max); if (O->Type == FMCOption::Int) V = FMath::FloorToDouble(V); if (O->Value == V) return; O->Value = V;
	if (O->Key == TEXT("extendedRenderDistance")) ShowDistance(*this, V > 0.5); else if (O->Key == TEXT("improvedTransparency")) ShowTransparency(); else if (O->Key == TEXT("mipmapLevels")) MCRebuildBlockAtlas(); if (O->Key == TEXT("graphicsPreset")) { Take((int32)V); return; }
	if (!bPreset) for (int32 I = 2; I < UE_ARRAY_COUNT(Presets); ++I) if (O->Key == Presets[I].Key) { Set(TEXT("graphicsPreset"), 4); return; } // one of them was changed by hand: it is an own mix now
}
FIntVector MCOptions_FullscreenMode()
{
	const FString Mode = GMCOptions.Strings.FindRef(TEXT("fullscreenResolution")); auto Num = [&Mode](const TCHAR* Key) { const FString Name = FString::Printf(TEXT("\"%s\":"), Key); const int32 At = Mode.Find(Name, ESearchCase::CaseSensitive); return At < 0 ? 0 : FMath::RoundToInt32(FCString::Atod(*Mode + At + Name.Len())); }; const FIntVector M(Num(TEXT("width")), Num(TEXT("height")), Num(TEXT("refresh_rate"))); return M.X > 0 && M.Y > 0 ? M : FIntVector::ZeroValue;
}

// ---- the file ----
static constexpr const TCHAR* Unbound = TEXT("key.keyboard.unknown");
FString FMCOptions::Written(const FMCOption& O) const
{
	switch (O.Type) { case FMCOption::Bool: return O.Value != 0 ? TEXT("true") : TEXT("false"); case FMCOption::Int: return LexToString((int32)O.Value); case FMCOption::Float: return FString::Printf(TEXT("%g"), O.Value); case FMCOption::Enum: return O.EnumKeys[FMath::Clamp((int32)O.Value, 0, O.EnumKeys.Num() - 1)]; default: return Strings.FindRef(O.Key); }
}
bool FMCOptions::Read(FMCOption& O, const FString& V)
{
	if (O.Type == FMCOption::String) { Strings.Add(O.Key, V); return true; } if (O.Type == FMCOption::Bool) { O.Value = V == TEXT("true"); return true; } if (O.Type == FMCOption::Enum) { const int32 I = O.EnumKeys.IndexOfByKey(V); if (I >= 0) O.Value = I; return I >= 0; }
	if (O.Type == FMCOption::Float && (V == TEXT("true") || V == TEXT("false"))) { O.Value = V == TEXT("true"); return true; } double N = 0; int32 Whole = 0; if (O.Type == FMCOption::Int ? !LexTryParseString(Whole, *V) : !LexTryParseString(N, *V)) return false; O.Value = O.Type == FMCOption::Int ? Whole : N; return true;
}
static void AfterStart(const FString& File) // once: the window as it was, and a way out when full screen kept the last start from finishing
{
	static bool bDone = false; const TCHAR* Line = FCommandLine::Get(); if (bDone) return; bDone = true; if (FParse::Param(Line, TEXT("RenderOffscreen")) || FParse::Param(Line, TEXT("mcnoinput")) || !GEngine || !GEngine->GameViewport) return;
	if (GMCOptions.Get(TEXT("startedCleanly")) == 0) { GMCOptions.Set(TEXT("fullscreen"), 0); UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: the last start did not finish, fullscreen is turned off")); } GMCOptions.Set(TEXT("startedCleanly"), 0); GMCOptions.Save(File);
	if (const int32 W = (int32)GMCOptions.Get(TEXT("overrideWidth")), H = (int32)GMCOptions.Get(TEXT("overrideHeight")); W > 0 && H > 0 && GMCOptions.Get(TEXT("fullscreen")) == 0) FSystemResolution::RequestResolutionChange(W, H, EWindowMode::Windowed);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([File, Turns = 0](float) mutable { if (++Turns < 4 || (GMCBootState != EMCBootState::Playing && GMCMenuLoading.Active())) return true; GMCOptions.Set(TEXT("startedCleanly"), 1); GMCOptions.Save(File); return false; }), 0.5f);
#if PLATFORM_WINDOWS
	GEngine->GameViewport->OnWindowCloseRequested().BindLambda([] { auto Down = [](int32 Key) { return (::GetAsyncKeyState(Key) & 0x8000) != 0; }; return GMCOptions.Get(TEXT("quitShortcuts")) != 0 || !(Down(VK_MENU) && Down(VK_F4)); }); // Alt+F4 may be switched off
#endif
}
void FMCOptions::Load(const FString& File)
{
	TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *File);
	for (const FString& Line : Lines)
	{
		FString Key, V; if (!Line.TrimEnd().Split(TEXT(":"), &Key, &V)) continue; if (V.Len() > 1 && V.StartsWith(TEXT("\"")) && V.EndsWith(TEXT("\"")) && !V.Contains(TEXT("\\"))) V = V.Mid(1, V.Len() - 2);
		if (Key.RemoveFromStart(TEXT("key_"))) { if (FMCKeyMapping* K = FindKey(Key)) { const bool bOk = V == Unbound || MCKey_Valid(V); if (!bOk) UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: there is no key \"%s\" for %s"), *V, *Key); K->Key = bOk ? V : FString(Unbound); } } else if (Key == TEXT("fullscreenResolution")) Strings.Add(Key, V); else if (FMCOption* O = Find(Key)) Read(*O, V);
	}
	if (!Lines.Num()) { if (this == &GMCOptions) AfterStart(File); return; } auto Own = [](const FString& K) { return K.StartsWith(TEXT("ultra")) || K.StartsWith(TEXT("fabulous")) || K == TEXT("vramLimit"); }; for (FMCOption& O : List) if (O.Type == FMCOption::Int && Own(O.Key)) O.Value = FMath::Clamp(O.Value, O.Min, O.Max); // a file of another version
	if (FMCOption* W = Find(TEXT("workerThreads")); W->Value < 0 || W->Value > W->Max) W->Value = 0; FMCOption *Far = Find(TEXT("extendedRenderDistance")), *R = Find(TEXT("renderDistance")); if (R->Value > 32) Far->Value = 1; R->Max = Far->Value > 0.5 ? 128 : 32; R->Value = FMath::Clamp(R->Value, R->Min, R->Max); ShowTransparency(); if (this == &GMCOptions) AfterStart(File);
}
void FMCOptions::Save(const FString& File) const // into a new file first: a crash in between leaves the old one
{
	FString Out = FString::Printf(TEXT("version:%d\n"), MCWire::World); auto Put = [&](int32 From, int32 To) { for (int32 I = From; I < To; ++I) Out += List[I].Key + TEXT(":") + Written(List[I]) + TEXT("\n"); }; Put(0, KeysAfter); for (const FMCKeyMapping& K : Keys) Out += TEXT("key_") + K.Name + TEXT(":") + K.Key + TEXT("\n"); Put(KeysAfter, List.Num());
	if (const FString Mode = Strings.FindRef(TEXT("fullscreenResolution")); Mode.Len()) Out += TEXT("fullscreenResolution:") + Mode + TEXT("\n"); const FString New = File + TEXT(".new"); IFileManager& Files = IFileManager::Get(); if (FFileHelper::SaveStringToFile(Out, *New) && Files.Move(*File, *New, true, true)) return; Files.Delete(*New, false, true, true); if (!FFileHelper::SaveStringToFile(Out, *File)) UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: %s could not be written"), *File);
}
