// The server of the own world has crashed. In Java it runs inside the game: Minecraft writes a crash report, saves what it can and ends (IntegratedServer.onServerCrash, Minecraft.emergencySaveAndCrash).
// Here the server is a program of its own, so the game lives on: the page of a lost connection says what happened, offers the folder with the report as Java's page does (DisconnectedScreen.java:53-55), and leads to the title.
#pragma once
#include "CoreMinimal.h"

struct FMCDisconnectScreen;
void MCOwnCrash_Watch(FMCDisconnectScreen& Page, bool bJustLost); // every frame while the page of a lost own world is open; bJustLost in the first one
