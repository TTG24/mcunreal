// The in-game HUD's place in Unreal: ticks GMCHud 20 times a second and paints what it draws (Gui/MCHud.h, Gui/MCGuiDraw.h).
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gui/MCGuiOps.h" // Q455: EMCCursor / GMCursorApplied / MCGui_CursorShape for the cursor answer
#include "MCHudWidget.generated.h"

class UMCConnection;

UCLASS()
class UMCHudWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetConnection(UMCConnection* InConnection) { Connection = InConnection; }

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FCursorReply NativeOnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override; // Q455

private:
	TWeakObjectPtr<UMCConnection> Connection;
	float FrameTicks = 0.0f; // game ticks in the last frame
};

// What lies above the open screen: the toasts, then the debug overlay (Gui.java:220-244).
UCLASS()
class UMCHudTopWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetConnection(UMCConnection* InConnection) { Connection = InConnection; }

protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

private:
	TWeakObjectPtr<UMCConnection> Connection;
};
