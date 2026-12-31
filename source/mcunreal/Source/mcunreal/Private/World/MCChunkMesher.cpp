#include "World/MCChunkMesher.h"
#include "HAL/IConsoleManager.h"
#include "World/MCBlock.h"
#include "World/MCEnvironment.h"
#include "World/MCModModels.h"
#include "World/MCSurround.h"

static TAutoConsoleVariable<int32> CVarMCAO(TEXT("mc.render.ao"), 1, TEXT("The option Smooth Lighting: 1 soft shadows in corners, 0 every face one light"));
static TAutoConsoleVariable<int32> CVarMCCutoutLeaves(TEXT("mc.render.cutoutleaves"), 1, TEXT("The option Cutout Leaves: 0 draws them without holes"));
static TAutoConsoleVariable<int32> CVarMCBiomeBlendRadius(TEXT("mc.render.biomeblendradius"), 2, TEXT("The option Biome Blend: how many blocks round a place its colours are mixed from, 0 to 7"));

namespace
{
constexpr auto& To = FMCSurround::To; enum : uint8 { IsLeaves = 1, IsSnow = 2, IsHanging = 4 }; constexpr uint8 SnowOnLeaves = 121;
uint8 Trait(uint32 State) { static const TArray<uint8> T = [] { using namespace MCBlk; const FKinds& K = FKinds::Get(); TArray<uint8> A; A.SetNumUninitialized(K.Of.Num()); for (int32 I = 0; I < A.Num(); ++I) { const FB B{ (uint32)I }; A[I] = (B.Is(EF::Leaves) ? IsLeaves : 0) | (B.Is(EF::Snow) ? IsSnow : 0) | (MCHang_Kind(I) ? IsHanging : 0); } return A; }(); return T.IsValidIndex((int32)State) ? T[State] : 0; }

// ---- light on a face ----
// Each corner of a face touches four places in front of it: the one straight ahead, two beside that and the one between those two. It gets the mean of the four; that makes the soft shadows in corners.
struct FSide { int32 Near[4]; uint8 Edge[4]; int32 Pair[4][2]; uint8 Corner[4]; }; // Near: steps to the four places beside; Edge: the same as ways; Pair: which two belong to a corner; Corner: which corner of the model's face that is
const FSide* Sides()
{
	static const TArray<FSide> All = []
	{
		static const uint8 Edges[6][4] = { { 4, 5, 2, 3 }, { 5, 4, 2, 3 }, { 1, 0, 5, 4 }, { 4, 5, 0, 1 }, { 1, 0, 2, 3 }, { 0, 1, 2, 3 } }, First[6] = { 0, 2, 3, 0, 3, 1 }; TArray<FSide> A; A.SetNum(6);
		for (int32 D = 0; D < 6; ++D) for (int32 K = 0; K < 4; ++K) { FSide& S = A[D]; S.Edge[K] = Edges[D][K]; S.Near[K] = To[Edges[D][K]]; S.Pair[K][0] = K / 2; S.Pair[K][1] = K == 0 || K == 3 ? 3 : 2; S.Corner[K] = (First[D] + K) & 3; } return A;
	}(); return All.GetData();
}
struct FFaceLight { uint8 Bright[4]; int32 Light[4]; };
struct FReach { float Low[3], High[3]; bool bWhole, bAtSide; }; // of a face in its block; bWhole: it fills the side, bAtSide: it lies on the side of the block, so the place in front of it lights it

FReach ReachOf(const FMCBakedQuad& Q, const FMCRenderState& S)
{
	FReach R; for (int32 A = 0; A < 3; ++A) { R.Low[A] = FMath::Min(FMath::Min(Q.Pos[A], Q.Pos[3 + A]), FMath::Min(Q.Pos[6 + A], Q.Pos[9 + A])); R.High[A] = FMath::Max(FMath::Max(Q.Pos[A], Q.Pos[3 + A]), FMath::Max(Q.Pos[6 + A], Q.Pos[9 + A])); }
	constexpr float E = 1e-4f; const int32 Own = Q.Dir < 2 ? 1 : Q.Dir < 4 ? 2 : 0; R.bWhole = true; for (int32 A = 0; A < 3; ++A) if (A != Own) R.bWhole &= R.Low[A] < E && R.High[A] > 1 - E; R.bAtSide = R.Low[Own] == R.High[Own] && ((Q.Dir & 1 ? R.High[Own] > 1 - E : R.Low[Own] < E) || S.Flags & FMCRenderState::CollisionFull); return R;
}
int32 Mean(int32 A, int32 B, int32 C, int32 Mid) // dark places are solid blocks: beside a lit place they take its light, else every wall would have a black rim
{
	if (((Mid >> 20 & 15) | 0) > 2 || (Mid >> 4 & 15) > 2) for (int32* P : { &A, &B, &C }) if (!*P) *P = Mid; else if (!(*P >> 20 & 15)) *P |= Mid & 0xFF0000; return (A + B + C + Mid) >> 2 & 0xFF00FF;
}
uint8 Byte(float V) { return (uint8)(int32)(V * 255); }

void Soft(const FMCSurround& S, const FMCRenderState& Me, int32 I, const FMCBakedQuad& Q, float Shade, FFaceLight& Out)
{
	const FReach R = ReachOf(Q, Me); const FSide& Side = Sides()[Q.Dir]; const int32 Ahead = I + To[Q.Dir], Base = R.bAtSide ? Ahead : I; const int32 Mid = S.Seen[R.bAtSide || !(S.Is[Ahead]->Flags & FMCRenderState::SolidRender) ? Ahead : I]; const float MidShade = S.Is[Base]->Shade; float Bright[4]; int32 Light[4]; bool bThrough[4];
	for (int32 K = 0; K < 4; ++K) bThrough[K] = (S.Is[Base + Side.Near[K] + To[Q.Dir]]->Flags & FMCRenderState::LightPermeable) != 0;
	for (int32 K = 0; K < 4; ++K)
	{
		const int32 A = Side.Pair[K][0], B = Side.Pair[K][1], Pa = Base + Side.Near[A], Pb = Base + Side.Near[B], Pc = bThrough[A] || bThrough[B] ? Pa + Side.Near[B] : Base + Side.Near[0]; // behind two walls nothing is seen of the fourth place
		Bright[K] = (S.Is[Pb]->Shade + S.Is[Pa]->Shade + S.Is[Pc]->Shade + MidShade) * 0.25f; Light[K] = Mean(S.Seen[Pb], S.Seen[Pa], S.Seen[Pc], Mid);
	}
	if (R.bWhole) { for (int32 K = 0; K < 4; ++K) { Out.Bright[Side.Corner[K]] = (uint8)(Byte(Bright[K]) * Shade); Out.Light[Side.Corner[K]] = Light[K]; } return; }
	const auto Close = [&R](uint8 Way, bool bNear) { const int32 A = Way < 2 ? 1 : Way < 4 ? 2 : 0; const float V = Way & 1 ? R.High[A] : R.Low[A]; return bNear ? V : 1 - V; }; // a small face takes from all four corners of the side, as far as it lies towards each
	for (int32 K = 0; K < 4; ++K)
	{
		float B = 0, Sky = 0, Lamps = 0; const uint8 A0 = Side.Edge[Side.Pair[K][0]], B0 = Side.Edge[Side.Pair[K][1]]; for (int32 J = 0; J < 4; ++J) { const uint8 A1 = Side.Edge[Side.Pair[J][0]], B1 = Side.Edge[Side.Pair[J][1]]; const float W = Close(A0, A1 & 1) * Close(B0, B1 & 1); B += Bright[J] * W; Sky += (Light[J] >> 16) * W; Lamps += (Light[J] & 255) * W; }
		Out.Bright[Side.Corner[K]] = (uint8)(Byte(FMath::Clamp(B, 0.0f, 1.0f)) * Shade); Out.Light[Side.Corner[K]] = ((int32)Lamps & 255) | ((int32)Sky & 255) << 16;
	}
}

// ---- the faces of a block ----
struct FFaces
{
	const FMCModelStore& Models; const FMCWorldAccess* World; FMCChunkMeshData& Out; const bool bNether, bFar, bSoft, bHoles; TFunctionRef<FColor(int32 Kind, int32 X, int32 Y, int32 Z)> Tint; TArray<const FMCModelPart*, TInlineAllocator<8>> Parts;

