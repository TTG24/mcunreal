// MCServerPinger.cpp — non-blocking Server List Ping port of c264 ServerStatusPinger.java.
#include "Net/MCServerPinger.h"
#include "Net/MCProtocol.h"
#include "Net/MCBuffer.h"    // FMCWriter/FMCReader wire primitives
#include "Net/MCServerAddress.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "Net/MCTransport.h" // FMCTransport: one select-based IO thread + socket per ping
#include "Gui/MCHud.h"       // MCHud_Text: component NBT tag -> FMCRichText with the client language
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/Base64.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include "Windows/HideWindowsPlatformTypes.h"

FMCServerPinger::~FMCServerPinger() = default;
FMCServerPinger::FJob::~FJob() = default;

namespace
{
	// VarInt at Offset in Buf: bytes consumed, or -1 when incomplete (>4 continuation bytes seen, or buffer ran out).
	int32 MC_PingTryVarInt(const TArray<uint8>& Buf, int32 Offset, int32& OutValue)
	{
		uint32 Result = 0;
		int32 Shift = 0;
		for (int32 i = 0; i < 5; ++i)
		{
			if (Offset + i >= Buf.Num()) return -1;
			const uint8 B = Buf[Offset + i];
			Result |= (uint32)(B & 0x7F) << Shift;
			if ((B & 0x80) == 0) { OutValue = (int32)Result; return i + 1; }
			Shift += 7;
		}
		return -1;
	}

	// [VarInt frameLen][VarInt packetId][body]; frameLen covers the id varint + body (MCPing.cpp:66-73, m264 PacketByteBuf framing).
	TArray<uint8> MC_PingFrame(uint8 PacketId, const TArray<uint8>& Body)
	{
		FMCWriter W;
		W.WriteVarInt(Body.Num() + 1); // id varint is 1 byte for ids < 128
		W.WriteVarInt(PacketId);
		W.WriteBytes(Body);
		return W.Data;
	}

	int64 MC_PingNowMs() { return (int64)(FPlatformTime::Seconds() * 1000.0); } // Util.getMillis: monotonic milliseconds (ServerStatusPinger.java:118,135)

