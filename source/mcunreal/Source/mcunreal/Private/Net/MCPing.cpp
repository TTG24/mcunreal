#include "Net/MCPing.h"
#include "Async/Async.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Net/MCServerAddress.h"
#include "Net/MCTransport.h"

namespace
{
void Two(TArray<uint8>& B, int32 V) { B.Add((uint8)(V >> 8)); B.Add((uint8)V); } void Words(TArray<uint8>& B, const FString& S) { Two(B, S.Len()); for (const TCHAR C : S) Two(B, C); }
TArray<uint8> Question(const FString& Host, uint16 Port) { TArray<uint8> In, Out = { 0xFE, 0x01, 0xFA }; In.Add(127); Words(In, Host); Two(In, 0); Two(In, Port); Words(Out, TEXT("MC|PingHost")); Two(Out, In.Num()); Out.Append(In); return Out; }
bool Answer(const TArray<uint8>& B, FMCOldServer& Out) // true: all of it is there. A letter takes two bytes; the parts are parted by zeros, and the first one says so
{
	if (B.Num() < 3) return false; const int32 N = B[1] << 8 | B[2]; if (B.Num() < 3 + 2 * N) return false; TArray<FString> P; P.AddDefaulted(); for (int32 I = 0; I < N; ++I) if (const TCHAR C = (TCHAR)(B[3 + 2 * I] << 8 | B[4 + 2 * I]); C || P.Num() == 6) P.Last().AppendChar(C); else P.AddDefaulted();
	auto Num = [](const FString& S, int32 Else) { const FString T = S.TrimStartAndEnd(); return T.IsNumeric() ? FCString::Atoi(*T) : Else; }; if (B[0] == 0xFF && P.Num() == 6 && P[0] == TEXT("\u00A71")) { Out.bOk = true; Out.Protocol = Num(P[1], 0); Out.Version = P[2]; Out.Motd = P[3]; Out.Players = Num(P[4], -1); Out.MaxPlayers = Num(P[5], -1); } return true;
}
}
void FMCOldPinger::Ping(const FString& Address, FDone Done)
{
	FString Host; uint16 Port = 25565; MCServerAddress_Parse(Address, Host, Port); const TSharedRef<FJob, ESPMode::ThreadSafe> Job = MakeShared<FJob, ESPMode::ThreadSafe>(); Jobs.Emplace(Job, MoveTemp(Done)); Async(EAsyncExecution::Thread, [Job, Host, Port]
	{
		FString Ip; uint16 Real = 0; FMCTransport Line; if (MCServerAddress_Resolve(Host, Port, Ip, Real) && !Job->bStop && Line.Connect(Ip, Real)) { const TArray<uint8> Ask = Question(Host, Port); Line.SendRaw(Ask.GetData(), Ask.Num()); TArray<uint8> Got; const double Until = FPlatformTime::Seconds() + 30; while (!Job->bStop && FPlatformTime::Seconds() < Until) { TArray<uint8> More; const bool bOpen = Line.IsConnected(); Line.PollReceived(More); Got.Append(More); if (Answer(Got, Job->Found) || (!bOpen && !More.Num())) break; FPlatformProcess::Sleep(0.02f); } } Line.Close(); Job->bReady = true;
	});
}
void FMCOldPinger::Tick() { for (int32 I = Jobs.Num() - 1; I >= 0; --I) if (Jobs.IsValidIndex(I) && Jobs[I].Key->bReady) { const auto Job = Jobs[I]; Jobs.RemoveAt(I); if (Job.Value) Job.Value(Job.Key->Found); } }
void FMCOldPinger::Cancel() { for (const auto& J : Jobs) J.Key->bStop = true; Jobs.Reset(); }
