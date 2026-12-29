// MCPing.cpp — Q204: legacy server ping implementation (LegacyServerPinger.java port).
#include "Net/MCPing.h"
#include "Net/MCServerAddress.h" // MCServerAddress_Parse / MCServerAddress_Resolve (blocking, so off-thread)
#include "Async/Async.h"
#include "Net/MCTransport.h"     // FMCTransport: one select-based IO thread + socket per ping

FMCLegacyPinger::~FMCLegacyPinger() = default;
FMCLegacyPinger::FJob::~FJob() = default;

namespace
{
	// Mth.getInt(String, default) (LegacyServerPinger.java:54,57-58): parse the integer, default when absent/bad.
	int32 MC_LegacyInt(const FString& S, int32 Def)
	{
		const FString T = S.TrimStartAndEnd();
		return T.IsNumeric() ? FCString::Atoi(*T) : Def;
	}

	// LegacyProtocolUtils.writeLegacyString (:14-17): short BE char count + the UTF-16BE code units.
	void MC_LegacyWriteString(TArray<uint8>& Out, const FString& S)
	{
		const int32 N = S.Len();
		Out.Add((uint8)((N >> 8) & 0xFF)); Out.Add((uint8)(N & 0xFF));
		for (int32 i = 0; i < N; ++i) { const uint16 C = (uint16)S[i]; Out.Add((uint8)(C >> 8)); Out.Add((uint8)(C & 0xFF)); }
	}

	// Splitter.on(U+0000).limit(6) (LegacyServerPinger.java:14,52): at most six parts, the last keeps the rest.
	TArray<FString> MC_LegacySplit(const FString& S)
	{
		TArray<FString> Parts;
		int32 Start = 0;
		for (int32 i = 0; i < S.Len() && Parts.Num() < 5; ++i)
			if (S[i] == (TCHAR)0) { Parts.Add(S.Mid(Start, i - Start)); Start = i + 1; }
		Parts.Add(S.Mid(Start));
		return Parts;
	}
}

void FMCLegacyPinger::Ping(const FString& Address, TFunction<void(const FMCLegacyPingResult&)> Done)
{
	TUniquePtr<FPing> Entry = MakeUnique<FPing>();
	FString Host; uint16 Port = 25565;
	MCServerAddress_Parse(Address, Host, Port); // ServerAddress.parseString withDefaultPort(25565) (ServerAddress.java:72)
	Entry->Done = MoveTemp(Done);
	Entry->Job = MakeShared<FJob, ESPMode::ThreadSafe>();
	Async(EAsyncExecution::Thread, [Job = Entry->Job, Host, Port]
	{
		FString Ip; uint16 RealPort = 0;
		if (MCServerAddress_Resolve(Host, Port, Ip, RealPort)) // resolveAddress (ServerStatusPinger.java:58)
		{
			Job->bResolved = true;
			TUniquePtr<FMCTransport> T = MakeUnique<FMCTransport>();
			if (T->Connect(Ip, RealPort)) // .connect(resolvedAddress.getAddress(), resolvedAddress.getPort()) (ServerStatusPinger.java:187)
			{
				// channelActive (LegacyServerPinger.java:24-46).
				TArray<uint8> Out;
				Out.Add(254); Out.Add(1); Out.Add(250); // GET_INFO_PACKET_ID, version 1, CUSTOM_PAYLOAD_PACKET_ID (LegacyProtocolUtils.java:7-10, LSP:29-31)
				MC_LegacyWriteString(Out, TEXT("MC|PingHost")); // CUSTOM_PAYLOAD_PACKET_PING_CHANNEL (LegacyProtocolUtils.java:8, LSP:32)
				const int32 SizeIndex = Out.Num();
				Out.Add(0); Out.Add(0);                 // short placeholder patched below (LSP:33-34)
				const int32 PayloadStart = Out.Num();
				Out.Add(127);                           // FAKE_PROTOCOL_VERSION (LegacyProtocolUtils.java:12, LSP:36)
				MC_LegacyWriteString(Out, Host);        // LSP:37
				Out.Add((uint8)((int32)Port >> 24)); Out.Add((uint8)((int32)Port >> 16)); Out.Add((uint8)((int32)Port >> 8)); Out.Add((uint8)(Port & 0xFF)); // writeInt(port) BE (LSP:38)
				const int32 PayloadSize = Out.Num() - PayloadStart;
				Out[SizeIndex] = (uint8)((PayloadSize >> 8) & 0xFF); Out[SizeIndex + 1] = (uint8)(PayloadSize & 0xFF); // setShort(sizeIndex, payloadSize) (LSP:39-40)
				T->SendRaw(Out.GetData(), Out.Num());  // writeAndFlush (LSP:41)
				Job->Transport = MoveTemp(T);
			}
		}
		Job->bReady = true;
	});
	Pings.Add(MoveTemp(Entry));
}