	bool Shows(const FMCSurround& S, int32 I, int32 Way, bool bLeaves) const { return Models.ShouldRenderFace(*S.Is[I], *S.Is[I + To[Way]], Way) && !(bLeaves && bFar && Trait(S.State[I + To[Way]]) & IsLeaves); } // far away nobody sees into a tree
	void Add(const FMCSurround& S, int32 I, const FIntVector& At, const FVector3f& Origin)
	{
		const FMCRenderState& Me = *S.Is[I]; const FMCStateModel* Model = Models.Model(S.State[I]); if (!Model || !Model->bAnyQuads || (Model->bHides && S.Buried(I))) return;
		const uint8 Traits = Trait(S.State[I]); const bool bLeaves = Traits & IsLeaves; int32 Known = 0, Shown = 0; if (Model->bHides) { for (int32 D = 0; D < 6; ++D) Shown |= Shows(S, I, D, bLeaves) << D; Known = 63; if (!Shown) return; } // most blocks have no face to show
		Parts.Reset(); Models.Collect(*Model, Me, At.X, At.Y, At.Z, Parts); if (!Parts.Num()) return; const FVector3f Shift = Origin + FMCModelStore::Offset(Me, At.X, At.Z) * 16; const bool bSmooth = bSoft && !Me.LightEmission && Parts[0]->bAO; const int32 From = Out.SolidVerts.Num();
		const uint8 Mark = bLeaves && !bHoles ? 0 : Traits & IsSnow && Trait(S.State[I + To[0]]) & IsLeaves ? SnowOnLeaves : 255; FColor Tints[2]; int32 Tinted = 0; FFaceLight L;
		for (const FMCModelPart* Part : Parts) for (const FMCBakedQuad& Q : Part->Quads)
		{
			if (Q.Tile == 0xFFFF) continue; if (Q.Cull >= 0) { const int32 Bit = 1 << Q.Cull; if (!(Known & Bit)) { Known |= Bit; if (Shows(S, I, Q.Cull, bLeaves)) Shown |= Bit; } if (!(Shown & Bit)) continue; }
			const float Shade = MCFace_Shade(Q.ShadeDir >= 0 ? Q.ShadeDir : Q.Dir, bNether);
			if (bSmooth) Soft(S, Me, I, Q, Shade, L); else { const int32 P = Q.Cull >= 0 ? I + To[Q.Cull] : ReachOf(Q, Me).bAtSide ? I + To[Q.Dir] : I; const int32 One = FMCSurround::With(Me, S.Raw[P]); const uint8 B = Byte(Shade); for (int32 K = 0; K < 4; ++K) { L.Light[K] = One; L.Bright[K] = B; } }
			FColor T = FColor::White; if (Q.Tint == 0 || Q.Tint == 1) { FColor& C = Tints[Q.Tint]; if (!(Tinted >> Q.Tint & 1)) { Tinted |= 1 << Q.Tint; const auto& K = Me.Tint[Q.Tint]; C = K.Kind == 0 ? FColor::White : K.Kind == 1 ? FColor(K.R, K.G, K.B) : K.Kind == 6 ? Tint(FMCTints::Grass, At.X, At.Y - 1, At.Z) : Tint(K.Kind, At.X, At.Y, At.Z); } T = C; }
			const bool bSemi = Q.Layer == 2 && !bLeaves; TArray<FMCVertex>& Verts = bSemi ? Out.SemiVerts : Out.SolidVerts; TArray<int32>& Tris = bSemi ? Out.SemiTris : Out.SolidTris; const int32 Base = Verts.AddUninitialized(4); FMCVertex* V = &Verts[Base];
			for (int32 K = 0; K < 4; ++K, ++V)
			{
				const int32 B = L.Bright[K], C = L.Light[K], Glow = Q.Emission << 4; const auto Dim = [B](uint8 X) { return (uint8)((X * B + 127) / 255); }; V->Pos = FVector3f(Q.Pos[K * 3], Q.Pos[K * 3 + 1], Q.Pos[K * 3 + 2]) * 16 + Shift; V->UV = FVector2f(Q.AU[K], Q.AV[K]); V->Tile = Q.Tile; V->Color = FColor(Dim(T.R), Dim(T.G), Dim(T.B), Mark);
				if (Glow) { V->BlockLight = (uint8)FMath::Max(C & 240, Glow); V->SkyLight = (uint8)FMath::Max(C >> 16 & 240, Glow); } else { V->BlockLight = (uint8)C; V->SkyLight = (uint8)(C >> 16); }
			}
			const int32 New = Tris.AddUninitialized(6); int32* Tri = &Tris[New]; for (const int32 K : { 0, 1, 2, 0, 2, 3 }) *Tri++ = Base + K;
		}
		if (!(Traits & IsHanging) || !World) return; int32 D, T; if (MCHang_At(S.State[I], [&](int32 N) { return World->GetStateId(At.X, At.Y + N, At.Z); }, D, T)) for (int32 K = From; K < Out.SolidVerts.Num(); ++K) { FMCVertex& V = Out.SolidVerts[K]; V.Color.A = MCHang_Mark(At, S.State[I], *World, (V.Pos.Y - Origin.Y) / 16, D, T); }
	}
};
}

