// Asks for the rules of the world, and changes them. The values are texts, the names come without "minecraft:".
#pragma once
#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

constexpr int32 GMC_GAME_RULE_VALUES_PACKET = 0x29, GMC_SET_GAME_RULE_PACKET = 0x3A, GMC_CLIENT_COMMAND_PACKET = 0x0C; // the numbers of the packets; the last one carries the question
void MCGameRules_Request(FMCWriter& W); bool MCGameRules_Read(FMCReader& R, TMap<FString, FString>& Out); void MCGameRules_Write(FMCWriter& W, const TMap<FString, FString>& Changed);
