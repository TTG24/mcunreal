// Q139: OptionsList.java over ContainerObjectSelectionList/AbstractSelectionList/AbstractScrollArea, layouts/HeaderAndFooterLayout.java.
#include "Gui/MCOptionsList.h"
#include "RHIGlobals.h"
#include "Render/MCUpscale.h"
#include "MCUltra.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCGuiDraw.h"        // MCGui_MaxScale
#include "Gui/MCNarrator.h"
#include "Net/MCConnection.h"      // Q418: UMCConnection::EnabledFeatures (MCConnection.h:340-342)
#include "Player/MCOptions.h"
#include "Thread/MeshJobPool.h"
#include "Sound/MCSoundLoops.h"    // Q418: MCSound_Connection() (MCSoundLoops.h:30), null outside a world = Java's level == null

// Mth.map(x, a, b, c, d) = c + (x - a) / (b - a) * (d - c) (Mth.java).
static double MCMapped(double X, double A, double B, double C, double D) { return C + (X - A) / (B - A) * (D - C); }

// Row height: header rows are paddingTop + lineHeight * 2 with lineHeight 9 and paddingTop 0 for the first entry else 18 (OptionsList.java:56-60); entries default 25 (:18,22).
int32 FMCOptionsList::RowHeight(int32 Index) const
{
	if (Index >= 0 && Index < Rows.Num() && !Rows[Index].Header.IsEmpty()) return (Index == 0 ? 0 : 18) + 18; // OptionsList.java:58-59
	return 25; // DEFAULT_ITEM_HEIGHT (OptionsList.java:18,22)
}

// repositionEntries: y starts at getFirstEntryY() = getY() + 2 minus (int)scrollAmount, each entry adds its height (AbstractSelectionList.java:100-102,139-148).
int32 FMCOptionsList::RowTop(int32 Index) const
{
	int32 Y = ListY() + 2 - (int32)ScrollAmount;
	for (int32 I = 0; I < Index && I < Rows.Num(); ++I) Y += RowHeight(I);
	return Y;
}

// contentHeight() = total entry height + 4 (AbstractSelectionList.java:194-202).
int32 FMCOptionsList::ContentHeight() const
{
	int32 Total = 4;
	for (int32 I = 0; I < Rows.Num(); ++I) Total += RowHeight(I);
	return Total;
}

// maxScrollAmount() = max(0, contentHeight - height) (AbstractScrollArea.java:83-85).
int32 FMCOptionsList::MaxScroll() const { return FMath::Max(0, ContentHeight() - ListH()); }

// scrollerHeight, resizingScrollbar true (AbstractScrollArea.java:99-103,149): clamp((int)((float)(height * height) / contentHeight), 32, max(height - 8, 32)); (int) truncates.
int32 FMCOptionsList::ScrollerHeight() const
{
	return FMath::Clamp((int32)((float)(ListH() * ListH()) / (float)ContentHeight()), 32, FMath::Max(ListH() - 8, 32));
}

// scrollBarY (AbstractScrollArea.java:109-113): getY() when not scrollable, else max(getY(), (int)(scrollAmount * (height - scrollerHeight) / maxScrollAmount) + getY()).
int32 FMCOptionsList::ScrollBarY() const
{
	if (MaxScroll() == 0) return ListY();
	return FMath::Max(ListY(), (int32)(ScrollAmount * (double)(ListH() - ScrollerHeight()) / (double)MaxScroll()) + ListY());
}

// setScrollAmount clamps to 0..maxScrollAmount (AbstractScrollArea.java:66-68).
void FMCOptionsList::SetScrollAmount(double NewAmount) { ScrollAmount = FMath::Clamp(NewAmount, 0.0, (double)MaxScroll()); }

// scroll(amount) = setScrollAmount(scrollAmount + amount) (AbstractSelectionList.java:281-283).
void FMCOptionsList::ScrollBy(double Amount) { SetScrollAmount(ScrollAmount + Amount); }

// scrollToEntry (AbstractSelectionList.java:254-264): called from setSelected when the last input was the keyboard (:49-58), keeps the focused row visible.
void FMCOptionsList::ScrollToEntry(int32 EntryY, int32 EntryH)
{
	const int32 TopDelta = EntryY - ListY() - 2; // entry.getY() - getY() - 2 (:255)
	if (TopDelta < 0) ScrollBy(TopDelta);        // scroll(topDelta) (:256-258)
	const int32 BottomDelta = (ListY() + ListH()) - EntryY - EntryH - 2; // getBottom() - entry.getY() - getHeight() - 2 (:260)
	if (BottomDelta < 0) ScrollBy(-BottomDelta);  // scroll(-bottomDelta) (:261-263)
}

// resize: updateSizeAndPosition repositions and refreshScrollAmount (AbstractSelectionList.java:178-191).
void FMCOptionsList::Layout(int32 NewGuiW, int32 NewGuiH)
{
	GuiW = NewGuiW;
	GuiH = NewGuiH;
	SetScrollAmount(ScrollAmount); // refreshScrollAmount (AbstractSelectionList.java:190)
}

