#include "Gui/MCOptionsList.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCTooltip.h"
#include "MCUltra.h"
#include "Net/MCConnection.h"
#include "Net/MCFriendsService.h"
#include "Player/MCOptions.h"
#include "RHIGlobals.h"
#include "Render/MCUpscale.h"
#include "Sound/MCSoundLoops.h"
#include "Thread/MeshJobPool.h"

namespace MCOptionRows
{
// Sliders that only stop at whole steps.
struct FSteps { const TCHAR* Key; int32 Low, High; double PerUnit; enum EWay { Straight, Power, View } Way = Straight; }; const FSteps Stepped[] = { { TEXT("maxFps"), 1, 26, 0.1 }, { TEXT("entityDistanceScaling"), 2, 20, 4 }, { TEXT("chunkSectionFadeInTime"), 0, 40, 20 }, { TEXT("chatDelay"), 0, 60, 10 }, { TEXT("notificationDisplayTime"), 5, 100, 10 }, { TEXT("mouseWheelSensitivity"), -200, 100, 100, FSteps::Power }, { TEXT("fov"), 30, 110, 40, FSteps::View } };
bool StepsOf(const FMCOption& O, FSteps& S) { for (const FSteps& T : Stepped) if (O.Key == T.Key) { S = T; return true; } S = { TEXT(""), (int32)O.Min, (int32)O.Max, 1 }; return O.Type == FMCOption::Int; }
double Value(const FSteps& S, int32 At) { At = FMath::Clamp(At, S.Low, S.High); return S.Way == FSteps::Power ? FMath::Pow(10.0, At / S.PerUnit) : S.Way == FSteps::View ? (At - 70) / S.PerUnit : At / S.PerUnit; }
int32 Step(const FSteps& S, double V) { constexpr double Bit = 1e-6; return S.Way == FSteps::Power ? FMath::FloorToInt32(FMath::LogX(10.0, V) * S.PerUnit + Bit) : (int32)(V * S.PerUnit + (S.Way == FSteps::View ? 70 : 0) + Bit); }
bool Squared(const FMCOption& O) { return O.Key == TEXT("fovEffectScale") || O.Key == TEXT("darknessEffectScale"); }
const TCHAR* Missing(const FString& Name)
{
	const bool bUltra = Name.StartsWith(TEXT("ultra")); if ((bUltra || Name.StartsWith(TEXT("fabulous"))) && GMCOptions.Get(TEXT("performanceMode")) > 0.5) return TEXT("Performance Mode is on.");
	if (bUltra && !MCUltra_Supported()) return TEXT("Your graphics card cannot trace rays.");
	if ((bUltra || (Name.StartsWith(TEXT("fabulous")) && Name != TEXT("fabulousLook")) || Name == TEXT("upscaler") || Name == TEXT("frameGeneration")) && GMCOptions.Get(TEXT("fabulousLook")) <= 0.0) return TEXT("Needs Realistic Light.");
	if (bUltra && Name != TEXT("ultraLook") && GMCOptions.Get(TEXT("ultraLook")) <= 0.0) return TEXT("Needs Ray Tracing.");
	if (Name == TEXT("ultraHdr") && !GRHISupportsHDROutput) return TEXT("Needs a screen with HDR switched on in Windows.");
	if (Name == TEXT("ultraReconstruct")) return !MCUpscale_HasRebuild() ? TEXT("Needs an NVIDIA RTX card.") : GMCOptions.Get(TEXT("upscaler")) < 1.5 ? TEXT("Set Upscaler to NVIDIA DLSS first.") : nullptr;
	return Name == TEXT("upscaler") && !MCUpscale_HasXeSS() && !MCUpscale_HasDLSS() ? TEXT("Not available here.") : nullptr;
}
struct FSays { const TCHAR* Name; const TCHAR* Text; }; const FSays Own[] = { // ours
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
	{ TEXT("ultraRain"), TEXT("Real drops and flakes, and storms that fit the biome: blizzards, downpours, squalls. Only to look at.") },
	{ TEXT("ultraPiles"), TEXT("Snow gathers in corners, leaves under trees.") },
	{ TEXT("ultraBiome"), TEXT("Pollen, petals, birds and more, different in every biome.") },
	{ TEXT("ultraMoon"), TEXT("A full moon gives bright nights, a new moon dark ones.") },
	{ TEXT("ultraFur"), TEXT("Real fur on animals close by.") },
	{ TEXT("skinLayers3d"), TEXT("Hats, jackets, sleeves and trousers of player skins stand out in real pixels. In every look.") },
	{ TEXT("ultraSound"), TEXT("Caves echo, walls and water muffle sounds.") },
	{ TEXT("ultraEnter"), TEXT("Fall into the world while it builds itself.") },
	{ TEXT("ultraHdr"), TEXT("Brighter lights on a screen that can show HDR.") },
	{ TEXT("ultraSteps"), TEXT("Splashes when you walk and jump in the rain.") },
	{ TEXT("zoomToggle"), TEXT("Hold: closer only while the key is held. Toggle: press once to look closer, once more to stop.") },
	{ TEXT("zoomLevel"), TEXT("How close the zoom starts. The mouse wheel changes it while you zoom.") },
	{ TEXT("zoomRemember"), TEXT("The zoom starts where you left it with the mouse wheel, and not at Starting Zoom.") },
	{ TEXT("zoomSmooth"), TEXT("Glides to the zoom. OFF: jumps there at once, easier for those who get motion sick.") },
	{ TEXT("scrollSettings"), TEXT("The mouse wheel changes the setting under the mouse. OFF: it only scrolls the page.") },
	{ TEXT("perspectiveWhileTyping"), TEXT("The key for the view (F5) also works while the chat is open.") },
	{ TEXT("ultraRange"), TEXT("How far ray traced light and water reach. Farther away they get simpler.") },
	{ TEXT("fabulousScale"), TEXT("Lower is faster, but less sharp.") },
	{ TEXT("upscaler"), TEXT("Smooths edges, and sharpens the picture when Resolution is below 100%.") },
	{ TEXT("vramLimit"), TEXT("How much graphics memory the world may use.") },
	{ TEXT("simpleFarLand"), TEXT("Land beyond 32 chunks gets simpler shapes. Much faster, and hard to tell apart.") },
	{ TEXT("extendedRenderDistance"), TEXT("Lets Render Distance go up to 128 in your own worlds.") },
	{ TEXT("precompileShaders"), TEXT("Gets all graphics ready at the start, so the game does not stutter later.") } };
const FSays Keys[] = { // the others, as the language has them
	{ TEXT("darkMojangStudiosBackground"), TEXT("options.darkMojangStudiosBackgroundColor.tooltip") },
	{ TEXT("hideLightningFlashes"), TEXT("options.hideLightningFlashes.tooltip") },
	{ TEXT("hideSplashTexts"), TEXT("options.hideSplashTexts.tooltip") },
	{ TEXT("graphicsPreset"), TEXT("options.graphics.preset.tooltip") },
	{ TEXT("weatherRadius"), TEXT("options.weatherRadius.tooltip") },
	{ TEXT("cutoutLeaves"), TEXT("options.cutoutLeaves.tooltip") },
	{ TEXT("vignette"), TEXT("options.vignette.tooltip") },
	{ TEXT("improvedFog"), TEXT("options.improvedFog.tooltip") },
	{ TEXT("improvedTransparency"), TEXT("options.improvedTransparency.oitWithCloudsInFog.tooltip") },
	{ TEXT("chunkSectionFadeInTime"), TEXT("options.chunkFade.tooltip") },
	{ TEXT("menuBackgroundBlurriness"), TEXT("options.accessibility.menu_background_blurriness.tooltip") },
	{ TEXT("highContrast"), TEXT("options.accessibility.high_contrast.tooltip") },
	{ TEXT("highContrastBlockOutline"), TEXT("options.accessibility.high_contrast_block_outline.tooltip") },
	{ TEXT("narratorHotkey"), TEXT("options.accessibility.narrator_hotkey.tooltip") },
	{ TEXT("notificationDisplayTime"), TEXT("options.notifications.display_time.tooltip") },
	{ TEXT("maxAnisotropyBit"), TEXT("options.maxAnisotropy.tooltip") },
	{ TEXT("allowCursorChanges"), TEXT("options.allowCursorChanges.tooltip") },
	{ TEXT("quitShortcuts"), TEXT("options.quitShortcuts.tooltip") },
	{ TEXT("rotateWithMinecart"), TEXT("options.rotateWithMinecart.tooltip") },
	{ TEXT("realmsNotifications"), TEXT("options.realmsNotifications.tooltip") },
	{ TEXT("allowServerListing"), TEXT("options.allowServerListing.tooltip") },
	{ TEXT("inGameNotification"), TEXT("options.inGameNotification.tooltip") },
	{ TEXT("showSubtitles"), TEXT("options.showSubtitles.tooltip") },
	{ TEXT("sprintWindow"), TEXT("options.sprintWindow.tooltip") },
	{ TEXT("hideMatchedNames"), TEXT("options.hideMatchedNames.tooltip") },
	{ TEXT("onlyShowSecureChat"), TEXT("options.onlyShowSecureChat.tooltip") },
	{ TEXT("saveChatDrafts"), TEXT("options.chat.drafts.tooltip") },
	{ TEXT("screenEffectScale"), TEXT("options.screenEffectScale.tooltip") },
	{ TEXT("fovEffectScale"), TEXT("options.fovEffectScale.tooltip") },
	{ TEXT("darknessEffectScale"), TEXT("options.darknessEffectScale.tooltip") },
	{ TEXT("glintSpeed"), TEXT("options.glintSpeed.tooltip") },
	{ TEXT("glintStrength"), TEXT("options.glintStrength.tooltip") },
	{ TEXT("damageTiltStrength"), TEXT("options.damageTiltStrength.tooltip") },
	{ TEXT("musicFrequency"), TEXT("options.music_frequency.tooltip") } };
}
using namespace MCOptionRows;

