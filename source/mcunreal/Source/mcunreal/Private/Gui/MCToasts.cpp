// Port of net.minecraft.client.gui.components.toasts (26.4): ToastManager.java, Toast.java, AdvancementToast.java, RecipeToast.java, SystemToast.java, TutorialToast.java.
#include "Gui/MCToasts.h"
#include "Gui/MCGameScreens.h" // GMCGameScreens.Kind: the now-playing toast is hidden while the pause screen is open, ToastManager.java:93-97
#include "Gui/MCGuiDraw.h" // MCGui_Split: Font.split
#include "Gui/MCTooltip.h" // MCLang: recipe.toast.* and advancements.toast.* en_us keys
#include "Player/MCOptions.h" // GMCOptions.Get: notificationDisplayTime multiplier, ToastManager.java:164-166; FindKey: the bound key for the social toast
#include "Gui/MCKeyBindsScreen.h" // MCBoundKeyMessage: the bound key's display text in the social toast (MCKeyBindsScreen.cpp:15)
#include "Sound/MCSoundLoops.h" // MCSoundLoops::CurrentSong: NowPlayingToast.getCurrentSongName (NowPlayingToast.java:45-47)

namespace
{
	// TutorialToast.Icons sprites in enum order (TutorialToast.java:122-128); SOCIAL_INTERACTIONS = PauseScreen.OTHER_PLAYERS_SPRITE (PauseScreen.java:46)
	const TCHAR* const MCTutorialIcons[7] = { TEXT("toast/movement_keys"), TEXT("toast/mouse"), TEXT("toast/tree"), TEXT("toast/recipe_book"), TEXT("toast/wooden_planks"), TEXT("pause_menu/other_players"), TEXT("toast/right_click") };

	// Q279 NowPlayingToast: the music note color state is static in Java, musicNoteColor starts at -1 (NowPlayingToast.java:23-25)
	int32 MCNoteTick = 0;
	int64 MCNoteLast = 0;
	int32 MCNoteColor = -1;

	// MUSIC_NOTE_DYES order (ColorLerper.java:10-23) as DyeColor ids (DyeColor.java:23-38): white, light gray, light blue, blue, cyan, green, lime, yellow, orange, pink, red, magenta
	const int32 MCNoteDyeIds[12] = { 0, 8, 3, 11, 9, 13, 5, 4, 1, 6, 14, 2 };

	// CommonColors.TEXTURE_TINT_COLORS in DyeColor id order (CommonColors.java:22-39)
	const int32 MCNoteTints[16] = { -393218, -425955, -3715395, -12930086, -75715, -8337633, -816214, -12103854, -6447721, -15295332, -7785800, -12827478, -8170446, -10585066, -5231066, -14869215 };

	// MUSIC_NOTE_COLORS entry: getModifiedColor(dye, TEXTURE_TINT_COLORS[id], 1.25F); WHITE is the special case -1644826 (ColorLerper.java:27-29,43-52)
	int32 MCNoteColorOf(int32 DyeId)
	{
		if (DyeId == 0) return -1644826; // DyeColor.WHITE, ColorLerper.java:44-45
		const int32 Src = MCNoteTints[DyeId];
		auto Ch = [&](int32 Shift) { return FMath::Clamp(FMath::FloorToInt(((Src >> Shift) & 0xFF) * 1.25F), 0, 255); }; // ARGB channel * brightness, Mth.floor, clamped 0..255 (ColorLerper.java:46-51)
		return (255 << 24) | (Ch(16) << 16) | (Ch(8) << 8) | Ch(0); // ARGB.color(255, r, g, b), ColorLerper.java:46
	}

	// ColorLerper.getLerpedColor(Type.MUSIC_NOTE, tick): colorDuration 30 (ColorLerper.java:31-41,56); the tick is an int so Mth.frac = 0 (:37)
	int32 MCNoteLerped(int32 Tick)
	{
		const int32 Value = Tick / 30; // tickCount / colorDuration, int division (ColorLerper.java:33)
		const int32 Col1 = MCNoteColorOf(MCNoteDyeIds[Value % 12]), Col2 = MCNoteColorOf(MCNoteDyeIds[(Value + 1) % 12]); // c1, c2 (:35-36,38-39)
		const float Sub = (float)(Tick % 30) / 30.0F; // subStep, :37
		auto Ch = [&](int32 Shift) { const int32 P0 = (Col1 >> Shift) & 0xFF, P1 = (Col2 >> Shift) & 0xFF; return P0 + FMath::FloorToInt32(Sub * (float)(P1 - P0)); }; // ARGB.srgbLerp per channel, Mth.lerpInt = p0 + floor(alpha * (p1 - p0)) (ARGB.java:251-257, Mth.java:531-533)
		return (Ch(24) << 24) | (Ch(16) << 16) | (Ch(8) << 8) | Ch(0); // ARGB.color(a, r, g, b), ARGB.java:256
	}

	// NowPlayingToast.tickMusicNotes (:49-58): only while a song is playing, and only every 25ms or more (MUSIC_COLOR_CHANGE_FREQUENCY_MS, :22)
	void MCNowNoteTick(double NowMs, bool bHasSong)
	{
		if (!bHasSong) return;
		if (NowMs > (double)MCNoteLast + 25.0) { MCNoteTick++; MCNoteLast = (int64)NowMs; MCNoteColor = MCNoteLerped(MCNoteTick); } // :52-55, getLerpedColor(Type.MUSIC_NOTE, tick)
	}

	// display.type().getDisplayName() = Component.translatable("advancements.toast." + name), name = task/challenge/goal (AdvancementType.java:14-16,29)
	FString MCAdvancementTypeName(int32 FrameType)
	{
		return FrameType == 1 ? MCLang(TEXT("advancements.toast.challenge")) : FrameType == 2 ? MCLang(TEXT("advancements.toast.goal")) : MCLang(TEXT("advancements.toast.task"));
	}