// The integer range behind a slider: OptionInstance.IntRange, plain or with xmap (Options.java:112-128, :247-253, :401-426, :475-488, :632-638, :808-819).
struct FMCOptSteps { int32 Lo = 0, Hi = 0; double PerUnit = 1; bool bLog = false, bFov = false; };
static bool MCOptStepsOf(const FMCOption& O, FMCOptSteps& S)
{
	static const struct { const TCHAR* Key; FMCOptSteps S; } Table[] = { { TEXT("maxFps"), { 1, 26, 0.1 } }, { TEXT("entityDistanceScaling"), { 2, 20, 4 } }, { TEXT("chunkSectionFadeInTime"), { 0, 40, 20 } }, { TEXT("chatDelay"), { 0, 60, 10 } },
		{ TEXT("notificationDisplayTime"), { 5, 100, 10 } }, { TEXT("mouseWheelSensitivity"), { -200, 100, 1, true, false } }, { TEXT("fov"), { 30, 110, 1, false, true } } };
	for (const auto& T : Table) if (O.Key == T.Key) { S = T.S; return true; }
	if (O.Type != FMCOption::Int) return false; S.Lo = (int32)O.Min; S.Hi = (int32)O.Max; return true;
}
static double MCOptStepValue(const FMCOptSteps& S, int32 I) { I = FMath::Clamp(I, S.Lo, S.Hi); return S.bLog ? FMath::Pow(10.0, I / 100.0) : S.bFov ? (I - 70.0) / 40.0 : I / S.PerUnit; }
static int32 MCOptStepIndex(const FMCOptSteps& S, double V) { return S.bLog ? FMath::FloorToInt32(FMath::LogX(10.0, V) * 100.0 + 1e-6) : S.bFov ? (int32)(V * 40.0 + 70.0 + 1e-6) : (int32)(V * S.PerUnit + 1e-6); }
static bool MCOptSquare(const FMCOption& O) { return O.Key == TEXT("fovEffectScale") || O.Key == TEXT("darknessEffectScale"); } // UnitDouble.xmap(Mth::square, Math::sqrt) (Options.java:857, :867)

// IntRangeBase.toSliderValue (OptionInstance.java:336-342): min -> 0, max -> 1, else map(value + 0.5, min, max + 1, 0, 1).
double MCOptionToSlider(const FMCOption& O)
{
	if (FMCOptSteps S; MCOptStepsOf(O, S))
	{
		const int32 I = MCOptStepIndex(S, O.Value); if (I <= S.Lo) return 0.0; if (I >= S.Hi) return 1.0;
		return MCMapped(I + 0.5, S.Lo, S.Hi + 1.0, 0.0, 1.0);
	}
	if (MCOptSquare(O)) return FMath::Sqrt(FMath::Max(0.0, O.Value));
	// Float: UnitDouble's slider is the value over 0..1 (OptionInstance.java:615-621), normalized here to the stored range.
	const double Span = O.Max - O.Min;
	return Span != 0.0 ? (O.Value - O.Min) / Span : 0.0;
}

// Option value from the slider: IntRangeBase.fromSliderValue (OptionInstance.java:344-350): slider >= 1 becomes 0.99999F, then Mth.floor(map(slider, 0, 1, min, max + 1)).
double MCOptionFromSlider(const FMCOption& O, double Slider)
{
	if (FMCOptSteps S; MCOptStepsOf(O, S))
	{
		if (Slider >= 1.0) Slider = 0.99999; // 0.99999F (OptionInstance.java:346)
		return MCOptStepValue(S, FMath::FloorToInt32(MCMapped(Slider, 0.0, 1.0, S.Lo, S.Hi + 1.0)));
	}
	if (MCOptSquare(O)) return Slider * Slider;
	return O.Min + Slider * (O.Max - O.Min); // Float: UnitDouble identity (OptionInstance.java:619-621) over the stored range
}

bool MCOptionStep(const FMCOption& O, int32 Dir, double& NewValue)
{
	FMCOptSteps S; if (!MCOptStepsOf(O, S)) return false;
	NewValue = MCOptStepValue(S, MCOptStepIndex(S, O.Value) + Dir); return true;
}

// The enums that options.txt holds as numbers (LEGACY_CODEC) and the GUI scale are cycle buttons too.
bool MCOptionIsCycle(const FMCOption& O)
{
	static const TSet<FString> Numbers = { TEXT("narrator"), TEXT("particles"), TEXT("prioritizeChunkUpdates"), TEXT("textureFiltering"), TEXT("chatVisibility"), TEXT("attackIndicator"), TEXT("guiScale") };
	return O.Type == FMCOption::Bool || O.Type == FMCOption::Enum || O.Type == FMCOption::String || Numbers.Contains(O.Key);
}

// Cycle value count: Bool is BOOLEAN_VALUES = TRUE, FALSE (OptionInstance.java:39); the enums cycle their values (:286-306), the GUI scale 0 (auto) up to what fits (:228-279), the sound device "" and the devices there are now (Options.java:971-972).
int32 MCOptionCycleCount(const FMCOption& O)
{
	if (O.Type == FMCOption::Bool) return 2;
	if (O.Key == TEXT("guiScale")) return MCGui_MaxScale() + 1;
	if (O.Key == TEXT("soundDevice")) return MCSound_Devices().Num() + 1;
	return O.Type == FMCOption::Int ? (int32)O.Max + 1 : O.EnumKeys.Num();
}

bool MCOptionCycle(const FString& Key, int32 Delta)
{
	const FMCOption* O = GMCOptions.Find(Key); const int32 Count = O ? MCOptionCycleCount(*O) : 0; if (Count <= 0) return false;
	const auto Next = [&](int32 At) { return ((At + Delta) % Count + Count) % Count; }; // Mth.positiveModulo
	if (Key == TEXT("soundDevice"))
	{
		TArray<FString> All = MCSound_Devices(); All.Insert(FString(), 0); const int32 I = Next(All.IndexOfByKey(GMCOptions.Strings.FindRef(Key))); if (!All.IsValidIndex(I)) return false; // the device was pulled out meanwhile
		GMCOptions.Strings.Add(Key, All[I]);
	}
	else if (Key == TEXT("graphicsPreset")) GMCOptions.Set(Key, (double)((Next(((int32)O->Value + 1) % Count) + Count - 1) % Count)); // the last number, Potato, is the first on the button
	else GMCOptions.Set(Key, (double)Next((int32)O->Value));
	return true;
}

