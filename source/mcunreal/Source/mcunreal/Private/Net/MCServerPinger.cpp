#include "Net/MCServerPinger.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Gui/MCHud.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Base64.h"
#include "Net/MCBuffer.h"
#include "Net/MCProtocol.h"
#include "Net/MCServerAddress.h"
#include "Net/MCTransport.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <atomic>

struct FMCServerPinger::FAsk { std::atomic<bool> bDone{ false }, bStop{ false }; FString Host; uint16 Port = 25565; FMCServerStatus Is; TUniquePtr<FNbtTag> Words; }; // Words become a text on the game thread, which knows the language

namespace
{
using FTag = TUniquePtr<FNbtTag>; using FValue = TSharedPtr<FJsonValue>; constexpr double Patience = 30; // seconds without a word
FTag TagOf(const FValue& V) // a text as the game itself sends it; null for nothing
{
	FTag T = MakeUnique<FNbtTag>(); const TArray<FValue>* All; const TSharedPtr<FJsonObject>* O; if (!V || V->IsNull()) return nullptr; if (V->Type == EJson::String) { T->Type = ENbtType::String; T->Str = V->AsString(); } else if (V->Type == EJson::Boolean) { T->Type = ENbtType::Byte; T->B = V->AsBool(); }
	else if (V->Type == EJson::Number) { const double D = V->AsNumber(); const int32 I = (int32)FMath::Clamp<double>(D, MIN_int32, MAX_int32); T->Type = I == D ? ENbtType::Int : ENbtType::Float; if (I == D) T->I = I; else T->F = (float)D; }
	else if (V->TryGetObject(O)) { T->Type = ENbtType::Compound; for (const auto& F : (*O)->Values) if (FTag Child = TagOf(F.Value)) T->Compound.Add(FString(F.Key), MoveTemp(Child)); }
	else if (V->TryGetArray(All) && All->Num()) { T->Type = ENbtType::List; for (const FValue& One : *All) { FTag Child = TagOf(One); if (!Child) { Child = MakeUnique<FNbtTag>(); Child->Type = ENbtType::String; } T->List.Add(MoveTemp(Child)); } } else return nullptr; return T;
}
bool Read(const FString& Json, FMCServerStatus& S, FTag& Words)
{
	TSharedPtr<FJsonObject> All; if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), All) || !All) return false; const TSharedPtr<FJsonObject>* O; const TArray<FValue>* L; FString Picture; Words = TagOf(All->TryGetField(TEXT("description")));
	if (All->TryGetObjectField(TEXT("players"), O)) { S.bHasPlayers = (*O)->TryGetNumberField(TEXT("max"), S.MaxPlayers) && (*O)->TryGetNumberField(TEXT("online"), S.OnlinePlayers); if ((*O)->TryGetArrayField(TEXT("sample"), L)) for (const FValue& V : *L) if (const TSharedPtr<FJsonObject>* P; V && V->TryGetObject(P)) { FMCStatusSample& One = S.Sample.AddDefaulted_GetRef(); (*P)->TryGetStringField(TEXT("id"), One.Id); (*P)->TryGetStringField(TEXT("name"), One.Name); } }
	if (All->TryGetObjectField(TEXT("version"), O)) S.bHasVersion = (*O)->TryGetStringField(TEXT("name"), S.VersionName) && (*O)->TryGetNumberField(TEXT("protocol"), S.VersionProtocol); // half of either is as good as none
	if (All->TryGetStringField(TEXT("favicon"), Picture) && Picture.RemoveFromStart(TEXT("data:image/png;base64,"))) { Picture.ReplaceInline(TEXT("\n"), TEXT("")); FBase64::Decode(Picture, S.Favicon); } return true;
}
bool Next(TArray<uint8>& In, TArray<uint8>& Packet) // takes the first whole packet out; its length stands before it, seven bits a byte
{
	uint32 Long = 0; int32 At = 0; for (bool bMore = true; bMore; ++At) { if (At > 4 || At >= In.Num()) return false; Long |= (uint32)(In[At] & 127) << At * 7; bMore = In[At] > 127; } if (Long > (uint32)(In.Num() - At)) return false; Packet = TArray<uint8>(&In[0] + At, (int32)Long); In.RemoveAt(0, At + (int32)Long); return true;
}
void Say(FMCTransport& To, uint8 Id, const FMCWriter& What) { FMCWriter W; W.WriteVarInt(What.Data.Num() + 1); W.WriteVarInt(Id); W.WriteBytes(What.Data); To.SendRaw(W.Data.GetData(), W.Data.Num()); }
}

