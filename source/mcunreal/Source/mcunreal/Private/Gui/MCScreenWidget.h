// MCScreenWidget.h — P5INV: container screens (survival inventory + chest) as raw Slate,
// mirroring the UMCHudWidget pattern (same atlas/brush/SS paint math, MCHudWidget.cpp:235-304).
//
// Paint order per frame (GMCScr.Kind != MC_SCR_CLOSED):
//   1. full-screen darkening overlay (task-required; vanilla 26.4 screens do NOT dim —
//      documented approximation)
//   2. centered background sprite: inventory.png(0,0) 176x166 (InventoryScreen.java:73-79)
//      or generic_54.png top 176x(rows*18+17) @ (0,0) + bottom 176x96 @ (0,126)
//      (ContainerScreen.java:16,:25-26); centered leftPos=(GuiW-176)/2, topPos=(GuiH-imgH)/2
//      (AbstractContainerScreen.java:92,:118-119)
//   3. inventory player-preview region (Left+26, Top+8) 49x70 stretched silhouette
//      (InventoryScreen.java:76-78; vanilla draws the player model — flat rect approximation)
//   4. empty armor/offhand slot icons 16x16 (SlotWidget.java:70-77)
//   5. hover highlight back 24x24 at (slotX-4, slotY-4) (AbstractContainerScreen.java:100-106)
//   6. slot items 16x16 + counts + durability bars (SlotWidget.java:47,:70-77; same item
//      decoration path as the HUD hotbar, MCHudWidget.cpp:532-579)
//   7. hover highlight front overlay (same sprite, drawn over items)
//   8. title text (ContainerScreen title from OPEN_SCREEN 0x3D; Approximation: first
//      Component string, drawn at topPos-8 like AbstractContainerScreen.renderTitle)
//   9. carried stack at cursor (mouseX-8, mouseY-8) (AbstractContainerScreen.java:233-234)
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Gui/MCGuiOps.h" // Q455: EMCCursor / GMCursorApplied / MCGui_CursorShape for the cursor answer
#include "MCScreenWidget.generated.h"

class UMCConnection;
class UTexture2D;

UCLASS()
class UMCScreenWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetConnection(UMCConnection* InConnection);

protected:
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry,
		const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements,
		int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FCursorReply NativeOnCursorQuery(const FGeometry& InGeometry, const FPointerEvent& InPointerEvent) override; // Q455

private:
	void EnsureContainerAtlas();
	void EnsureFontAtlas();
	void EnsureItemAtlas();
	void EnsureCont2Atlas(); // CONT2: mccont2.png (furnace/crafting/brewing sprites)
	void EnsureCont3Atlas(); // CONT3: mccont3.png (CONT2-task screen sprites)

	UPROPERTY()
	TObjectPtr<UTexture2D> ContainerAtlasTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> Cont2AtlasTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> Cont3AtlasTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> FontAtlasTexture = nullptr;

	UPROPERTY()
	TObjectPtr<UTexture2D> ItemAtlasTexture = nullptr;

	TWeakObjectPtr<UMCConnection> Connection;

	mutable int32 LastLoggedScale = -1;
};