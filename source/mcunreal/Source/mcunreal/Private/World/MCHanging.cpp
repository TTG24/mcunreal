// MCHanging.cpp: what hangs: chains, lanterns, signs. With ULTRA they swing (MCUltra.ush MCUltraHang). The free numbers of the vertex alpha tell the shader how: 1..120 = 1 + T (T - 1) / 2 + D, T the length of all that hangs
// together in blocks, D how many blocks of it are above this one; 127 = the place it is fixed at. 121 = snow that lies on leaves and goes along with them. 0 and 255 keep their meaning, and every other look reads 1..127 like 255.
#include "World/MCBlock.h"
#include "World/MCChunkMesher.h"

using namespace MCBlk;
enum : uint8 { Stands, Chain, Light, SignBelow, SignBeside };

uint8 MCHang_Kind(uint32 State)
{
	static const TArray<uint8> Kinds = [] { const FKinds& K = FKinds::Get(); TArray<uint8> A; A.SetNumZeroed(K.Of.Num()); for (int32 I = 0; I < A.Num(); ++I) { const FB B{ (uint32)I }; const FString& N = B.Name(); A[I] = B.Is(EF::Hanging) ? SignBelow : B.Is(EF::HangingWall) ? SignBeside : B.Is(EF::Lantern) && B.On(TEXT("hanging")) ? Light : N.EndsWith(TEXT("chain")) && B.Says(TEXT("axis"), TEXT("y")) ? Chain : Stands; } return A; }(); return Kinds.IsValidIndex((int32)State) ? Kinds[State] : 0;
}
bool MCHang_At(uint32 Id, TFunctionRef<uint32(int32)> Rel, int32& D, int32& T) // Rel(n): the block n above (below: negative)
{
	const uint8 Kind = MCHang_Kind(Id); D = 0; T = 1; if (Kind == Stands || Kind == SignBeside) return Kind != Stands; const auto Nothing = [&Rel](int32 N) { const FB B{ Rel(N) }; return B.Air() || B.Is(TEXT("water")); }; const auto Goes = [&Rel](int32 From, int32 Way) { int32 N = 0; while (N < 40 && MCHang_Kind(Rel(From + N * Way)) == Chain) ++N; return N; };
	D = Goes(1, 1); if (Nothing(D + 1)) return false; int32 Below = 0; if (Kind == Chain) { Below = Goes(-1, -1); const uint8 End = MCHang_Kind(Rel(-Below - 1)); if (End == Light || End == SignBelow) ++Below; else if (!Nothing(-Below - 1)) return false; } // fixed to nothing, or held at both ends: it does not move
	const int32 Over = FMath::Max(D + 1 + Below - 15, 0); T = D + 1 + Below - Over; D -= Over; return D >= 0; // a very long one: only its lowest fifteen blocks move
}
uint8 MCHang_Mark(const FIntVector&, uint32 Id, const FMCWorldAccess&, float Up, int32 D, int32 T) { const int32 At = D - (Up >= 0.9999f); return At < 0 || (T == 1 && Up > 0.874f && MCHang_Kind(Id) == SignBeside) ? 127 : (uint8)(1 + T * (T - 1) / 2 + At); }