double MCOptionToSlider(const FMCOption& O) { if (FSteps S; StepsOf(O, S)) { const int32 I = Step(S, O.Value); return I <= S.Low ? 0 : I >= S.High ? 1 : (I + 0.5 - S.Low) / (S.High + 1 - S.Low); } if (Squared(O)) return FMath::Sqrt(FMath::Max(0.0, O.Value)); return O.Max > O.Min ? (O.Value - O.Min) / (O.Max - O.Min) : 0; }
double MCOptionFromSlider(const FMCOption& O, double At) { if (FSteps S; StepsOf(O, S)) return Value(S, S.Low + (int32)(FMath::Min(At, 0.99999) * (S.High + 1 - S.Low))); return Squared(O) ? At * At : FMath::Lerp(O.Min, O.Max, At); }
bool MCOptionStep(const FMCOption& O, int32 Dir, double& NewValue) { FSteps S; if (!StepsOf(O, S)) return false; NewValue = Value(S, Step(S, O.Value) + Dir); return true; }
bool MCOptionIsCycle(const FMCOption& O) { static const TSet<FString> Whole = { TEXT("narrator"), TEXT("particles"), TEXT("prioritizeChunkUpdates"), TEXT("textureFiltering"), TEXT("chatVisibility"), TEXT("attackIndicator"), TEXT("guiScale") }; return O.Type == FMCOption::Bool || O.Type == FMCOption::Enum || O.Type == FMCOption::String || Whole.Contains(O.Key); }
int32 MCOptionCycleCount(const FMCOption& O) { return O.Type == FMCOption::Bool ? 2 : O.Key == TEXT("guiScale") ? MCGui_MaxScale() + 1 : O.Key == TEXT("soundDevice") ? MCSound_Devices().Num() + 1 : O.Type == FMCOption::Int ? (int32)O.Max + 1 : O.EnumKeys.Num(); }
bool MCOptionCycle(const FString& Key, int32 By)
{
	const FMCOption* O = GMCOptions.Find(Key); const int32 N = O ? MCOptionCycleCount(*O) : 0; if (N <= 0) return false; auto Turn = [By, N](int32 At) { return ((At + By) % N + N) % N; };
	if (Key == TEXT("soundDevice")) { TArray<FString> All = MCSound_Devices(); All.Insert(FString(), 0); const int32 I = Turn(All.IndexOfByKey(GMCOptions.Strings.FindRef(Key))); if (!All.IsValidIndex(I)) return false; GMCOptions.Strings.Add(Key, All[I]); } else if (Key == TEXT("graphicsPreset")) GMCOptions.Set(Key, (Turn(((int32)O->Value + 1) % N) + N - 1) % N); else GMCOptions.Set(Key, Turn((int32)O->Value)); return true; // the last preset stands before the first one
}
FString MCOptionTooltipKey(const FString& Name, const FMCOption& O)
{
	struct FByValue { const TCHAR* Key; const TCHAR* Value[3]; }; static const FByValue ByValue[] = { { TEXT("directionalAudio"), { TEXT("off"), TEXT("on") } }, { TEXT("exclusiveFullscreen"), { TEXT("off"), TEXT("on") } }, { TEXT("inactivityFpsLimit"), { TEXT("minimized"), TEXT("afk") } }, { TEXT("musicToast"), { TEXT("never"), TEXT("pauseMenu"), TEXT("pauseMenuAndToast") } }, { TEXT("prioritizeChunkUpdates"), { TEXT("none"), TEXT("byPlayer"), TEXT("nearby") } }, { TEXT("textureFiltering"), { TEXT("none"), TEXT("rgss"), TEXT("anisotropic") } } }; for (const auto& V : ByValue) if (Name == V.Key) return FString::Printf(TEXT("options.%s.%s.tooltip"), V.Key, V.Value[FMath::Clamp((int32)O.Value, 0, V.Value[2] ? 2 : 1)]);
	if (Name == TEXT("renderDistance") && O.Value > 32) return TEXT("More than 32 works in your own worlds only. New land takes a minute or two to appear."); if (const TCHAR* Why = Missing(Name)) return Why; if (Name == TEXT("frameGeneration")) return MCUpscale_FrameNote(); for (const FSays& S : Own) if (Name == S.Name) return S.Text; for (const FSays& S : Keys) if (Name == S.Name) return S.Text; return FString();
}
FString MCGenericLabel(const FString& Name, const FString& Value) { return MCLang(TEXT("options.generic_value"), { Name, Value }); }
FString MCOptionValueText(const FMCOption& O) { const FString Raw = O.Text(O.Value); FString Key, With; if (!Raw.Split(TEXT(" "), &Key, &With)) return MCLang(*Raw); return MCLang_Has(*Key) ? MCLang(*Key, { With }) : Raw; } // "key value", or words
static FString Words(const FMCOption& O)
{
	const FString Name = O.Caption.IsEmpty() ? FString() : MCLang(*O.Caption), Raw = O.Text(O.Value); FString Points; if (O.Key == TEXT("chunkSectionFadeInTime")) return O.Value > 0 ? FString::Printf(TEXT("Chunk Fade: %.2f s"), O.Value) : FString(TEXT("Chunk Fade: OFF")); if (Raw.StartsWith(TEXT("options.chat.delay"))) return MCOptionValueText(O); if (Raw.Split(TEXT("options.pixel_value "), nullptr, &Points)) return MCLang(TEXT("options.pixel_value"), { Name, Points }); return MCGenericLabel(Name, MCOptionValueText(O));
}
bool MCOptionRowActive(const FMCOptionsList& List, const FString& Key)
{
	if (Key == TEXT("maxAnisotropyBit")) return GMCOptions.Get(TEXT("textureFiltering")) == 2; if (Missing(Key)) return false; if (Key == TEXT("narrator")) return GMCNarrator.IsActive(); if (Key == TEXT("inGameNotification")) return GMCSocial.IsFriendListEnabled(); if (Key == TEXT("highContrast")) return List.bHighContrastAvailable; if (Key == TEXT("rotateWithMinecart")) { const UMCConnection* C = MCSound_Connection(); return C && C->HasEnabledFeature(TEXT("minecraft:minecart_improvements")); } return true;
}

