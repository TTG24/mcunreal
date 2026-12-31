#include "Gui/MCParts.h"
#include "Net/MCStacks.h"

bool FMCParts::Read(FMCReader& R)
{
	const int32 Has = R.ReadVarInt(), Without = R.ReadVarInt(); if (Has < 0 || Without < 0 || Has + Without > R.RawSize()) return false;
	for (int32 I = 0; I < Has; ++I) { const int32 Id = R.ReadVarInt(); const uint8* const From = R.Here(); if (!MCStack_SkipPart(R, Id)) return false; All.Add({ Id, TConstArrayView<uint8>(From, (int32)(R.Here() - From)) }); } for (int32 I = 0; I < Without; ++I) Lost.Add(R.ReadVarInt()); return true;
}
TArray<uint8> FMCParts::Write() const
{
	FMCWriter W; if (Empty()) return W.Data; W.WriteVarInt(All.Num()); W.WriteVarInt(Lost.Num()); for (const FPart& P : All) { W.WriteVarInt(P.Id); W.WriteBytes(P.Bytes.GetData(), P.Bytes.Num()); } for (const int32 Id : Lost) W.WriteVarInt(Id); return W.Data;
}