// Our own graphics options: why this one does nothing right now, or null. Such a row is grey
static const TCHAR* MCOption_Missing(const FString& Name)
{
	const bool bUltra = Name.StartsWith(TEXT("ultra")); if ((bUltra || Name.StartsWith(TEXT("fabulous"))) && GMCOptions.Get(TEXT("performanceMode")) > 0.5) return TEXT("Performance Mode is on.");
	if (bUltra && !MCUltra_Supported()) return TEXT("Your graphics card cannot trace rays.");
	if ((bUltra || (Name.StartsWith(TEXT("fabulous")) && Name != TEXT("fabulousLook")) || Name == TEXT("upscaler") || Name == TEXT("frameGeneration")) && GMCOptions.Get(TEXT("fabulousLook")) <= 0.0) return TEXT("Needs Realistic Light.");
	if (bUltra && Name != TEXT("ultraLook") && GMCOptions.Get(TEXT("ultraLook")) <= 0.0) return TEXT("Needs Ray Tracing.");
	if (Name == TEXT("ultraHdr") && !GRHISupportsHDROutput) return TEXT("Needs a screen with HDR switched on in Windows.");
	if (Name == TEXT("ultraReconstruct")) return !MCUpscale_HasRebuild() ? TEXT("Needs an NVIDIA RTX card.") : GMCOptions.Get(TEXT("upscaler")) < 1.5 ? TEXT("Set Upscaler to NVIDIA DLSS first.") : nullptr;
	return Name == TEXT("upscaler") && !MCUpscale_HasXeSS() && !MCUpscale_HasDLSS() ? TEXT("Not available here.") : nullptr;
}

