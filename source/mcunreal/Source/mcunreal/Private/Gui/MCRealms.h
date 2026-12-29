// MCRealms.h: Minecraft Realms (com/mojang/realmsclient): RealmsMainScreen and every screen behind it, drawn and driven as one page
// of the menu. The screens live in MCRealmsUi.h / MCRealmsScreens*.cpp, the service in Net/MCRealmsClient.h.
//
// Coordinates are GUI pixels. Key codes are the ones of MCMenu_Vk (MCMainMenu.cpp:541): 41 escape, 40 enter, 44 space, 9 tab, the arrows
// 1073741903..1073741906, 8 backspace, 127 delete, 97/99/118/120 with control for select all / copy / paste / cut.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCGuiOps.h"

void MCRealms_Open();        // the title button TitleScreen.java:207-209
bool MCRealms_IsOpen();      // a Realms screen is the open screen; while true it takes all input and is drawn instead of the title page
void MCRealms_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs); // background included
bool MCRealms_Click(int32 Mx, int32 My, int32 Button); // mouse button down, 0 left / 1 right / 2 middle; true = consumed
void MCRealms_Release(int32 Mx, int32 My);             // mouse button up
void MCRealms_Scroll(double Mx, double My, double ScrollY); // wheel, positive = up
void MCRealms_Drag(double Mx, double My, double DX, double DY); // every mouse move; does nothing while no button is held
void MCRealms_Key(int32 Vk, bool bShift, bool bCtrl);
void MCRealms_Char(TCHAR C); // typed characters (not with control held, except AltGr)
void MCRealms_Tick();        // every frame while the menu runs, open or not: runs the 20 game ticks per second and the answers of the service
void MCRealms_Close();       // leaves Realms without asking, back to the title page

// RealmsNotificationsScreen: the icons on the title page's Realms button. Call it after the title page is drawn, once its fade in is
// over (TitleScreen.java:371-373). It also runs the notification requests, which Java makes only while the title page is the open screen.
void MCRealms_DrawTitleIcons(FMCGuiList& L, int32 GuiW, int32 GuiH, double NowMs);

// Other ways in and out, for the owners of the start options and of the pause menu.
void MCRealms_QuickPlay(const FString& RealmId); // --quickPlayRealms (QuickPlay.joinRealmsWorld)
struct FMCRealmsNewWorld // what the create world page made, for RealmsCreateWorldFlow
{
	TArray<FString> Values;            // as MCWorldRepair_Create takes them: name, game mode, difficulty, hardcore, commands, seed, structures, bonus chest, preset, biome, enabled packs, disabled packs and, for a flat world, its generator settings as JSON
	TMap<FString, FString> Rules;      // the changed game rules
	TFunction<void(const FString&)> CopyPacks; // copies the chosen data packs into a folder
};
using FMCRealmsOpenCreate = TFunction<void(TFunction<void(const FMCRealmsNewWorld&)> Create, TFunction<void()> Cancel)>;
FMCRealmsOpenCreate& MCRealms_CreatePage();      // set by the owner of the create world page: opens it, its Create button gives the world to Create instead of starting it
bool MCRealms_InRealm();                         // the current connection was made through Realms (ServerData.isRealm)
void MCRealms_ReturnFromRealm();                 // leaving a realm: the title page with RealmsMainScreen on it (Minecraft.disconnectFromWorld)
