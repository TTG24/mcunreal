// MCAccount.h: the Minecraft account the game plays with (net.minecraft.client.User). Signing in is not part of the game, as in Java: signin.py does it
// and leaves the account sealed by Windows for this user. Nobody plays without one: MCOwner_* below.
#pragma once

#include "CoreMinimal.h"

struct FMCAccount { FString Name, AccessToken; FGuid Id; FDateTime Expires; bool IsValid() const { return !AccessToken.IsEmpty() && Id.IsValid(); } };
const FMCAccount& MCAccount();       // empty when nobody is signed in
void MCAccount_Reload();             // reads the file again
// Does this account own Minecraft: Java Edition? Asked at Mojang at every start, before the title screen; no answer counts as no. Without a yes there is no title, no world and no server: AMCUnrealPlayerController::BeginPlay,
// ConnectToMinecraftServer and MCMenu_StartSingleplayer ask MCOwner_Ok. There is no name to play with but the one of the account.
void MCOwner_Ask();                  // once, at the start of the game
bool MCOwner_Ok();                   // Mojang has said yes in this run
bool MCOwner_NameIsFree();           // only the tests on the computer where MCUnreal is made: Net/MCTestDoor.h, in no release and not in the public source
FString MCAccount_SessionHost();     // https://sessionserver.mojang.com
FString MCAccount_NamesHost();       // https://api.mojang.com
FString MCAccount_ServicesHost();    // https://api.minecraftservices.com
// YggdrasilMinecraftSessionService.joinServer; Done on the game thread with the language key of the reason, empty = joined.
void MCAccount_JoinServer(const FString& ServerId, TFunction<void(const FString& ErrorKey)> Done);

struct FMCAccountKeys { FString PrivatePem; TArray<uint8> PublicDer, Signature; int64 ExpiresMs = 0, RefreshMs = 0; bool IsValid() const { return PublicDer.Num() && Signature.Num() && !PrivatePem.IsEmpty(); } };
void MCAccount_FetchKeys(TFunction<void(const FMCAccountKeys&)> Done);  // POST /player/certificates: the key pair of signed chat
void MCAccount_FetchServiceKeys(TFunction<void()> Done);                // GET /publickeys, once; Done always runs
bool MCAccount_HasServiceKeys();
bool MCAccount_CheckService(bool bPlayerKey, const TArray<uint8>& Data, const TArray<uint8>& Signature); // signed by Mojang: a player's chat key, or a profile property
