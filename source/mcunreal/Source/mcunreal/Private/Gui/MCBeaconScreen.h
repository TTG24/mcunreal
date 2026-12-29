// MCBeaconScreen.h — port of CL/gui/screens/inventory/BeaconScreen.java: the beacon container screen
// (image 230x219, BeaconScreen.java:46) as FMCGuiList ops plus the button hit/click state machine.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCBeaconScreen
{
	int32 Levels = 0; // beaconData.get(0) (BeaconMenu.java:124-126): current levels; gates the power buttons (BeaconScreen.java:220).
	int32 Primary = -1, Secondary = -1; // client selection (BeaconScreen.java:42-43): MobEffect registry ids, -1 = null Holder.
	int32 ServerPrimary = -1, ServerSecondary = -1; // what ServerboundSetBeaconPacket carries on confirm (BeaconScreen.java:160-165),
	// same -1 = none convention; wire encoding is BeaconMenu.encodeEffect (BeaconMenu.java:128-130): null -> 0, else registry id + 1.
	bool bHasPayment = false; // menu.hasPayment() = !beacon.getItem(0).isEmpty() (BeaconMenu.java:163-165).

	void Draw(FMCGuiList& L, int32 Left, int32 Top, int32 MouseX, int32 MouseY, TFunctionRef<FString(const FString& Key)> Translate, TFunctionRef<int32(const FString& Name)> ItemId) const;
	enum class EHit { None, Primary, Secondary, Upgrade, Confirm, Cancel };
	EHit Hit(int32 Left, int32 Top, double MouseX, double MouseY, int32& OutEffect) const;
	void Click(EHit H, int32 Effect);
	bool CanConfirm() const;
};