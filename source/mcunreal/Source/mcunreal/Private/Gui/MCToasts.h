// Top-right toasts: ToastManager slots + slide timing (ToastManager.java, Toast.java) and AdvancementToast, RecipeToast, SystemToast, TutorialToast, FriendToast (26.4 source).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

// SystemToast.SystemToastId declaration order (SystemToast.java:196-207): the token getToast matches on (ToastManager.java:121-135)
namespace MCToastId
{
	enum { NarratorToggle = 0, WorldBackup = 1, PackLoadFailure = 2, WorldAccessFailure = 3, PackCopyFailure = 4, FileDropFailure = 5, PeriodicNotification = 6, LowDiskSpace = 7, ChunkLoadFailure = 8, ChunkSaveFailure = 9, UnsecureServerWarning = 10, FriendSystemNotification = 11 };
}

struct FMCToast
{
	enum class EKind : uint8 { Advancement, Recipe, System, Tutorial, Friend };
	EKind Kind = EKind::System;
	FMCRichText Title, Text; // Advancement: Title = title (split at 125); System: title/message (split at 200); Tutorial: title/message (split at 126, title colored -11534256); Recipe: unused (fixed strings)
	int32 ItemId = 0, ItemId2 = 0; // Advancement: icon; Recipe: unused (RecipeItems carries the pair); Tutorial: icon ordinal 0-6 (TutorialToast.Icons)
	int32 FrameType = 0; // Advancement: AdvancementType id, 0 task / 1 challenge / 2 goal (AdvancementType.java:14-16)
	TArray<TPair<int32, int32>> RecipeItems; // Recipe kind only: (craftingStation, unlockedItem) entries cycled by DisplayedRecipeIndex (RecipeToast.java:20,85)
	double ShownMs = -1; // Display time ms; -1 = kind default: 5000 Advancement/Recipe/System (AdvancementToast.java:23, RecipeToast.java:17, SystemToast.java:214-216), 0 Tutorial (TutorialToast.java:54-56)
	bool Progressable = false; // TutorialToast.progressable (:32,50): gates the bar (:99) and the update smoothing branch (:72-75); the social toast passes true (Gui.java:361)
	float Progress = 0.0F;     // TutorialToast.progress (:31), set by updateProgress (:117-119); carried into the instance at promotion
	int32 TutorialOwner = 0;   // tutorial step owning this toast (MCTutorial.h owner ids 1-6); the social toast is 0, matched by FrameType 5 (Gui.java:356)
	FGuid FaceId;              // Friend kind: the player whose face is drawn (FriendToast.skinProfile), invalid = none; Title is the message
	int32 TokenId = -1;        // System kind: MCToastId ordinal (SystemToast.getToken, SystemToast.java:113-115); -1 = no token like Toast.NO_TOKEN (Toast.java:14,28-29) for the other kinds
};