// Q417: the option's tooltip translation key. Value-dependent fields first (the OptionInstance tooltip function), then the cachedConstantTooltip table; "" = noTooltip(), the field was built without a tooltip so the row shows nothing. The preferredGraphicsBackend / preferDXGIPresent restart prefix (options.needsRestart + empty line when the value differs from startup) is added by FMCOptionsScreens (Options.java:138-141,156-159).
FString MCOptionTooltipKey(const FString& Name, const FMCOption& O)
{
	if (Name == TEXT("directionalAudio")) return O.Value != 0.0 ? TEXT("options.directionalAudio.on.tooltip") : TEXT("options.directionalAudio.off.tooltip"); // :576-579 value ? on : off
	if (Name == TEXT("exclusiveFullscreen")) return O.Value != 0.0 ? TEXT("options.exclusiveFullscreen.on.tooltip") : TEXT("options.exclusiveFullscreen.off.tooltip"); // :601-605 value ? on : off
	if (Name == TEXT("inactivityFpsLimit")) return (int32)O.Value == 0 ? TEXT("options.inactivityFpsLimit.minimized.tooltip") : TEXT("options.inactivityFpsLimit.afk.tooltip"); // :175-183 MINIMIZED -> minimized, AFK -> afk (InactivityFpsLimit.java:8-9)
	// :999 value.tooltip() = Component.translatable(translationKey + ".tooltip"); keys MusicToastDisplayState.java:8-10.
	if (Name == TEXT("musicToast")) { static const TCHAR* const Keys[] = { TEXT("options.musicToast.never.tooltip"), TEXT("options.musicToast.pauseMenu.tooltip"), TEXT("options.musicToast.pauseMenuAndToast.tooltip") }; return Keys[FMath::Clamp((int32)O.Value, 0, 2)]; }
	// :258-267 NONE / PLAYER_AFFECTED / NEARBY tooltip functions (PrioritizeChunkUpdates.java:10-12).
	if (Name == TEXT("prioritizeChunkUpdates")) { static const TCHAR* const Keys[] = { TEXT("options.prioritizeChunkUpdates.none.tooltip"), TEXT("options.prioritizeChunkUpdates.byPlayer.tooltip"), TEXT("options.prioritizeChunkUpdates.nearby.tooltip") }; return Keys[FMath::Clamp((int32)O.Value, 0, 2)]; }
	// :444-453 NONE / RGSS / ANISOTROPIC tooltip functions (TextureFilteringMethod.java:10-12).
	if (Name == TEXT("textureFiltering")) { static const TCHAR* const Keys[] = { TEXT("options.textureFiltering.none.tooltip"), TEXT("options.textureFiltering.rgss.tooltip"), TEXT("options.textureFiltering.anisotropic.tooltip") }; return Keys[FMath::Clamp((int32)O.Value, 0, 2)]; }
	// our own, one short sentence each
	if (Name == TEXT("renderDistance") && O.Value > 32.0) return TEXT("More than 32 works in your own worlds only. New land takes a minute or two to appear.");
	if (const TCHAR* Why = MCOption_Missing(Name)) return Why;
	static const struct { const TCHAR* Name; const TCHAR* Text; } Ours[] = {
		{ TEXT("performanceMode"), TEXT("Only the basics are drawn: the most FPS and the least memory.") },
		{ TEXT("fabulousLook"), TEXT("Real sunlight, shadows and sky. OFF is Minecraft's own look. With Ray Tracing on, Low to High look nearly the same.") },
		{ TEXT("ultraLook"), TEXT("True shadows, reflections and water. Needs a strong graphics card.") },
		{ TEXT("ultraPath"), TEXT("Light bounces even more like in real life. Photo: gets finer while you stand still.") },
		{ TEXT("fabulousSoftShadows"), TEXT("Shadows get softer the farther they fall.") },
		{ TEXT("fabulousParallax"), TEXT("Blocks close to you get real depth.") },
		{ TEXT("ultraWind"), TEXT("Leaves, grass and flowers move in the wind.") },
		{ TEXT("ultraWet"), TEXT("Rain makes the ground dark and shiny, snowfall turns it white.") },
		{ TEXT("ultraLens"), TEXT("Raindrops, water after a dive and frost on the screen.") },
		{ TEXT("ultraAurora"), TEXT("Northern lights, Milky Way, falling stars and rainbows. Richer Nether and End skies.") },
		{ TEXT("ultraTracks"), TEXT("Plants bend, water ripples, and feet and explosions leave marks.") },
		{ TEXT("ultraFog"), TEXT("Mist in low places in the morning, in the evening and after rain.") },
		{ TEXT("ultraWaves"), TEXT("Real waves on the ocean, higher in a storm. You and boats still float level.") },
		{ TEXT("ultraParticles"), TEXT("Smoke, sparks, lightning, fireflies, dust, embers and breath.") },
		{ TEXT("ultraFine"), TEXT("Fine detail on blocks close to you.") },
		{ TEXT("ultraGlare"), TEXT("The sun dazzles when you look at it.") },
		{ TEXT("ultraFocus"), TEXT("Through a spyglass, only what you look at is sharp.") },
		{ TEXT("ultraBlur"), TEXT("Fast movement gets a little blurry.") },
		{ TEXT("ultraBounces"), TEXT("Fewer is faster, more lights up caves and houses better.") },
		{ TEXT("ultraColor"), TEXT("The mood of the picture. Costs no speed.") },
		{ TEXT("ultraReconstruct"), TEXT("NVIDIA's AI cleans up the light. Less noise and sharper reflections.") },
		{ TEXT("ultraPace"), TEXT("Shoots fewer light rays while the game is slower than this.") },
		{ TEXT("ultraRays"), TEXT("More rays, less noise, much slower.") },
		{ TEXT("ultraSkins"), TEXT("Fine structure on skins, mobs and armor.") },
		{ TEXT("ultraOres"), TEXT("Ores shine in the dark.") },
		{ TEXT("ultraWeather"), TEXT("Players and mobs get wet, snowy or dusty.") },
		{ TEXT("ultraHang"), TEXT("Lanterns, chains and hanging signs move in the wind.") },
		{ TEXT("ultraHeld"), TEXT("Torches and other bright things light the way in your hand.") },
		{ TEXT("ultraSand"), TEXT("Bad weather in a desert brings sand. Only to look at.") },
		{ TEXT("ultraPiles"), TEXT("Snow gathers in corners, leaves under trees.") },
		{ TEXT("ultraBiome"), TEXT("Pollen, petals, birds and more, different in every biome.") },
		{ TEXT("ultraMoon"), TEXT("A full moon gives bright nights, a new moon dark ones.") },
		{ TEXT("ultraFur"), TEXT("Real fur on animals close by.") },
		{ TEXT("ultraSound"), TEXT("Caves echo, walls and water muffle sounds.") },
		{ TEXT("ultraEnter"), TEXT("Fall into the world while it builds itself.") },
		{ TEXT("ultraHdr"), TEXT("Brighter lights on a screen that can show HDR.") },
		{ TEXT("ultraSteps"), TEXT("Splashes when you walk and jump in the rain.") },
		{ TEXT("scrollSettings"), TEXT("The mouse wheel changes the setting under the mouse. OFF: it only scrolls the page.") },
		{ TEXT("perspectiveWhileTyping"), TEXT("The key for the view (F5) also works while the chat is open.") },
		{ TEXT("ultraRange"), TEXT("How far ray traced light and water reach. Farther away they get simpler.") },
		{ TEXT("fabulousScale"), TEXT("Lower is faster, but less sharp.") },
		{ TEXT("upscaler"), TEXT("Smooths edges, and sharpens the picture when Resolution is below 100%.") },
		{ TEXT("vramLimit"), TEXT("How much graphics memory the world may use.") },
		{ TEXT("extendedRenderDistance"), TEXT("Lets Render Distance go up to 128 in your own worlds.") },
		{ TEXT("precompileShaders"), TEXT("Gets all graphics ready at the start, so the game does not stutter later.") } };
	for (const auto& E : Ours) if (Name == E.Name) return E.Text;
	if (Name == TEXT("frameGeneration")) return MCUpscale_FrameNote();
	if (Name == TEXT("workerThreads")) return TEXT("More threads load the world faster. Auto fits your processor.");
	if (Name == TEXT("preferredGraphicsBackend")) return TEXT("options.graphicsApi.tooltip");            // GRAPHICS_API_TOOLTIP (:134)
	if (Name == TEXT("preferDXGIPresent")) return TEXT("options.preferDXGIPresent.tooltip.experimental"); // PREFER_DXGI_TOOLTIP (:154)
	static const struct { const TCHAR* Name; const TCHAR* Key; } Table[] = {
		{ TEXT("darkMojangStudiosBackground"), TEXT("options.darkMojangStudiosBackgroundColor.tooltip") }, // :90-92
		{ TEXT("hideLightningFlashes"), TEXT("options.hideLightningFlashes.tooltip") },                     // :94-96
		{ TEXT("hideSplashTexts"), TEXT("options.hideSplashTexts.tooltip") },                               // :98-100
		{ TEXT("graphicsPreset"), TEXT("options.graphics.preset.tooltip") },                                // :166-168
		{ TEXT("weatherRadius"), TEXT("options.weatherRadius.tooltip") },                                   // :211-214
		{ TEXT("cutoutLeaves"), TEXT("options.cutoutLeaves.tooltip") },                                     // :220-222
		{ TEXT("vignette"), TEXT("options.vignette.tooltip") },                                             // :227-229
		{ TEXT("improvedFog"), TEXT("options.improvedFog.tooltip") },                                       // :231-233
		{ TEXT("improvedTransparency"), TEXT("options.improvedTransparency.oitWithCloudsInFog.tooltip") },  // :235-237
		{ TEXT("chunkSectionFadeInTime"), TEXT("options.chunkFade.tooltip") },                              // :246-249
		{ TEXT("menuBackgroundBlurriness"), TEXT("options.accessibility.menu_background_blurriness.tooltip") }, // :301-305
		{ TEXT("highContrast"), TEXT("options.accessibility.high_contrast.tooltip") },                      // :327-329
		{ TEXT("highContrastBlockOutline"), TEXT("options.accessibility.high_contrast_block_outline.tooltip") }, // :341-343
		{ TEXT("narratorHotkey"), TEXT("options.accessibility.narrator_hotkey.tooltip") },                  // :347-351 non-Mac branch
		{ TEXT("notificationDisplayTime"), TEXT("options.notifications.display_time.tooltip") },            // :412-415
		{ TEXT("maxAnisotropyBit"), TEXT("options.maxAnisotropy.tooltip") },                                // :430-433
		{ TEXT("allowCursorChanges"), TEXT("options.allowCursorChanges.tooltip") },                         // :491-493
		{ TEXT("quitShortcuts"), TEXT("options.quitShortcuts.tooltip") },                                   // :500-502
		{ TEXT("rotateWithMinecart"), TEXT("options.rotateWithMinecart.tooltip") },                         // :518-520
		{ TEXT("realmsNotifications"), TEXT("options.realmsNotifications.tooltip") },                       // :543-545
		{ TEXT("allowServerListing"), TEXT("options.allowServerListing.tooltip") },                         // :547-549
		{ TEXT("inGameNotification"), TEXT("options.inGameNotification.tooltip") },                         // :554-556
		{ TEXT("showSubtitles"), TEXT("options.showSubtitles.tooltip") },                                   // :572-574
		{ TEXT("sprintWindow"), TEXT("options.sprintWindow.tooltip") },                                     // :631-634
		{ TEXT("hideMatchedNames"), TEXT("options.hideMatchedNames.tooltip") },                             // :643-645
		{ TEXT("onlyShowSecureChat"), TEXT("options.onlyShowSecureChat.tooltip") },                         // :648-650
		{ TEXT("saveChatDrafts"), TEXT("options.chat.drafts.tooltip") },                                    // :652-654
		{ TEXT("screenEffectScale"), TEXT("options.screenEffectScale.tooltip") },                           // :843-846
		{ TEXT("fovEffectScale"), TEXT("options.fovEffectScale.tooltip") },                                 // :852-855
		{ TEXT("darknessEffectScale"), TEXT("options.darknessEffectScale.tooltip") },                       // :862-865
		{ TEXT("glintSpeed"), TEXT("options.glintSpeed.tooltip") },                                         // :871-874
		{ TEXT("glintStrength"), TEXT("options.glintStrength.tooltip") },                                   // :880-883
		{ TEXT("damageTiltStrength"), TEXT("options.damageTiltStrength.tooltip") },                         // :889-892
		{ TEXT("musicFrequency"), TEXT("options.music_frequency.tooltip") },                                // :988-991
	};
	for (const auto& Entry : Table) if (Name == Entry.Name) return Entry.Key;
	return TEXT(""); // noTooltip(): sound categories (:1354-1355), soundDevice (:961-986), modelPart_* / mainHand (:359-366), chat options (:277-403), narrator (:952-953), fov (:808-810), guiScale (:919-921), toggleCrouch/Sprint/Attack/Use (:619-629), etc.
}