	// Status JSON (a Component) -> NBT tag shape MCRichText_FromNbt consumes: strings, compounds, lists, numbers, bools map 1:1.
	TUniquePtr<FNbtTag> MC_StatusJsonToTag(const TSharedPtr<FJsonValue>& V)
	{
		if (!V.IsValid()) return nullptr;
		TUniquePtr<FNbtTag> T = MakeUnique<FNbtTag>();
		switch (V->Type) // FJsonValue.Type is
		{
		case EJson::String:
			T->Type = ENbtType::String; T->Str = V->AsString(); return T;
		case EJson::Number:
		{
			const double D = V->AsNumber();
			if (D == FMath::FloorToDouble(D) && FMath::Abs(D) <= 2147483647.0) { T->Type = ENbtType::Int; T->I = (int32)D; }
			else { T->Type = ENbtType::Float; T->F = (float)D; }
			return T;
		}
		case EJson::Boolean:
			T->Type = ENbtType::Byte; T->B = V->AsBool() ? 1 : 0; return T;
		case EJson::Object:
		{
			T->Type = ENbtType::Compound;
			const TSharedPtr<FJsonObject> O = V->AsObject();
			if (!O.IsValid()) return nullptr;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : O->Values)
			{
				if (TUniquePtr<FNbtTag> Child = MC_StatusJsonToTag(Field.Value)) T->Compound.Add(Field.Key, MoveTemp(Child));
			}
			return T;
		}
		case EJson::Array:
		{
			const TArray<TSharedPtr<FJsonValue>> Items = V->AsArray();
			if (Items.IsEmpty()) return nullptr;
			T->Type = ENbtType::List;
			bool bAllCompound = true;
			for (const TSharedPtr<FJsonValue>& Item : Items) if (!Item.IsValid() || Item->Type != EJson::Object) bAllCompound = false;
			T->ListElementType.Add(bAllCompound ? ENbtType::Compound : ENbtType::String);
			for (const TSharedPtr<FJsonValue>& Item : Items)
			{
				TUniquePtr<FNbtTag> Child = MC_StatusJsonToTag(Item);
				if (!Child) { Child = MakeUnique<FNbtTag>(); Child->Type = ENbtType::String; } // null element: empty literal
				T->List.Add(MoveTemp(Child));
			}
			return T;
		}
		default:
			return nullptr; // Null
		}
	}

	// ClientboundStatusResponsePacket body: VarInt jsonLength (lenientJson 32767) + UTF-8 JSON (ClientboundStatusResponsePacket.java:15-19).
	// Field order and optionality per ServerStatus.CODEC (ServerStatus.java:25-35). True when the JSON decoded.
	bool MC_StatusReadResponse(const FString& Json, TFunctionRef<FMCRichText(const FNbtTag&)> Text, FMCServerStatus& S)
	{
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return false;

		// description: Component, lenientOptionalFieldOf default CommonComponents.EMPTY (ServerStatus.java:27).
		if (const TSharedPtr<FJsonValue> Desc = Root->TryGetField(TEXT("description"))) // TryGetField returns by value (JsonObject.h:355)
		{
			if (const TUniquePtr<FNbtTag> Tag = MC_StatusJsonToTag(Desc)) S.Description = Text(*Tag);
		}

		// players: lenientOptionalFieldOf (ServerStatus.java:28); Players.CODEC: INT max, INT online, lenientOptional list sample (ServerStatus.java:55-62).
		if (const TSharedPtr<FJsonValue> Players = Root->TryGetField(TEXT("players")))
		{
			const TSharedPtr<FJsonObject>* P = nullptr; // TryGetObject takes const TSharedPtr<FJsonObject>*& (JsonValue.h:90)
			if (Players->TryGetObject(P) && P) // TryGetObject succeeds only for objects and always yields a non-null FJsonObject
			{
				S.bHasPlayers = (*P)->TryGetNumberField(TEXT("max"), S.MaxPlayers) && (*P)->TryGetNumberField(TEXT("online"), S.OnlinePlayers); // both are needed
				if (const TSharedPtr<FJsonValue> Sample = (*P)->TryGetField(TEXT("sample")))
				{
					const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
					if (Sample->TryGetArray(Items))
					{
						for (const TSharedPtr<FJsonValue>& Item : *Items)
						{
							const TSharedPtr<FJsonObject>* Entry = nullptr;
							if (Item.IsValid() && Item->TryGetObject(Entry) && Entry)
							{
								FMCStatusSample Sam;
								Sam.Id = (*Entry)->GetStringField(TEXT("id"));     // NameAndId.CODEC fieldOf "id" UUID string (NameAndId.java:13)
								Sam.Name = (*Entry)->GetStringField(TEXT("name")); // NameAndId.CODEC fieldOf "name"
								S.Sample.Add(MoveTemp(Sam));
							}
						}
					}
				}
			}
		}

		// version: lenientOptionalFieldOf (ServerStatus.java:29); Version.CODEC: STRING name, INT protocol (ServerStatus.java:65-69).
		if (const TSharedPtr<FJsonValue> Version = Root->TryGetField(TEXT("version")))
		{
			const TSharedPtr<FJsonObject>* V = nullptr;
			if (Version->TryGetObject(V) && V)
			{
				S.bHasVersion = (*V)->TryGetStringField(TEXT("name"), S.VersionName) && (*V)->TryGetNumberField(TEXT("protocol"), S.VersionProtocol); // both are needed
			}
		}

		// favicon: lenientOptionalFieldOf (ServerStatus.java:30); prefix check, strip "\n", base64 decode; bad format/malformed = absent (ServerStatus.java:38-51).
		if (const TSharedPtr<FJsonValue> Favicon = Root->TryGetField(TEXT("favicon")))
		{
			FString Icon;
			static const FString Prefix = TEXT("data:image/png;base64,"); // Favicon.PREFIX (ServerStatus.java:38)
			if (Favicon->TryGetString(Icon) && Icon.StartsWith(Prefix)) // FJsonValue::TryGetString is a direct member (JsonValue.h)
			{
				Icon = Icon.RightChop(Prefix.Len());
				Icon.ReplaceInline(TEXT("\n"), TEXT("")); // replaceAll("\n", "") (ServerStatus.java:45)
				FBase64::Decode(Icon, S.Favicon); // decode failure leaves it empty = favicon absent (ServerStatus.java:48-50)
			}
		}

		// enforcesSecureChat: Codec.BOOL lenientOptionalFieldOf default false (ServerStatus.java:31).
		if (const TSharedPtr<FJsonValue> Secure = Root->TryGetField(TEXT("enforcesSecureChat")))
		{
			bool bVal = false;
			if (Secure->TryGetBool(bVal)) S.bEnforcesSecureChat = bVal;
		}

		// contact: Codec.STRING lenientOptionalFieldOf (ServerStatus.java:32).
		if (const TSharedPtr<FJsonValue> Contact = Root->TryGetField(TEXT("contact")))
		{
			FString Val;
			if (Contact->TryGetString(Val)) S.Contact = Val;
		}
		return true;
	}
}

