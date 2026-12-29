// MCScreenWidget.h: draws the open container page (MCScreen.h) over the game.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "MCScreenWidget.generated.h"

class UMCConnection;

UCLASS()
class UMCScreenWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* InConnection) { Connection = InConnection; }
protected:
	virtual void NativeTick(const FGeometry& Geometry, float Seconds) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;
	virtual FCursorReply NativeOnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) override;
private:
	TWeakObjectPtr<UMCConnection> Connection;
};