	// Display time: ShownMs or the per-kind default (AdvancementToast.java:23, RecipeToast.java:17, SystemToast.java:210-216, TutorialToast.java:33,54-56) times the notificationDisplayTime multiplier (ToastManager.java:164-166); Tutorial is unmultiplied (TutorialToast.java:65-71)
	double MCShownMs(const FMCToast& T)
	{
		const double Base = T.ShownMs >= 0 ? T.ShownMs : (T.Kind == FMCToast::EKind::Tutorial ? 0.0 : 5000.0);
		return T.Kind == FMCToast::EKind::Tutorial ? Base : Base * GMCOptions.Get(TEXT("notificationDisplayTime"));
	}

	// font.split(text, MaxW) = StringSplitter.splitLines (AdvancementToast.java:63, SystemToast.java:41-43, TutorialToast.java:45-47, FriendToast.java:45)
	TArray<FMCRichText> MCToastSplit(const FMCRichText& Src, int32 MaxW) { TArray<FMCRichText> Lines; MCGui_Split(Src, MaxW, Lines); return Lines; }

	// TutorialToast constructor lines: title split at 126 with color -11534256, then message split at 126 (TutorialToast.java:44-48)
	TArray<FMCRichText> MCTutorialLines(const FMCToast& T)
	{
		TArray<FMCRichText> Lines;
		FMCRichText Title = T.Title;
		for (FMCTextRun& R : Title) { R.Color = -11534256 & 0xFFFFFF; R.bHasColor = true; } // title.copy().withColor(-11534256), TutorialToast.java:45
		Lines.Append(MCToastSplit(Title, 126)); // TEXT_WIDTH = 126, TutorialToast.java:25
		if (!T.Text.IsEmpty()) Lines.Append(MCToastSplit(T.Text, 126)); // TutorialToast.java:46-48
		return Lines;
	}

	// SystemToast.extractTextLines: each line at x = 18 (TEXT_X_START), y = yStart + i * 12 (LINE_SPACING), SystemToast.java:20-22,89-95
	void MCToastDrawLines(FMCGuiList& L, const TArray<FMCRichText>& Lines, int32 YStart, int32 Color)
	{
		for (int32 i = 0; i < Lines.Num(); i++) L.String(Lines[i], 18, YStart + i * 12, Color, false);
	}

	// Mth.clampedLerp(factor, min, max) (Mth.java:108-114): factor < 0 -> min, factor > 1 -> max, else min + factor * (max - min)
	float MCMClampedLerp(float Factor, float Min, float Max)
	{
		if (Factor < 0.0F) return Min;
		return Factor > 1.0F ? Max : Min + Factor * (Max - Min);
	}

	// Toast.update per kind; display times use the notificationDisplayTime multiplier via MCShownMs (ToastManager.java:164-166)
	void MCToastUpdate(FMCToasts::FInstance& I)
	{
		const FMCToast& T = I.Toast;
		switch (T.Kind)
		{
		case FMCToast::EKind::Advancement:
			I.bWantedShow = I.FullyVisibleFor < MCShownMs(T); // display is always present in this port: AdvancementToast.java:39-46
			break;
		case FMCToast::EKind::Friend:
			if (I.FullyVisibleFor >= MCShownMs(T)) I.bWantedShow = false; // FriendToast.java:55-59; the visibility starts SHOW (:35)
			break;
		case FMCToast::EKind::Recipe:
		{
			if (I.bChanged) { I.LastChanged = I.FullyVisibleFor; I.bChanged = false; } // RecipeToast.java:36-39; addItem sets changed to restart the timer (:67-70)
			const int32 MCRecipeCount = T.RecipeItems.Num();
			if (MCRecipeCount == 0) I.bWantedShow = false; // :41-42 recipeItems empty → HIDE
			else I.bWantedShow = I.FullyVisibleFor - I.LastChanged < MCShownMs(T); // :44-46 SHOW while fully visible for less than 5000 * multiplier
			// :49-51 displayedRecipeIndex = (int)(fullyVisibleFor / Math.max(1.0, 5000 * mult / size) % size); double % is Fmod, the (int) cast truncates
			I.DisplayedRecipeIndex = MCRecipeCount > 0 ? (int32)(FMath::Fmod(I.FullyVisibleFor / FMath::Max(1.0, MCShownMs(T) / MCRecipeCount), (double)MCRecipeCount)) : 0;
			break;
		}
		case FMCToast::EKind::System:
			if (I.bChanged) { I.LastChanged = I.FullyVisibleFor; I.bChanged = false; } // SystemToast.java:68-71
			I.bWantedShow = I.FullyVisibleFor - I.LastChanged < MCShownMs(T); // :73-75, displayTime * multiplier; forceHide is a ShownMs of 0
			break;
		case FMCToast::EKind::Tutorial:
			if (MCShownMs(T) > 0) // timeToDisplayMs > 0 branch, TutorialToast.java:65-71
			{
				I.Progress = FMath::Min((float)(I.FullyVisibleFor / MCShownMs(T)), 1.0F); // :66
				I.SmoothedProgress = I.Progress; // :67
				I.LastSmoothingTime = I.FullyVisibleFor; // :68
				if (I.FullyVisibleFor > MCShownMs(T)) I.bWantedShow = false; // hide(), :69-71,113-115
			}
			else if (T.Progressable) // :72-75
			{
				I.SmoothedProgress = MCMClampedLerp((float)(I.FullyVisibleFor - I.LastSmoothingTime) / 100.0F, (float)I.SmoothedProgress, (float)T.Progress); // Mth.clampedLerp((fullyVisibleForMs - lastSmoothingTime) / 100.0F, smoothedProgress, progress), Mth.java:108-114
				I.LastSmoothingTime = I.FullyVisibleFor; // :74
			}
			break;
		}
	}

