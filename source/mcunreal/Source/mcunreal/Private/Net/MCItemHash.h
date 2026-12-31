// MCItemHash.h: a short number for everything that is special about a stack. A click tells the server only these numbers: when both sides come to the same ones, nothing has to be sent back.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

// Reads one part of a stack, the bytes behind its number. Name: without "minecraft:". False: unknown or broken, R stands somewhere inside of it.
// bExact false: read well, but the server cannot make the same number (parts that are never saved, songs and paintings written in place, conditions with data in them).
bool MCItemHash_Component(FMCReader& R, const FString& Name, int32& OutHash, bool& bExact);

struct FMCHashedPatch { TArray<TPair<int32, int32>> Added; TArray<int32> Removed; bool bExact = true; }; // number of the part and its fingerprint
bool MCItemHash_Patch(const TArray<uint8>& Patch, FMCHashedPatch& Out);        // Patch: as the stack came; empty = nothing special
void MCItemHash_WriteStack(FMCWriter& W, const FMCHudState::FSlot& S);         // for a click

// For the creative inventory, where the client makes the stacks: whole, with the length before each part. False: something in it is not certain; W is as before and Why says what. Never send such a stack, the server ends the connection over one it cannot read.
bool MCItemHash_WriteUntrusted(FMCWriter& W, const FMCHudState::FSlot& S, FString& Why);

bool MCItemHash_PredicateNbt(FMCReader& R, FNbtTag& Out);                      // can_break and can_place_on as a tree: [{ blocks: "#tag" or [names], state: { property: value or { min, max } }, nbt }]
uint32 MCItemHash_Crc32c(const uint8* Data, int32 Num);
bool MCItemHash_SelfTest(FString& OutReport);
