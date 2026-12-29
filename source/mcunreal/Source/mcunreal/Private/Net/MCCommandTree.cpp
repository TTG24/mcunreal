#include "Net/MCCommandTree.h"
#include "MCUnreal.h" // LogMCUnreal

FMCCommandTree GMCCommandTree;

// canBuild (CCP:260-262): a redirecting node is buildable once its redirect target left the unbuilt set.
static bool GMCCommandTree_CanBuild(const FMCCommandNode& Node, const TSet<int32>& Unbuilt)
{
	return (Node.Flags & 8) != 0 ? !Unbuilt.Contains(Node.Redirect) : true;
}

// canResolve (CCP:264-272): a node resolves once none of its children are unresolved.
static bool GMCCommandTree_CanResolve(const FMCCommandNode& Node, const TSet<int32>& Unresolved)
{
	for (int32 Child : Node.Children) if (Unresolved.Contains(Child)) return false;
	return true;
}

// validateEntries (CCP:72-86): removeIf fixed point over all indices; bBuild selects canBuild vs canResolve.
// Java throws IllegalStateException("Server sent an impossible command tree"); we log and keep the tree.
static void GMCCommandTree_Validate(const TArray<FMCCommandNode>& Nodes, bool bBuild)
{
	TSet<int32> Elements;
	for (int32 i = 0; i < Nodes.Num(); ++i) Elements.Add(i);
	while (!Elements.IsEmpty())
	{
		bool bWorked = false;
		const TArray<int32> Snapshot = Elements.Array();
		for (int32 Idx : Snapshot)
		{
			const FMCCommandNode& Node = Nodes[Idx];
			const bool bOk = bBuild ? GMCCommandTree_CanBuild(Node, Elements) : GMCCommandTree_CanResolve(Node, Elements);
			if (bOk) { Elements.Remove(Idx); bWorked = true; }
		}
		if (!bWorked) { UE_LOG(LogMCUnreal, Warning, TEXT("COMMANDS: Server sent an impossible command tree")); return; }
	}
}

// Argument payload per ArgTypeId (SerializableArgumentTypes.java:31-93 registration order = registry id).
static void GMCCommandTree_ReadArgumentPayload(FMCReader& R, FMCCommandNode& Node)
{
	switch (Node.ArgTypeId)
	{
	case 11: // double: Bounds<DOUBLE> (DoubleArgument.java:17; MinMaxBounds.java:124-128 flags byte + optional min/max)
	case 15: // float: Bounds<FLOAT> (FloatArgument.java:17)
	{
		const uint8 BoundsFlags = R.ReadUByte();
		Node.bHasMin = (BoundsFlags & 1) != 0;
		Node.bHasMax = (BoundsFlags & 2) != 0;
		if (Node.bHasMin) Node.DMin = Node.ArgTypeId == 15 ? (double)R.ReadFloat() : R.ReadDouble();
		if (Node.bHasMax) Node.DMax = Node.ArgTypeId == 15 ? (double)R.ReadFloat() : R.ReadDouble();
	}
	break;
	case 24: // integer: Bounds<INT>: ByteBufCodecs.INT is a plain 4-byte int (ByteBufCodecs.java:104), not a VarInt
	case 58: // time: Bounds<INT>, the same 4-byte ints (TimeArgument.java:28-29)
	{
		const uint8 BoundsFlags = R.ReadUByte();
		Node.bHasMin = (BoundsFlags & 1) != 0;
		Node.bHasMax = (BoundsFlags & 2) != 0;
		if (Node.bHasMin) Node.Min = R.ReadInt();
		if (Node.bHasMax) Node.Max = R.ReadInt();
	}
	break;
	case 29: // long: Bounds<LONG>: plain 8-byte longs (ByteBufCodecs.java:125)
	{
		const uint8 BoundsFlags = R.ReadUByte();
		Node.bHasMin = (BoundsFlags & 1) != 0;
		Node.bHasMax = (BoundsFlags & 2) != 0;
		if (Node.bHasMin) Node.Min = R.ReadLong();
		if (Node.bHasMax) Node.Max = R.ReadLong();
	}
	break;
	case 12: // entity: flags byte bit1 singleResult, bit2 playersOnly (EntityArgument.java:36-41)
	{
		const uint8 EntityFlags = R.ReadUByte();
		Node.bSingleResult = (EntityFlags & 1) != 0;
		Node.bPlayersOnly = (EntityFlags & 2) != 0;
	}
	break;
	case 41: // pattern: STRING_UTF8 pattern + TRUSTED_OPTIONAL<Component> = bool + NBT tag (PatternStringArgument.java:29-35, ComponentSerialization.java:41-43)
		Node.Pattern = R.ReadUtf();
		Node.bHasPatternError = R.ReadBool();
		if (Node.bHasPatternError) FMCNbt_ReadTag(R, Node.PatternError, true);
		break;
	case 43: // resource: Identifier = STRING_UTF8 (ResourceArgument.java:42-44, ResourceKey.java:15-16, Identifier.java:20)
	case 45: // resource_or_tag (ResourceOrTagArgument.java:35-37)
	case 46: // resource_selector (ResourceSelectorArgument.java:31-33)
		Node.RegistryId = R.ReadUtf();
		break;
	case 48: // score_holder: BOOL multiple (ScoreHolderArgument.java:40-42)
	case 60: // vec2: BOOL centerCorrect (Vec2Argument.java:30)
	case 61: // vec3: BOOL centerCorrect (Vec3Argument.java:29)
		Node.bFlag = R.ReadBool();
		break;
	case 7:  // context_float_provider (ContextFloatProviderArgument.java:11)
	case 8:  // context_int_provider (ContextIntProviderArgument.java:11)
	case 30: // loot_modifier (LootModifierArgument.java:11)
	case 31: // loot_predicate (LootPredicateArgument.java:10)
	case 32: // loot_table (LootTableArgument.java:11)
	case 50: // slot_source (SlotSourceArgument.java:26)
		Node.ContextSetId = R.ReadVarInt(); // CONTEXT_KEY_SET registry VarInt (ValidatableArgument.java:20, LootContextParamSets.java:21)
		break;
	default: break; // singletonType = StreamCodec.unit = zero payload bytes (SerializableArgument.java:48-50)
	}
}

