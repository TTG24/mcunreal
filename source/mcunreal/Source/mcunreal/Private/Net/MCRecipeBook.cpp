#include "Net/MCRecipeBook.h"
#include "Entity/MCEntityStore.h"
#include "MCUnreal.h"
#include "Net/MCTagStore.h"

namespace
{
TArray<FMCRecipe> Recipes; TMap<int32, int32> ById; TSet<int32> Fresh; TArray<FMCRecipeBook::FGroup> Grouped; FMCRecipeBook::FSetting Settings[4]; TArray<FMCToast> Toasts; FMCRecipe GhostRecipe; int32 GhostIn = -1, Changes = 0; using FRegs = FMCRecipeBook::FRegistries;

FMCChoice::FPart OneItem(int32 Item, int32 Count = 1) { FMCChoice::FPart P; P.Item = Item; P.Count = Count; return P; }
void ReadItems(FMCReader& R, FMCChoice& Out) { int32 N = R.ReadVarInt(); if (!N) { FMCChoice::FPart P; P.Tag = R.ReadUtf(); Out.Parts.Add(MoveTemp(P)); } while (--N > 0 && R.Remaining() > 0) Out.Parts.Add(OneItem(R.ReadVarInt())); } // the name of a tag, or items
FMCChoice ReadChoice(FMCReader& R, const FRegs* Regs) // choices may lie in one another; what can be seen of them is kept
{
	enum { Nothing, AnyFuel, AnyPotion, OnlyWith, Item, Stack, Items, Dyed, Trimmed, LeavesRest, Several }; FMCChoice C; switch (R.ReadVarInt())
	{
	case AnyPotion: C = ReadChoice(R, Regs); break; case OnlyWith: C = ReadChoice(R, Regs); R.ReadVarInt(); break; case Item: C.Parts.Add(OneItem(R.ReadVarInt())); break; case Items: ReadItems(R, C); break;
	case Stack: { const int32 I = R.ReadVarInt(), N = R.ReadVarInt(); FMCEquipItem Rest; MC_ReadItemPatch(R, Regs, &Rest); C.Parts.Add(OneItem(I, N)); break; }
	case Dyed: ReadChoice(R, Regs); C = ReadChoice(R, Regs); break; case LeavesRest: C = ReadChoice(R, Regs); ReadChoice(R, Regs); break;
	case Trimmed: C = ReadChoice(R, Regs); ReadChoice(R, Regs); if (!R.ReadVarInt()) { R.ReadUtf(); FNbtTag Name; FMCNbt_ReadTag(R, Name, true); R.ReadBool(); } break; // a pattern that is not in the registry is written out
	case Several: for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) C.Parts.Append(ReadChoice(R, Regs).Parts); break; default: break;
	}
	return C;
}
void ReadShape(FMCReader& R, FMCRecipe& E, const FRegs* Regs)
{
	auto Next = [&] { return ReadChoice(R, Regs); }; E.Kind = R.ReadVarInt(); switch (E.Kind) { case FMCRecipe::Shaped: E.W = R.ReadVarInt(); E.H = R.ReadVarInt(); [[fallthrough]]; case FMCRecipe::Loose: for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) E.Needs.Add(Next()); break; case FMCRecipe::Oven: E.Needs.Add(Next()); E.Fuel = Next(); break; case FMCRecipe::Cutter: E.Needs.Add(Next()); break; case FMCRecipe::Smithing: for (int32 I = 0; I < 3; ++I) E.Needs.Add(Next()); break; default: return; }
	E.Result = Next(); E.Station = Next(); if (E.Kind == FMCRecipe::Oven) { R.ReadVarInt(); R.ReadFloat(); } // how long it takes and what it gives: not shown
}
void Changed() { ++Changes; ById.Reset(); Grouped.Reset(); TMap<TPair<int32, int32>, int32> Known; for (int32 I = 0; I < Recipes.Num(); ++I) { const FMCRecipe& E = Recipes[I]; ById.Add(E.Id, I); int32 At = -1; if (E.Group >= 0) if (const int32* G = Known.Find({ E.Tab, E.Group })) At = *G; if (At < 0) { At = Grouped.Add({ E.Tab, {} }); if (E.Group >= 0) Known.Add({ E.Tab, E.Group }, At); } Grouped[At].Ids.Add(E.Id); } }
}
TArray<FMCStackPair> FMCChoice::Stacks() const { TArray<FMCStackPair> R; for (const FPart& P : Parts) { if (P.Item >= 0) R.Emplace(P.Item, P.Count); if (P.Tag.Len()) if (const TArray<int32>* In = GMCTags.Find(TEXT("minecraft:item"), P.Tag)) for (const int32 I : *In) R.Emplace(I, 1); } return R; }
int32 FMCRecipe::Place(int32 I, int32 GridW, int32 GridH) const { if (Kind != Shaped || !W) return I; auto Edge = [](int32 Size, int32 Grid) { return Size * 2 < Grid ? (Grid - Size) / 2 : 0; }; return (Edge(H, GridH) + I / W) * GridW + Edge(W, GridW) + I % W; } // a small one lies in the middle