void FMCServerPinger::Ping(const FString& Address, FDone Done)
{
	const TSharedPtr<FAsk> A = MakeShared<FAsk>(); MCServerAddress_Parse(Address, A->Host, A->Port); Asks.Emplace(A, MoveTemp(Done)); Async(EAsyncExecution::Thread, [A]
	{
		FMCServerStatus& S = A->Is; FString Ip; uint16 Port = 0; FMCTransport Wire; ON_SCOPE_EXIT { Wire.Close(); A->bDone = true; }; if (!MCServerAddress_Resolve(A->Host, A->Port, Ip, Port)) return; if (!Wire.Connect(Ip, Port)) { S.bUnreachable = true; return; }
		FMCWriter Hello; Hello.WriteVarInt(MCWire::Protocol); Hello.WriteUtf(A->Host, 1024); Hello.WriteUShort(A->Port); Hello.WriteVarInt(1); Say(Wire, 0, Hello); Say(Wire, 0, FMCWriter()); // who asks, and that it only wants to know; then the question itself
		TArray<uint8> In, Packet; double Heard = FPlatformTime::Seconds(), Asked = 0; while (!A->bStop)
		{
			const bool bOpen = Wire.IsConnected(); TArray<uint8> New; Wire.PollReceived(New); const double Now = FPlatformTime::Seconds(); if (New.Num()) { In.Append(New); Heard = Now; } // a server may answer and hang up at once
			while (Next(In, Packet)) { FMCReader R(Packet.GetData(), Packet.Num()); const int32 Id = Packet.Num() ? R.ReadVarInt() : -1; if (Id == 1 && Asked > 0) { S.PingMs = (int64)((Now - Asked) * 1000); return; } if (Id) continue; if (Asked > 0 || !Read(R.ReadUtf(MAX_int32), S, A->Words)) return; S.bOk = true; Asked = FPlatformTime::Seconds(); FMCWriter W; W.WriteLong((int64)(Asked * 1000)); Say(Wire, 1, W); } // the second question measures the way
			if (!bOpen || Now - Heard > Patience) return; FPlatformProcess::Sleep(Asked > 0 ? 0.001f : 0.01f);
		}
	});
}
void FMCServerPinger::Tick()
{
	TArray<TPair<TSharedPtr<FAsk>, FDone>> Come; for (int32 I = 0; I < Asks.Num(); ) if (Asks[I].Key->bDone) { Come.Add(MoveTemp(Asks[I])); Asks.RemoveAt(I); } else ++I; for (const auto& C : Come) { FAsk& A = *C.Key; if (A.Words) A.Is.Description = MCHud_Text(*A.Words); C.Value(A.Is); } // whoever is told may ask again
}
void FMCServerPinger::Cancel() { for (const auto& A : Asks) A.Key->bStop = true; Asks.Reset(); }

FMCRichText MCStatus_ComponentFromJson(const FString& Json)
{
	TArray<FValue> A; if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Json + TEXT("]")), A) && A.Num()) if (const FTag T = TagOf(A[0])) return MCHud_Text(*T); return MCPlainText(Json); // it may be a bare word, which only a list can hold
}
static FAutoConsoleCommand GMCTestPing(TEXT("mc.test.slp"), TEXT("mc.test.slp <address>: logs the answer"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (!A.Num()) return; const TSharedRef<FMCServerPinger> P = MakeShared<FMCServerPinger>(); const TSharedRef<bool> bDone = MakeShared<bool>(false); P->Ping(A[0], [bDone, At = A[0]](const FMCServerStatus& S) { *bDone = true; UE_LOG(LogTemp, Display, TEXT("PING %s ok %d unreachable %d motd '%s' version '%s' %d players %d/%d icon %d ping %lld"), *At, S.bOk, S.bUnreachable, *MCTextString(S.Description), *S.VersionName, S.VersionProtocol, S.OnlinePlayers, S.MaxPlayers, S.Favicon.Num(), S.PingMs); });
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([P, bDone](float) { P->Tick(); return !*bDone; }));
}));
