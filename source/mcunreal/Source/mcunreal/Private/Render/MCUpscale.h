// MCUpscale.h: which program makes the full picture of the realistic look out of fewer pixels (Unreal's TSR or Intel's XeSS), and frame generation.
#pragma once
#include "CoreMinimal.h"

void MCUpscale_Options();       // after MCLook_Options: that sets r.ScreenPercentage, this chooses the upscaler for it
bool MCUpscale_HasDLSS();       // NVIDIA's: the plugin is there and the card can do it
bool MCUpscale_HasRebuild();    // and Ray Reconstruction
bool MCUpscale_HasXeSS();       // the plugin is there and the graphics card can do it
int32 MCUpscale_Shown(float& PerSecond); // for the log
int32 MCUpscale_FitTo(int32 Limit); // the same for a limit of so many real pictures a second (0 = none), fitted to the screen
int32 MCUpscale_FrameFactor();   // pictures on the screen for each real one: 1, or 2 and more with frame generation
FString MCUpscale_FrameLabel(double V); // OFF, 2X ..., with a word when it waits for the next start
FString MCUpscale_FrameNote();  // for the tooltip: what frame generation can do here, and whether the game must be started again
