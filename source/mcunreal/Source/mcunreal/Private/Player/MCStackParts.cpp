#include "Player/MCStackParts.h"
#include "Generated/MCItemIcons.generated.h"
#include "Gui/MCHud.h"
#include "Gui/MCItemDecor.h"
#include "Gui/MCStackFacts.h"
#include "Gui/MCMenuRules.h"
#include "Net/MCRegistryData.h"
#include "Net/MCTagStore.h"
#include "Player/MCHand.h"
#include "Player/MCItemData.h"
#include "World/MCBlockFx.h"
#include "World/MCBlockRegistry.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
using FStack = FMCHudState::FSlot;
namespace
{
FString Sound(FMCReader& R) { if (const int32 Id = R.ReadVarInt(); Id > 0) return MCBlockFx::SoundName(Id - 1); const FString Name = R.ReadUtf(); if (R.ReadBool()) R.ReadFloat(); return Name; }
bool Binds(int32 Enchantment) { const FNbtTag* Data = MCReg_At(TEXT("enchantment"), Enchantment); return Data ? MCReg_Get(Data, TEXT("effects.minecraft:prevent_armor_change")) != nullptr : MCEntity_RegistryName(TEXT("minecraft:enchantment"), Enchantment) == TEXT("minecraft:binding_curse"); }
void ReadPart(int32 Comp, FMCReader& R, FMCStackParts& Out)
{
	switch (MCItemIcons::GCompTypes[Comp].Kind)
	{
	case MCItemIcons::MC_COMP_USE_COOLDOWN: Out.CooldownSeconds = R.ReadFloat(); if (R.ReadBool()) Out.CooldownGroup = R.ReadUtf(); break;
	case MCItemIcons::MC_COMP_ATTACK_RANGE: Out.bReach = true; for (float& F : Out.Reach) F = R.ReadFloat(); break;
	case MCItemIcons::MC_COMP_PIERCING: Out.bPierces = true; R.ReadBool(); R.ReadBool(); if (R.ReadBool()) Out.PierceSound = Sound(R); break;
	case MCItemIcons::MC_COMP_CONSUMABLE: Out.EatSeconds = R.ReadFloat(); R.ReadVarInt(); Out.bEatSound = R.ReadBool(); if (Out.bEatSound) Out.EatSound = Sound(R); Out.bCrumbs = R.ReadBool(); break;
	case MCItemIcons::MC_COMP_ENCH_MAP: for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { Out.bCursed |= Binds(R.ReadVarInt()); R.ReadVarInt(); } break;
	case MCItemIcons::MC_COMP_EQUIPPABLE:
		Out.WornAt = R.ReadVarInt(); if (R.ReadBool()) Sound(R); if (R.ReadBool()) R.ReadUtf(); if (R.ReadBool()) R.ReadUtf(); if (R.ReadBool()) { const int32 N = R.ReadVarInt(); if (!N) R.ReadUtf(); for (int32 I = 1; I < N && !R.Eof(); ++I) R.ReadVarInt(); } R.ReadBool(); Out.bSwaps = R.ReadBool(); break;
	default: break;
	}
}
}
const FMCStackParts& MCStackParts_Of(const TArray<uint8>& Patch)
{
	static const FMCStackParts Nothing; static TMap<uint64, FMCStackParts> Known; if (!Patch.Num()) return Nothing; const uint64 Key = (uint64)Patch.Num() << 32 | FCrc::MemCrc32(Patch.GetData(), Patch.Num()); if (const FMCStackParts* Had = Known.Find(Key)) return *Had;
	if (Known.Num() > 256) Known.Reset(); FMCStackParts& Out = Known.Add(Key); MCMenu_EachPart(Patch, [&Out](int32 Comp, FMCReader& R) { ReadPart(Comp, R, Out); }); return Out;
}
FString MCItemCooldownPatchGroup(const TArray<uint8>& Patch) { return GMCHud.Cooldowns.Cooldowns.Num() ? MCStackParts_Of(Patch).CooldownGroup : FString(); }
FString MCStack_Group(const FStack& S) { return MCItemCooldownGroup(TEXT("minecraft:") + MCItemModels::NameOf(S.ItemId), MCStackParts_Of(S.Ext.Patch).CooldownGroup); }
bool MCStack_Cools(const FStack& S) { if (!GMCHud.Cooldowns.Cooldowns.Num() || S.ItemId < 0) return false; const FMCItemCooldowns::FInstance* I = GMCHud.Cooldowns.Find(MCStack_Group(S)); return I && I->EndTime > GMCHud.Cooldowns.TickCount; }
void MCStack_Cool(const FStack& S, int32 Ticks) { if (Ticks > 0) GMCHud.Cooldowns.AddCooldown(MCStack_Group(S), Ticks); }

