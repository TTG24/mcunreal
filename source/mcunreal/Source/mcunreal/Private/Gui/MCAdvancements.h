// MCAdvancements.h — Q41: advancement data.
// Store: m264/net/minecraft/advancements/{Advancement,DisplayInfo,AdvancementProgress,CriterionProgress,AdvancementRequirements,AdvancementHolder,AdvancementType}.java,
// wire: m264/net/minecraft/network/protocol/game/ClientboundUpdateAdvancementsPacket.java,
// handler: c264/net/minecraft/client/multiplayer/ClientAdvancements.java:38-81.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

struct FMCAdvancements
{
	struct FEntry
	{
		FString Id;                  // AdvancementHolder.java:11 id; Identifier is one Utf "namespace:path" (Identifier.java:20)
		FString Parent;              // Advancement.java:28 Optional<Identifier>, "" = absent (optional at :54)
		bool bDisplay = false;       // Advancement.java:29 Optional<DisplayInfo> present (:56)
		FMCRichText Title;           // DisplayInfo.java:41 title Component (named NBT tag, TRUSTED_STREAM_CODEC)
		FMCRichText Description;     // DisplayInfo.java:42 description Component
		int32 IconItem = 0;          // DisplayInfo.java:43 icon ItemStackTemplate via ReadIcon; -1 = item registry id unresolvable
		FString Background;          // DisplayInfo.java:59 background Identifier, "" when flags&1 clear (DisplayInfo.java:68)
		int32 Type = 0;              // DisplayInfo.java:44 AdvancementType id: 0 task, 1 challenge, 2 goal (AdvancementType.java:14-16); out of range -> TASK (ByteBufCodecs.java:653-655 ZERO strategy)
		bool bToast = false;         // DisplayInfo.java:69 showToast = (flags & 2) != 0
		bool bHidden = false;        // DisplayInfo.java:70 hidden = (flags & 4) != 0; announceToChat is always false on the wire (:71)
		float X = 0, Y = 0;          // ClientboundUpdateAdvancementsPacket.java:52-55 PositionedAdvancement x, y
		TArray<TArray<FString>> Requirements; // AdvancementRequirements.java:15 list of criterion-name sets (wire :20-23)
		TMap<FString, int64> Done;   // criterion name -> obtained epoch millis; 0 = not done (null obtained, CriterionProgress.java:14,23-25)
	};

	TMap<FString, FEntry> All;    // ClientAdvancements.java:28 tree contents, keyed by advancement id
	TArray<FString> NewToasts;    // ClientAdvancements.java:68-71 ids toasted by the last Read

	bool Read(FMCReader& R, TFunctionRef<FMCRichText(const FNbtTag&)> Text, TFunctionRef<bool(FMCReader&, int32& ItemId)> ReadIcon);
	bool IsDone(const FEntry& E) const;   // AdvancementRequirements.test (AdvancementRequirements.java:38-50)
	float Percent(const FEntry& E) const; // AdvancementProgress.getPercent (AdvancementProgress.java:118-126)
	void Reset() { All.Reset(); NewToasts.Reset(); } // ClientAdvancements.java:39-45 shouldReset: tree.clear + progress.clear
};