// Options.genericValueLabel: translatable "options.generic_value" ("%s: %s") with name and value substituted (Options.java genericValueLabel; same build as MCOptionsList.cpp:92-102).
FString MCGenericLabel(const FString& Name, const FString& Value)
{
	FString Label = MCLang(TEXT("options.generic_value"));
	const int32 First = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (First != INDEX_NONE) Label = Label.Left(First) + Name + Label.Mid(First + 2);
	const int32 Second = Label.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Second != INDEX_NONE) Label = Label.Left(Second) + Value + Label.Mid(Second + 2);
	return Label;
}

// FMCOption::Text returns a lang key ("options.narrator.off", "options.fov.min", a plain value "95") or a lang key followed by a
// space and an argument ("options.chunks 12", "options.framerate 120", Options.java's translatable(key, arg) value labels):
// the screen text must be the resolved translation ("12 chunks" = MCLang("options.chunks") with %s replaced by the argument).
FString MCOptionValueText(const FMCOption& O)
{
	const FString Raw = O.Text ? O.Text(O.Value) : FString();
	int32 Space = INDEX_NONE;
	if (!Raw.FindChar(TEXT(' '), Space)) return MCLang(*Raw); // no argument: the whole string is the key (or a plain value MCLang passes through)
	const FString Key = Raw.Left(Space);
	const FString Arg = Raw.Mid(Space + 1);
	FString Trans = MCLang(*Key);
	const int32 Ph = Trans.Find(TEXT("%s"), ESearchCase::CaseSensitive);
	if (Trans == Key) return Raw; // plain text with a space in it, no language key
	if (Ph != INDEX_NONE) Trans = Trans.Left(Ph) + Arg + Trans.Mid(Ph + 2);
	return Trans;
}

// Every option's button and slider text is "name: value" (AbstractCycleButton.java:122-124; Options.genericValueLabel / percentValueLabel, OptionInstance.java:453-456).
static FString MCOptionCycleLabel(const FMCOption& O)
{
	const FString Name = O.Caption.IsEmpty() ? FString() : MCLang(*O.Caption), Raw = O.Text ? O.Text(O.Value) : FString();
	if (O.Key == TEXT("chunkSectionFadeInTime")) return O.Value <= 0.0 ? FString(TEXT("Chunk Fade: OFF")) : FString::Printf(TEXT("Chunk Fade: %.2f s"), O.Value); // our own, asked for on 2026-12-27: Java's text is longer than the slider, the number could not be seen
	if (Raw.StartsWith(TEXT("options.chat.delay"))) return MCOptionValueText(O); // the whole text, without the caption (Options.java:404-406)
	FString Px; if (Raw.Split(TEXT("options.pixel_value "), nullptr, &Px)) // pixelValueLabel (:2055-2057): "%s: %spx" takes the caption itself
	{
		FString T = MCLang(TEXT("options.pixel_value")); for (const FString& V : { Name, Px }) if (const int32 At = T.Find(TEXT("%s"), ESearchCase::CaseSensitive); At != INDEX_NONE) T = T.Left(At) + V + T.Mid(At + 2);
		return T;
	}
	return MCGenericLabel(Name, MCOptionValueText(O));
}