// ---- the list
FMCOptionsList::FCell FMCOptionsList::Cell(const FString& Key, int32 X, int32 Y, int32 W) const { FCell C; C.Key = Key; C.X = X; C.Y = Y; C.W = W; if (Key.StartsWith(TEXT("@"))) { if ((C.Own = Others.Find(Key))) { C.bActive = C.Own->bActive; C.bCycle = C.Own->Slider < 0; } } else if ((C.Option = GMCOptions.Find(Key))) { C.bActive = MCOptionRowActive(*this, Key); C.bCycle = MCOptionIsCycle(*C.Option); } return C; }
TArray<FMCOptionsList::FCell> FMCOptionsList::Cells() const
{
	TArray<FCell> Out; const int32 X = GuiW / 2 - 155; int32 Y = Pane.First() + 4; for (int32 I = 0; I < Rows.Num(); Y += RowHigh(I++)) for (const FString* Key : { &Rows[I].Left, &Rows[I].Right }) if (Key->Len()) if (FCell C = Cell(*Key, Key == &Rows[I].Right ? X + 160 : X, Y, Rows[I].bBig ? 310 : 150); C.Option || C.Own) Out.Add(MoveTemp(C)); return Out;
}
void FMCOptionsList::DrawCell(FMCGuiList& L, const FCell& C, int32 Mx, int32 My, double NowMs) const
{
	const bool bOn = FocusKey.Len() && FocusKey == C.Key; auto Draw = [&](auto& W) { W.X = C.X; W.Y = C.Y; W.W = C.W; W.bActive = C.bActive; W.bKeyboard = FocusKey.Len() > 0; W.bFocused = bOn; W.Text = MCPlainText(C.Own ? C.Own->Text : Words(*C.Option)); W.Draw(L, Mx, My, NowMs); }; if (C.bCycle) { FMCButton B; Draw(B); return; } FMCSlider S; S.bCanChangeValue = bOn && bFocusArmed; S.Value = C.Own ? C.Own->Slider : MCOptionToSlider(*C.Option); Draw(S);
}
void FMCOptionsList::Draw(FMCGuiList& L, int32 Mx, int32 My, double NowMs)
{
	const int32 Bottom = Pane.Y + Pane.H; L.Texture(TEXT("textures/gui/menu_list_background.png"), 0, Pane.Y, 0, Pane.At, GuiW, Pane.H, 32, 32); L.Clip(0, Pane.Y, GuiW, Bottom); if (!Over(My)) Mx = My = -1; for (int32 I = 0, Y = Pane.First() + 2; I < Rows.Num(); Y += RowHigh(I++)) if (Rows[I].Header.Len()) { FMCRichText T = MCPlainText(MCLang(*Rows[I].Header)); for (FMCTextRun& R : T) R.bBold = R.bUnderlined = true; L.String(T, (GuiW - L.WidthOf(T)) / 2, Y + RowHigh(I) - 16, -1, false); }
	for (const FCell& C : Cells()) if (Pane.Sees(C.Y, 20)) DrawCell(L, C, Mx, My, NowMs); L.Unclip(); L.Texture(TEXT("textures/gui/header_separator.png"), 0, Pane.Y - 2, 0, 0, GuiW, 2, 32, 2); L.Texture(TEXT("textures/gui/footer_separator.png"), 0, Bottom, 0, 0, GuiW, 2, 32, 2); Pane.Bar(L);
}
void FMCOptionsList::Slide(const FCell& C, int32 Mx) { const double To = FMath::Clamp((Mx - C.X - 4) / (double)(C.W - 8), 0.0, 1.0); if (C.Own) { if (OnSlide) OnSlide(To); return; } GMCOptions.Set(C.Key, MCOptionFromSlider(*C.Option, To)); if (OnChanged) OnChanged(C.Key); }
void FMCOptionsList::Press(const FCell& C, int32 Mx, int32 By) { if (!C.bCycle) { Held = C; Slide(C, Mx); return; } const FString Key = C.Key; if (C.Own) { if (OnPress) OnPress(Key); } else if (MCOptionCycle(Key, By) && OnChanged) OnChanged(Key); }
void FMCOptionsList::Step(const FCell& C, int32 By) { const double Now = C.Own ? C.Own->Slider : MCOptionToSlider(*C.Option), To = FMath::Clamp(Now + By / (double)(C.W - 8), 0.0, 1.0); if (C.Own) { if (OnSlide) OnSlide(To); return; } double V = 0; GMCOptions.Set(C.Key, MCOptionStep(*C.Option, By, V) ? V : MCOptionFromSlider(*C.Option, To)); if (OnChanged) OnChanged(C.Key); } // a key moves it by one step, or by one point of the screen
bool FMCOptionsList::Click(int32 Mx, int32 My, bool bShift) { if (Pane.Press(Mx, My)) return true; if (Over(My)) for (const FCell& C : Cells()) if (C.Has(Mx, My)) { if (C.bActive) { if (C.bCycle) MCUi_Mark(); Press(C, Mx, bShift ? -1 : 1); } return true; } return false; }
void FMCOptionsList::Drag(int32 Mx, int32 My, double By) { if (Held.Key.Len()) Slide(Cell(Held.Key, Held.X, Held.Y, Held.W), Mx); else Pane.Drag(My, By); }
void FMCOptionsList::Release() { if (Held.Key.Len()) MCUi_Click(); Letgo(); }
void FMCOptionsList::Wheel(double By, int32 Mx, int32 My) { if (!Over(My) || By == 0) return; if (MCOptions_WheelCycles()) for (const FCell& C : Cells()) if (C.Option && C.bActive && C.bCycle && C.Has(Mx, My)) { Press(C, Mx, By > 0 ? -1 : 1); return; } Pane.To(Pane.At - By * 12); }
