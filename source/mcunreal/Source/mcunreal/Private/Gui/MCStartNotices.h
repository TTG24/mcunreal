// MCStartNotices.h - what Java shows before the first title screen (Gui.addInitialScreens): the notices about a banned account, name or skin (BanNoticeScreens.java), from the answers the account
// service gives when a player is signed in; the rights those answers carry (Minecraft.allowsMultiplayer, allowsRealms); and the warning about unsupported graphics (GpuWarnlistManager.java,
// UnsupportedGraphicsWarningScreen.java).
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

struct FMCBanDetails { FString Reason, ReasonMessage; bool bHasMessage = false, bTemporary = false; FDateTime Expires; };

void MCStartNotices_Begin();    // Minecraft.<init>: asks for the attributes and the own profile when signed in; nothing without an account
bool MCStartNotices_Pending();  // the answers are not here yet: buildInitialScreens waits for them
void MCStartNotices_Tick();     // opens the notices once the answers are here
bool MCStartNotices_IsOpen();
void MCStartNotices_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // with its background
bool MCStartNotices_Click(int32 Mx, int32 My);
void MCStartNotices_Key(int32 Vk, bool bShift);

FString MCStartNotices_MultiplayerDisabledKey(); // TitleScreen.getMultiplayerDisabledReason: the language key of the reason, empty = multiplayer is allowed
bool MCStartNotices_AllowsRealms();              // Minecraft.allowsRealms

// GpuWarnlistManager: the lists of gpu_warnlist.json only count on the OpenGL backend. No code of 26.4 calls showWarning, so the screen never comes up by itself, in Java as here.
bool MCGpuWarnlist_WillShow();
void MCGpuWarnlist_Show();       // showWarning
bool MCGpuWarnlist_IsShowing();  // VideoSettingsScreen.mouseClicked asks this after a click that changed something
void MCGpuWarnlist_Reset();      // the VideoSettingsScreen constructor
void MCGpuWarnlist_OpenScreen(TFunction<void(bool)> Accepted); // the warning; the answer goes into improvedTransparency
