#include "World/MCSurround.h"

void FMCSurround::Read(const FMCWorldAccess& W, int32 X0, int32 Y0, int32 Z0, bool bSky)
{
	const FMCModelStore& M = FMCModelStore::Get(); struct FSpan { int32 From, To; }; static constexpr FSpan Parts[3] = { { -2, -1 }, { 0, 15 }, { 16, 17 } };
	for (const FSpan& Z : Parts) for (const FSpan& X : Parts)
	{
		const FMCChunk* C = W.ColumnAt((X0 + X.From) >> 4, (Z0 + Z.From) >> 4); if (!C) { for (int32 V = -2; V < 18; ++V) for (int32 B = Z.From; B <= Z.To; ++B) for (int32 A = X.From; A <= X.To; ++A) { const int32 I = At(A, V, B); State[I] = W.GetStateId(X0 + A, Y0 + V, Z0 + B); Raw[I] = (uint8)((bSky ? W.GetSkyLight(X0 + A, Y0 + V, Z0 + B) << 4 : 0) | W.GetBlockLight(X0 + A, Y0 + V, Z0 + B)); } continue; }
		for (const FSpan& Y : Parts)
		{
			const int32 S = ((Y0 + Y.From) >> 4) - C->MinSectionY; const FMCSection* Blocks = C->Sections.IsValidIndex(S) ? &C->Sections[S] : nullptr; const FMCSectionLight *Lamps = C->BlockLight.IsValidIndex(S + 1) ? &C->BlockLight[S + 1] : nullptr, *Sky = bSky && C->SkyLight.IsValidIndex(S + 1) ? &C->SkyLight[S + 1] : nullptr;
			const bool bSkyHere = Sky && (Sky->bHasData || Sky->bPresent), bEven = (!Lamps || !Lamps->Data.Num()) && (!bSky || (Sky ? bSkyHere && !Sky->Data.Num() : true)); const uint8 Same = (uint8)((!bSky ? 0 : !Sky ? 15 : Sky->bHasData ? Sky->Flat : 0) << 4 | (Lamps && Lamps->bHasData ? Lamps->Flat : 0)); // most sections have one light for all
			for (int32 V = Y.From; V <= Y.To; ++V) for (int32 B = Z.From; B <= Z.To; ++B)
			{
				int32 I = At(X.From, V, B); const int32 Row = (V & 15) << 8 | (B & 15) << 4; if (!Blocks || Blocks->bSingle) { const uint32 One = Blocks ? Blocks->SingleStateId : 0; for (int32 A = X.From, K = I; A <= X.To; ++A) State[K++] = One; } else for (int32 A = X.From, K = I; A <= X.To; ++A) State[K++] = Blocks->At(Row | (A & 15));
				if (bEven) { FMemory::Memset(&Raw[I], Same, X.To - X.From + 1); continue; } for (int32 A = X.From; A <= X.To; ++A) Raw[I++] = (uint8)((!bSky ? 0 : bSkyHere ? Sky->GetNibble(A & 15, V & 15, B & 15) : C->GetSkyLight(A & 15, Y0 + V, B & 15)) << 4 | (Lamps ? Lamps->GetNibble(A & 15, V & 15, B & 15) : 0));
			}
		}
	}
	uint32 Last = MAX_uint32; const FMCRenderState* Known = nullptr; for (int32 I = 0; I < All; ++I) { if (State[I] != Last) { Last = State[I]; Known = &M.State(Last); } Is[I] = Known; Seen[I] = With(*Known, Raw[I]); }
}