// Q418: whether the row's option widget is active (AbstractWidget.active; inactive -> _disabled sprite, grey text -6250336 = 0xFFA0A0A0 (AW:342-344), no click AW:122-125, no wheel AW:173-175, no focus AW:164-170, no keys).
// maxAnisotropyBit: active only when texture filtering is ANISOTROPIC (VideoSettingsScreen.java:178-181 tick(); TextureFilteringMethod.ANISOTROPIC = ordinal 2, as the tooltip key table :114).
// highContrast: active only with the high_contrast pack available (AccessibilityOptionsScreen.java:57-61; the repository's available ids mirrored in FMCOptionsList::bHighContrastAvailable).
// rotateWithMinecart: active only with the MINECART_IMPROVEMENTS feature flag (AccessibilityOptionsScreen.java:63-66,87-89: minecraft.level != null && level.enabledFeatures().contains(FeatureFlags.MINECART_IMPROVEMENTS); FeatureFlags.java:37 createVanilla -> "minecraft:minecart_improvements"; MCSound_Connection() null outside a world; the synced features live in UMCConnection::EnabledFeatures).
bool MCOptionRowActive(const FMCOptionsList& List, const FString& Key)
{
	if (Key == TEXT("maxAnisotropyBit"))
	{
		const FMCOption* Filtering = GMCOptions.Find(TEXT("textureFiltering"));
		return Filtering && Filtering->Value == 2.0; // TextureFilteringMethod.ANISOTROPIC (VideoSettingsScreen.java:179)
	}
	if (MCOption_Missing(Key)) return false; // our own
	if (Key == TEXT("narrator")) return GMCNarrator.IsActive(); // OptionsSubScreen.java:43-46
	if (Key == TEXT("highContrast")) return List.bHighContrastAvailable; // AccessibilityOptionsScreen.java:57
	if (Key == TEXT("rotateWithMinecart"))
	{
		const UMCConnection* Conn = MCSound_Connection();
		return Conn && Conn->HasEnabledFeature(TEXT("minecraft:minecart_improvements")); // AccessibilityOptionsScreen.java:87-89
	}
	return true; // every other option widget is active
}

// extractWidgetRenderState order (AbstractSelectionList.java:216-223): background, scissor, items, disableScissor, separators, scrollbar.
void FMCOptionsList::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	LastMx = Mx;
	LastMy = My; // graphics.mouseX()/mouseY() (AbstractScrollArea.java:122,130)
	const int32 ListBottom = ListY() + ListH();
	// extractListBackground (AbstractSelectionList.java:229-243): level == null so MENU_LIST_BACKGROUND = textures/gui/menu_list_background.png (Screen.java:66); blit(x = getX, y = getY, u = getRight, v = getBottom + scrollAmount, w = getWidth, h = getHeight, 32, 32).
	L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, ListY(), RowLeft() + 310, ListBottom + ScrollAmount, GuiW, ListH(), 32, 32);
	// enableScissor (AbstractSelectionList.java:245-252): Math.clamp each corner to the screen.
	L.Clip(FMath::Clamp(0.0, 0.0, (double)GuiW), FMath::Clamp((double)ListY(), 0.0, (double)GuiH), FMath::Clamp((double)(RowLeft() + 310), 0.0, (double)GuiW), FMath::Clamp((double)ListBottom, 0.0, (double)GuiH));
	// extractListItems (AbstractSelectionList.java:349-355): rows overlapping the list; ContainerObjectSelectionList draws no selection outline (entriesCanBeSelected false, ContainerObjectSelectionList.java:85-87).
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const int32 Top = RowTop(I);
		if (Top + RowHeight(I) < ListY() || Top > ListBottom) continue; // child.getY() + getHeight() >= getY() && getY() <= getBottom (AbstractSelectionList.java:351)
		const FRow& R = Rows[I];
		if (!R.Header.IsEmpty())
		{
			// HeaderEntry.extractContent (OptionsList.java:207-210): widget centred at screen.width / 2, y = getContentY + paddingTop; padding 0 for the first entry else 18 (:58).
			// Q418: section headers are BOLD and UNDERLINED (VideoSettingsScreen.java:39-44; OnlineOptionsScreen.java:24-29); the only pages with headers in the port are Online and Video.
			FMCRichText HeaderText = MCPlainText(MCLang(*R.Header));
			if (HeaderText.Num() > 0) { HeaderText[0].bBold = true; HeaderText[0].bUnderlined = true; }
			L.String(HeaderText, GuiW / 2 - L.WidthOf(HeaderText) / 2, Top + 2 + (I == 0 ? 0 : 18), -1, false); // FocusableTextWidget label, no shadow (OptionsList.java:195-198)
		}
		else
		{
			// Entry.extractContent (OptionsList.java:155-164): x = screen.width / 2 - 155, widgets at x + xOffset with xOffset += 160, y = getContentY = getY() + 2 (AbstractSelectionList.java:474-476).
			const int32 ContentY = Top + 2;
			int32 ChildIdx = 0; // child index inside the entry, the order the widgets were added (OptionsList.java:155-164)
			for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2); ++Slot)
			{
				const FString& Key = Slot == 0 ? R.Left : R.Right;
				if (Key.IsEmpty()) continue;
				FMCOption* Opt = GMCOptions.Find(Key);
				if (!Opt) continue;
				const int32 WX = GuiW / 2 - 155 + Slot * 160;      // OptionsList.java:157,162
				const int32 WW = R.bBig ? 310 : 150;               // big ctor 310 (OptionsList.java:119); createButton default width 150 (OptionInstance.java:122-124)
				const bool bChildFocused = bKeyboardFocus && FocusRow == I && FocusChild == ChildIdx; // keyboard focus highlight (AW:223-230; ASB:36-40)
				const bool bActive = MCOptionRowActive(*this, Key); // Q418: widget.active (VideoSettingsScreen.java:178-181; AccessibilityOptionsScreen.java:57-66); inactive draws the _disabled sprite with grey text and no highlight
				++ChildIdx;
				if (!MCOptionIsCycle(*Opt))
				{
					FMCSlider S; // OptionInstanceSliderButton, height 20 (OptionInstance.java:207-211)
					S.X = WX;
					S.Y = ContentY;
					S.W = WW;
					S.H = 20;
					S.bActive = bActive;          // Q418: AbstractWidget.active
					S.bKeyboard = bKeyboardFocus;
					S.bFocused = bChildFocused; // setFocused (ASB:93-103)
					S.bCanChangeValue = bChildFocused && bFocusArmed; // canChangeValue only while focused (ASB:28)
					S.Text = MCPlainText(MCOptionCycleLabel(*Opt)); // updateMessage sets the value label only (OptionInstance.java:453-456)
					S.Value = MCOptionToSlider(*Opt);
					S.Draw(L, Mx, My, NowMs);
				}
				else
				{
					FMCButton B; // CycleButton, height 20 (OptionInstance.java:213-222)
					B.X = WX;
					B.Y = ContentY;
					B.W = WW;
					B.H = 20;
					B.bActive = bActive; // Q418: AbstractWidget.active
					B.bKeyboard = bKeyboardFocus;
					B.bFocused = bChildFocused; // setFocused (AW:223-230)
					B.Text = MCPlainText(MCOptionCycleLabel(*Opt));
					B.Draw(L, Mx, My, NowMs);
				}
			}
		}
	}
	L.Unclip(); // disableScissor (AbstractSelectionList.java:220)
	// extractListSeparators (AbstractSelectionList.java:225-227 -> Screen.java:512-519), level == null so not inWorld: header at top - 2, footer at bottom, height 2, texture 32 wide.
	L.Texture(TEXT("textures/gui/header_separator.png"), 0, ListY() - 2, 0, 0, GuiW, 2, 32, 2);
	L.Texture(TEXT("textures/gui/footer_separator.png"), 0, ListBottom, 0, 0, GuiW, 2, 32, 2);
	// extractScrollbar (AbstractScrollArea.java:115-140): scrollable -> background then scroller; !scrollable draws nothing because disabledScrollerSprite is null in defaultSettings (:148-150). Cursor requests have no GUI list op.
	if (MaxScroll() > 0)
	{
		L.Sprite(TEXT("widget/scroller_background"), ScrollBarX(), ListY(), 6, ListH());   // extractBackground (:136-140)
		L.Sprite(TEXT("widget/scroller"), ScrollBarX(), ScrollBarY(), 6, ScrollerHeight()); // (:129)
	}
}

