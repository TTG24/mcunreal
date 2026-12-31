// MCParts.h: the parts (components) that a stack of items brings beyond what every stack of its kind has. Reading makes a list of where each one lies in the bytes; nothing is copied until something is changed.
#pragma once

#include "CoreMinimal.h"
#include "Gui/MCHudState.h"
#include "Net/MCBuffer.h"

struct FMCParts
{
	struct FPart { int32 Id; TConstArrayView<uint8> Bytes; FMCReader Reader() const { return FMCReader(Bytes.GetData(), Bytes.Num()); } };
	TArray<FPart, TInlineAllocator<12>> All; TArray<int32, TInlineAllocator<4>> Lost; bool bOk = true; // Lost: the kind has them, this stack does not

	FMCParts() {} explicit FMCParts(const TArray<uint8>& Patch) { if (Patch.Num()) { FMCReader R(Patch.GetData(), Patch.Num()); bOk = Read(R); } }     // Patch has to live as long as this
	explicit FMCParts(const FMCHudState::FSlot& S) : FMCParts(S.Ext.Patch) {} FMCParts(const FMCParts&) = delete;
	bool Read(FMCReader& R); TArray<uint8> Write() const; bool Empty() const { return !All.Num() && !Lost.Num(); }

	const FPart* Find(int32 Id) const { return All.FindByPredicate([Id](const FPart& P) { return P.Id == Id; }); } const FPart* Said(int32 Id) const { const FPart* P = Find(Id); return P && P->Bytes.Num() ? P : nullptr; }
	int32 Number(int32 Id, int32 Usual) const { const FPart* P = Said(Id); return P ? P->Reader().ReadVarInt() : Lost.Contains(Id) ? 0 : Usual; }                   // Usual: what its kind has
	void Usual(int32 Id) { All.RemoveAll([Id](const FPart& P) { return P.Id == Id; }); Lost.Remove(Id); }                                                       // as its kind again
	void Put(int32 Id, TArray<uint8>&& Bytes) { Usual(Id); const TArray<uint8>& Mine = Kept.Emplace_GetRef(MoveTemp(Bytes)); All.Add({ Id, Mine }); } void PutNumber(int32 Id, int32 V, int32 UsualV) { if (V == UsualV) { Usual(Id); return; } FMCWriter W; W.WriteVarInt(V); Put(Id, MoveTemp(W.Data)); }
private:
	TArray<TArray<uint8>> Kept;
};
