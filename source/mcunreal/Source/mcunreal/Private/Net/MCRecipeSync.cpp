#include "Net/MCRecipeSync.h"
#include "Gui/MCMenuRules.h"
#include "MCUnreal.h"
#include "Net/MCTagStore.h"
#include "World/MCItemModels.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace
{
TArray<FMCStonecutterEntry> Cuts; int32 Reads = 0; const TCHAR* const Patterns = TEXT("minecraft:banner_pattern"); FString NameOf(int32 Id) { return MCEntity_RegistryName(Patterns, Id).Replace(TEXT("minecraft:"), TEXT("")); }

void Items(FMCReader& R, TArray<int32>* Ids = nullptr, FString* Tag = nullptr) { const int32 N = R.ReadVarInt(); if (N == 0) { const FString T = R.ReadUtf(); if (Tag) *Tag = T; } for (int32 I = 1; I < N && !R.Eof(); ++I) { const int32 Id = R.ReadVarInt(); if (Ids) Ids->Add(Id); } } // a tag, or a list with one more than its length before it
void Picture(FMCReader& R, FMCStonecutterEntry* Out) // how a recipe shows an item. d: another one inside, n: a number, i: an item, s: some items, t: a trim, l: a list of others
{
	static const char* const Parts[] = { "", "", "d", "dn", "n", "i", "s", "dd", "ddt", "dd", "l" }; const int32 Kind = R.ReadVarInt(); if (Kind < 0 || Kind >= UE_ARRAY_COUNT(Parts)) return; for (const char* P = Parts[Kind]; *P && !R.Eof(); ++P) switch (*P)
	{
	case 'd': Picture(R, nullptr); break;
	case 'n': R.ReadVarInt(); break;
	case 'i': { int32 Item = -1, Count = 1; MC_RecipeSkipTemplate(R, Item, Count); if (Out) { Out->ResultItemId = Item; Out->ResultCount = Count; } break; }
	case 's': Items(R); break;
	case 't': if (R.ReadVarInt() == 0) { R.ReadUtf(); FNbtTag Words; FMCNbt_ReadTag(R, Words, true); R.ReadBool(); } break;
	default: for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) Picture(R, nullptr);
	}
}
bool FromTag(const FString& Tag, TArray<FString>& Out) { const TArray<int32>* Ids = GMCTags.Find(Patterns, Tag); if (Ids) for (const int32 Id : *Ids) if (const FString N = NameOf(Id); !N.IsEmpty()) Out.Add(N); return Ids != nullptr; }
}

bool FMCStonecutterEntry::Takes(int32 Item) const { return Item > 0 && (TagName.IsEmpty() ? ItemIds.Contains(Item) : GMCTags.Has(TEXT("minecraft:item"), TagName, Item)); }
int32 FMCRecipeSync::SyncGeneration() { return Reads; }
TArray<const FMCStonecutterEntry*> FMCRecipeSync::StonecutterFor(int32 Item) { TArray<const FMCStonecutterEntry*> Out; for (const FMCStonecutterEntry& E : Cuts) if (E.Takes(Item)) Out.Add(&E); return Out; }
void FMCRecipeSync::Read(FMCReader& R)
{
	for (int32 Sets = R.ReadVarInt(); Sets > 0 && !R.Eof(); --Sets) { R.ReadUtf(); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) R.ReadVarInt(); } // MCMenu_ReadPropertySets keeps these
	Cuts.Reset(); for (int32 N = R.ReadVarInt(); N > 0 && !R.Eof(); --N) { FMCStonecutterEntry& E = Cuts.AddDefaulted_GetRef(); Items(R, &E.ItemIds, &E.TagName); Picture(R, &E); } ++Reads; if (R.Remaining() > 0) UE_LOG(LogMCUnreal, Warning, TEXT("RECIPES: %d bytes were not read"), R.Remaining());
}

TArray<FString> FMCRecipeSync::LoomPatternsFor(int32 Item, const TArray<uint8>* Patch)
{
	TArray<FString> Out; TArray<uint8> Own; bool bGone = false; if (Item > 0 && Patch && Patch->Num() && MCMenu_PatchValue(*Patch, MCC_PROVIDES_BANNER_PATTERNS, Own, bGone)) { if (bGone) return Out; FMCReader R(Own.GetData(), Own.Num()); TArray<int32> Ids; FString Tag; Items(R, &Ids, &Tag); if (!Tag.IsEmpty()) FromTag(Tag, Out); for (const int32 Id : Ids) Out.Add(NameOf(Id)); return Out; }
	if (Item > 0) { FString Name = MCItemModels::NameOf(Item); if (Name.RemoveFromEnd(TEXT("_banner_pattern")) && !FromTag(TEXT("minecraft:pattern_item/") + Name, Out)) Out.Add(Name); return Out; } if (FromTag(TEXT("minecraft:no_item_required"), Out)) return Out;
	FString(TEXT("square_bottom_left square_bottom_right square_top_left square_top_right stripe_bottom stripe_top stripe_left stripe_right stripe_center stripe_middle stripe_downright stripe_downleft small_stripes cross straight_cross triangle_bottom triangle_top triangles_bottom triangles_top diagonal_left diagonal_up_right diagonal_up_left diagonal_right circle rhombus half_vertical half_horizontal half_vertical_right half_horizontal_bottom border gradient gradient_up")).ParseIntoArray(Out, TEXT(" ")); return Out; // a server without tags
}