	// width()/height() and line layout per kind: defaults Toast.java:40-46, SystemToast.java:46-55,108-111, TutorialToast.java:79-85
	void MCToastMeasure(FMCToasts::FInstance& I, const TFunction<int32(const FMCRichText&)>& W)
	{
		const FMCToast& T = I.Toast;
		I.Width = 160;
		I.Height = 32;
		switch (T.Kind)
		{
		case FMCToast::EKind::System:
		{
			I.TitleLines = MCToastSplit(T.Title, 200); // splitToLength, MAX_LINE_SIZE = 200, SystemToast.java:19,41-43
			I.MessageLines = T.Text.IsEmpty() ? TArray<FMCRichText>() : MCToastSplit(T.Text, 200); // nullToEmpty, :37-39
			I.Height = 20 + (I.TitleLines.Num() - 1) * 12 + FMath::Max(I.MessageLines.Num(), 1) * 12; // height(), :51-55, LINE_SPACING = 12 :20
			int32 MaxLineW = -1; // recalculateWidth, :108-111
			for (const FMCRichText& Line : I.TitleLines) MaxLineW = FMath::Max(MaxLineW, W ? W(Line) : 0);
			for (const FMCRichText& Line : I.MessageLines) MaxLineW = FMath::Max(MaxLineW, W ? W(Line) : 0);
			I.Width = FMath::Max(160, MaxLineW < 0 ? 200 : MaxLineW) + 30; // Math.max(160, ...max().orElse(200)) + 30, :109-110
			break;
		}
		case FMCToast::EKind::Tutorial:
		case FMCToast::EKind::Friend:
			I.Lines = T.Kind == FMCToast::EKind::Friend ? MCToastSplit(T.Title, 160 - (T.FaceId.IsValid() ? 30 : 7) - 4) : MCTutorialLines(T); // FriendToast.java:44-45: textLeft with or without the face
			I.Height = 7 + FMath::Max(I.Lines.Num(), 2) * 11 + 3; // height() = 7 + contentHeight() + 3, contentHeight = max(lines, 2) * 11, TutorialToast.java:79-85,21-23
			break;
		default:
			break; // Advancement/Recipe keep the Toast defaults 160 x 32 (Toast.java:40-46)
		}
	}
}

void FMCToasts::Add(const FMCToast& T)
{
	Queued.Add(T); // addToast, ToastManager.java:143-145
}

// RecipeToast.addOrUpdate (RecipeToast.java:72-83): getToast(RecipeToast.class, NO_TOKEN) finds the one singleton
// recipe toast among the visible instances (ToastManager.java:122-126) then the queue (:128-132); when absent a
// new one is queued (:74-77). addItem appends the entry and sets changed (:67-70), which update() reads to
// restart the display timer (MCToastUpdate Recipe case); a queued toast has no instance yet, so its fresh
// instance starts with changed consumed at promotion exactly like Java's resetToast (ToastManager.java:215-222).
void FMCToasts::AddOrUpdateRecipeToast(int32 StationItem, int32 UnlockedItem)
{
	const TPair<int32, int32> MCEntry(StationItem, UnlockedItem); // RecipeToast.Entry(craftingStation, unlockedItem), :85
	for (FInstance& I : VisibleToasts)
		if (I.Toast.Kind == FMCToast::EKind::Recipe) { I.Toast.RecipeItems.Add(MCEntry); I.bChanged = true; return; } // visibleToasts match (:122-126) + changed = true (RecipeToast.java:69)
	for (int32 Q = 0; Q < Queued.Num(); Q++)
		if (Queued[Q].Kind == FMCToast::EKind::Recipe) { Queued[Q].RecipeItems.Add(MCEntry); return; } // queued match (:128-132)
	FMCToast T; // toast == null → new RecipeToast + addToast (:74-77)
	T.Kind = FMCToast::EKind::Recipe;
	T.RecipeItems.Add(MCEntry);
	Add(T); // toastManager.addToast (ToastManager.java:143-145)
}

void FMCToasts::ForceHideSystemToast(int32 TokenId)
{
	for (FInstance& I : VisibleToasts) if (I.Toast.Kind == FMCToast::EKind::System && I.Toast.TokenId == TokenId) { I.Toast.ShownMs = 0; return; } // getToast: the visible ones first; a time of 0 is never still running
	for (FMCToast& T : Queued) if (T.Kind == FMCToast::EKind::System && T.TokenId == TokenId) { T.ShownMs = 0; return; }
}