struct FMCToasts
{
	void Add(const FMCToast&);
	void AddOrUpdateRecipeToast(int32 StationItem, int32 UnlockedItem); // RecipeToast.addOrUpdate (RecipeToast.java:72-83): one singleton toast cycles its entries, addItem restarts its timer (:36-39,67-70)
	void ForceHideSystemToast(int32 TokenId); // SystemToast.forceHide (SystemToast.java:57-59, :130-135): it slides out with the text it has
	void AddSystemToast(int32 TokenId, const FMCRichText& Title, const FMCRichText& Text, double ShownMs); // SystemToast.addOrUpdate (SystemToast.java:121-128): TokenId = MCToastId ordinal, ShownMs = SystemToastId displayTime (-1 = the 5000 default, :214-216)
	void Tick(double NowMs, TArray<FString>& OutSounds);
	void Draw(FMCGuiList& L, int32 GuiW, double NowMs) const;
	void Reset();
	bool SocialToastLive = false;     // Gui.socialInteractionsToast != null (Gui.java:82,356): added, not yet hidden or nulled
	bool SocialToastAdded = false;    // Gui.addSocialInteractionsToast ran once (Gui.java:353-365; Java guards it with options.joinedFirstServer, Minecraft.java:1957-1959)
	void AddSocialInteractionsToast();  // Gui.addSocialInteractionsToast (Gui.java:353-365)
	void HideSocialInteractionsToast(); // Gui.java:393-396: socialInteractionsToast.hide() then null
	void AddTutorialToast(int32 Owner, int32 Icon, const FMCRichText& Title, const FMCRichText& Text, bool bProgressable); // TutorialToast.java:54-56, ToastManager.java:143-145
	void SetTutorialProgress(int32 Owner, float P); // TutorialToast.updateProgress (:117-119)
	void HideTutorialToast(int32 Owner); // TutorialToast.hide (:113-115) + the step field nulled by the caller
	// Q279 NowPlayingToast: the toastManager's separate instance (ToastManager.java:32), slot 0, yPos 0 (NowPlayingToast.java:108-110)
	bool NowPlayingExists = false;      // setMusicToastDisplayState: never = null, pause/pause_and_toast create it (ToastManager.java:176-189)
	bool NowPlayingUpdate = false;      // updateToast, set by showToast (NowPlayingToast.java:26,64-68)
	bool NowPlayingWanted = false;      // wantedVisibility starts HIDE (NowPlayingToast.java:29)
	bool NowPlayingVisible = false;     // ToastInstance visibility starts HIDE (ToastManager.java:218)
	bool NowPlayingFinished = false;    // hasFinishedRendering (ToastManager.java:221)
	double NowPlayingAnimStart = -1, NowPlayingFullyAt = -1; // -1 sentinels, resetToast (ToastManager.java:215-222)
	float NowPlayingPortion = 0.0F;     // visiblePortion (ToastManager.java:220)
	double NowPlayingMult = 1.0;        // notificationDisplayTime multiplier captured at showToast (NowPlayingToast.java:66)
	void DrawNowPlaying(FMCGuiList& L, bool bPauseScreen) const; // NowPlayingToast.extractToast (:35-44) at the current pose; bPauseScreen: PauseScreen.tick and extractRenderState (:205-218), notes included
	void ShowNowPlayingToast();         // resetToast + showToast (ToastManager.java:147-152)
	void HideNowPlayingToast();         // wantedVisibility = HIDE (ToastManager.java:154-158)
	void SetMusicToastDisplayState(int32 State); // MusicToastDisplayState ordinal 0 never / 1 pause / 2 pause_and_toast (ToastManager.java:176-190)

	struct FInstance // ToastManager.ToastInstance (ToastManager.java:192-273) plus per-toast state
	{
		FMCToast Toast;
		int32 FirstSlotIndex = 0, OccupiedSlotCount = 1;
		double AnimationStartTime = -1, BecameFullyVisibleAt = -1; // -1 sentinels, resetToast (ToastManager.java:215-222)
		bool bVisibleShow = false;  // instance Visibility starts HIDE (ToastManager.java:218); Tutorial's wanted starts SHOW (TutorialToast.java:28)
		bool bWantedShow = false;
		double FullyVisibleFor = 0;
		float VisiblePortion = 0;
		bool bFinishedRendering = false;
		bool bChanged = false;      // RecipeToast.java:22, SystemToast.java:27
		double LastChanged = 0;
		int32 DisplayedRecipeIndex = 0; // RecipeToast.java:24
		double Progress = 0, SmoothedProgress = 0, LastSmoothingTime = 0; // TutorialToast.java:29-31
		double Width = 160, Height = 32; // Toast.width()/height() defaults (Toast.java:40-46); System/Tutorial recompute
		TArray<FMCRichText> TitleLines, MessageLines, Lines; // SystemToast.java:24-25, TutorialToast.java:27
	};

private:
	int32 FreeSlotCount() const; // 5 - occupiedSlots.cardinality(), ToastManager.java:117-119
	int32 FindFreeSlotsIndex(int32 Required) const; // ToastManager.java:101-115

	mutable TArray<FInstance> VisibleToasts; // List<ToastInstance<?>>, ToastManager.java:28
	TArray<FMCToast> Queued;                 // Deque<Toast> queued, ToastManager.java:30
	bool OccupiedSlots[5] = { false, false, false, false, false }; // BitSet(5), ToastManager.java:29
	mutable TFunction<int32(const FMCRichText&)> WidthFn; // FMCGuiList::Width cached by Draw; used by Tick to measure System/Tutorial text before the first draw
};