bool MCStack_WorksOn(const FStack& S, uint32 State, bool bToPlace)
{
	const FMCBlockState* Block = GMCBlockRegistry.GetState(State); if (S.ItemId <= 0 || S.Count <= 0 || !Block) return false; const FMCStackFacts V = MCStackFacts_Of(S); if (!V.Has.Contains(bToPlace ? MCPart::PlaceOn : MCPart::Breaks)) return false; const FNbtTag& Rule = bToPlace ? V.PlaceOn : V.Breaks;
	auto Text = [](const FNbtTag* T) { return T && T->Type == ENbtType::String ? &T->Str : nullptr; }; const int32 Id = FMCGameplayData::Get().BlockOf(State);
	auto Named = [&](const FNbtTag& T) { const FString* Name = Text(&T); const bool bTag = !Name || Name->StartsWith(TEXT("#")); if (!Name) Name = T.Type == ENbtType::Compound ? Text(T.Find(TEXT("tag"))) : nullptr; if (!Name) return false; FString Bare = *Name; Bare.RemoveFromStart(TEXT("#")); if (bTag) return GMCTags.Has(TEXT("minecraft:block"), Bare, Id); Bare.RemoveFromStart(TEXT("minecraft:")); return Bare == Block->Name; };
	auto Less = [](const FString& A, const FString& B) { return A.IsNumeric() && B.IsNumeric() ? FCString::Atoi(*A) < FCString::Atoi(*B) : A < B; };
	auto Fits = [&](const FNbtTag& One) // a list of blocks, and how the block has to stand
	{
		const FNbtTag* Blocks = One.Type == ENbtType::Compound ? One.Find(TEXT("blocks")) : nullptr; if (!Blocks || One.Find(TEXT("nbt"))) return false; if (Blocks->Type != ENbtType::List ? !Named(*Blocks) : !Blocks->List.ContainsByPredicate([&](const TUniquePtr<FNbtTag>& B) { return B && Named(*B); })) return false;
		const FNbtTag* Stands = One.Find(TEXT("state")); if (!Stands || Stands->Type != ENbtType::Compound) return true;
		for (const TPair<FString, TUniquePtr<FNbtTag>>& Want : Stands->Compound) { const FString* Has = Block->Props.Find(Want.Key); if (!Has || !Want.Value) return false; if (const FString* Exact = Text(Want.Value.Get())) { if (*Exact != *Has) return false; continue; } if (Want.Value->Type != ENbtType::Compound) return false; const FString *Low = Text(Want.Value->Find(TEXT("min"))), *High = Text(Want.Value->Find(TEXT("max"))); if ((Low && Less(*Has, *Low)) || (High && Less(*High, *Has))) return false; } return true;
	};
	return Rule.Type == ENbtType::List ? Rule.List.ContainsByPredicate([&](const TUniquePtr<FNbtTag>& One) { return One && Fits(*One); }) : Fits(Rule);
}
bool MCStack_Reaches(const FMCHudState::FSlot& Weapon, double Far, bool bCreative)
{
	const FMCStackParts& Parts = MCStackParts_Of(Weapon.Ext.Patch); static const float Spear[] = { 2, 4.5f, 2, 6.5f, 0.125f }; if (!Parts.bReach && !(FMCItemUse::Of(Weapon.ItemId).Flags & FMCItemUse::AttackRange)) return true; const float* R = Parts.bReach ? Parts.Reach : Spear; const int32 I = bCreative ? 2 : 0; return Far >= R[I] - R[4] && Far <= R[I + 1] + R[4];
}