// SystemToast.addOrUpdate (SystemToast.java:121-128): getToast(System.class, id) (ToastManager.java:121-135) finds the
// toast with this token among the visible instances then the queue; found -> reset(title, message) re-splits the text
// (:97-106, our MCToastMeasure redoes it each Draw) and sets changed = true (:99) so update restarts the display
// timer (:68-75); absent -> add queues a fresh SystemToast (:117-119). The queued case mirrors the Recipe comment
// above: the fresh instance starts with changed consumed at promotion.
void FMCToasts::AddSystemToast(int32 TokenId, const FMCRichText& Title, const FMCRichText& Text, double ShownMs)
{
	for (FInstance& I : VisibleToasts)
		if (I.Toast.Kind == FMCToast::EKind::System && I.Toast.TokenId == TokenId) // visibleToasts match (:122-126)
		{
			I.Toast.Title = Title; I.Toast.Text = Text; I.Toast.ShownMs = ShownMs; // reset (:97-98, :102-106)
			I.bChanged = true; // reset sets changed (:99); MCToastUpdate's System case turns it into a timer restart (:68-71)
			return;
		}
	for (int32 Q = 0; Q < Queued.Num(); Q++)
		if (Queued[Q].Kind == FMCToast::EKind::System && Queued[Q].TokenId == TokenId) // queued match (:128-132)
		{
			Queued[Q].Title = Title; Queued[Q].Text = Text; Queued[Q].ShownMs = ShownMs; // reset on the queued toast; changed is consumed at promotion like Java's shared object
			return;
		}
	FMCToast T; // toast == null -> add (:123-124)
	T.Kind = FMCToast::EKind::System;
	T.TokenId = TokenId;
	T.Title = Title;
	T.Text = Text;
	T.ShownMs = ShownMs; // SystemToastId displayTime: 5000 default, 10000 for LOW_DISK_SPACE / UNSECURE_SERVER_WARNING (SystemToast.java:203,206,214-216)
	Add(T); // toastManager.addToast (ToastManager.java:143-145)
}

void FMCToasts::Reset()
{
	for (bool& B : OccupiedSlots) B = false;
	VisibleToasts.Empty();
	Queued.Empty(); // clear(), ToastManager.java:137-141
	SocialToastLive = false; // the toast instances went with the queue; Gui.socialInteractionsToast itself survives (Gui.java:82)
}

// Gui.addSocialInteractionsToast (Gui.java:353-365): the SOCIAL_INTERACTIONS tutorial toast. Added once on the first
// tick in a world of a multiplayer server (Minecraft.java:1957-1960, guarded by options.joinedFirstServer; the tick is
// AMCUnrealPlayerController::TickMcGame). OpenSocial only hides it (Gui.java:393-396).
void FMCToasts::AddSocialInteractionsToast()
{
	FMCToast T;
	T.Kind = FMCToast::EKind::Tutorial; // Gui.java:356
	T.FrameType = 5;                    // Icons.SOCIAL_INTERACTIONS is enum ordinal 5 (TutorialToast.java:121-128)
	T.Progressable = true;              // 6-arg ctor passes progressable true (Gui.java:361), so the bar draws and smooths (TutorialToast.java:72-75,99)
	T.Title = MCPlainText(MCLang(TEXT("tutorial.other_players.title"))); // Component.translatable (Gui.java:354)
	// Message arg: Tutorial.key("otherPlayers") = Component.keybind("key.otherPlayers").withStyle(BOLD) (Gui.java:355,
	// Tutorial.java:105-106): the BOUND key's display text ("P"), not the action name, drawn bold.
	const FString MCDesc = MCLang(TEXT("tutorial.other_players.description")); // translatable(key, arg) fills the %s (Gui.java:355, MCLang.generated.h:8276) = "Press %s to open"
	const FMCKeyMapping* MCMapping = GMCOptions.FindKey(TEXT("key.otherPlayers")); // KeyMapping "key.otherPlayers" (MCOptions.cpp:281, default key.keyboard.p)
	FMCRichText MCMsg;
	int32 MPCut = INDEX_NONE;
	MCDesc.FindChar(TEXT('%'), MPCut); // the "%s" the key text goes into
	if (MPCut != INDEX_NONE)
	{
		FMCTextRun MCDPrefix; MCDPrefix.Text = MCDesc.Left(MPCut); MCMsg.Add(MCDPrefix);           // "Press " before %s
		const FMCRichText MCKeyRuns = MCBoundKeyMessage(MCMapping ? MCMapping->Key : FString(TEXT("key.keyboard.p"))); // MCKeyBindsScreen.cpp:15, KeyMapping.getTranslatedKeyMessage (KeyMapping.java:178-180)
		for (const FMCTextRun& MCRun : MCKeyRuns) { FMCTextRun MCBold = MCRun; MCBold.bBold = true; MCMsg.Add(MCBold); } // .withStyle(BOLD) (Tutorial.java:106)
		FMCTextRun MCSuffix; MCSuffix.Text = MCDesc.Mid(MPCut + 2); MCMsg.Add(MCSuffix);             // " to open" after %s
	}
	else MCMsg = MCPlainText(MCDesc); // no %s: the plain description
	T.Text = MCMsg;
	T.ShownMs = (double)(int32)(8000.0 * GMCOptions.Get(TEXT("notificationDisplayTime"))); // (int)(8000.0 * getNotificationDisplayTimeMultiplier()) (Gui.java:362); Tutorial reads ShownMs unmultiplied (MCShownMs, MCToasts.cpp:20-21)
	Add(T); // toastManager.addToast (Gui.java:364)
	SocialToastLive = true;  // gui.socialInteractionsToast = ... (Gui.java:356)
	SocialToastAdded = true; // the one-time add (Minecraft.java:1957-1959)
}

// Gui.java:393-396 keyOtherPlayers: hide() sets visibility HIDE (TutorialToast.java:113-115) and the field is nulled.
void FMCToasts::HideSocialInteractionsToast()
{
	for (FInstance& I : VisibleToasts)
		if (I.Toast.Kind == FMCToast::EKind::Tutorial && I.Toast.FrameType == 5) I.bWantedShow = false; // getWantedVisibility() = HIDE (TutorialToast.java:59-61)
	for (int32 Q = Queued.Num() - 1; Q >= 0; Q--)
		if (Queued[Q].Kind == FMCToast::EKind::Tutorial && Queued[Q].FrameType == 5) Queued.RemoveAt(Q); // a hidden queued toast never shows: promotion sets wanted SHOW (Tick, TutorialToast.java:28)
	SocialToastLive = false; // socialInteractionsToast = null (Gui.java:395)
}

