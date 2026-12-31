#include "Sound/MCModSounds.h"
#include "MCUnreal.h"
#include "Net/MCBuffer.h"
#include "Sound/MCSoundEngine.h"

namespace
{
struct FModSound : FMCSoundInstance { using FMCSoundInstance::FMCSoundInstance; }; TMap<int32, TSharedPtr<FModSound>> Running; enum { Relative = 1, Loops = 2, Everywhere = 4, GoesOn = 8 };
}
void MCModSounds::Hear(uint8 What, const TArray<uint8>& Word)
{
	FMCReader R(Word); const int32 Id = R.ReadInt(); if (What == 'z') { TSharedPtr<FModSound> S; if (Running.RemoveAndCopyValue(Id, S) && S) { S->bStopped = true; FMCSoundEngine::Get().Stop(S); } return; }
	const uint8 Source = R.ReadUByte(), How = R.ReadUByte(); const float Loud = R.ReadFloat(), High = R.ReadFloat(); const auto D = [&R] { return R.ReadDouble(); }; FVector At; At.X = D(); At.Y = D(); At.Z = D(); R.ReadUByte(); if (At.ContainsNaN() || !FMath::IsFinite(Loud) || !FMath::IsFinite(High)) return;
	if (What == 'y') { if (const TSharedPtr<FModSound>* S = Running.Find(Id)) { (*S)->Pos = At; (*S)->Volume = Loud; (*S)->Pitch = High; } return; }
	const TArray<uint8> Name = R.ReadBytes(R.Remaining()); const FUTF8ToTCHAR U((const ANSICHAR*)Name.GetData(), Name.Num()); const TSharedRef<FModSound> S = MakeShared<FModSound>(FString::ConstructFromPtrSize(U.Get(), U.Length()), (EMCSoundSource)FMath::Min<int32>(Source, (int32)EMCSoundSource::Num - 1), FMath::Clamp(Loud, 0.f, 16.f), FMath::Clamp(High, 0.1f, 4.f), FMath::Rand());
	static TSet<FString> Told; if (bool bHad = false; Told.Add(S->Event, &bHad), !bHad) UE_LOG(LogMCUnreal, Log, TEXT("SHAPES: a mod plays %s, known %d"), *S->Event, FMCSoundEngine::Get().HasEvent(S->Event));
	S->Pos = At; S->bRelative = How & Relative; S->bLinear = !(How & Everywhere); S->bLooping = (How & Loops) != 0; S->bTicking = (How & GoesOn) != 0; S->bCanStartSilent = S->bTicking; if (S->bTicking) Running.Add(Id, S); FMCSoundEngine::Get().Play(S);
}
void MCModSounds::StopAll() { for (const auto& S : Running) if (S.Value) { S.Value->bStopped = true; FMCSoundEngine::Get().Stop(S.Value); } Running.Reset(); }
