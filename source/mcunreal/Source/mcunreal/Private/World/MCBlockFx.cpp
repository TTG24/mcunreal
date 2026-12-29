#include "World/MCBlockFx.h"
#include "Entity/MCEntityHitboxes.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCDebugRenderers.h"
#include "Render/MCGameTestMarkers.h"
#include "World/MCAmbientParticles.h"

namespace
{
struct FFacts { TArray<uint8> Flags; TArray<uint32> Beam; TArray<FString> Sounds; };
const FFacts& Facts_()
{
	static const FFacts All = []
	{
		FFacts F; TArray<uint8> B; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblockfacts.bin"); if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCF1", 4)) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCKFX: cannot load %s"), *Path); return F; }
		int32 At = 4; auto Int = [&] { int32 V; FMemory::Memcpy(&V, &B[At], 4); At += 4; return V; }; for (int32 N = Int(); N > 0; --N) { F.Flags.Add(B[At++]); F.Beam.Add((uint32)Int()); }
		for (int32 N = Int(); N > 0; --N) { const int32 Long = B[At] | B[At + 1] << 8; F.Sounds.Add(FString(FUTF8ToTCHAR((const ANSICHAR*)&B[At + 2], Long))); At += 2 + Long; } return F;
	}(); return All;
}
}
namespace MCBlockFx
{
uint8 Facts(uint32 State) { const TArray<uint8>& F = Facts_().Flags; return F.IsValidIndex((int32)State) ? F[(int32)State] : 0; }
uint32 BeamColor(uint32 State) { const TArray<uint32>& B = Facts_().Beam; return B.IsValidIndex((int32)State) ? B[(int32)State] : 0; }
const FString& SoundName(int32 Id) { static const FString None; const TArray<FString>& S = Facts_().Sounds; return S.IsValidIndex(Id) ? S[Id] : None; }
FIntVector Step(int32 Side) { FIntVector S = FIntVector::ZeroValue; S[AxisOf(Side)] = Side & 1 ? 1 : -1; return S; }

bool BlockEvent(UMCConnection& C, int32 X, int32 Y, int32 Z, int32 What, int32 Value) { const FIntVector At(X, Y, Z); return GatewayEvent(At, What) || PistonEvent(C, At, What, Value); }
void ChunkMeshed(int32 CX, int32 CZ, const TArray<FMCSpecialBlock>& Blocks) { MCAmbientParticles::ChunkMeshed(CX, CZ, Blocks); PistonsMeshed(CX, CZ); BeamsMeshed(CX, CZ, Blocks); }
void ForgetChunk(int32 CX, int32 CZ) { ChunkMeshed(CX, CZ, {}); ForgetPistons(CX, CZ); }
void Tick(UMCConnection& C, FMCPlayerPhysics& P, const FMCPhysWorld& W) { TickPistons(C, P, W); TickBeams(C); }
void Draw(UWorld* W, float Partial) { DrawPistons(W, Partial); DrawBeams(W, Partial); DrawOutline(W); TickPortals(Partial); MCEntityHitboxes_Draw(W, Partial); MCDebugRenderers_Draw(W, Partial); MCGameTestMarkers_Draw(W); }
}
