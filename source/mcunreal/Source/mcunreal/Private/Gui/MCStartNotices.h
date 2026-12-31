// Pages that come before the title when something has to be said first.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCBanDetails { FString Reason, ReasonMessage; bool bHasMessage = false, bTemporary = false; FDateTime Expires; };

void MCStartNotices_Begin();    // Minecraft.<init>: asks for the attributes and the own profile when signed in; nothing without an account
bool MCStartNotices_Pending();  // the answers are not here yet
void MCStartNotices_Tick();     // opens the notices once the answers are here
bool MCStartNotices_IsOpen();
void MCStartNotices_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // with its background
bool MCStartNotices_Click(int32 Mx, int32 My);
void MCStartNotices_Key(int32 Vk, bool bShift);

FString MCStartNotices_MultiplayerDisabledKey();
bool MCStartNotices_AllowsRealms();

// the lists of gpu_warnlist.json only count on the OpenGL backend.
bool MCGpuWarnlist_WillShow();
void MCGpuWarnlist_Show();
bool MCGpuWarnlist_IsShowing();
void MCGpuWarnlist_Reset();
void MCGpuWarnlist_OpenScreen(TFunction<void(bool)> Accepted);
