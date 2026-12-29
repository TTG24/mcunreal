// MCSignaling.h: the live connection of the friends service, over which it says at once that a friend's status or the friends list has changed: MinecraftServicesSignalingService (SIG),
// SignalingJsonRpcClient (RPC) and SignalingMethod (SM) of authlib 13.0.85, started by Minecraft.<init> (:760-766) and closed by Minecraft.close (:1151). JSON-RPC 2.0 over a WebSocket.
// The same rules as in MCFriendsService.h: only when signed in, the addresses come from the discovery answer, wss only, and with a test host only ws://127.0.0.1. Game thread only.
#pragma once

#include "CoreMinimal.h"

void MCSignaling_Start(); // SIG.start: once; tries again on its own until the service refuses the session (401)
void MCSignaling_Stop();  // SIG.close
