#include "Render/MCMips.h"

namespace
{
constexpr int32 Alpha = 3;
struct FLight // between the bytes of a picture and the light they stand for: mixing is only right in light
{
	float Of[256]; uint8 Byte[4096]; FLight() { for (int32 I = 0; I < 256; ++I) { const float V = I / 255.0f; Of[I] = V < 0.04045f ? V / 12.92f : FMath::Pow((V + 0.055f) / 1.055f, 2.4f); } for (int32 I = 0; I < 4096; ++I) { const float V = I / 4095.0f; Byte[I] = (uint8)FMath::RoundToInt32(255 * (V < 0.0031308f ? V * 12.92f : 1.055f * FMath::Pow(V, 1 / 2.4f) - 0.055f)); } }
	uint8 Back(float V) const { return Byte[(int32)(FMath::Clamp(V, 0.0f, 1.0f) * 4095 + 0.5f)]; }
}; const FLight Light;
struct FShare // how much of a picture is there if everything under some alpha is left out; between four pixels it is looked at in 16 places
{
	static constexpr int32 Bins = 4096; TArray<int32> Above; int64 All = 0;
	FShare(const TArray<uint8>& Px, int32 W, int32 H)
	{
		Above.SetNumZeroed(Bins + 1); auto A = [&](int32 X, int32 Y) { return Px[(Y * W + X) * 4 + Alpha] / 255.0f; }; for (int32 Y = 0; Y + 1 < H; ++Y) for (int32 X = 0; X + 1 < W; ++X) for (int32 S = 0; S < 16; ++S) { const float U = (S % 4 + 0.5f) / 4, V = (S / 4 + 0.5f) / 4; ++Above[(int32)(FMath::BiLerp(A(X, Y), A(X + 1, Y), A(X, Y + 1), A(X + 1, Y + 1), U, V) * (Bins - 1) + 0.5f)]; ++All; } for (int32 I = Bins - 1; I >= 0; --I) Above[I] += Above[I + 1];
	}
	float Over(float Limit) const { return All ? Above[FMath::Clamp(FMath::FloorToInt32(Limit * (Bins - 1) + 0.5f) + 1, 0, Bins)] / (float)All : 0; }
};
void Keep(TArray<uint8>& Px, int32 W, int32 H, float Want, float Limit, float Bias) // makes the alpha stronger or weaker until as much is there as in the big picture
{
	const FShare S(Px, W, H); float Lo = 0, Hi = 4, Try = 1, Best = 1, Off = MAX_flt; for (int32 I = 0; I < 5; ++I) { const float Is = Try > 0 ? S.Over(Limit / Try) : 0; if (FMath::Abs(Is - Want) < Off) { Off = FMath::Abs(Is - Want); Best = Try; } if (Is == Want) break; (Is < Want ? Lo : Hi) = Try; Try = (Lo + Hi) / 2; } for (int32 I = Alpha; I < Px.Num(); I += 4) Px[I] = (uint8)FMath::Clamp(Px[I] * Best + (Bias + 0.025f) * 255, 0.0f, 255.0f);
}
}
void MCMips_Spread(TArray<uint8>& Px, int32 W, int32 H)
{
	TArray<int32> Edge, Next; TBitArray<> Has(false, W * H); for (int32 I = 0; I < W * H; ++I) if (Px[I * 4 + Alpha]) { Has[I] = true; Edge.Add(I); } while (Edge.Num()) { Next.Reset(); for (const int32 I : Edge) { const int32 X = I % W; const TPair<bool, int32> Sides[] = { { X + 1 < W, I + 1 }, { X > 0, I - 1 }, { I + W < W * H, I + W }, { I >= W, I - W } }; for (const auto& S : Sides) if (S.Key && !Has[S.Value]) { Has[S.Value] = true; FMemory::Memcpy(&Px[S.Value * 4], &Px[I * 4], Alpha); Next.Add(S.Value); } } Swap(Edge, Next); } // outwards, one ring after the other
}
void MCMips_Shade(TArray<uint8>& Px, int32 W, int32 H)
{
	const uint8* Dark = nullptr; auto Sum = [](const uint8* P) { return P[0] + P[1] + P[2]; }; for (int32 I = 0; I < W * H; ++I) if (const uint8* P = &Px[I * 4]; P[Alpha] && (!Dark || Sum(P) < Sum(Dark))) Dark = P; uint8 C[3] = { 191, 191, 191 }; if (Dark) for (int32 K = 0; K < 3; ++K) C[K] = (uint8)(Dark[K] * 3 / 4); for (int32 I = 0; I < W * H; ++I) if (!Px[I * 4 + Alpha]) FMemory::Memcpy(&Px[I * 4], C, 3);
}
void MCMips_Make(const TArray<uint8>& From, int32 FromW, const FIntRect& Part, bool bHoles, const FMCMipLook& Look, int32 Levels, TArray<TArray<uint8>>& Out)
{
	int32 W = Part.Width(), H = Part.Height(); Out.Reset(); Out.SetNum(Levels + 1); Out[0].SetNumUninitialized(W * H * 4); for (int32 Y = 0; Y < H; ++Y) FMemory::Memcpy(&Out[0][Y * W * 4], &From[((int64)(Part.Min.Y + Y) * FromW + Part.Min.X) * 4], W * 4); if (Look.How != FMCMipLook::Auto) bHoles = Look.How != FMCMipLook::Mean; const float Limit = Look.How == FMCMipLook::Strict ? 0.3f : 0.5f, Want = bHoles ? FShare(Out[0], W, H).Over(Limit) : 0;
	const int32 Fits = Part.Min.X | Part.Min.Y | W | H; const bool bDark = Look.How == FMCMipLook::Dark; for (int32 L = 1; L <= Levels && W > 1 && H > 1; ++L, W /= 2, H /= 2)
	{
		const TArray<uint8>& Big = Out[L - 1]; TArray<uint8>& Small = Out[L]; const int32 Nw = W / 2, Nh = H / 2; const bool bEven = Fits % (1 << L) == 0; Small.SetNumUninitialized(Nw * Nh * 4); for (int32 Y = 0; Y < Nh; ++Y) for (int32 X = 0; X < Nw; ++X)
		{
			const uint8* A = &Big[(Y * 2 * W + X * 2) * 4]; uint8* To = &Small[(Y * Nw + X) * 4]; if (!bEven) { FMemory::Memcpy(To, A, 4); continue; } const uint8* Four[] = { A, A + 4, A + W * 4, A + W * 4 + 4 }; float Sum[4] = {}; int32 Seen = 0; for (const uint8* P : Four) { Seen += P[Alpha]; if (bDark && !P[Alpha]) continue; for (int32 K = 0; K < 4; ++K) Sum[K] += Light.Of[P[K]]; } for (int32 K = 0; K < 4; ++K) To[K] = Light.Back(Sum[K] / 4); if (!bDark) To[Alpha] = (uint8)(Seen / 4);
		}
		if (bHoles) Keep(Small, Nw, Nh, Want, Limit, Look.Bias);
	}
}