// Tutorial step
// (TutorialToast.java:40-56, ToastManager.java:143-145); the 5-arg ctor leaves timeToDisplayMs = 0 (:54-56),
// so MCToastUpdate takes the progressable branch and the toast stays until the step hides it or advances.
void FMCToasts::AddTutorialToast(int32 Owner, int32 Icon, const FMCRichText& Title, const FMCRichText& Text, bool bProgressable)
{
	FMCToast T;
	T.Kind = FMCToast::EKind::Tutorial;
	T.FrameType = Icon; // Icons ordinal 0-6 (TutorialToast.java:121-128), drawn by MCToastMeasure/MCTutorialIcons
	T.Title = Title;
	T.Text = Text;
	T.ShownMs = 0.0; // timeToDisplayMs = 0 (TutorialToast.java:54-56)
	T.Progressable = bProgressable; // :50
	T.TutorialOwner = Owner;
	Add(T); // addToast (ToastManager.java:143-145)
}

// TutorialToast.updateProgress (:117-119): progress = the value. The instance copies the toast at promotion, so
// both are written; a queued toast carries it into the instance when promoted (Tick).
void FMCToasts::SetTutorialProgress(int32 Owner, float P)
{
	for (FInstance& I : VisibleToasts)
		if (I.Toast.Kind == FMCToast::EKind::Tutorial && I.Toast.TutorialOwner == Owner) { I.Toast.Progress = P; I.Progress = P; return; }
	for (int32 Q = 0; Q < Queued.Num(); Q++)
		if (Queued[Q].Kind == FMCToast::EKind::Tutorial && Queued[Q].TutorialOwner == Owner) { Queued[Q].Progress = P; return; }
}

// TutorialToast.hide (:113-115): wanted visibility HIDE; same shape as HideSocialInteractionsToast (:242-249).
// The step nulls its own toast field (MovementTutorialStepInstance.java:96-106 etc.).
void FMCToasts::HideTutorialToast(int32 Owner)
{
	for (FInstance& I : VisibleToasts)
		if (I.Toast.Kind == FMCToast::EKind::Tutorial && I.Toast.TutorialOwner == Owner) I.bWantedShow = false;
	for (int32 Q = Queued.Num() - 1; Q >= 0; Q--)
		if (Queued[Q].Kind == FMCToast::EKind::Tutorial && Queued[Q].TutorialOwner == Owner) Queued.RemoveAt(Q);
}

// ToastManager.showNowPlayingToast (:147-152): resetToast, then showToast(options)
void FMCToasts::ShowNowPlayingToast()
{
	if (!NowPlayingExists) return; // :148-151, the null check
	NowPlayingAnimStart = -1; NowPlayingFullyAt = -1; NowPlayingVisible = false; NowPlayingPortion = 0.0F; NowPlayingFinished = false; // resetToast, ToastManager.java:215-222
	NowPlayingUpdate = true; NowPlayingMult = GMCOptions.Get(TEXT("notificationDisplayTime")); NowPlayingWanted = true; // showToast, NowPlayingToast.java:64-68
}

// ToastManager.hideNowPlayingToast (:154-158): wantedVisibility = HIDE
void FMCToasts::HideNowPlayingToast()
{
	if (NowPlayingExists) NowPlayingWanted = false; // :155-157
}

// ToastManager.setMusicToastDisplayState (:176-190); state = musicToast option index: 0 never / 1 pause / 2 pause_and_toast (MusicToastDisplayState.java)
void FMCToasts::SetMusicToastDisplayState(int32 State)
{
	if (State == 0) { NowPlayingExists = false; return; } // case NEVER: nowPlayingToast = null, :187-188
	NowPlayingExists = true; // :172,179,182,208
	NowPlayingUpdate = false; NowPlayingWanted = false; // the fresh NowPlayingToast starts with updateToast false (:26) and wantedVisibility HIDE (:29)
	NowPlayingAnimStart = -1; NowPlayingFullyAt = -1; NowPlayingVisible = false; NowPlayingPortion = 0.0F; NowPlayingFinished = false; // resetToast, :215-222
	if (State == 2 && GMCOptions.Get(TEXT("soundCategory_master")) * GMCOptions.Get(TEXT("soundCategory_music")) > 0.0) ShowNowPlayingToast(); // PAUSE_AND_TOAST shows it when :183-185, Options.java:1342-1343
}

int32 FMCToasts::FreeSlotCount() const
{
	int32 N = 0;
	for (bool B : OccupiedSlots) if (!B) N++;
	return N; // 5 - occupiedSlots.cardinality(), ToastManager.java:117-119
}

int32 FMCToasts::FindFreeSlotsIndex(int32 Required) const
{
	if (FreeSlotCount() >= Required)
	{
		int32 Consecutive = 0;
		for (int32 i = 0; i < 5; i++) // first run of Required consecutive free slots
		{
			if (OccupiedSlots[i]) Consecutive = 0;
			else if (++Consecutive == Required) return i + 1 - Consecutive;
		}
	}
	return -1; // ToastManager.java:101-115
}

