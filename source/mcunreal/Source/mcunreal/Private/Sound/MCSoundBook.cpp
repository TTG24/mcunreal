#include "Sound/MCSoundBook.h"
#include "HAL/FileManager.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCServerPacks.h"
#include "Util/MCDice.h"

void FMCSoundBook::Load()
{
	MC_MEM("Sound"); TArray<uint8> B; int32 At = 4, Files = 0, Num = 0; bool bGood = FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcsounds.bin"))) && B.Num() > 8 && !FMemory::Memcmp(B.GetData(), "MCS2", 4); const auto Has = [&](int32 N) { return bGood = bGood && At + N <= B.Num(); };
	const auto Get = [&](auto& V) { FMemory::Memzero(V); if (Has(sizeof(V))) { FMemory::Memcpy(&V, &B[At], sizeof(V)); At += sizeof(V); } }; const auto Yes = [&] { uint8 V; Get(V); return V != 0; }; const auto Word = [&] { uint16 N; Get(N); if (!Has(N) || !N) return FString(); At += N; return FString(N, (const UTF8CHAR*)&B[At - N]); };
	Get(Num); while (bGood && Num-- > 0) { FEvent& E = Own.Add(Word()); Yes(); E.Subtitle = Word(); uint16 Count; Get(Count); for (; bGood && Count; --Count, ++Files) { FMCSoundFile& F = E.Sounds.AddDefaulted_GetRef(); F.Path = Word(); F.bEvent = Yes(); Get(F.Volume); Get(F.Pitch); Get(F.Weight); F.bStream = Yes(); Get(F.Attenuation); F.bPreload = Yes(); } }
	if (bGood) { UE_LOG(LogMCUnreal, Log, TEXT("SOUND: %d events, %d files"), Own.Num(), Files); } else UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot use mcsounds.bin"));
}
void FMCSoundBook::Fresh() { if (Version != GMCServerPackLangVersion) { Version = GMCServerPackLangVersion; Made.Reset(); There.Reset(); Packed.Reset(); } }
const FMCSoundBook::FEvent* FMCSoundBook::Find(const FString& Name)
{
	Fresh(); if (const TUniquePtr<FEvent>* Had = Made.Find(Name)) return Had->Get(); TUniquePtr<FEvent>& New = Made.Add(Name); const FEvent* Mine = Own.Find(Name); if (!Mine && Name.StartsWith(TEXT("minecraft/"))) Mine = Own.Find(Name.Mid(10));
	const TArray<FMCPackSound>* Theirs = GMCServerPackSounds.Find(TEXT("minecraft/") + Name); if (!Theirs) Theirs = GMCServerPackSounds.Find(Name); if (!Mine && !Theirs) return nullptr; New = Mine ? MakeUnique<FEvent>(*Mine) : MakeUnique<FEvent>(); bool bAny = Mine != nullptr;
	if (Theirs) for (const FMCPackSound& P : *Theirs) { if (P.bReplace || !bAny) { New->Subtitle = P.Subtitle; New->Sounds.Reset(); } New->Sounds.Append(P.Sounds); bAny = true; } FEvent* E = New.Get(); Weigh(*E); return E; // the map may grow while others are looked up
}
int32 FMCSoundBook::Weigh(FEvent& E) // an event that leads back to itself weighs nothing there
{
	if (E.All >= 0) return E.All; E.All = 0; int32 Sum = 0; for (const FMCSoundFile& F : E.Sounds) { const FEvent* Of = F.bEvent ? Find(F.Path) : nullptr; Sum += E.Shares.Add_GetRef(F.bEvent ? Of ? Of->All : 0 : F.Weight); } return E.All = Sum;
}
bool FMCSoundBook::Choose(const FEvent& E, FMCDice& Dice, FMCSoundFile& Out, int32 Deep)
{
	if (E.All <= 0 || Deep > 8) return false; int32 Left = Dice.Below(E.All), I = 0; while (Left >= E.Shares[I]) Left -= E.Shares[I++]; const FMCSoundFile& F = E.Sounds[I]; if (!F.bEvent) { Out = F; return true; } const FEvent* Of = Find(F.Path); if (!Of || !Choose(*Of, Dice, Out, Deep + 1)) return false; Out.Volume *= F.Volume; Out.Pitch *= F.Pitch; Out.bStream |= F.bStream; return true;
}
void FMCSoundBook::EachPreload(TFunctionRef<void(const FString&)> Do) const { for (const auto& E : Own) for (const FMCSoundFile& F : E.Value.Sounds) if (F.bPreload && !F.bEvent) Do(F.Path); }
FString FMCSoundBook::OnDisk(const FString& Path) { return FPaths::ProjectContentDir() / TEXT("MCUnreal/SoundsOgg") / Path; }
bool FMCSoundBook::HasFile(const FString& Path) { Fresh(); if (const bool* Had = There.Find(Path)) return *Had; return There.Add(Path, GMCServerPackOgg.Contains(Path.ToLower()) || IFileManager::Get().FileExists(*OnDisk(Path.ToLower()))); }
TSharedPtr<const TArray<uint8>> FMCSoundBook::OfPack(const FString& Path) { Fresh(); if (const auto* Had = Packed.Find(Path)) return *Had; const TArray<uint8>* Bytes = GMCServerPackOgg.Find(Path.ToLower()); return Packed.Add(Path, Bytes ? MakeShared<const TArray<uint8>>(*Bytes) : TSharedPtr<const TArray<uint8>>()); } // of their own: the packs may go while one still sounds
