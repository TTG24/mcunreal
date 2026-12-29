#include "MCTerrainFaces.h"
#include "MCMem.h"
#include "MCTerrainGpu.h"
#include "RHICommandList.h"
#include "RHIStaticStates.h"
#include "HAL/IConsoleManager.h"
#include "Hash/CityHash.h"

DEFINE_LOG_CATEGORY_STATIC(LogMCFaces, Log, All);
static TAutoConsoleVariable<int32> CVarFaceLimit(TEXT("mc.terrain.kinds"), 0, TEXT("test: a table counts as full with so many entries; 0: its real size"));

static TAutoConsoleVariable<int32> CVarFaceCheck(TEXT("mc.terrain.check"), 0, TEXT("test: unpacks every face again and counts what is not the same"));

// A table that only grows, in two halves. Entries never move, so they are read without a lock.
template <class TEntry> struct TMCKinds
{
	static constexpr int32 Shards = 64, BlockBits = 12; const uint32 HalfSize; const TCHAR* Name; TArray<TEntry*> Blocks; FCriticalSection BlockLock, FreshLock; TArray<uint32> Fresh; std::atomic<uint32> Next[2] = { 0, 0 };
	struct FShard { FCriticalSection Lock; TArray<uint32> Seats; int32 Used = 0; }; /* open places, a number and 8 bits of its hash each; 0xffffffff: free */ FShard Shard[2][Shards]; FBufferRHIRef Buffer; FShaderResourceViewRHIRef View; uint32 Room = 0;
	TMCKinds(const TCHAR* N, uint32 Half) : HalfSize(Half), Name(N) { Blocks.SetNumZeroed((Half * 2) >> BlockBits); }
	const TEntry& At(uint32 I) const { return Blocks[I >> BlockBits][I & ((1 << BlockBits) - 1)]; }
	uint32 Find(const TEntry& E, uint32 Half, bool& bFull)
	{
		const uint64 H = CityHash64((const char*)&E, sizeof(E)); FShard& S = Shard[Half][H >> 58]; FScopeLock Lock(&S.Lock);
		if (S.Used * 4 >= S.Seats.Num() * 3) { TArray<uint32> Old = MoveTemp(S.Seats); S.Seats.Init(~0u, FMath::Max(1024, Old.Num() * 2)); for (const uint32 K : Old) if (K != ~0u) { const uint64 G = CityHash64((const char*)&At(K & 0xffffff), sizeof(E)); uint32 P = (uint32)(G >> 8) & (S.Seats.Num() - 1); while (S.Seats[P] != ~0u) P = (P + 1) & (S.Seats.Num() - 1); S.Seats[P] = K; } }
		const uint32 Tag = (uint32)H << 24, Mask = S.Seats.Num() - 1; uint32 Seat = (uint32)(H >> 8) & Mask; for (; S.Seats[Seat] != ~0u; Seat = (Seat + 1) & Mask) if ((S.Seats[Seat] & 0xff000000) == Tag) if (const uint32 K = S.Seats[Seat] & 0xffffff; !FMemory::Memcmp(&At(K), &E, sizeof(E))) return K;
		uint32 N = Next[Half].fetch_add(1); const uint32 Limit = CVarFaceLimit.GetValueOnAnyThread() > 0 ? FMath::Min((uint32)CVarFaceLimit.GetValueOnAnyThread(), HalfSize) : HalfSize; if (N >= Limit - Limit / 8) bFull = true; if (N >= HalfSize) { Next[Half] = HalfSize; N = HalfSize - 1; } // past the end nothing breaks, faces only look wrong until they are made anew
		const uint32 I = Half * HalfSize + N; { FScopeLock B(&BlockLock); TEntry*& P = Blocks[I >> BlockBits]; if (!P) P = (TEntry*)FMemory::MallocZeroed(sizeof(TEntry) << BlockBits); P[I & ((1 << BlockBits) - 1)] = E; }
		S.Seats[Seat] = Tag | I; ++S.Used; { FScopeLock F(&FreshLock); Fresh.Add(I); } return I;
	}
	void Empty(uint32 Half) { for (FShard& S : Shard[Half]) { FScopeLock L(&S.Lock); S.Seats.Empty(); S.Used = 0; } Next[Half] = 0; }
	void Send(FRHICommandListImmediate& R)
	{
		TArray<uint32> New; { FScopeLock F(&FreshLock); New = MoveTemp(Fresh); Fresh.Reset(); } if (!New.Num() && Buffer) return; New.Sort(); const uint32 Need = New.Num() ? New.Last() + 1 : 1, Stride = sizeof(TEntry) == sizeof(FMCShade) ? 12 : 16;
		if (Need > Room)
		{
			uint32 To = FMath::Max(Room, 65536u); while (To < Need) To *= 2; To = FMath::Min(To, HalfSize * 2); Buffer = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(Name, To * sizeof(TEntry), Stride).AddUsage(EBufferUsageFlags::ShaderResource | EBufferUsageFlags::Static).SetInitialState(ERHIAccess::SRVMask));
			if (Room) { New.Reset(); for (uint32 h = 0; h < 2; ++h) for (uint32 i = 0, N = FMath::Min(Next[h].load(), HalfSize); i < N; ++i) if (const uint32 I = h * HalfSize + i; I < To && Blocks[I >> BlockBits]) New.Add(I); } // all of them again: small buffers may lie in one resource, and the card cannot copy within one
			View = R.CreateShaderResourceView(Buffer, FRHIViewDesc::CreateBufferSRV().SetTypeFromBuffer(Buffer)); Room = To;
		}
		if (!New.Num()) return; const uint32 Bytes = New.Num() * sizeof(TEntry); FBufferRHIRef Staging = R.CreateBuffer(FRHIBufferCreateDesc::CreateStructured(TEXT("MCFaces.Upload"), Bytes, Stride).AddUsage(EBufferUsageFlags::Volatile | EBufferUsageFlags::ShaderResource).SetInitialState(ERHIAccess::CopySrc));
		TEntry* To = (TEntry*)R.LockBuffer(Staging, 0, Bytes, RLM_WriteOnly); for (int32 i = 0; i < New.Num(); ++i) FMemory::Memcpy(&To[i], &At(New[i]), sizeof(TEntry)); R.UnlockBuffer(Staging);
		R.Transition(FRHITransitionInfo(Buffer, ERHIAccess::SRVMask, ERHIAccess::CopyDest)); for (int32 i = 0; i < New.Num();) { int32 j = i + 1; while (j < New.Num() && New[j] == New[j - 1] + 1) ++j; R.CopyBufferRegion(Buffer, (uint64)New[i] * sizeof(TEntry), Staging, (uint64)i * sizeof(TEntry), (uint64)(j - i) * sizeof(TEntry)); i = j; } R.Transition(FRHITransitionInfo(Buffer, ERHIAccess::CopyDest, ERHIAccess::SRVMask));
	}
};