void FMCToasts::Tick(double NowMs, TArray<FString>& OutSounds)
{
	bool bVisibilitySoundPlayed = false; // MutableBoolean visibilityChangeSoundPlayed, ToastManager.java:40-47
	TArray<FString> PlayedToastSounds;   // playedToastSounds dedup, cleared at the end of every update, ToastManager.java:31,75

	// Update visible toasts, removing finished ones (removeIf, ToastManager.java:41-55): forward scan, so when several toasts
	// change visibility in one tick the first in list order is the one whose sound plays (:44-47)
	for (int32 V = 0; V < VisibleToasts.Num();)
	{
		FInstance& I = VisibleToasts[V];
		bool bPrevShow = I.bVisibleShow;
		if (I.AnimationStartTime == -1) { I.AnimationStartTime = NowMs; I.bVisibleShow = true; } // ToastInstance.update, ToastManager.java:240-243
		if (I.bVisibleShow && NowMs - I.AnimationStartTime <= 600) I.BecameFullyVisibleAt = NowMs; // SLIDE_ANIMATION_DURATION_MS = 600, :193,245-247
		I.FullyVisibleFor = NowMs - I.BecameFullyVisibleAt; // :249
		float P = FMath::Clamp((float)(NowMs - I.AnimationStartTime) / 600.0F, 0.0F, 1.0F); // calculateVisiblePortion, :228-230
		P *= P; // :230
		I.VisiblePortion = I.bVisibleShow ? P : 1.0F - P; // :231-235
		MCToastUpdate(I); // toast.update(manager, fullyVisibleFor), :251
		if (I.bWantedShow != I.bVisibleShow) // :252-256
		{
			I.AnimationStartTime = NowMs - (int32)((1.0F - I.VisiblePortion) * 600.0F); // float->int cast truncates
			I.bVisibleShow = I.bWantedShow;
		}
		bool bWasFinished = I.bFinishedRendering;
		I.bFinishedRendering = !I.bVisibleShow && NowMs - I.AnimationStartTime > 600; // :258-259
		if (I.bFinishedRendering && !bWasFinished) { } // toast.onFinishedRendering() is a no-op by default (Toast.java:52-53), ToastManager.java:260-262
		if (I.bVisibleShow != bPrevShow && !bVisibilitySoundPlayed) // first visibility change of this update plays its sound, :44-47
		{
			bVisibilitySoundPlayed = true;
			OutSounds.Add(I.bVisibleShow ? TEXT("minecraft:ui.toast.in") : TEXT("minecraft:ui.toast.out")); // Visibility sounds, Toast.java:55-57; ids SoundEvents.java:1139-1140
		}
		if (I.bFinishedRendering) // :49-51
		{
			for (int32 S = I.FirstSlotIndex; S < I.FirstSlotIndex + I.OccupiedSlotCount; S++) OccupiedSlots[S] = false;
			VisibleToasts.RemoveAt(V); // removeIf removes during the scan, so the index is not advanced
		}
		else V++;
	}

	// Promote queued toasts into free slots (ToastManager.java:56-73)
	if (!Queued.IsEmpty() && FreeSlotCount() > 0)
	{
		for (int32 Q = 0; Q < Queued.Num();)
		{
			const FMCToast& T = Queued[Q];
			FInstance Probe; // occcupiedSlotCount() needs the toast height; WidthFn is null before the first Draw
			Probe.Toast = T;
			MCToastMeasure(Probe, WidthFn);
			int32 Occ = (int32)((Probe.Height + 31) / 32); // Mth.positiveCeilDiv(height, 32), Toast.java:48-50
			int32 First = FindFreeSlotsIndex(Occ);
			if (First == -1) { Q++; continue; } // :59-62
			FInstance& I = VisibleToasts.AddDefaulted_GetRef();
			I.Toast = T;
			I.FirstSlotIndex = First;
			I.OccupiedSlotCount = Occ;
			MCToastMeasure(I, WidthFn);
			if (T.Kind == FMCToast::EKind::Friend) I.bWantedShow = true; // FriendToast.java:35
			if (T.Kind == FMCToast::EKind::Tutorial) { I.bWantedShow = true; I.Progress = T.Progress; } // TutorialToast's wanted visibility starts SHOW (TutorialToast.java:28,59-61); progress carries over so a queued toast starts at its set value (updateProgress ran before promotion)
			for (int32 S = First; S < First + Occ; S++) OccupiedSlots[S] = true; // occupiedSlots.set, :65
			FString Sound; // toast.getSoundEvent(), :66-69
			if (T.Kind == FMCToast::EKind::Advancement && T.FrameType == 1) Sound = TEXT("minecraft:ui.toast.challenge_complete"); // isChallengeAdvancement, AdvancementToast.java:49-51; id SoundEvents.java:1138
			if (!Sound.IsEmpty() && !PlayedToastSounds.Contains(Sound)) { PlayedToastSounds.Add(Sound); OutSounds.Add(Sound); }
			Queued.RemoveAt(Q); // removeIf true for promoted toasts, :71
		}
	}
	// playedToastSounds.clear() (:75); the now-playing toast is a separate instance, updated every tick (:76-78)
	if (NowPlayingExists)
	{
		if (NowPlayingAnimStart == -1) { NowPlayingAnimStart = NowMs; NowPlayingVisible = true; } // ToastInstance.update, ToastManager.java:240-243
		if (NowPlayingVisible && NowMs - NowPlayingAnimStart <= 600) NowPlayingFullyAt = NowMs; // :245-247
		const double FullyFor = NowMs - NowPlayingFullyAt; // fullyVisibleFor, :249
		float NP = FMath::Clamp((float)(NowMs - NowPlayingAnimStart) / 600.0F, 0.0F, 1.0F); // calculateVisiblePortion, :228-230
		NP *= NP; // :230
		NowPlayingPortion = NowPlayingVisible ? NP : 1.0F - NP; // :231-235
		if (NowPlayingUpdate) // NowPlayingToast.update, :71-76: only while the toast is showing
		{
			NowPlayingWanted = FullyFor < 5000.0 * NowPlayingMult; // wantedVisibility = SHOW or HIDE, VISIBILITY_DURATION = 5000, NowPlayingToast.java:20,73
			MCNowNoteTick(NowMs, !MCSoundLoops::CurrentSong().IsEmpty()); // tickMusicNotes, :74
		}
		if (NowPlayingWanted != NowPlayingVisible) // :252-256
		{
			NowPlayingAnimStart = NowMs - (int32)((1.0F - NowPlayingPortion) * 600.0F); // float->int cast truncates
			NowPlayingVisible = NowPlayingWanted;
		}
		const bool bWasFinished = NowPlayingFinished;
		NowPlayingFinished = !NowPlayingVisible && NowMs - NowPlayingAnimStart > 600; // hasFinishedRendering, :258-259
		if (NowPlayingFinished && !bWasFinished) NowPlayingUpdate = false; // onFinishedRendering, NowPlayingToast.java:84-86
	}
}