void FMCLegacyPinger::Tick()
{
	// Completed callbacks fire after the loop, like FMCServerPinger::Tick.
	struct FDone { TFunction<void(const FMCLegacyPingResult&)> Done; FMCLegacyPingResult Result; };
	TArray<FDone> Completed;

	TArray<TUniquePtr<FPing>> Now = MoveTemp(Pings); Pings.Reset();
	for (TUniquePtr<FPing>& Entry : Now)
	{
		if (Entry->Job)
		{
			if (!Entry->Job->bReady) { Pings.Add(MoveTemp(Entry)); continue; }
			Entry->Transport = MoveTemp(Entry->Job->Transport); Entry->Job.Reset();
			if (!Entry->Transport) { Completed.Add(FDone{ MoveTemp(Entry->Done), Entry->Result }); continue; } // resolve/connect failed: the listener's onPingFailed already ran, Java's legacy channel never even opened
		}
		if (!Entry->Transport->IsConnected())
		{
			Completed.Add(FDone{ MoveTemp(Entry->Done), Entry->Result }); // exceptionCaught (:67-69) just closes: bOk stays false
			continue;
		}
		TArray<uint8> Received;
		Entry->Transport->PollReceived(Received);
		Entry->Buf.Append(Received);
		if (Entry->Buf.Num() < 3) continue; // firstByte + short charCount (channelRead0 :49-51, readLegacyString :20)
		const uint8 FirstByte = Entry->Buf[0];                              // msg.readUnsignedByte() (:49)
		const int32 CharCount = (int16)((Entry->Buf[1] << 8) | Entry->Buf[2]); // msg.readShort() is SIGNED (readLegacyString :20)
		if (CharCount < 0) { Entry->Transport->Close(); Completed.Add(FDone{ MoveTemp(Entry->Done), Entry->Result }); continue; } // bad length -> exceptionCaught closes (:67-69)
		if (Entry->Buf.Num() < 3 + CharCount * 2) continue; // wait for the whole UTF-16BE string (:22)
		FString Str;
		Str.Reserve(CharCount);
		for (int32 i = 0; i < CharCount; ++i) Str += (TCHAR)((uint16)((Entry->Buf[3 + i * 2] << 8) | Entry->Buf[4 + i * 2])); // msg.toString(..., UTF_16BE) (:22-23)
		if (FirstByte == 255) // DISCONNECT_PACKET_ID (LegacyProtocolUtils.java:11, LSP:50)
		{
			const TArray<FString> Parts = MC_LegacySplit(Str);
			if (Parts.Num() >= 6 && Parts[0] == FString(TEXT("\u00A7" "1"))) // "\u00A71".equals(split.get(0)) (LSP:53); a short answer throws in Java and closes
			{
				Entry->Result.bOk = true;
				Entry->Result.Protocol = MC_LegacyInt(Parts[1], 0);   // Mth.getInt(split.get(1), 0) (:54)
				Entry->Result.Version = Parts[2];                     // split.get(2) (:55)
				Entry->Result.Motd = Parts[3];                        // split.get(3) (:56)
				Entry->Result.Players = MC_LegacyInt(Parts[4], -1);   // Mth.getInt(split.get(4), -1) (:57)
				Entry->Result.MaxPlayers = MC_LegacyInt(Parts[5], -1);// Mth.getInt(split.get(5), -1) (:58)
			}
		}
		Entry->Transport->Close(); // ctx.close() after the first message (:63)
		Completed.Add(FDone{ MoveTemp(Entry->Done), Entry->Result });
	}

	for (FDone& Finished : Completed) Finished.Done(Finished.Result);
}

void FMCLegacyPinger::Cancel()
{
	for (const TUniquePtr<FPing>& Entry : Pings) if (Entry->Transport) Entry->Transport->Close();
	Pings.Empty();
}