// mouseClicked (AbstractContainerWidget.java:73-76): updateScrolling grabs the bar (AbstractScrollArea.java:70-77, the button is always left), then the child under the point handles the click (AbstractSelectionList.java:164-172,297-299).
bool FMCOptionsList::Click(int32 Mx, int32 My, bool bShift)
{
	LastMx = Mx;
	LastMy = My;
	const int32 ListBottom = ListY() + ListH();
	// isOverScrollbar (AbstractScrollArea.java:75-77): x in [scrollBarX, scrollBarX + 6], y in [getY, getBottom).
	bScrolling = MaxScroll() > 0 && Mx >= ScrollBarX() && Mx <= ScrollBarX() + 6 && My >= ListY() && My < ListBottom;
	DragRow = INDEX_NONE;
	int32 HitRow = INDEX_NONE; // getEntryAtPosition: first entry whose rectangle contains the point (AbstractSelectionList.java:164-172)
	if (My >= ListY() && My < ListBottom) for (int32 I = 0; I < Rows.Num(); ++I) // isMouseOver: a row that is scrolled under the title or the Done button takes no clicks
	{
		const int32 Top = RowTop(I);
		if (Mx >= RowLeft() && My >= Top && Mx < RowLeft() + 310 && My < Top + RowHeight(I)) { HitRow = I; break; }
	}
	if (HitRow == INDEX_NONE) return bScrolling;
	const FRow& R = Rows[HitRow];
	if (!R.Header.IsEmpty()) return true; // the HeaderEntry FocusableTextWidget has no click action (OptionsList.java:187-216)
	const int32 ContentY = RowTop(HitRow) + 2; // getContentY (AbstractSelectionList.java:474-476)
	for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2); ++Slot)
	{
		const FString& Key = Slot == 0 ? R.Left : R.Right;
		if (Key.IsEmpty()) continue;
		const int32 WX = GuiW / 2 - 155 + Slot * 160; // OptionsList.java:157,162
		const int32 WW = R.bBig ? 310 : 150;          // OptionsList.java:119; OptionInstance.java:122-124
		if (Mx < WX || My < ContentY || Mx >= WX + WW || My >= ContentY + 20) continue; // widget mouseClicked rectangle (AbstractWidget.java:127-132,321-323), height 20 (OptionInstance.java:209,217)
		FMCOption* Opt = GMCOptions.Find(Key);
		if (!Opt) continue;
		if (!MCOptionRowActive(*this, Key)) continue; // Q418: !active -> mouseClicked false (AbstractWidget.java:122-125): an inactive widget takes no click
		if (!MCOptionIsCycle(*Opt))
		{
			// AbstractSliderButton.onClick -> setValueFromMouse (ASB:87-90,125-127): (mouseX - (x + 4)) / (width - 8), clamped 0..1 (ASB:131); applyValue applies immediately (OptionInstance.java:459-465).
			const double Slider = FMath::Clamp((double)(Mx - (WX + 4)) / (double)(WW - 8), 0.0, 1.0);
			GMCOptions.Set(Key, MCOptionFromSlider(*Opt, Slider));
			if (OnChanged) OnChanged(Key);
			DragRow = HitRow;
			DragSlot = Slot; // dragging = active (ASB:89)
			return true;
		}
		// CycleButton onPress (AbstractCycleButton.java:60-66): shift clicks back (-1), plain clicks forward (+1); cycleValue positiveModulo (AbstractCycleButton.java:68-74); the change is instance.set + options.save (OptionInstance.java:217-221).
		MCUi_Mark(); if (MCOptionCycle(Key, bShift ? -1 : 1) && OnChanged) OnChanged(Key);
		return true;
	}
	return bScrolling;
}

