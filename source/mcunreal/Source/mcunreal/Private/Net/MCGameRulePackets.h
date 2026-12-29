// Asks for the rules of the world, and changes them.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

constexpr int32 GMC_GAME_RULE_VALUES_PACKET = 0x29;
constexpr int32 GMC_SET_GAME_RULE_PACKET = 0x3A;
constexpr int32 GMC_CLIENT_COMMAND_PACKET = 0x0C;

bool MCGameRules_Read(FMCReader& R, TMap<FString,FString>& Out);

void MCGameRules_Write(FMCWriter& W, const TMap<FString,FString>& Changed);

void MCGameRules_Request(FMCWriter& W);