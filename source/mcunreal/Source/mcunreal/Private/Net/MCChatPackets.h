// MCChatPackets.h: what players and the server say, as it comes over the wire: names around the words, signatures, and messages that are taken back.
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

class UMCConnection;
struct FMCHud;
bool MCChat_Packet(FMCHud& Hud, UMCConnection& C, uint8 Id, FMCReader& R); // false: it is no chat packet
void MCChat_ForgetPackets();                                              // another server: signatures and numbers begin anew
