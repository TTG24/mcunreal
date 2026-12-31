#include "World/MCBlockRegistry.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCMods.h"

UMCBlockRegistry GMCBlockRegistry;

bool UMCBlockRegistry::LoadDump(const FString& Path) // a line for every state: its number, the number of its block, the name, and "Block{name}[key=value,...]"
{
	TArray<FString> Lines; if (!FFileHelper::LoadFileToStringArray(Lines, *Path)) { UE_LOG(LogMCUnreal, Error, TEXT("BLOCKS: cannot read %s"), *Path); return false; } States.SetNum(Lines.Num());
	for (const FString& Line : Lines)
	{
		TArray<FString> P; Line.ParseIntoArray(P, TEXT("\t")); const int32 Id = P.Num() > 2 ? FCString::Atoi(*P[0]) : -1; if (!States.IsValidIndex(Id)) continue; FMCBlockState& S = States[Id]; S.Name = P[2]; S.Name.RemoveFromStart(TEXT("minecraft:")); S.BlockIdx = (uint16)FCString::Atoi(*P[1]);
		int32 Open; if (P.Num() < 4 || !P[3].FindChar('[', Open)) continue; TArray<FString> Pairs; P[3].Mid(Open + 1, P[3].Len() - Open - 2).ParseIntoArray(Pairs, TEXT(",")); for (const FString& One : Pairs) { FString K, V; if (One.Split(TEXT("="), &K, &V)) S.Props.Add(K, V); }
	}
	UE_LOG(LogMCUnreal, Log, TEXT("BLOCKS: %d states"), States.Num()); return true;
}
void UMCBlockRegistry::LoadFacts()
{
	namespace B = GMCBlockModels; namespace A = GMCAtlas; const int32 N = B::GCBNumStates; if (States.Num() < N) States.SetNum(N); for (int32 I = 0; I < N; ++I) { FMCBlockState& S = States[I]; S.Flags = B::GCBStateFlags[I]; S.Skip = B::GCBStateSkip[I]; if (S.Name.IsEmpty()) S.BlockIdx = B::GCBStateBlock[I]; } // the numbers of the blocks are those of the server, when the list of states was there
	for (int32 I = 0; I < Mods().Num() && States.IsValidIndex(ModsFrom() + I); ++I) { FMCBlockState& S = States[ModsFrom() + I]; S.Flags = Mods()[I].Kind; S.Skip = Mods()[I].Leaves; } AtlasW = A::GAtlasWidth; AtlasH = A::GAtlasHeight; Tiles.Reset(); for (int32 I = 0; I < (int32)A::GAtlasNumTextures; ++I) { const auto& R = A::GAtlasRects[I]; Tiles.Add({ FString(UTF8_TO_TCHAR(B::GCBTextureNames[I])), (uint16)R.X, (uint16)R.Y, (uint16)R.W, (uint16)R.H }); } bLoaded = true;
}
static TPair<int32, TArray<FMCModState>>& ModStates()
{
	static TPair<int32, TArray<FMCModState>> All = []
	{
		TPair<int32, TArray<FMCModState>> M; M.Key = MAX_int32; TArray<uint8> B; const FString Path = MCMods_Table(TEXT("mcmodstates.bin")); if (!MCMods().Any() || !FPaths::FileExists(Path) || !FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 12 || FMemory::Memcmp(B.GetData(), "MCX1", 4)) return M; int64 At = 4; auto Get = [&](auto&... V) { ((At + (int64)sizeof(V) <= B.Num() ? (FMemory::Memcpy(&V, &B[At], sizeof(V)), At += sizeof(V)) : (At = B.Num())), ...); };
		int32 N = 0; Get(M.Key, N); N = FMath::Clamp(N, 0, B.Num() / 17); if (M.Key + (int64)N > MAX_uint16) { UE_LOG(LogMCUnreal, Error, TEXT("MODS: %d states are more than 65,535"), M.Key + N); N = FMath::Max(0, MAX_uint16 - M.Key); } M.Value.SetNum(N); for (FMCModState& S : M.Value) Get(S.Flags, S.Light, S.Shade, S.Sides, S.Shifts, S.Skip, S.Connect, S.Block, S.Fluid, S.Amount, S.Falling, S.Kind, S.Leaves); return M;
	}(); return All;
}
const TArray<FMCModState>& UMCBlockRegistry::Mods() { return ModStates().Value; }
int32 UMCBlockRegistry::ModsFrom() { return ModStates().Key; }
bool UMCBlockRegistry::Load(const FString& DataDir) // the list lies beside the other tables on a player's computer, where the launcher has made it
{
	const FString Own = MCMods_Table(TEXT("blockstatedump.tsv")); const bool bOk = LoadDump(FPaths::FileExists(Own) ? Own : DataDir / TEXT("blockstatedump.tsv")); LoadFacts(); return bOk;
}