void FMCRecipeBook::ReadAdd(FMCReader& R, const FRegistries* Regs)
{
	TArray<FMCRecipe> New; TArray<uint8> Marks; const int32 Told = R.ReadVarInt(); while (New.Num() < Told && R.Remaining() > 0) { FMCRecipe& E = New.AddDefaulted_GetRef(); E.Id = R.ReadVarInt(); ReadShape(R, E, Regs); E.Group = R.ReadVarInt() - 1; E.Tab = R.ReadVarInt(); if (R.ReadBool()) for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) ReadItems(R, E.Costs.AddDefaulted_GetRef()); Marks.Add(R.ReadUByte()); }
	if (R.ReadBool()) { Recipes.Reset(); ById.Reset(); Fresh.Reset(); } UE_LOG(LogMCUnreal, Log, TEXT("RECIPES: %d of %d, %d bytes left"), New.Num(), Told, (int32)R.Remaining());
	for (int32 I = 0; I < New.Num(); ++I)
	{
		enum { Tell = 1, Mark = 2 }; const FMCRecipe& E = New[I]; if (Marks[I] & Mark) Fresh.Add(E.Id); if (Marks[I] & Tell) { if (!Toasts.Num()) Toasts.AddDefaulted_GetRef().Kind = FMCToast::EKind::Recipe; Toasts[0].RecipeItems.Emplace(E.Station.First(), E.Result.First()); }
		if (const int32* At = ById.Find(E.Id)) Recipes[*At] = E; else { ById.Add(E.Id, Recipes.Num()); Recipes.Add(E); }
	}
	Changed();
}
void FMCRecipeBook::ReadRemove(FMCReader& R) { TSet<int32> Gone; for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) Gone.Add(R.ReadVarInt()); Recipes.RemoveAll([&Gone](const FMCRecipe& E) { return Gone.Contains(E.Id); }); Fresh = Fresh.Difference(Gone); Changed(); }
void FMCRecipeBook::ReadSettings(FMCReader& R) { for (FSetting& S : Settings) { S.bOpen = R.ReadBool(); S.bOnlyDoable = R.ReadBool(); } ++Changes; }
void FMCRecipeBook::ReadGhost(FMCReader& R, const FRegistries* Regs) { GhostIn = R.ReadVarInt(); GhostRecipe = FMCRecipe(); ReadShape(R, GhostRecipe, Regs); }
const TArray<FMCRecipe>& FMCRecipeBook::All() { return Recipes; } const FMCRecipe* FMCRecipeBook::Find(int32 Id) { const int32* I = ById.Find(Id); return I ? &Recipes[*I] : nullptr; } const FMCRecipe* FMCRecipeBook::Ghost(int32 In) { return In == GhostIn ? &GhostRecipe : nullptr; }
const TArray<FMCRecipeBook::FGroup>& FMCRecipeBook::Groups() { return Grouped; } int32 FMCRecipeBook::Version() { return Changes; } FMCRecipeBook::FSetting FMCRecipeBook::Setting(int32 Book) { return Settings[Book & 3]; } void FMCRecipeBook::Set(int32 Book, FSetting S) { Settings[Book & 3] = S; ++Changes; }
bool FMCRecipeBook::IsNew(int32 Id) { return Fresh.Contains(Id); } void FMCRecipeBook::Seen(int32 Id) { Fresh.Remove(Id); } void FMCRecipeBook::TakeToasts(TArray<FMCToast>& Out) { Out = MoveTemp(Toasts); Toasts.Reset(); }
