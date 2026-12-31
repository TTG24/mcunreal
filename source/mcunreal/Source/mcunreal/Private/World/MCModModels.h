// MCModModels.h: blocks and items of mods whose model is built by the mod or its loader. The hidden game finishes them (Tools/shadow/Models.java) and sends their faces once; from then on they are models like those of a pack.
#pragma once
#include "CoreMinimal.h"
#include "World/MCModels.h"
#include "World/MCPackModels.h"

struct FMCPackItemLayer;
namespace MCModModels
{
	void Hear(const TArray<uint8>& Word);                                       // new ones: blocks and pictures are made again with them
	const FMCPackModel* Block(const FString& Name, const TMap<FString, FString>& Props, int32& Number); // Number: the same for states that look the same
	struct FFluid { FString Name, Still, Flow; uint8 Kind = 0; FColor Color = FColor::White; bool bClear = true; }; const TArray<FFluid>& Fluids(); // Kind: as FMCRenderState::Tint
	void Dress(TArray<FMCRenderState>& States); void Textures(TArray<FString>& Add); // colors and fluids of mods
	bool Any(); bool Item(const FString& Id, TArray<FMCPackItemLayer>& Out);     // false: it has none, look into the files
	void HearPicture(const TArray<uint8>& Word); void AddPictures();             // pictures without a file of theirs; AddPictures: after every loading of packs
	void Forget();
}
