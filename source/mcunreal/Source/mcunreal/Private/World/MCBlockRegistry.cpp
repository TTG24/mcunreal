#include "MCBlockRegistry.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

UMCBlockRegistry GMCBlockRegistry;

bool UMCBlockRegistry::LoadDump(const FString& Path)
{
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
	{
		UE_LOG(LogMCUnreal, Error, TEXT("MCBlockRegistry: cannot read %s"), *Path);
		return false;
	}

	States.SetNum(Lines.Num());
	for (const FString& Line : Lines)
	{
		TArray<FString> Parts;
		Line.ParseIntoArray(Parts, TEXT("\t"), true);
		if (Parts.Num() < 3) continue;
		const int32 StateId = FCString::Atoi(*Parts[0]);
		if (!States.IsValidIndex(StateId)) continue;

		FMCBlockState& S = States[StateId];
		FString Name = Parts[2];
		if (Name.StartsWith(TEXT("minecraft:"))) Name = Name.RightChop(10);
		S.Name = Name;

		// Properties from "Block{minecraft:name}[a=b,c=d]"
		if (Parts.Num() >= 4)
		{
			const int32 Open = Parts[3].Find(TEXT("["));
			const int32 Close = Parts[3].Len() - 1;
			if (Open != INDEX_NONE && Close > Open)
			{
				const FString PropsStr = Parts[3].Mid(Open + 1, Close - Open - 1);
				TArray<FString> KVs;
				PropsStr.ParseIntoArray(KVs, TEXT(","), true);
				for (const FString& KV : KVs)
				{
					const int32 Eq = KV.Find(TEXT("="));
					if (Eq > 0) S.Props.Add(KV.Left(Eq), KV.Mid(Eq + 1));
				}
			}
		}
	}
	UE_LOG(LogMCUnreal, Log, TEXT("MCBlockRegistry: loaded %d block states from dump"), States.Num());
	return true;
}

void UMCBlockRegistry::LoadFacts()
{
	using namespace GMCBlockModels; using namespace GMCAtlas; const int32 N = GCBNumStates;
	if (States.Num() < N) States.SetNum(N);
	for (int32 i = 0; i < N; ++i) { States[i].Flags = GCBStateFlags[i]; States[i].Skip = GCBStateSkip[i]; States[i].BlockIdx = GCBStateBlock[i]; }
	AtlasW = GAtlasWidth; AtlasH = GAtlasHeight; Tiles.SetNum(GAtlasNumTextures);
	for (int32 i = 0; i < (int32)GAtlasNumTextures; ++i) { const auto& R = GAtlasRects[i]; Tiles[i] = { FString(UTF8_TO_TCHAR(GCBTextureNames[i])), (uint16)R.X, (uint16)R.Y, (uint16)R.W, (uint16)R.H }; }
	bLoaded = true;
}

bool UMCBlockRegistry::Load(const FString& DataDir)
{
	const FString Own = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/blockstatedump.tsv"); // a player's computer: made there by the setup of the launcher
	const bool bDump = LoadDump(FPaths::FileExists(Own) ? Own : FPaths::Combine(DataDir, TEXT("blockstatedump.tsv")));
	LoadFacts(); return bDump;
}