FMCChunkMeshData FMC_BuildChunkMesh(const FMCChunk& Chunk, const UMCBlockRegistry& Reg, const FMCWorldAccess& World, bool bFar)
{
	FMCChunkMeshData Out; if (!Reg.bLoaded) return Out; static thread_local TUniquePtr<FMCSurround> Round; if (!Round) Round = MakeUnique<FMCSurround>(); FMCSurround& S = *Round; static thread_local int32 Usual = 0; Out.SolidVerts.Reserve(Usual); Out.SolidTris.Reserve(Usual / 4 * 6);
	const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bSky = Env.HasSkyLight(), bNether = Env.NetherShade(); const int32 X0 = Chunk.ChunkX * 16, Z0 = Chunk.ChunkZ * 16; FMCTints Tints(World, X0, Z0, CVarMCBiomeBlendRadius.GetValueOnAnyThread()); FMCFluids Fluids(Out, bNether);
	FFaces Faces{ FMCModelStore::Get(), &World, Out, bNether, bFar, CVarMCAO.GetValueOnAnyThread() != 0, CVarMCCutoutLeaves.GetValueOnAnyThread() != 0, [&Tints](int32 Kind, int32 X, int32 Y, int32 Z) { return Tints.At(Kind, X, Y, Z); } };
	for (int32 I = 0; I < Chunk.Sections.Num(); ++I)
	{
		const FMCSection& Section = Chunk.Sections[I]; if (Section.bSingle ? !Section.SingleStateId : !Section.NonEmptyCount) continue; const int32 Y0 = (Chunk.MinSectionY + I) * 16; S.Read(World, X0, Y0, Z0, bSky);
		for (int32 Y = 0; Y < 16; ++Y) for (int32 Z = 0; Z < 16; ++Z) for (int32 X = 0, P = FMCSurround::At(0, Y, Z); X < 16; ++X, ++P)
		{
			const uint32 State = S.State[P]; if (!State) continue; const FIntVector At(X0 + X, Y0 + Y, Z0 + Z); const FVector3f Origin(X * 16.0f, At.Y * 16.0f, Z * 16.0f); // corners are counted from the column, 16 to a block; the column itself stands at its place in the world
			if (const uint8 Fluid = S.Is[P]->Fluid) { const int32 Mod = S.Is[P]->Other - 1; const MCModModels::FFluid* Of = MCModModels::Fluids().IsValidIndex(Mod) ? &MCModModels::Fluids()[Mod] : nullptr; const auto K = Of ? Of->Kind : 0; Fluids.Add(S, P, Origin, Of ? K == 0 ? FColor::White : K == 1 ? Of->Color : Tints.At(K, At.X, At.Y, At.Z) : Fluid == 2 ? FColor::White : Tints.At(FMCTints::Water, At.X, At.Y, At.Z)); } if (const EMCSpecial Kind = MCSpecial_KindOf(State); Kind != EMCSpecial::None) Out.Specials.Add({ At.X, At.Y, At.Z, State, Kind }); Faces.Add(S, P, At, Origin);
		}
	}
	Usual = Out.SolidVerts.Num(); return Out;
}

