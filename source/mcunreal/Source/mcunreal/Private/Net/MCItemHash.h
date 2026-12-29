#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

// Component hashes of container clicks: HashedStack / HashedPatchMap (m264 network/) with HashOps over CRC32C (util/HashOps.java),
// computed from the raw DataComponentPatch bytes of a stack. The server compares them with its own (AbstractContainerMenu.synchronizeSlotToRemote)
// and sends the slot again only when they differ.

// Reads one component value (the bytes after its type id) completely. ShortName: the type without "minecraft:".
// False = unknown type or broken bytes, R is then not at the end of the value. bExact false: read correctly, but the hash is not the one of Java:
//  - creative_slot_lock, map_post_processing, additional_trade_cost: not persistent (Java itself throws for them);
//  - an inline jukebox song / painting variant (RegistryFixedCodec: Java has no encoding either);
//  - a dialog written in place in a show_dialog click event;
//  - can_break / can_place_on with an nbt or predicates part; lock with predicates.
bool MCItemHash_Component(FMCReader& R, const FString& ShortName, int32& OutHash, bool& bExact);

// can_break / can_place_on (AdventureModePredicate) from the wire into the form of BlockPredicate.CODEC: a list of { blocks: "#tag" | name | [names], state: { property: value | { min, max } }, nbt }.
// The parts about components are read but left out.
bool MCItemHash_PredicateNbt(FMCReader& R, FNbtTag& Out);

// DataComponentPatch.STREAM_CODEC -> the two parts of HashedPatchMap. Patch empty = no changed components.
struct FMCHashedPatch { TArray<TPair<int32, int32>> Added; TArray<int32> Removed; bool bExact = true; };
bool MCItemHash_Patch(const TArray<uint8>& Patch, FMCHashedPatch& Out);

void MCItemHash_WriteStack(FMCWriter& W, const FMCHudState::FSlot& S); // HashedStack.STREAM_CODEC

// ItemStack.OPTIONAL_UNTRUSTED_STREAM_CODEC, what set_creative_mode_slot carries: DataComponentPatch.DELIMITED_STREAM_CODEC puts the length of every component's bytes before them.
// Every component is read completely on the way. False = something in the stack is not certain (unknown component, value that does not end where it should, id outside its registry, impossible count):
// W is unchanged then and Why says what it was. Such a stack must not be sent, because the server ends the connection over a packet it cannot read.
bool MCItemHash_WriteUntrusted(FMCWriter& W, const FMCHudState::FSlot& S, FString& Why);

uint32 MCItemHash_Crc32c(const uint8* Data, int32 Num); // Guava Hashing.crc32c
bool MCItemHash_SelfTest(FString& OutReport); // the console command mc.itemhash.test: known values worked out from HashOps.java by hand