void FMCToasts::Draw(FMCGuiList& L, int32 GuiW, double NowMs) const
{
	const TFunction<int32(const FMCRichText&)>& W = L.Width;
	WidthFn = W; // cache for Tick measurements
	// HUD-hidden check and nextStratum belong to the caller's layer (ToastManager.java:83-87); NowMs is unused: rendering reads the state stored by Tick (:265-271)
	for (const FInstance& I : VisibleToasts)
	{
		if (I.bFinishedRendering) continue; // :266
		FInstance& MI = const_cast<FInstance&>(I);
		MCToastMeasure(MI, W); // System/Tutorial sizes and lines depend on the live font
		double X = GuiW - I.Width * I.VisiblePortion;             // Toast.xPos = screenWidth - width() * visiblePortion, Toast.java:32-34
		double Y = I.FirstSlotIndex * I.Height;                   // Toast.yPos = firstSlotIndex * height(), Toast.java:36-38
		double OX0 = L.OX, OY0 = L.OY, S0 = L.Scale;
		L.OX = OX0 + L.Scale * X;                                  // pose().pushMatrix(); pose().translate(xPos, yPos), ToastManager.java:267-268
		L.OY = OY0 + L.Scale * Y;
		switch (I.Toast.Kind)
		{
		case FMCToast::EKind::Advancement:
		{
			L.Sprite(TEXT("toast/advancement"), 0, 0, I.Width, I.Height); // blitSprite(TEXTURED, toast/advancement, 0, 0, width, height), AdvancementToast.java:22,61
			TArray<FMCRichText> Lines = MCToastSplit(I.Toast.Title, 125); // font.split(display.title(), 125), :63
			int32 TitleColor = I.Toast.FrameType == 1 ? -30465 : -256;    // CHALLENGE ? -30465 : -256, :64
			FString TypeName = MCAdvancementTypeName(I.Toast.FrameType);  // display.type().getDisplayName(), :66
			if (Lines.Num() == 1)
			{
				L.String(MCPlainText(TypeName), 30, 7, TitleColor, false); // :66
				L.String(Lines[0], 30, 18, -1, false);                     // :67
			}
			else
			{
				if (I.FullyVisibleFor < 1500) // unlockTextTime = 1500, unlockFadeTime = 300, :69-73
				{
					int32 Alpha = FMath::FloorToInt(FMath::Clamp((float)(1500 - I.FullyVisibleFor) / 300.0F, 0.0F, 1.0F) * 255.0F);
					L.String(MCPlainText(TypeName), 30, 11, Alpha << 24 | (TitleColor & 0xFFFFFF), false); // ARGB.color(alpha, titleColor), ARGB.java:285
				}
				else
				{
					int32 Alpha = FMath::FloorToInt(FMath::Clamp((float)(I.FullyVisibleFor - 1500) / 300.0F, 0.0F, 1.0F) * 252.0F); // :75
					int32 Y2 = (int32)I.Height / 2 - Lines.Num() * 9 / 2; // y = height() / 2 - lines.size() * 9 / 2, int math, :76
					for (const FMCRichText& Line : Lines)
					{
						L.String(Line, 30, Y2, Alpha << 24 | 0xFFFFFF, false); // ARGB.white(alpha), ARGB.java:297, :78-81
						Y2 += 9;
					}
				}
			}
			L.Item(I.Toast.ItemId, 8, 8); // graphics.fakeItem(iconItem, 8, 8), AdvancementToast.java:85
			break;
		}
		case FMCToast::EKind::Recipe:
		{
			L.Sprite(TEXT("toast/recipe"), 0, 0, I.Width, I.Height); // blitSprite(toast/recipe, 0, 0, width, height), RecipeToast.java:16,56
			L.String(MCPlainText(MCLang(TEXT("recipe.toast.title"))), 30, 7, -11534256, false);    // TITLE_TEXT, RecipeToast.java:18,57
			L.String(MCPlainText(MCLang(TEXT("recipe.toast.description"))), 30, 18, -16777216, false); // DESCRIPTION_TEXT, :19,58
			int32 MCCatItem = 0, MCUnlockItem = 0; // recipeItems.get(displayedRecipeIndex), :59 (Java would throw when empty; we draw nothing)
			if (I.Toast.RecipeItems.IsValidIndex(I.DisplayedRecipeIndex)) { MCCatItem = I.Toast.RecipeItems[I.DisplayedRecipeIndex].Key; MCUnlockItem = I.Toast.RecipeItems[I.DisplayedRecipeIndex].Value; }
			L.Scale = S0 * 0.6;                     // pose().scale(0.6F, 0.6F), :60-61
			L.Item(MCCatItem, 3, 3);                // fakeItem(items.categoryItem(), 3, 3), :62
			L.Scale = S0;                           // pose().popMatrix(), :63
			L.Item(MCUnlockItem, 8, 8);             // fakeItem(items.unlockedItem(), 8, 8), :64
			break;
		}
		case FMCToast::EKind::System:
			L.Sprite(TEXT("toast/system"), 0, 0, I.Width, I.Height); // blitSprite(toast/system, 0, 0, width, height), SystemToast.java:18,80
			if (I.MessageLines.IsEmpty())
			{
				MCToastDrawLines(L, I.TitleLines, 12, -256); // extractTextLines(titleLines, 12, -256), :81-82
			}
			else
			{
				MCToastDrawLines(L, I.TitleLines, 7, -256); // :84
				MCToastDrawLines(L, I.MessageLines, 7 + I.TitleLines.Num() * 12, -1); // :85
			}
			break;
		case FMCToast::EKind::Friend: // FriendToast.extractRenderState (:71-90)
		{
			L.Sprite(TEXT("friends/toast_background"), 0, 0, I.Width, I.Height);
			const bool bFace = I.Toast.FaceId.IsValid(); const int32 Left = bFace ? 30 : 7, Top = 7 + (FMath::Max(I.Lines.Num(), 2) * 11 - I.Lines.Num() * 11) / 2;
			if (bFace) { const FString Id = I.Toast.FaceId.ToString(); L.Texture(TEXT("head:") + Id, 6, 6, 8, 8, 20, 20, 64, 64); L.Texture(TEXT("hat:") + Id, 6, 6, 40, 8, 20, 20, 64, 64); } // PlayerFaceExtractor, size 20
			for (int32 i = 0; i < I.Lines.Num(); i++) L.String(I.Lines[i], Left, Top + i * 11, -1, false);
			break;
		}
		case FMCToast::EKind::Tutorial:
		{
			int32 Height = (int32)I.Height;
			L.Sprite(TEXT("toast/tutorial"), 0, 0, I.Width, Height); // blitSprite(toast/tutorial, 0, 0, width, height), TutorialToast.java:16,88-90
			int32 Icon = FMath::Clamp(I.Toast.FrameType, 0, 6);
			L.Sprite(MCTutorialIcons[Icon], 6, 6, 20, 20); // icon.extractRenderState(graphics, 6, 6) blits 20x20, :91,136-138
			int32 TextHeight = I.Lines.Num() * 11;
			int32 TextTop = 7 + (FMath::Max(I.Lines.Num(), 2) * 11 - TextHeight) / 2; // textTop = 7 + (contentHeight - textHeight) / 2, int math, :92-93
			for (int32 i = 0; i < I.Lines.Num(); i++) L.String(I.Lines[i], 30, TextTop + i * 11, -16777216, false); // TEXT_LEFT = 30, LINE_SPACING = 11, :23-24,95-97
			if (I.Toast.Progressable) // the bar is gated on `progressable` (TutorialToast.java:99); timed toasts (social) are also progressable (Gui.java:361)
			{
				int32 PBY = Height - 4; // PROGRESS_BAR_MARGIN_BOTTOM = 4, :20,100
				L.Fill(3, PBY, 157, PBY + 1, -1); // fill(3, y, 3 + PROGRESS_BAR_WIDTH(154), y + 1, -1), :17-19,101
				int32 Col = I.Progress >= I.SmoothedProgress ? -16755456 : -11206656; // :102-107
				L.Fill(3, PBY, (int32)(3.0F + 154.0F * (float)I.SmoothedProgress), PBY + 1, Col); // :109
			}
			break;
		}
		}
		L.OX = OX0; // pose().popMatrix(), ToastManager.java:270
		L.OY = OY0;
		L.Scale = S0;
	}

	// The now-playing toast (ToastManager.java:93-97): musicToast renders it (PAUSE_AND_TOAST), the instance exists, and the screen is not the pause screen
	if (NowPlayingExists && !NowPlayingFinished && GMCOptions.Get(TEXT("musicToast")) == 2.0 && GMCGameScreens.Kind != FMCGameScreens::EKind::Pause)
	{
		DrawNowPlaying(L, false);
	}
}

