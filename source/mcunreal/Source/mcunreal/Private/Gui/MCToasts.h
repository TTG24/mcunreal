// The small notices that slide in at the top right, and the name of the music at the top left.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

namespace MCToastId { enum { NarratorToggle = 0, WorldBackup = 1, PackLoadFailure = 2, WorldAccessFailure = 3, PackCopyFailure = 4, FileDropFailure = 5, PeriodicNotification = 6, LowDiskSpace = 7, ChunkLoadFailure = 8, ChunkSaveFailure = 9, UnsecureServerWarning = 10, FriendSystemNotification = 11 }; } // notices of the same number replace each other
struct FMCToast
{
	enum class EKind : uint8 { Advancement, Recipe, System, Tutorial, Friend }; EKind Kind = EKind::System; FMCRichText Title, Text; int32 ItemId = 0, FrameType = 0, TutorialOwner = 0, TokenId = -1; TArray<TPair<int32, int32>> RecipeItems; double ShownMs = -1; bool Progressable = false; float Progress = 0; FGuid FaceId; // FrameType: the kind of an advancement, or the picture of a hint; RecipeItems: where it is made, and what; ShownMs: -1 the usual time
};
struct FMCToastSlide // comes in, stays, goes out
{
	static constexpr double Takes = 600; double Since = -1, FullSince = -1, Full = 0; float Out = 0; bool bIn = false, bWanted = true, bGone = false; void Step(double NowMs); bool Turn(double NowMs); // Out: 0 hidden to 1; Full: how long it has been all there; Turn: follows bWanted, true when it starts to go the other way
};
struct FMCToasts
{
	bool SocialToastLive = false, SocialToastAdded = false; void Add(const FMCToast& T) { Queued.Add(T); } void AddOrUpdateRecipeToast(int32 StationItem, int32 UnlockedItem); void AddSystemToast(int32 TokenId, const FMCRichText& Title, const FMCRichText& Text, double ShownMs); void ForceHideSystemToast(int32 TokenId);
	void AddSocialInteractionsToast(); void HideSocialInteractionsToast(); void AddTutorialToast(int32 Owner, int32 Icon, const FMCRichText& Title, const FMCRichText& Text, bool bProgressable); void SetTutorialProgress(int32 Owner, float P); void HideTutorialToast(int32 Owner);
	void Tick(double NowMs, TArray<FString>& OutSounds); void Draw(FMCGuiList& L, int32 GuiW, double NowMs) const; void Reset(); void DrawNowPlaying(FMCGuiList& L, bool bPauseScreen) const; void ShowNowPlayingToast(); void HideNowPlayingToast() { Music.bWanted = false; } void SetMusicToastDisplayState(int32 State); // State: 0 never, 1 in the menu, 2 always
private:
	static constexpr int32 Places = 5; struct FShown { FMCToast Of; FMCToastSlide Slide; int32 Place = 0, Takes = 1, W = 160, H = 32; bool bNew = false; double Changed = 0, Bar = 0; TArray<FMCRichText> Head, Body; void Measure(); void Judge(); }; // bNew: it was changed while it is there; Bar: how full it is drawn
	TArray<FShown> Shown; TArray<FMCToast> Queued; bool bMusic = false, bMusicOn = false; double MusicTimes = 1; FMCToastSlide Music; void DrawOne(FMCGuiList& L, const FShown& I) const; void Each(FMCToast::EKind Kind, TFunctionRef<void(FMCToast&, FShown*)> F); int32 FreePlace(int32 Needs) const;
};