static TMCKinds<FMCShape>& ShapeTable() { static TMCKinds<FMCShape> T(TEXT("MCFaces.Shapes"), 512 * 1024); return T; }   // 20 bits
static TMCKinds<FMCShade>& ShadeTable() { static TMCKinds<FMCShade> T(TEXT("MCFaces.Shades"), 8 * 1024 * 1024 - 4096); return T; } // 24 bits, and never the number that means free
static TMCKinds<FMCHue>& HueTable() { static TMCKinds<FMCHue> T(TEXT("MCFaces.Hues"), 2 * 1024 * 1024); return T; }
static std::atomic<uint32> GHalf{ 0 }; static std::atomic<int32> GFull{ 0 }, GUsed[2] = { 0, 0 }; // GFull: 0 fine, 1 to be told, 2 told

static uint32 MCFaces_Octahedral(const FVector3f& V) { FVector3f N = V / FMath::Max(FMath::Abs(V.X) + FMath::Abs(V.Y) + FMath::Abs(V.Z), 1e-9f); FVector2f O(N.X, N.Y); if (N.Z < 0) O = FVector2f((1 - FMath::Abs(N.Y)) * (N.X >= 0 ? 1 : -1), (1 - FMath::Abs(N.X)) * (N.Y >= 0 ? 1 : -1)); const auto C = [](float F) { return (uint32)FMath::Clamp(FMath::RoundToInt32((F * 0.5f + 0.5f) * 65535.0f), 0, 65535); }; return C(O.X) | C(O.Y) << 16; }

