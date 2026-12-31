// MCSkin3D.cpp, see MCSkin3D.h. Every part is made once for each skin: neighbouring pixels lie in one face as far as possible, and sides stand only where the next pixel is empty.
#include "Entity/MCSkin3D.h"
#include "MCUnreal.h"
#include "Entity/MCModelRuntime.h"
#include "Player/MCOptions.h"

bool MCWorldTexture_Pixels(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // Entity/MCModelDraw.cpp

namespace
{
struct FSkin { int32 W = 0, H = 0; TBitArray<> Solid; TMap<const mcm::PartDef*, TUniquePtr<mcm::PartDef>> Parts; }; TMap<FString, TUniquePtr<FSkin>> Skins; const FString* Now = nullptr; int32 Quads = 0; constexpr int32 Most = 400000; // about forty megabytes on the card; whoever comes after that keeps the flat layer

FVector3f V3(const float* A) { return FVector3f(A[0], A[1], A[2]); } FVector3f V3(const mcm::Vertex& V) { return FVector3f(V.x, V.y, V.z); }
struct FKind { const char* Name; float Out, Up; }; // Out: how far the box stands off the body already, Up: how much further it goes. Armour lies 1 off, that of the legs only 0.5
const FKind Kinds[] = { { "hat", 0.5f, 0.35f }, { "jacket", 0.25f, 0.22f }, { "left_sleeve", 0.25f, 0.33f }, { "right_sleeve", 0.25f, 0.33f }, { "left_pants", 0.25f, 0.22f }, { "right_pants", 0.25f, 0.22f } };

struct FSide // one side of the box, counted in the pixels of its picture
{
	const FSkin& S; FVector3f P0, Ax, Ay, N; int32 X0, Y0, Nx, Ny; bool bOk = false, bRight = true, bFlipX = false, bFlipY = false; float U0 = 0, V0 = 0; bool First[4][2] = {};
	FSide(const FSkin& Of, const mcm::Polygon& G) : S(Of), N(V3(G.Normal))
	{
		float A[2] = { 1e9f, 1e9f }, B[2] = { -1e9f, -1e9f }; for (const mcm::Vertex& V : G.V) { A[0] = FMath::Min(A[0], V.u); B[0] = FMath::Max(B[0], V.u); A[1] = FMath::Min(A[1], V.v); B[1] = FMath::Max(B[1], V.v); }
		X0 = FMath::RoundToInt32(A[0] * S.W); Y0 = FMath::RoundToInt32(A[1] * S.H); Nx = FMath::RoundToInt32(B[0] * S.W) - X0; Ny = FMath::RoundToInt32(B[1] * S.H) - Y0; if (Nx < 1 || Ny < 1) return; FVector3f C[2][2]; bool Has[2][2] = {};
		for (int32 I = 0; I < 4; ++I) { First[I][0] = G.V[I].u > (A[0] + B[0]) / 2; First[I][1] = G.V[I].v > (A[1] + B[1]) / 2; C[First[I][0]][First[I][1]] = V3(G.V[I]); Has[First[I][0]][First[I][1]] = true; } if (!Has[0][0] || !Has[0][1] || !Has[1][0] || !Has[1][1]) return;
		P0 = C[0][0]; Ax = (C[1][0] - P0) / (float)Nx; Ay = (C[0][1] - P0) / (float)Ny; bRight = (FVector3f::CrossProduct(V3(G.V[1]) - V3(G.V[0]), V3(G.V[3]) - V3(G.V[0])) | N) > 0; bOk = true;
	}
	FVector3f At(float X, float Y) const { return P0 + Ax * X + Ay * Y; } bool In(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < Nx && Y < Ny; }
	bool Solid(int32 X, int32 Y) const { const int32 A = X0 + X, B = Y0 + Y; return In(X, Y) && A >= 0 && B >= 0 && A < S.W && B < S.H && S.Solid[B * S.W + A]; }
	bool Covers(const FVector3f& P) const // a point on this side: is there a pixel?
	{
		const FVector3f D = P - P0; if (FMath::Abs(D | N) > 0.02f) return false; return Solid(FMath::FloorToInt32((D | Ax) / Ax.SizeSquared()), FMath::FloorToInt32((D | Ay) / Ay.SizeSquared()));
	}
};

void Make(const FSkin& S, const mcm::PartDef& D, const FKind& K, mcm::PartDef& To)
{
	TArray<FSide, TInlineAllocator<6>> Sides; FBox3f Box(ForceInit); for (const mcm::Polygon& G : D.Faces) { Sides.Emplace(S, G); for (const mcm::Vertex& V : G.V) Box += V3(V); } const FVector3f Mid = Box.GetCenter(), Half = Box.GetExtent(), Grow = (Half + FVector3f(K.Up)) / Half; const float Deep = K.Out + K.Up + 0.02f;
	const auto Out = [&](const FVector3f& P) { return Mid + (P - Mid) * Grow; };
	const auto Put = [&](const FVector3f& N, const FVector3f (&P)[4], const FVector2f (&Uv)[4], bool bTurn) { mcm::Polygon& G = To.Faces.emplace_back(); for (int32 I = 0; I < 3; ++I) G.Normal[I] = N[I]; for (int32 I = 0; I < 4; ++I) { const int32 J = bTurn ? (4 - I) & 3 : I; G.V[I] = { P[J].X, P[J].Y, P[J].Z, Uv[J].X / S.W, Uv[J].Y / S.H }; } };
	for (int32 F = 0; F < Sides.Num(); ++F)
	{
		const FSide& A = Sides[F]; if (!A.bOk) continue; TBitArray<> Done(false, A.Nx * A.Ny); const auto Free = [&](int32 X, int32 Y) { return A.Solid(X, Y) && !Done[Y * A.Nx + X]; };
		for (int32 Y = 0; Y < A.Ny; ++Y) for (int32 X = 0; X < A.Nx; ++X) // what one sees from outside, in rectangles as large as they get
		{
			if (!Free(X, Y)) continue; int32 X1 = X + 1, Y1 = Y + 1; while (X1 < A.Nx && Free(X1, Y)) ++X1; for (bool bRow = true; bRow && Y1 < A.Ny;) { for (int32 I = X; I < X1 && bRow; ++I) bRow = Free(I, Y1); if (bRow) ++Y1; } for (int32 J = Y; J < Y1; ++J) for (int32 I = X; I < X1; ++I) Done[J * A.Nx + I] = true;
			FVector3f P[4]; FVector2f Uv[4]; for (int32 I = 0; I < 4; ++I) { const int32 Px = A.First[I][0] ? X1 : X, Py = A.First[I][1] ? Y1 : Y; P[I] = Out(A.At(Px, Py)); Uv[I] = FVector2f(A.X0 + Px, A.Y0 + Py); } Put(A.N, P, Uv, false);
		}
		for (int32 Way = 0; Way < 4; ++Way) // the sides of the pixels: left, right, above, below
		{
			const bool bAcross = Way < 2, bFar = Way & 1; const int32 Lines = bAcross ? A.Nx : A.Ny, Long = bAcross ? A.Ny : A.Nx; const FVector3f N = ((bAcross ? A.Ax : A.Ay) * (bFar ? 1.0f : -1.0f)).GetSafeNormal(); const auto Pixel = [&](int32 L, int32 I) { return bAcross ? A.Solid(L, I) : A.Solid(I, L); };
			const auto Open = [&](int32 L, int32 I) // nothing beside it; over the edge of the box the next side goes on
			{
				if (!Pixel(L, I)) return false; const int32 Beside = L + (bFar ? 1 : -1); if (Beside >= 0 && Beside < Lines) return !Pixel(Beside, I); const float E = L + (bFar ? 1 : 0), M = I + 0.5f; const FVector3f P = (bAcross ? A.At(E, M) : A.At(M, E)) - A.N * 0.4f; for (int32 O = 0; O < Sides.Num(); ++O) if (O != F && Sides[O].bOk && Sides[O].Covers(P)) return false; return true;
			};
			for (int32 L = 0; L < Lines; ++L) for (int32 I = 0; I < Long;)
			{
				if (!Open(L, I)) { ++I; continue; } int32 To1 = I + 1; while (To1 < Long && Open(L, To1)) ++To1; const float E = L + (bFar ? 1 : 0); const FVector3f Pa = Out(bAcross ? A.At(E, I) : A.At(I, E)), Pb = Out(bAcross ? A.At(E, To1) : A.At(To1, E)), In = A.N * -Deep; const FVector3f P[4] = { Pa, Pb, Pb + In, Pa + In };
				const auto Tex = [&](float Along, float Inner) { return bAcross ? FVector2f(A.X0 + L + Inner, A.Y0 + Along) : FVector2f(A.X0 + Along, A.Y0 + L + Inner); }; const float H0 = bFar ? 0.8f : 0.2f, H1 = 1 - H0; const FVector2f Uv[4] = { Tex(I, H0), Tex(To1, H0), Tex(To1, H1), Tex(I, H1) }; // the colour of the pixel that it belongs to
				Put(N, P, Uv, ((FVector3f::CrossProduct(P[1] - P[0], P[3] - P[0]) | N) > 0) != A.bRight); I = To1;
			}
		}
	}
}
}

FMCSkin3D::FMCSkin3D(const FString& Texture, bool bNear) : Was(Now)
{
	Now = nullptr; if (!bNear || !IsInGameThread() || !(Texture.StartsWith(TEXT("mob/skins/")) || Texture.StartsWith(TEXT("mob/player/"))) || GMCOptions.Get(TEXT("skinLayers3d")) <= 0) return; Mine = Texture; Now = &Mine;
}
FMCSkin3D::~FMCSkin3D() { Now = Was; }

const mcm::PartDef& FMCSkin3D::Of(const mcm::PartDef& D)
{
	if (!Now || D.Faces.size() != 6) return D; const FKind* K = Algo::FindByPredicate(Kinds, [&D](const FKind& O) { return D.Name == O.Name; }); if (!K) return D; TUniquePtr<FSkin>& S = Skins.FindOrAdd(*Now);
	if (!S) { S = MakeUnique<FSkin>(); TArray<uint8> Px; if (MCWorldTexture_Pixels(*Now, S->W, S->H, Px) && S->W >= 64 && S->W <= 128 && S->H == S->W && Px.Num() >= S->W * S->H * 4) { S->Solid.Init(false, S->W * S->H); for (int32 I = 0; I < S->W * S->H; ++I) S->Solid[I] = Px[I * 4 + 3] > 25; } else S->W = 0; }
	if (!S->W) return D; if (const TUniquePtr<mcm::PartDef>* P = S->Parts.Find(&D)) return **P; if (Quads > Most) return D; TUniquePtr<mcm::PartDef>& P = S->Parts.Add(&D, MakeUnique<mcm::PartDef>()); P->Name = D.Name; P->Pose = D.Pose; Make(*S, D, *K, *P); Quads += (int32)P->Faces.size();
	UE_LOG(LogMCUnreal, Log, TEXT("SKIN: %s raised, %d faces (%d in all)"), UTF8_TO_TCHAR(D.Name.c_str()), (int32)P->Faces.size(), Quads); return *P;
}