FMCChunkMeshData FMC_BuildSingleBlock(uint32 State, int32 X, int32 Y, int32 Z, const FMCWorldAccess& World) // alone in the air, with the light and the colours of a place in the world; corners are counted from the block
{
	static TUniquePtr<FMCSurround> Alone; const FMCModelStore& Models = FMCModelStore::Get(); if (!Alone) Alone = MakeUnique<FMCSurround>(); FMCSurround& S = *Alone; const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bSky = Env.HasSkyLight(); for (int32 I = 0; I < FMCSurround::All; ++I) { S.State[I] = 0; S.Is[I] = &Models.State(0); }
	constexpr int32 M = 8; const int32 Mid = FMCSurround::At(M, M, M); S.State[Mid] = State; S.Is[Mid] = &Models.State(State); for (int32 C = -2; C < 3; ++C) for (int32 B = -2; B < 3; ++B) for (int32 A = -2; A < 3; ++A) { const int32 I = FMCSurround::At(M + A, M + B, M + C); S.Raw[I] = (uint8)((bSky ? World.GetSkyLight(X + A, Y + B, Z + C) << 4 : 0) | World.GetBlockLight(X + A, Y + B, Z + C)); S.Seen[I] = FMCSurround::With(*S.Is[I], S.Raw[I]); }
	const auto Colors = MCBiomeColors(); const int32 Biome = World.GetBiomeId(X, Y, Z); const bool bKnown = Colors && Colors->Grass.IsValidIndex(Biome); FMCChunkMeshData Out;
	FFaces{ Models, nullptr, Out, Env.NetherShade(), false, CVarMCAO.GetValueOnAnyThread() != 0, CVarMCCutoutLeaves.GetValueOnAnyThread() != 0, [&](int32 Kind, int32 A, int32, int32 B) { return !bKnown ? FColor::White : Kind == FMCTints::Grass ? MCBiome_GrassAt(*Colors, Biome, A, B) : (Kind == FMCTints::Foliage ? Colors->Foliage : Kind == FMCTints::Dry ? Colors->Dry : Colors->Water)[Biome]; } }.Add(S, Mid, FIntVector(X, Y, Z), FVector3f::ZeroVector); return Out;
}
