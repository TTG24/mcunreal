// MCSubtitles.h — Q35: sound subtitles. Port of c264/net/minecraft/client/gui/components/SubtitleOverlay.java.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCSubtitles
{
	struct FPlayedAt // SubtitleOverlay.java:125-126 record SoundPlayedAt(Vec3 location, long time)
	{
		FVector Location = FVector::ZeroVector;
		double Time = 0; // Util.getMillis() in Java
	};

	struct FSubtitle // SubtitleOverlay.java:128-197
	{
		FMCRichText Text;               // :129
		float Range = 0;                // :130
		TArray<FPlayedAt> PlayedAt;     // :131
		bool bLooping = false;          // :132 sound.isLooping() (:121)

		int32 GetBrightness(const FPlayedAt& Closest, double NowMs, double DisplayTimeMultiplier) const; // :141-151
		const FPlayedAt* GetBestSubtitleCandidate(const FVector& Position) const; // :157-169 @Nullable
		void Refresh(const FVector& Location, double NowMs); // :171-174
		bool IsAudibleFrom(const FVector& Camera) const;     // :176-187
		void PurgeOldInstances(double MaxAge, double NowMs); // :189-192
		bool IsStillActive() const { return !PlayedAt.IsEmpty(); } // :194-196
	};

	// onPlaySound (SubtitleOverlay.java:109-123). bLooping = sound.isLooping() (:121), only used for brightness (:142).
	void Play(const FMCRichText& Text, const FVector& Pos, float Range, double NowMs, bool bLooping = false);
	// extractRenderState (SubtitleOverlay.java:33-106). Right vector = Forward.CrossProduct(Up) (ListenerTransform.java:8-10).
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs, const FVector& Listener, const FVector& Forward, const FVector& Up);
	void Reset() { Subtitles.Empty(); } // subtitles list (:24)

	TArray<FSubtitle> Subtitles; // :24
};