// One entry (readNode CCP:121-127): flags + children + optional redirect + stub (read CCP:129-139).
static void GMCCommandTree_ReadNode(FMCReader& R, FMCCommandNode& Node)
{
	Node.Flags = R.ReadUByte();
	const int32 ChildCount = R.ReadVarInt(); // VarIntArray (CCP:123)
	Node.Children.SetNum(ChildCount);
	for (int32 i = 0; i < ChildCount; ++i) Node.Children[i] = R.ReadVarInt();
	Node.Redirect = (Node.Flags & 8) != 0 ? R.ReadVarInt() : 0; // CCP:124
	const int32 Type = Node.Flags & 3; // CCP:130
	Node.Type = Type;
	if (Type == 2) // argument stub (CCP:131-135, :227-245): id + argument type + optional custom suggestion
	{
		Node.Name = R.ReadUtf();
		Node.ArgTypeId = R.ReadVarInt(); // registry(COMMAND_ARGUMENT_TYPE) VarInt id (SerializableArgumentTypes.java:27-28)
		GMCCommandTree_ReadArgumentPayload(R, Node);
		if ((Node.Flags & 16) != 0) // FLAG_CUSTOM_SUGGESTIONS (CCP:52, :206-214): suggestion type registry VarInt + payload
		{
			Node.SuggestTypeId = R.ReadVarInt();
			if (Node.SuggestTypeId == 4) // literal: VarInt count + STRING_UTF8 list (SerializableSuggestionTypes.java:26, SuggestLiteralString.java:22-24)
			{
				const int32 LiteralCount = R.ReadVarInt();
				Node.SuggestLiterals.SetNum(LiteralCount);
				for (int32 i = 0; i < LiteralCount; ++i) Node.SuggestLiterals[i] = R.ReadUtf();
			}
			// ask_server/available_sounds/summonable_entities/post_effects are singletonType = unit codec, zero bytes
		}
	}
	else if (Type == 1) Node.Name = R.ReadUtf(); // literal stub: STRING_UTF8 id (CCP:137, :275-289)
	// Type == 0: root, null stub (CCP:137)
}

void FMCCommandTree::Read(FMCReader& R)
{
	// RAW_STREAM_CODEC (CCP:43-45): VarInt entry count + entries + VarInt rootIndex.
	Nodes.Empty();
	const int32 Count = R.ReadVarInt();
	Nodes.SetNum(Count);
	for (int32 i = 0; i < Count; ++i) GMCCommandTree_ReadNode(R, Nodes[i]);
	RootIndex = R.ReadVarInt();
	GMCCommandTree_Validate(Nodes, true);  // validateEntries pass 1 (CCP:84)
	GMCCommandTree_Validate(Nodes, false); // validateEntries pass 2 (CCP:85)
	// Every byte of the packet body must be consumed; log node count + bytes left (card JOB).
	int32 Unnamed = 0; for (const FMCCommandNode& N : Nodes) Unnamed += N.Name.IsEmpty(); // only the root has none; more means that a payload was read wrong and the packet ran out early
	UE_LOG(LogMCUnreal, Log, TEXT("COMMANDS tree: %d nodes, %d without a name, %d bytes left"), Nodes.Num(), Unnamed, R.Remaining());
}