void FMCServerPinger::Ping(const FString& Address, TFunction<void(const FMCServerStatus&)> Done)
{
	TUniquePtr<FPing> Entry = MakeUnique<FPing>();
	MCServerAddress_Parse(Address, Entry->Host, Entry->Port); Entry->Done = MoveTemp(Done);
	Entry->Job = MakeShared<FJob, ESPMode::ThreadSafe>();
	Async(EAsyncExecution::Thread, [Job = Entry->Job, Host = Entry->Host, Port = Entry->Port]
	{
		FString Ip; uint16 RealPort = 0;
		if (MCServerAddress_Resolve(Host, Port, Ip, RealPort)) { Job->bResolved = true; TUniquePtr<FMCTransport> T = MakeUnique<FMCTransport>(); if (T->Connect(Ip, RealPort)) Job->Transport = MoveTemp(T); }
		Job->bReady = true;
	});
	Pings.Add(MoveTemp(Entry));
}

void FMCServerPinger::Tick()
{
	// Completed callbacks fire after the loop: Done may Ping() again and mutate Pings.
	struct FDone { TFunction<void(const FMCServerStatus&)> Done; FMCServerStatus Status; };
	TArray<FDone> Completed;

	TArray<TUniquePtr<FPing>> Now = MoveTemp(Pings); Pings.Reset();
	for (TUniquePtr<FPing>& Entry : Now)
	{

		if (Entry->Job)
		{
			if (!Entry->Job->bReady) { Pings.Add(MoveTemp(Entry)); continue; }
			Entry->Transport = MoveTemp(Entry->Job->Transport); const bool bResolved = Entry->Job->bResolved; Entry->Job.Reset(); Entry->LastData = FPlatformTime::Seconds();
			if (!Entry->Transport) { Entry->Status.bUnreachable = bResolved; Entry->Status.ErrorTextKey = TEXT("multiplayer.status.cannot_connect"); Completed.Add(FDone{ MoveTemp(Entry->Done), MoveTemp(Entry->Status) }); continue; }
			FMCWriter W; W.WriteVarInt(MC264::ProtocolVersion); W.WriteUtf(Entry->Host, 1024); W.WriteUShort(Entry->Port); W.WriteVarInt(1); // ClientIntentionPacket: protocol, the typed host and port, intention STATUS
			TArray<uint8> Out = MC_PingFrame(0x00, W.Data); Out.Append(MC_PingFrame(0x00, TArray<uint8>())); // and the empty status request
			Entry->Transport->SendRaw(Out.GetData(), Out.Num());
		}
		const bool bOpen = Entry->Transport->IsConnected(); // read before the last bytes are taken: a server may answer and close at once

		TArray<uint8> Received;
		Entry->Transport->PollReceived(Received);
		Entry->Buf.Append(Received); if (Received.Num()) Entry->LastData = FPlatformTime::Seconds();

		// Consume whole frames: [VarInt len][VarInt packetId][payload].
		int32 Offset = 0;
		while (true)
		{
			int32 FrameLen = 0;
			const int32 VLen = MC_PingTryVarInt(Entry->Buf, Offset, FrameLen);
			if (VLen < 0 || Offset + VLen + FrameLen > Entry->Buf.Num()) break; // incomplete frame: wait for more bytes
			if (FrameLen <= 0) { ++Offset; continue; }                          // degenerate length: skip the byte, keep scanning
			FMCReader R(Entry->Buf.GetData() + Offset + VLen, FrameLen);
			const int32 PacketId = R.ReadVarInt();
			const TArray<uint8> Payload = R.ReadBytes(FrameLen - R.Tell());
			Entry->Buf.RemoveAt(0, Offset + VLen + FrameLen);
			Offset = 0;

			if (PacketId == 0x00 && !Entry->bReceivedPing)
			{
				// ClientboundStatusResponsePacket, id 0 (StatusProtocols.java:22). handleStatusResponse (ServerStatusPinger.java:72-122).
				Entry->bReceivedPing = true; // :76
				FMCReader PR(Payload.GetData(), Payload.Num()); // FMCReader takes (const uint8*, int32) (MCBuffer.h:77)
				int32 JsonLen = PR.ReadVarInt(); JsonLen = FMath::Clamp(JsonLen, 0, PR.Remaining()); // lenientJson(32767) counts characters, not bytes
				const TArray<uint8> JsonBytes = PR.ReadBytes(JsonLen);
				FString Json;
				{
					const FUTF8ToTCHAR Conv(reinterpret_cast<const char*>(JsonBytes.GetData()), JsonBytes.Num());
					Json = FString::ConstructFromPtrSize(Conv.Get(), Conv.Length()); // FString(ptr, n) would take n as slack and read past the end
				}
				const auto Text = [](const FNbtTag& T) { return MCHud_Text(T); };
				if (MC_StatusReadResponse(Json, Text, Entry->Status))
				{
					Entry->Status.bOk = true;
					Entry->PingStart = MC_PingNowMs(); // :118
					FMCWriter W;
					W.WriteLong(Entry->PingStart);     // ServerboundPingRequestPacket writeLong (:22-24)
					const TArray<uint8> Frame = MC_PingFrame(0x01, W.Data); // ping_request id 1 (StatusProtocols.java:17)
					Entry->Transport->SendRaw(Frame.GetData(), Frame.Num());
					Entry->bSuccess = true;            // :120
				}
				else
				{
					Entry->Transport->Close(); // JSON decode failure breaks the connection; onDisconnect then reports cannot_connect
				}
			}
			else if (PacketId == 0x00)
			{
				Entry->Transport->Close(); // second status response: disconnect "multiplayer.status.unrequested" (:73-74)
			}
			else if (PacketId == 0x01)
			{
				// ClientboundPongResponsePacket, id 1 (StatusProtocols.java:23): one long, echoed back unread (ClientboundPongResponsePacket.java:13-15).
				FMCReader PR(Payload.GetData(), Payload.Num());
				PR.ReadLong();
				Entry->Status.PingMs = MC_PingNowMs() - Entry->PingStart; // data.ping = now - then (:134-136)
				Entry->Transport->Close();                                 // connection.disconnect "multiplayer.status.finished" (:137)
				Entry->bDone = true;
				Completed.Add(FDone{ MoveTemp(Entry->Done), MoveTemp(Entry->Status) }); // onPongResponse.run() (:138)
			}
		}

		if (Entry->bDone) continue;
		if (!bOpen || !Entry->Transport->IsConnected() || FPlatformTime::Seconds() - Entry->LastData > 30.0) // handleDisconnection (ServerStatusPinger.java:141-146); the ping of servers before 1.7 is not ported
		{
			if (!Entry->bSuccess) { Entry->Status.bOk = false; Entry->Status.ErrorTextKey = TEXT("multiplayer.status.cannot_connect"); }
			Completed.Add(FDone{ MoveTemp(Entry->Done), MoveTemp(Entry->Status) }); continue;
		}
		Pings.Add(MoveTemp(Entry)); // back in; order within one tick is irrelevant (Java iterates a synchronized list too)
	}

	for (FDone& Finished : Completed) Finished.Done(Finished.Status);
}

