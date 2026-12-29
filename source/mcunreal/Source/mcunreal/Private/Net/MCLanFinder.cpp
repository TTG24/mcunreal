#include "Net/MCLanFinder.h"
#include "MCUnreal.h"
#include "Misc/CoreDelegates.h"
#include "SocketSubsystem.h"

namespace
{
constexpr int32 Port = 4445; const TCHAR* const Group = TEXT("224.0.2.60"); // where games call out that a world is open
FString Between(const FString& S, const TCHAR* Open, const TCHAR* Shut) { FString Rest, In; return S.Split(Open, nullptr, &Rest, ESearchCase::CaseSensitive) && Rest.Split(Shut, &In, nullptr, ESearchCase::CaseSensitive) ? In : FString(); }
}
void FMCLanFinder::Begin()
{
	if (Thread) return; static bool bOnce = false; if (!bOnce) { bOnce = true; FCoreDelegates::OnPreExit.AddRaw(this, &FMCLanFinder::End); } Found.Reset(); bStop = bNews = false; ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM); const TSharedRef<FInternetAddr> Any = Net->CreateInternetAddr(), Many = Net->CreateInternetAddr(); bool bGood = false; Any->SetAnyAddress(); Any->SetPort(Port); Many->SetIp(Group, bGood);
	Ear = Net->CreateSocket(NAME_DGram, TEXT("LAN worlds"), false); if (Ear && Ear->SetReuseAddr(true) && Ear->Bind(*Any)) { Ear->JoinMulticastGroup(*Many); Thread.Reset(FRunnableThread::Create(this, TEXT("LAN worlds"))); } if (!Thread) { UE_LOG(LogMCUnreal, Warning, TEXT("Worlds in the network cannot be found: port %d is taken"), Port); End(); }
}
void FMCLanFinder::End() { bStop = true; if (Thread) Thread->WaitForCompletion(); Thread.Reset(); if (!Ear) return; Ear->Close(); if (ISocketSubsystem* Net = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)) Net->DestroySocket(Ear); Ear = nullptr; }
uint32 FMCLanFinder::Run() // "[MOTD]name[/MOTD][AD]port[/AD]", again and again
{
	const TSharedRef<FInternetAddr> From = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateInternetAddr(); uint8 Data[1024]; while (!bStop)
	{
		int32 Got = 0; if (!Ear->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromMilliseconds(100)) || !Ear->RecvFrom(Data, sizeof(Data), Got, *From) || Got <= 0) continue; const FString Said(FUTF8ToTCHAR((const ANSICHAR*)Data, Got)), At = Between(Said, TEXT("[AD]"), TEXT("[/AD]")); if (At.IsEmpty()) continue;
		FMCLanWorld W{ Between(Said, TEXT("[MOTD]"), TEXT("[/MOTD]")), From->ToString(false) + TEXT(":") + At }; if (W.Motd.IsEmpty()) W.Motd = TEXT("missing no"); FScopeLock L(&Lock); if (!Found.ContainsByPredicate([&W](const FMCLanWorld& O) { return O.Address == W.Address; })) { Found.Add(MoveTemp(W)); bNews = true; }
	}
	return 0;
}
