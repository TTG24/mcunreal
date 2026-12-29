// The page after the player has died: how, with how many points, and whether to go on or to leave.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gui/MCGuiOps.h"
#include "InputCoreTypes.h"
#include "MCDeathScreen.generated.h"

class UMCConnection;
extern bool GMCShowDeathScreen, GMCDeathOpen, GMCDeathHardcore; // Show: a game rule can bring the player back at once
extern int32 GMCDeathDelayTicker, GMCDeathScore, GMCRespawnPackets, GMCAddEntityCount; // the last two are counted by the connection
extern UMCConnection* GMCDeathConnection; extern FMCRichText GMCDeathCause;

UCLASS()
class UMCDeathScreenWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* C) { GMCDeathConnection = C; } bool HandleDeathClick(int32 X, int32 Y); void HandleDeathKey(const FKey& Key, bool bShift); // X, Y: in pixels of the menus
protected:
	virtual void NativeTick(const FGeometry& G, float Seconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
};
