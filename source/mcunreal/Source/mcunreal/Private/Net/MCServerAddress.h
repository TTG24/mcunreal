// Server addresses as the player types them: ServerAddress.java (SA) and resolver/ServerNameResolver.java with the DNS SRV redirect.
#pragma once
#include "CoreMinimal.h"

// parseString (SA:53-78). False = INVALID; Host is then "server.invalid" (SA:18) and Port 25565.
bool MCServerAddress_Parse(const FString& Input, FString& Host, uint16& Port);

// resolveAddress: SRV redirect of _minecraft._tcp.<host> when the port is 25565, then the IPv4 address. BLOCKS: call it off the game thread.
bool MCServerAddress_Resolve(const FString& Host, uint16 Port, FString& OutIp, uint16& OutPort);
