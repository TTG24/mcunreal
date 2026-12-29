#pragma once
#include "CoreMinimal.h"

class UMaterialInterface;

// Q307 item 2: ClientboundPostEffectsPacket (play 0x54, cfg 0x0A) — the server-sent active post
// effect list, the LocalPlayer.postEffects counterpart.
namespace MCPostEffects
{
	void SetActive(const TArray<FString>& InIds); // LocalPlayer.setActivePostEffects (LocalPlayer.java:1292-1295): clear + addAll
	const TArray<FString>& GetActive();           // LocalPlayer.getActivePostEffects (LocalPlayer.java:1297-1299)

	// Q317: the one runtime post process material for the spectated mob views (creeper / spider / invert);
	// "Effect" scalar 0 = creeper, 1 = spider, 2 = invert. Null outside editor builds, like MCBlockFx's portal.
	UMaterialInterface* GetSpectatorMaterial();
}