FColor FMCTints::Of(int32 Kind, int32 Biome, int32 X, int32 Z) const
{
	if (!Colors || !Colors->Grass.IsValidIndex(Biome)) return FColor(145, 189, 89); switch (Kind) { case Grass: return MCBiome_GrassAt(*Colors, Biome, X, Z); case Foliage: return Colors->Foliage[Biome]; case Dry: return Colors->Dry[Biome]; default: return Colors->Water[Biome]; }
}
FMCTints::FEven FMCTints::Look(int32 Section) const
{
	FEven E{ -1, {} }; for (int32 Z = (Z0 - Blend) >> 4; Z <= (Z0 + 15 + Blend) >> 4; ++Z) for (int32 X = (X0 - Blend) >> 4; X <= (X0 + 15 + Blend) >> 4; ++X)
	{
		const FMCChunk* C = W.ColumnAt(X, Z); if (!C || !C->Biomes.Num()) return { -1, {} }; const FMCSection& B = C->Biomes[FMath::Clamp(Section - C->MinSectionY, 0, C->Biomes.Num() - 1)]; if (!B.bSingle || (E.Biome >= 0 && E.Biome != (int32)B.SingleStateId)) return { -1, {} }; E.Biome = (int32)B.SingleStateId;
	}
	for (int32 K = 0; K < 4; ++K) E.Of[K] = Of(Grass + K, E.Biome, X0, Z0); return E;
}
FColor FMCTints::At(int32 Kind, int32 X, int32 Y, int32 Z)
{
	if (const int32 S = Y >> 4; S != LastSection) { LastSection = S; if (const FEven* E = Even.Find(S)) Last = *E; else Last = Even.Add(S, Look(S)); } if (Last.Biome >= 0 && !Varies(Kind, Last.Biome)) return Last.Of[Kind - Grass];
	TUniquePtr<FTable>& T = Tables.FindOrAdd(Y << 3 | Kind); if (!T) { T = MakeUnique<FTable>(); Fill(*T, Kind, Y); } return T->Of[(Z - Z0) << 4 | (X - X0)];
}
void FMCTints::Fill(FTable& T, int32 Kind, int32 Y) // the mean of a square round each place, from running sums over the whole area
{
	const int32 Wide = 16 + 2 * Blend, Num = 2 * Blend + 1; int32 Biome[30 * 30], First = MIN_int32; bool bSame = true, bGaps = false;
	for (int32 Z = 0; Z < Wide; ++Z) for (int32 X = 0; X < Wide; ++X) { const int32 B = Biome[Z * Wide + X] = W.GetBiomeId(X0 + X - Blend, Y, Z0 + Z - Blend); if (First == MIN_int32) First = B; bSame &= B == First; bGaps |= B < 0; }
	if (bSame && !Varies(Kind, First)) { const FColor C = Of(Kind, First, X0, Z0); for (FColor& To : T.Of) To = C; return; }
	if (bGaps) { for (int32 Z = 0; Z < 16; ++Z) for (int32 X = 0; X < 16; ++X) { const int32 Own = Biome[(Z + Blend) * Wide + X + Blend]; FIntVector Sum(0); for (int32 B = 0; B < Num; ++B) for (int32 A = 0; A < Num; ++A) { const int32 Id = Biome[(Z + B) * Wide + X + A]; const FColor C = Of(Kind, Id < 0 ? Own : Id, X0 + X + A - Blend, Z0 + Z + B - Blend); Sum += FIntVector(C.R, C.G, C.B); } Sum /= Num * Num; T.Of[Z << 4 | X] = FColor((uint8)Sum.X, (uint8)Sum.Y, (uint8)Sum.Z); } return; } // at the edge of the loaded world a place beyond it counts as its own
	FIntVector Sums[31 * 31]; for (int32 K = 0; K <= Wide; ++K) Sums[K] = Sums[K * (Wide + 1)] = FIntVector(0);
	for (int32 Z = 0; Z < Wide; ++Z) { FIntVector Row(0); for (int32 X = 0; X < Wide; ++X) { const FColor C = Of(Kind, Biome[Z * Wide + X], X0 + X - Blend, Z0 + Z - Blend); Row += FIntVector(C.R, C.G, C.B); Sums[(Z + 1) * (Wide + 1) + X + 1] = Sums[Z * (Wide + 1) + X + 1] + Row; } }
	for (int32 Z = 0; Z < 16; ++Z) for (int32 X = 0; X < 16; ++X) { const FIntVector *A = &Sums[Z * (Wide + 1) + X], *B = A + Num * (Wide + 1); const FIntVector Sum = (B[Num] - B[0] - A[Num] + A[0]) / (Num * Num); T.Of[Z << 4 | X] = FColor((uint8)Sum.X, (uint8)Sum.Y, (uint8)Sum.Z); }
}
