// What the F3 keys do besides the text: choosing the game mode, copying what one looks at as a command, crashing on purpose.
#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InputCoreTypes.h"
#include "MCDebugKeys.generated.h"

class UMCConnection;
class AMCUnrealPlayerController;

struct FMCModeWheel // F3 and F4: creative, survival, adventure, spectator
{
	bool bOpen = false; int32 At = 0; void Open(int32 Now, int32 Before); void Next() { At = (At + 1) % 4; bAimed = false; } void Take(UMCConnection* Conn, int32 Now); // Take: when F3 is let go
	bool bAimed = false; FIntPoint Aim; // where the mouse was when it opened: it chooses only once it moves
};
extern FMCModeWheel GMCGameModeSwitcher;
extern bool GMCDebugUsedAsModifier; // F3 did something else, so letting it go does not open the text
extern bool GMCChunkBordersOn;

struct FMCCrashKeys { double Since = -1, SaidAt = 0; bool bWarned = false; bool On() const { return Since > 0; } void Begin(); void End() { Since = -1; } void Tick(); }; // F3 and C held for ten seconds
extern FMCCrashKeys GMCCrashKeys;

FKey MCDModifierKey(); // F3, if it was not changed
void MCDDebugFeedback(const FString& Message);
void MCDDebugFeedbackTranslated(const TCHAR* Key);
void MCCopyRecreateCommand(UMCConnection& Conn, bool bAddNbt, bool bPullFromServer, const AMCUnrealPlayerController* PC); // F3 and I

UCLASS()
class UMCMGameModeSwitcherWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetConnection(UMCConnection* In);
protected:
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	TWeakObjectPtr<UMCConnection> Connection;
};
