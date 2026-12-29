#pragma once

#include "CoreMinimal.h"
#include "Net/MCBuffer.h"

// ClientboundCommandsPacket (m264 network/protocol/game/ClientboundCommandsPacket.java).
// Wire body (RAW_STREAM_CODEC :43-45): VarInt entry count + entries + VarInt rootIndex.
// Entry (readNode :121-127): flags byte + VarIntArray children + VarInt redirect when flags&8,
// then the stub. Flags (:49-53): MASK_TYPE=3, FLAG_EXECUTABLE=4, FLAG_REDIRECT=8,
// FLAG_CUSTOM_SUGGESTIONS=16, FLAG_RESTRICTED=32. Type = flags&3 (:54-56): 0 root, 1 literal, 2 argument.
// Stub: literal = STRING_UTF8 id (:275-289); argument = STRING_UTF8 id + argument type codec
// (:227-245) + custom suggestion codec when flags&16 (:204-225); root = null (:137).
// Argument type id = COMMAND_ARGUMENT_TYPE registry id, registration order of
// SerializableArgumentTypes.java:31-93 (63 types; the audit's "ArgumentTypeInfos.java" does not
// exist in this source). singletonType = StreamCodec.unit = zero payload bytes (SerializableArgument.java:48-50).
// Custom suggestion id = COMMAND_SUGGESTION_TYPE registry order (SerializableSuggestionTypes.java:21-27:
// ask_server=0, available_sounds=1, summonable_entities=2, post_effects=3, literal=4).
// Wire ids: play 0x11 = GameProtocols.java:158 (id = line - 141; anchors :157 -> 0x10, :159 -> 0x12),
// config 0x15 = ConfigurationProtocols.java:72 (MCProtocol.h:91 CFG_CB_COMMANDS).

struct FMCCommandNode
{
	uint8 Flags = 0;       // CCP:49-53 bits
	int32 Redirect = 0;    // read only when Flags&8 (CCP:124), else 0
	TArray<int32> Children; // VarIntArray (CCP:123)
	int32 Type = 0;        // Flags & 3 (CCP:54-56, :130)
	FString Name;          // stub id: literal text (CCP:180) or argument name (CCP:168)
	int32 ArgTypeId = -1;  // -1 for root/literal; else COMMAND_ARGUMENT_TYPE id
	// Bounds payload (double :17 / float :15 / integer :24 / long :29 / time :58 of the type list;
	// MinMaxBounds.Bounds.createStreamCodec, MinMaxBounds.java:119-129: flags byte + optional min + optional max):
	bool bHasMin = false, bHasMax = false;
	int64 Min = 0, Max = 0;        // integer / long / time bounds
	double DMin = 0.0, DMax = 0.0; // double / float bounds
	bool bSingleResult = false, bPlayersOnly = false; // entity (EntityArgument.java:36-41: flags byte bit1/bit2)
	bool bFlag = false;            // score_holder multiple (ScoreHolderArgument.java:40-42) / vec2 / vec3 centerCorrect
	FString RegistryId;            // resource / resource_or_tag / resource_selector: Identifier = STRING_UTF8 (ResourceKey.java:15-16, Identifier.java:20)
	FString Pattern;               // pattern (PatternStringArgument.java:29-35): STRING_UTF8 pattern + optional component
	FNbtTag PatternError;          // pattern error message component (TRUSTED_OPTIONAL = bool + NBT tag, ComponentSerialization.java:41-43)
	bool bHasPatternError = false;
	int32 ContextSetId = 0;        // context_float/int_provider, loot_modifier/predicate/table, slot_source: CONTEXT_KEY_SET registry VarInt (ValidatableArgument.java:20, LootContextParamSets.java:21)
	int32 SuggestTypeId = -1;      // custom suggestion registry id (flags&16)
	TArray<FString> SuggestLiterals; // suggestion id 4 literal: VarInt count + STRING_UTF8 list (SuggestLiteralString.java:22-24)
};

// Plain struct tree, replaced by each ClientboundCommandsPacket, cleared on disconnect.
struct FMCCommandTree
{
	TArray<FMCCommandNode> Nodes; // nodes by index; children/redirect refer to indices
	int32 RootIndex = 0;

	void Reset() { Nodes.Empty(); RootIndex = 0; }
	void Read(FMCReader& R); // parses one packet body into Nodes/RootIndex and logs nodes + bytes left
};

extern FMCCommandTree GMCCommandTree;