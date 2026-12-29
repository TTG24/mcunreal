// The servers that the player keeps, how they answer right now, and joining one.
#pragma once
#include "CoreMinimal.h"
#include "Gui/MCServerListScreen.h"

struct FMCServerEntry { FString Name, Host, Icon; int32 Port = 25565, AcceptedCoC = 0; uint8 PackStatus = 2; bool bHidden = false; FString Address() const { return FString::Printf(TEXT("%s:%d"), *Host, Port); } }; // PackStatus: its own look: 0 always, 1 never, 2 ask; AcceptedCoC: which rules of the server were agreed to; bHidden: joined by its address, not kept in the list
extern TArray<FMCServerEntry> GMCServerList; extern FMCServerListScreen GMCMenuServerScreen; extern bool GMCMenuJoinedLan; // first those of the list, then the hidden ones
void MCMenu_SaveServerList(); void MCMenu_EnterServerList(); void MCMenu_JoinAddress(const FString& Address);
void MCServerMenu_Tick(bool bShown); void MCServerMenu_Leave(); void MCServerMenu_Do(FMCServerListScreen::EAction A); void MCServerMenu_AskDirect(); // Do: what was pressed on the list
