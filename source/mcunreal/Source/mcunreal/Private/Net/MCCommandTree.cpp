#include "Net/MCCommandTree.h"
#include "MCUnreal.h"

FMCCommandTree GMCCommandTree;
static void ReadLimits(FMCReader& R, FMCCommandNode& N) // what else is said about a value, by the number of its kind in the registry
{
	auto Range = [&](auto Take, auto& Lo, auto& Hi) { const uint8 Has = R.ReadUByte(); N.bHasMin = (Has & 1) != 0; N.bHasMax = (Has & 2) != 0; if (N.bHasMin) Lo = Take(); if (N.bHasMax) Hi = Take(); };
	switch (N.ArgTypeId)
	{
	case 11: Range([&R] { return R.ReadDouble(); }, N.DMin, N.DMax); break; case 15: Range([&R] { return (double)R.ReadFloat(); }, N.DMin, N.DMax); break; case 24: case 58: Range([&R] { return (int64)R.ReadInt(); }, N.Min, N.Max); break; case 29: Range([&R] { return (int64)R.ReadLong(); }, N.Min, N.Max); break;
	case 12: { const uint8 Who = R.ReadUByte(); N.bSingleResult = (Who & 1) != 0; N.bPlayersOnly = (Who & 2) != 0; break; } case 41: N.Pattern = R.ReadUtf(); N.bHasPatternError = R.ReadBool(); if (N.bHasPatternError) FMCNbt_ReadTag(R, N.PatternError, true); break;
	case 43: case 45: case 46: N.RegistryId = R.ReadUtf(); break; case 48: case 60: case 61: N.bFlag = R.ReadBool(); break; case 7: case 8: case 30: case 31: case 32: case 50: N.ContextSetId = R.ReadVarInt(); break; default: break;
	}
}
void FMCCommandTree::Read(FMCReader& R)
{
	enum { OwnList = 4 }; Reset(); for (int32 Left = R.ReadVarInt(); Left > 0 && R.Remaining() > 0; --Left)
	{
		using FNode = FMCCommandNode; FNode& N = Nodes.AddDefaulted_GetRef(); N.Flags = R.ReadUByte(); N.Type = N.Flags & FNode::Kinds; for (int32 I = R.ReadVarInt(); I > 0 && R.Remaining() > 0; --I) N.Children.Add(R.ReadVarInt()); if (N.Flags & FNode::GoesOn) N.Redirect = R.ReadVarInt(); if (N.Type != FNode::Root) N.Name = R.ReadUtf(); if (N.Type != FNode::Value) continue;
		N.ArgTypeId = R.ReadVarInt(); ReadLimits(R, N); if (!(N.Flags & FNode::Suggests)) continue; N.SuggestTypeId = R.ReadVarInt(); if (N.SuggestTypeId == OwnList) for (int32 I = R.ReadVarInt(); I > 0 && R.Remaining() > 0; --I) N.SuggestLiterals.Add(R.ReadUtf());
	}
	RootIndex = R.ReadVarInt(); for (FMCCommandNode& N : Nodes) N.Children.RemoveAll([this](int32 I) { return !Nodes.IsValidIndex(I); }); UE_LOG(LogMCUnreal, Log, TEXT("COMMANDS: %d words and values, %d bytes left"), Nodes.Num(), (int32)R.Remaining());
}