void FMCServerPinger::Cancel()
{
	// removeAll (ServerStatusPinger.java:212-224): connected ones get disconnect "multiplayer.status.cancelled" and are removed; no callback runs.
	for (const TUniquePtr<FPing>& Entry : Pings) if (Entry->Transport) Entry->Transport->Close();
	Pings.Empty();
}
// mc.test.slp <address>: logs the answer (tests)
FMCRichText MCStatus_ComponentFromJson(const FString& Json)
{
	TArray<TSharedPtr<FJsonValue>> A; // wrapped in a list, because a component may be a bare string
	const TSharedRef<TJsonReader<>> Rd = TJsonReaderFactory<>::Create(TEXT("[") + Json + TEXT("]"));
	if (FJsonSerializer::Deserialize(Rd, A) && A.Num() > 0)
		if (const TUniquePtr<FNbtTag> Tag = MC_StatusJsonToTag(A[0])) return MCHud_Text(*Tag);
	return MCPlainText(Json);
}

static FAutoConsoleCommand GMCTestPing(TEXT("mc.test.slp"), TEXT("mc.test.slp <address>"), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& A)
{
	if (!A.Num()) return; TSharedRef<FMCServerPinger> P = MakeShared<FMCServerPinger>(); TSharedRef<bool> bDone = MakeShared<bool>(false); const FString Addr = A[0];
	P->Ping(Addr, [bDone, Addr](const FMCServerStatus& S) { *bDone = true; UE_LOG(LogTemp, Display, TEXT("PING %s ok %d unreachable %d motd '%s' version '%s' %d players %d/%d icon %d ping %lld"), *Addr, S.bOk, S.bUnreachable, *MCTextString(S.Description), *S.VersionName, S.VersionProtocol, S.OnlinePlayers, S.MaxPlayers, S.Favicon.Num(), S.PingMs); });
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([P, bDone](float) { P->Tick(); return !*bDone; }));
}));