uint32 MCFaces::Now() { return GHalf; }
FMCGpuQuad MCFaces::Pack(const FMCGpuVertex* V, uint32 Half)
{
	int32 P[4][3], Lo[3] = { 65535, 65535, 65535 }; for (int32 k = 0; k < 4; ++k) { P[k][0] = V[k].PosXY & 0xffff; P[k][1] = V[k].PosXY >> 16; P[k][2] = V[k].PosZLight & 0xffff; for (int32 a = 0; a < 3; ++a) Lo[a] = FMath::Min(Lo[a], P[k][a]); }
	int32 Cell[3]; for (int32 a = 0; a < 3; ++a) Cell[a] = FMath::Clamp((Lo[a] - 2048) >> 11, 0, 15); FMCShape S; FMCShade D; FMCHue Hu; const auto U = [V](int32 k, int32 a) { return (int32)(a ? V[k].UV >> 16 : V[k].UV & 0xffff); };
	const FVector3f A(P[0][0], P[0][1], P[0][2]), N = ((FVector3f(P[1][0], P[1][1], P[1][2]) - A) ^ (FVector3f(P[2][0], P[2][1], P[2][2]) - A)).GetSafeNormal(); const uint32 Way = MCFaces_Octahedral(N);
	for (int32 k = 0; k < 4; ++k)
	{
		uint32 In = 0; for (int32 a = 0; a < 2; ++a) { const int32 T = U(0, a) + U(2, a) - 2 * U(k, a); In |= (T > 0 ? 1u : T < 0 ? 2u : 0u) << a * 2; } // towards the middle of the face, by 1/100 texel (MCTerrainVertexFactory.ush)
		S.W[k * 4] = (uint32)(P[k][0] - Cell[0] * 2048) | (uint32)(P[k][1] - Cell[1] * 2048) << 16; S.W[k * 4 + 1] = (uint32)(P[k][2] - Cell[2] * 2048) | In << 16; S.W[k * 4 + 2] = V[k].UV; S.W[k * 4 + 3] = Way;
		Hu.W[k] = V[k].Color; D.W[1] |= (V[k].PosZLight >> 16 & 0xff) << k * 8; D.W[2] |= (V[k].PosZLight >> 24) << k * 8;
	}
	bool bFull = false; FMCGpuQuad Q; Q.Shape = ShapeTable().Find(S, Half, bFull) | (uint32)Cell[0] << 20 | (uint32)Cell[1] << 24 | (uint32)Cell[2] << 28; D.W[0] = HueTable().Find(Hu, Half, bFull); Q.Shade = ShadeTable().Find(D, Half, bFull);
	if (CVarFaceCheck.GetValueOnAnyThread()) { static std::atomic<int64> All{ 0 }, Bad{ 0 }; FMCGpuVertex W[4]; Unpack(Q, W); if (FMemory::Memcmp(W, V, sizeof(W))) ++Bad; if (++All % 1000000 == 0) UE_LOG(LogMCFaces, Log, TEXT("FACECHECK: %lld faces, %lld came back different"), All.load(), Bad.load()); }
	if (bFull && GFull == 0 && GUsed[Half ^ 1] == 0) { int32 Was = 0; GFull.compare_exchange_strong(Was, 1); } return Q;
}