void FMCToasts::DrawNowPlaying(FMCGuiList& L, bool bPauseScreen) const
{
	{
		const FString Song = MCSoundLoops::CurrentSong(); // getCurrentSongName (NowPlayingToast.java:36,45-47)
		if (!Song.IsEmpty())
		{
			if (bPauseScreen) MCNowNoteTick(FPlatformTime::Seconds() * 1000.0, true); // tickMusicNotes
			const FMCRichText Text = MCPlainText(MCLang(*Song)); // MCLang takes const TCHAR*, Song is the FString key (:60-62) // Component.translatable(currentSongKey.replace("/", ".")), NowPlayingToast.java:60-62; song keys are already dotted
			const int32 Width = 30 + MCGui_Width(Text) + 7;     // width() = 30 + font.width(text) + 7 (PADDING, MUSIC_NOTES_SPACE), NowPlayingToast.java:16,19,93-95
			double OX0 = L.OX, OY0 = L.OY;
			L.OX = OX0 + L.Scale * (bPauseScreen ? 0.0 : Width * (double)NowPlayingPortion - Width); // xPos = width * visiblePortion - width (:103-105)
			L.OY = OY0;                                                        // yPos = 0.0F (:108-110)
			L.Sprite(TEXT("toast/now_playing"), 0, 0, Width, 30);              // blitSprite(TEXTURED, NOW_PLAYING_BACKGROUND_SPRITE, 0, 0, getWidth, HEIGHT), :38; HEIGHT = 30, :18
			L.Sprite(TEXT("icon/music_notes"), 7, 7, 16, 16, MCNoteColor);     // blitSprite(MUSIC_NOTES_SPRITE, 7, 7, 16, 16, musicNoteColor), :39-40; size 16, :17
			L.String(Text, 30, 11, -2894893, true);                            // text at (30, 15 - 9 / 2), TEXT_COLOR, shadow default true (:21,41, GuiGraphicsExtractor.java:295-297)
			L.OX = OX0; // pose().popMatrix(), ToastManager.java:270
			L.OY = OY0;
		}
	}
}