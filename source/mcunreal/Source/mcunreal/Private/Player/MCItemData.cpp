#include "Player/MCItemData.h"
#include "Entity/MCEntityTypeIds.generated.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCTagStore.h"
#include "Player/MCPhysics.h"
#include "World/MCPackItems.h"

const FMCGameplayData& FMCGameplayData::Get() { static const FMCGameplayData Data = [] { FMCGameplayData New; if (!New.Read()) { UE_LOG(LogMCUnreal, Error, TEXT("ACTIONS: Data/mcgameplay.bin is missing or cut short")); New = FMCGameplayData(); } return New; }(); return Data; }
bool FMCGameplayData::Read()
{
	TArray<uint8> File; if (!FFileHelper::LoadFileToArray(File, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcgameplay.bin")))) return false; int64 At = 0; bool bWhole = true;
	auto Next = [&](auto& To) { bWhole &= At + (int64)sizeof(To) <= File.Num(); if (bWhole) FMemory::Memcpy(&To, &File[At], sizeof(To)); At += sizeof(To); }; auto Count = [&] { int32 N = 0; Next(N); bWhole &= N >= 0 && N < 1 << 20; return bWhole ? N : 0; };
	uint32 Magic = 0; Next(Magic); if (Magic != 0x3147434D) return false; const int32 States = Count(); Hardness.SetNumZeroed(States); BlockId.SetNumZeroed(States); StateFlags.SetNumZeroed(States); for (int32 I = 0; I < States; ++I) { Next(Hardness[I]); Next(BlockId[I]); Next(StateFlags[I]); }
	const int32 Blocks = Count(); Items.SetNum(Count());
	for (FMCItemInfo& I : Items) { Next(I.Flags); Next(I.UseTicks); if (!(I.Flags & FMCItemInfo::HasTool)) continue; Next(I.DefaultSpeed); I.Speed.SetNumZeroed(Blocks); I.Correct.SetNumZeroed(Blocks); for (int32 B = 0; B < Blocks; ++B) { Next(I.Speed[B]); Next(I.Correct[B]); } }
	for (int32 I = 0, N = Count(); I < N; ++I) { FVector3f Size(0); Next(Size.X); Next(Size.Y); Next(Size.Z); if (I < (int32)MCEntityTypes::GEntityTypeIdCount) Sizes.Add(FString(MCEntityTypes::GEntityTypeIds[I]), FVector2f(Size.X, Size.Y)); } return bWhole;
}
FVector2f FMCGameplayData::EntitySize(const FString& TypeName) const { FString Name = TypeName; Name.RemoveFromStart(TEXT("minecraft:")); const FVector2f* Size = Sizes.Find(Name); return Size ? *Size : FVector2f(0.6f, 1.8f); }
float FMCGameplayData::DigShare(uint32 State, const FMCHudState::FSlot& Tool) const
{
	if (!Hardness.IsValidIndex((int32)State) || Hardness[State] < 0) return 0; const int32 Block = BlockId[State]; const FMCItemInfo& I = Item(Tool.Count > 0 ? Tool.ItemId : -1); const FMCPackComps* Own = Tool.Count > 0 ? Tool.Ext.Pack.Get() : nullptr; float Speed = 1; bool bRight = false;
	if (Own && Own->Has.Contains(TEXT("tool"))) // the stack brings rules of its own: the first that says something counts
	{
		bool bSpeed = false, bSaid = false; Speed = Own->ToolSpeed;
		for (const FMCPackComps::FToolRule& R : Own->ToolRules) { if (R.Tag.IsEmpty() ? !R.Blocks.Contains(Block) : !GMCTags.Has(TEXT("minecraft:block"), R.Tag, Block)) continue; if (!bSpeed && R.Speed >= 0) { bSpeed = true; Speed = R.Speed; } if (!bSaid && R.Correct >= 0) { bSaid = true; bRight = R.Correct == 1; } }
	}
	else if ((I.Flags & FMCItemInfo::HasTool) && !(Own && Own->Gone.Contains(TEXT("tool")))) { Speed = I.Speed[Block]; bRight = I.Correct[Block] != 0; }
	const FMCPlayerPhysics& P = GMCPlayer; const int32 Haste = FMath::Max(P.Haste, P.ConduitPower); if (Speed > 1) Speed += P.AttrMiningEfficiency; Speed *= P.AttrBlockBreakSpeed * (1 + 0.2f * (Haste + 1)); if (P.MiningFatigue >= 0) Speed *= FMath::Pow(0.3f, P.MiningFatigue + 1.0f); if (P.bEyeInWater) Speed *= P.AttrSubmergedMining; if (!P.bOnGround) Speed /= 5;
	return Speed / Hardness[State] / (bRight || !(StateFlags[State] & NeedsTool) ? 30 : 100);
}