void MCFaces::Unpack(const FMCGpuQuad& Q, FMCGpuVertex* V)
{
	const FMCShape& S = ShapeTable().At(Q.Shape & 0xfffff); const FMCShade& D = ShadeTable().At(Q.Shade); const FMCHue& Hu = HueTable().At(D.W[0]); const uint32 X = (Q.Shape >> 20 & 15) * 2048, Y = (Q.Shape >> 24 & 15) * 2048, Z = (Q.Shape >> 28) * 2048;
	for (int32 k = 0; k < 4; ++k) { V[k].PosXY = ((S.W[k * 4] & 0xffff) + X) | ((S.W[k * 4] >> 16) + Y) << 16; V[k].PosZLight = ((S.W[k * 4 + 1] & 0xffff) + Z) | (D.W[1] >> k * 8 & 0xff) << 16 | (D.W[2] >> k * 8 & 0xff) << 24; V[k].UV = S.W[k * 4 + 2]; V[k].Color = Hu.W[k]; }
}

bool MCFaces::Valid(const FMCGpuQuad& Q) { const uint32 S = Q.Shape & 0xfffff; if (Q.Shade >= ShadeTable().HalfSize * 2 || !ShapeTable().Blocks[S >> 12] || !ShadeTable().Blocks[Q.Shade >> 12]) return false; const uint32 H = ShadeTable().At(Q.Shade).W[0]; return H < HueTable().HalfSize * 2 && HueTable().Blocks[H >> 12]; }
void MCFaces::Upload(FRHICommandListImmediate& R) { ShapeTable().Send(R); HueTable().Send(R); ShadeTable().Send(R); }
FRHIShaderResourceView* MCFaces::Shapes() { return ShapeTable().View; }
FRHIShaderResourceView* MCFaces::Shades() { return ShadeTable().View; }
FRHIShaderResourceView* MCFaces::Hues() { return HueTable().View; }
void MCFaces::Uses(uint32 H, int32 By)
{
	const int32 Left = GUsed[H & 1] += By; if (Left > 0 || By > 0 || GFull != 2 || (H & 1) == GHalf) return; // nobody stands on the old half any more
	ShapeTable().Empty(H & 1); ShadeTable().Empty(H & 1); HueTable().Empty(H & 1); GFull = 0; UE_LOG(LogMCFaces, Log, TEXT("FACES: the old half of the tables is empty again"));
}
bool MCFaces::TakeFull()
{
	int32 One = 1; if (!GFull.compare_exchange_strong(One, 2)) return false; GHalf = GHalf ^ 1; UE_LOG(LogMCFaces, Log, TEXT("FACES: %s; the other half is used from now on"), *Report()); return true;
}
void MCFaces::Release() { ENQUEUE_RENDER_COMMAND(MCFacesRelease)([](FRHICommandListImmediate&) { ShapeTable().Buffer.SafeRelease(); ShapeTable().View.SafeRelease(); ShadeTable().Buffer.SafeRelease(); ShadeTable().View.SafeRelease(); HueTable().Buffer.SafeRelease(); HueTable().View.SafeRelease(); ShapeTable().Room = ShadeTable().Room = HueTable().Room = 0; }); }
FString MCFaces::Report()
{
	const auto& A = ShapeTable(); const auto& B = ShadeTable(); const auto& C = HueTable(); return FString::Printf(TEXT("%u + %u shapes, %u + %u shades, %u + %u colours, tables %d MB on the card"), A.Next[0].load(), A.Next[1].load(), B.Next[0].load(), B.Next[1].load(), C.Next[0].load(), C.Next[1].load(), (int32)(((int64)A.Room * sizeof(FMCShape) + (int64)B.Room * sizeof(FMCShade) + (int64)C.Room * sizeof(FMCHue)) >> 20));
}
