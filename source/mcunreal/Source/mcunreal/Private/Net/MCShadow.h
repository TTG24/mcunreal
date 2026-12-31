// The mods' other half. Many mods bring pages, keys and displays that are written for Minecraft's own game. For them the player's own Minecraft runs beside this game with the mods in it, without a window and without a sound (Tools/shadow):
// it gets every packet that we get, the player stands there where they stand here, and it draws only what mods draw. The picture comes back through memory that both see, mouse and keys go there while one of its pages is open.
// Only with "-mcmodclient=<file>" from the launcher: the arguments for Java. Without mods that need it nothing of this runs.
#pragma once
#include "CoreMinimal.h"

struct FMCGuiList; class APlayerController; class UMCConnection;

bool MCShadow_Wanted(); bool MCShadow_Waits(); bool MCShadow_Speaks();             // it is asked for; it is about to be there; it is there and answers for the mods while a server is joined
void MCShadow_Start(); void MCShadow_Stop();
void MCShadow_Join(const FGuid& Who, const FString& Name); void MCShadow_Left();
bool MCShadow_InSetup();                                    // a server is joined, and the mods have not yet answered everything: the last word of the setup waits for them
void MCShadow_Give(const uint8* Packet, int32 Size);        // every packet of the setup and of the game, as it came
void MCShadow_Tick(APlayerController& P, UMCConnection* C); // once a frame: what it has said, what is pressed, where the player is
void MCShadow_Draw(FMCGuiList& L);            // what mods show, over the own display or as a page
bool MCShadow_TakesPages(); void MCShadow_OpenInventory();  // mods add something to pages with slots: then these come from there as well, with what the mods add
bool MCShadow_HasList(); void MCShadow_OpenList();           // the page with the settings of all mods
void MCShadow_KeysChanged();                                 // the player has set other keys for mods
bool MCShadow_Page(); void MCShadow_Type(TCHAR C); void MCShadow_Wheel(double By);
