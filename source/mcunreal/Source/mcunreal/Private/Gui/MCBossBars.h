// MCBossBars.h — Q08: boss bars.
// Port of c264/net/minecraft/client/gui/components/BossHealthOverlay.java + LerpingBossEvent.java,
// wire codec from m264/net/minecraft/network/protocol/game/ClientboundBossEventPacket.java,
// event fields from m264/net/minecraft/world/BossEvent.java.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Gui/MCGuiOps.h"
#include "Net/MCBuffer.h"

// LerpingBossEvent extends BossEvent (LerpingBossEvent.java:11); fields per BossEvent.java:10-17.
struct FMCBossEvent
{
	FGuid Id;                    // BossEvent.java:10 UUID
	FMCRichText Name;            // BossEvent.java:11 Component (converted from the wire NBT tag by the caller)
	float BaseProgress = 1.0f;   // BossEvent.java:12 progress, constructor starts at 1.0F (:24)
	float TargetPercent = 1.0f;  // LerpingBossEvent.java:13 targetPercent
	double SetTime = 0;          // LerpingBossEvent.java:14 setTime = Util.getMillis() (:29); NowMs plays that role
	int32 Color = 0;             // BossBarColor ordinal, BossEvent.java:90-97 (PINK..WHITE, 7 values)
	int32 Overlay = 0;           // BossBarOverlay ordinal, BossEvent.java:122-127 (PROGRESS..NOTCHED_20, 5 values)
	bool bDarkenScreen = false;  // BossEvent.java:15
	bool bPlayBossMusic = false; // BossEvent.java:16
	bool bCreateWorldFog = false;// BossEvent.java:17

	// LerpingBossEvent.getProgress (:41-45): lerpPercent = clamp((float)(now-setTime)/100, 0, 1); Mth.lerp(lp, progress, target).
	float GetProgress(double NowMs) const
	{
		const float LP = FMath::Clamp<float>((float)(NowMs - SetTime) / 100.0f, 0.0f, 1.0f); // :43, LERP_MILLISECONDS=100 (:12)
		return BaseProgress + LP * (TargetPercent - BaseProgress); // Mth.lerp = p0 + a*(p1-p0), Mth.java:540-542
	}

	// LerpingBossEvent.setProgress (:35-39): progress = getProgress(); targetPercent = progress; setTime = now.
	void SetProgress(float P, double NowMs)
	{
		BaseProgress = GetProgress(NowMs);
		TargetPercent = P;
		SetTime = NowMs;
	}
};

struct FMCBossBars
{
	TArray<FMCBossEvent> Events; // BossHealthOverlay.java:54 LinkedHashMap<UUID, LerpingBossEvent>: insertion order kept, so TArray

	// ClientboundBossEventPacket ctor (:43-47): readUUID + readEnum(OperationType); Text turns the Component NBT tag into FMCRichText.
	void Read(FMCReader& R, double NowMs, TFunctionRef<FMCRichText(const FNbtTag&)> Text);
	void Reset() { Events.Empty(); } // BossHealthOverlay.reset (:155-157) events.clear()
	void Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs) const; // extractRenderState (:60-86)
	bool DarkenScreen() const; // shouldDarkenScreen (:171-181): any event darkens
	bool WorldFog() const;     // shouldCreateWorldFog (:183-193): any event creates fog
	bool Music() const;        // shouldPlayMusic (:159-169): any event plays music

	FMCBossEvent* Find(const FGuid& Id) { for (FMCBossEvent& E : Events) if (E.Id == Id) return &E; return nullptr; } // events.get(id)
};