#include "Gui/MCAdvancements.h"
#include "Algo/AllOf.h"
#include "Algo/Count.h"

using FWords = TFunctionRef<FMCRichText(const FNbtTag&)>;
static bool Met(const FMCAdvancements::FEntry& E, const TArray<FString>& AnyOf) { return AnyOf.ContainsByPredicate([&E](const FString& Name) { return E.Done.FindRef(Name) != 0; }); }
bool FMCAdvancements::IsDone(const FEntry& E) const { return E.Requirements.Num() && Algo::AllOf(E.Requirements, [&E](const TArray<FString>& S) { return Met(E, S); }); }
float FMCAdvancements::Percent(const FEntry& E) const { return E.Requirements.Num() && E.Done.Num() ? (float)Algo::CountIf(E.Requirements, [&E](const TArray<FString>& S) { return Met(E, S); }) / E.Requirements.Num() : 0; }

static FMCAdvancements::FEntry ReadEntry(FMCReader& R, FWords Text, TFunctionRef<bool(FMCReader&, int32& ItemId)> ReadIcon)
{
	FMCAdvancements::FEntry E; auto Words = [&] { FNbtTag T; FMCNbt_ReadTag(R, T, true); return Text(T); }; E.Id = R.ReadUtf(); if (R.ReadBool()) E.Parent = R.ReadUtf(); E.bDisplay = R.ReadBool(); if (E.bDisplay)
	{
		E.Title = Words(); E.Description = Words(); if (!ReadIcon(R, E.IconItem)) E.IconItem = -1; const int32 Type = R.ReadVarInt(); E.Type = Type >= 0 && Type < 3 ? Type : 0; const int32 Has = R.ReadInt(); if (Has & 1) { E.Background = R.ReadUtf(); E.Background.RemoveFromStart(TEXT("minecraft:")); E.Background = TEXT("textures/") + E.Background + TEXT(".png"); } E.bToast = (Has & 2) != 0; E.bHidden = (Has & 4) != 0;
	}
	for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) { TArray<FString>& S = E.Requirements.AddDefaulted_GetRef(); for (int32 M = R.ReadVarInt(); M > 0 && R.Remaining() > 0; --M) S.Add(R.ReadUtf()); } R.ReadBool(); E.X = R.ReadFloat(); E.Y = R.ReadFloat(); return E; // the flag is only for the server's statistics
}
bool FMCAdvancements::Read(FMCReader& R, FWords Text, TFunctionRef<bool(FMCReader&, int32& ItemId)> ReadIcon) // what is new, what is gone, how far the player is, and whether to say so
{
	const bool bAnew = R.ReadBool(); if (bAnew) Reset(); TArray<FEntry> New; for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) New.Add(ReadEntry(R, Text, ReadIcon)); for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N) All.Remove(R.ReadUtf()); for (FEntry& E : New) { const FString Id = E.Id; All.Add(Id, MoveTemp(E)); }
	TArray<FString> Changed; for (int32 N = R.ReadVarInt(); N > 0 && R.Remaining() > 0; --N)
	{
		const FString Id = R.ReadUtf(); TMap<FString, int64> When; for (int32 M = R.ReadVarInt(); M > 0 && R.Remaining() > 0; --M) { const FString Name = R.ReadUtf(); When.Add(Name, R.ReadBool() ? R.ReadLong() : 0); } FEntry* E = All.Find(Id); if (!E) continue; E->Done.Reset(); for (const TArray<FString>& S : E->Requirements) for (const FString& Name : S) E->Done.Add(Name, When.FindRef(Name)); Changed.Add(Id);
	}
	if (R.ReadBool() && !bAnew) for (const FString& Id : Changed) if (const FEntry& E = All[Id]; E.bDisplay && E.bToast && IsDone(E)) NewToasts.Add(Id); return true;
}
