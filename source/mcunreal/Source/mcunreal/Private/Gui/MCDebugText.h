// MCDebugText.h: the text of F3: small panels with facts, at the left and the right of the screen. Which ones are shown is chosen on the page of F3+F6.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiOps.h"

class UMCConnection;
void MCDebug_Draw(FMCGuiList& L, const FMCGuiScale& S, const UMCConnection& C, int32 Fps);
void MCDebug_Plain(const UMCConnection& C, TArray<FString>& Out); // the same as lines, for tests