// mouseDragged (AbstractContainerWidget.java:85-88): the scroll bar drag when grabbed (AbstractScrollArea.java:38-55), else the slider onDrag (ASB:139-143,154-161).
void FMCOptionsList::Drag(int32 Mx, int32 My, double dY)
{
	const int32 ListBottom = ListY() + ListH();
	if (bScrolling)
	{
		if (My < ListY()) SetScrollAmount(0.0);                    // event.y() < getY() (AbstractScrollArea.java:40-41)
		else if (My > ListBottom) SetScrollAmount((double)MaxScroll()); // event.y() > getBottom() (:42-43)
		else
		{
			const double Max = (double)FMath::Max(1, MaxScroll()); // Math.max(1, maxScrollAmount) (:45)
			const double YDragScale = Max / (double)FMath::Max(1, ListH() - ScrollerHeight()); // max / Math.max(1, height - barHeight) (:46-47)
			SetScrollAmount(ScrollAmount + dY * YDragScale);       // (:48)
		}
		return;
	}
	if (DragRow >= 0 && DragRow < Rows.Num())
	{
		const FRow& R = Rows[DragRow];
		const FString& Key = DragSlot == 0 ? R.Left : R.Right;
		if (Key.IsEmpty()) return;
		FMCOption* Opt = GMCOptions.Find(Key);
		if (!Opt) return;
		const int32 WX = GuiW / 2 - 155 + DragSlot * 160; // OptionsList.java:157,162
		const int32 WW = R.bBig ? 310 : 150;              // OptionsList.java:119; OptionInstance.java:122-124
		const double Slider = FMath::Clamp((double)(Mx - (WX + 4)) / (double)(WW - 8), 0.0, 1.0); // setValueFromMouse (ASB:126,141), clamped (ASB:131)
		GMCOptions.Set(Key, MCOptionFromSlider(*Opt, Slider));
		if (OnChanged) OnChanged(Key);
	}
}

// onRelease (AbstractScrollArea.java:58-60): scrolling = false; the slider stops dragging (ASB:149-153). applyValueImmediately's resetValue (OptionInstance.java:494-500) is a no-op because the value was applied on every change.
void FMCOptionsList::Release()
{
	bScrolling = false;
	if (DragRow != INDEX_NONE) MCUi_Click(); // AbstractSliderButton.onRelease (:149-153)
	DragRow = INDEX_NONE;
}

// Wheel: children get the event first; a cycle button under the mouse consumes it (AbstractCycleButton.java:82-90), otherwise the list scrolls (AbstractScrollArea.java:28-35).
void FMCOptionsList::Wheel(double ScrollY)
{
	if (LastMy < ListY() || LastMy >= ListY() + ListH()) return; // not over the list: the screen asks no other child
	int32 HitRow = INDEX_NONE; // getEntryAtPosition with the last mouse position (AbstractSelectionList.java:164-172)
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const int32 Top = RowTop(I);
		if (LastMx >= RowLeft() && LastMy >= Top && LastMx < RowLeft() + 310 && LastMy < Top + RowHeight(I)) { HitRow = I; break; }
	}
	if (MCOptions_WheelCycles() && HitRow != INDEX_NONE && Rows[HitRow].Header.IsEmpty()) // only with Scroll to Change Settings, Java always does it; header rows hold no cycle button (OptionsList.java:187-216)
	{
		const FRow& R = Rows[HitRow];
		const int32 ContentY = RowTop(HitRow) + 2;
		for (int32 Slot = 0; Slot < (R.bBig ? 1 : 2); ++Slot)
		{
			const FString& Key = Slot == 0 ? R.Left : R.Right;
			if (Key.IsEmpty()) continue;
			const int32 WX = GuiW / 2 - 155 + Slot * 160; // OptionsList.java:157,162
			const int32 WW = R.bBig ? 310 : 150;          // OptionsList.java:119; OptionInstance.java:122-124
			if (LastMx < WX || LastMy < ContentY || LastMx >= WX + WW || LastMy >= ContentY + 20) continue;
			FMCOption* Opt = GMCOptions.Find(Key);
			if (!Opt) continue;
			if (!MCOptionRowActive(*this, Key)) continue; // Q418: isMouseOver requires active (AbstractWidget.java:173-175): an inactive widget gets no wheel, the event falls through to the list scroll
			if (!MCOptionIsCycle(*Opt)) continue; // only cycle buttons override mouseScrolled (AbstractCycleButton.java:82-90)
			if (ScrollY != 0.0 && MCOptionCycle(Key, ScrollY > 0.0 ? -1 : 1) && OnChanged) OnChanged(Key); // scrollY > 0 -> cycleValue(-1) (AbstractCycleButton.java:83-87); consumed either way (:89)
			return;
		}
	}
	// mouseScrolled on the list (AbstractScrollArea.java:28-35): scrollAmount - scrollY * scrollRate; scrollRate = defaultEntryHeight / 2 = 25 / 2 = 12 int division (AbstractSelectionList.java:40).
	if (MaxScroll() > 0) SetScrollAmount(ScrollAmount - ScrollY * 12.0);
}