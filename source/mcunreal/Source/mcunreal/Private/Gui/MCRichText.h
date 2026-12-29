// MCRichText.h: texts as the server writes them, turned into runs of one look each; and the order in which letters are drawn.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FNbtTag;
FMCRichText MCText_Read(const FNbtTag& Tag, bool bNoCodes = false);                                                                       // in the player's language; NoCodes: leaves out colours written with a paragraph sign
FMCRichText MCText_Fill(const FString& Pattern, const TArray<FMCRichText>& Args, const FMCTextRun& Look = FMCTextRun()); // "%s is %2$s": a pattern that does not fit its arguments stays as it is
FMCRichText MCRichText_FromLegacy(const FString& S, const FMCTextRun& Base);                                                              // colours written with a paragraph sign
bool MCTextColorParse(const FString& Color, int32& OutRgb);                                                                                // "red" or "#ff5555"

bool MCText_NeedsBidi(const FString& S);
void MCText_VisualOrder(const FString& Logical, TFunctionRef<void(uint32, int32)> Fn); // every character as it stands on the line, and where it came from
FMCRichText MCText_Visual(const FMCRichText& T);
