#include "MCConnection.h"
#include "Net/MCShadow.h"
#include "Net/MCMods.h"
#include "Async/Async.h"
#include "Async/ParallelFor.h"
#include "Entity/MCSkins.h"
#include "Gui/MCChat.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCRichText.h"
#include "Gui/MCServerDebug.h"
#include "Gui/MCTooltip.h"
#include "HAL/ConsoleManager.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCAccount.h"
#include "Net/MCCommandTree.h"
#include "Net/MCLanFinder.h"
#include "Net/MCServerAddress.h"
#include "Net/MCServerPacks.h"
#include "Net/MCServerPinger.h"
#include "Net/MCTagStore.h"
#include "Player/MCOptions.h"
#include "Render/MCPostEffects.h"
#include "Sound/MCSoundManager.h"
#include "zlib.h"

extern bool GMCMinecartImprovements;
bool GMCMenuJoinWasTransfer = false; // the title of the page when joining fails
FMCWorldPace GMCPace;
TMap<int64, FMCChunk>* UMCConnection::FWorldChunks::Of = nullptr;

namespace
{
constexpr int32 LongestFrame = (1 << 21) - 1, LongestPacket = 8 << 20;
constexpr double SilenceAllowed = 30;

FMCRichText Words(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
FString With(const TCHAR* Key, const FString& What) { return MCLang(Key).Replace(TEXT("%s"), *What, ESearchCase::CaseSensitive); }
FMCServerEntry* EntryOf(const FString& Host, uint16 Port) { return GMCServerList.FindByPredicate([&](const FMCServerEntry& E) { return E.Port == Port && E.Host == Host; }); }

int32 SevenBits(uint32 V) { int32 N = 1; for (; V > 127; V >>= 7) ++N; return N; }

// zlib keeps 40 KB of tables for unpacking; one set for each thread, used again and again.
struct FUnpacker
{
	z_stream Z; bool bReady; FUnpacker() { FMemory::Memzero(Z); bReady = inflateInit(&Z) == Z_OK; } ~FUnpacker() { if (bReady) inflateEnd(&Z); }
	bool Run(const uint8* From, int32 Size, uint8* To, int32 Want)
	{
		if (!bReady || inflateReset(&Z) != Z_OK) return false;
		Z.next_in = const_cast<Bytef*>(From); Z.avail_in = Size; Z.next_out = To; Z.avail_out = Want; return inflate(&Z, Z_FINISH) == Z_STREAM_END && Z.avail_out == 0;
	}
};

struct FArrived // a packet in the bytes that have arrived
{
	const uint8* From = nullptr; int32 Size = 0, Want = 0, End = 0; bool bGood = true; TArray<uint8> Data; // Want: its size when unpacked, 0 = it came as it is
	void Unpack()
	{
		if (!Want) return;
		thread_local FUnpacker Unpacker; Data.SetNumUninitialized(Want, EAllowShrinking::No); bGood = Unpacker.Run(From, Size, Data.GetData(), Want); From = Data.GetData(); Size = Want;
	}
};
}

// ---- beginning and end ----

void UMCConnection::Reset()
{
	Transport.Close(); Crypto.Reset(); InBuf.Reset(); InAt = 0; bPackedIn = bPackedOut = false; Threshold = -1; bConnecting = false; ++Attempt;
}

bool UMCConnection::ConnectToServer(const FString& Host, uint16 Port, const FString& Name)
{
	const bool bSentHere = bMovedHere; bMovedHere = false; Reset();
	const FString Key = FString::Printf(TEXT("%s:%d"), *Host, Port); const FMCServerEntry* Entry = EntryOf(Host, Port); GMCServerPacks.BeginConnection(this, Key, Entry ? Entry->PackStatus : GMCServerPacks.GetStatus(Key));
	ServerHost = Host; ServerPort = Port; Username = Name; ProfileId = FGuid(); if (!GMCBootOwnWorld && MCAccount().IsValid()) { Username = MCAccount().Name; ProfileId = MCAccount().Id; }

	if (!bSentHere) { Cookies.Reset(); bWarnedUnsigned = false; } // a server that passes the player on may give them something for the next one
	Registries.Reset(); GMCTags.Reset(); EnabledFeatures.Reset(); CustomChatCompletions.Reset(); CustomReportDetails.Reset(); ServerBrand.Reset(); ToldOptions.Reset();
	bConductSeen = false; ConductHash = 0; PingRttMs = -1; Rate = {}; LastHeard = 0;

	State = EMCNetState::Handshake; GMCMenuJoinWasTransfer = bSentHere; GMCConnectStatusKey = bSentHere ? TEXT("connect.transferring") : TEXT("connect.connecting"); GMCGameScreens.Kind = FMCGameScreens::EKind::Connect;
	bConnecting = true; // names and dialling can take seconds
	Async(EAsyncExecution::Thread, [Me = TWeakObjectPtr<UMCConnection>(this), Mine = Attempt, Host, Port, bSentHere]
	{
		FString Ip, Why; uint16 Real = Port; SOCKET S = INVALID_SOCKET;
		if (!MCServerAddress_Resolve(Host, Port, Ip, Real)) Why = MCLang(TEXT("disconnect.unknownHost")); else if ((S = FMCTransport::Open(Ip, Real, &Why)) == INVALID_SOCKET && Why.IsEmpty()) Why = MCLang(TEXT("connect.failed"));
		AsyncTask(ENamedThreads::GameThread, [=]
		{
			UMCConnection* C = Me.Get(); if (!C || C->Attempt != Mine) { FMCTransport::Discard(S); return; } // given up meanwhile
			C->bMovedHere = bSentHere; C->Dialled(S, Ip, Real, Why); C->bMovedHere = false;
		});
	});
	return true;
}

void UMCConnection::Dialled(SOCKET S, const FString& Ip, uint16 Port, const FString& Why)
{
	bConnecting = false;
	if (S == INVALID_SOCKET)
	{
		State = EMCNetState::Disconnected; GMCGameScreens.Kind = FMCGameScreens::EKind::None; GMCGameScreens.bJoinFailed = true; GMCBootState = EMCBootState::Menu; GMCBootStatus = With(TEXT("disconnect.genericReason"), Why);
		UE_LOG(LogMCUnreal, Warning, TEXT("Joining failed: %s (%s)"), *Why, *ServerHost); return;
	}
	Transport.Adopt(S, Ip, Port); LastHeard = FPlatformTime::Seconds();
	FMCPacket Hello(0); Hello.Num(MCWire::Protocol).Text(ServerHost + (MCShadow_Speaks() ? MCMods_AddressMark() : FString()), 1024); Hello.W.WriteUShort(ServerPort); Hello.Num(bMovedHere ? MCWire::ToPlayMovedHere : MCWire::ToPlay); Send(Hello);
	State = EMCNetState::Login; FMCPacket Who(MCWire::LoginOut::Hello); Who.Text(Username, 16).W.WriteUUID(ProfileId); Send(Who);
}

void UMCConnection::Disconnect(const FString& Reason)
{
	MCShadow_Left();
	UE_LOG(LogMCUnreal, Log, TEXT("Disconnected: %s"), *Reason);
	const EMCNetState Was = State; const bool bOnTheWay = GMCBootState == EMCBootState::Joining || Was == EMCNetState::Handshake || Was == EMCNetState::Login || (Was == EMCNetState::Configuration && GMCBootState != EMCBootState::Playing);
	Reset(); State = EMCNetState::Disconnected; MCSoundManager::StopAll(); MCPostEffects::SetActive({}); GMCCommandTree.Reset();
	if (Was != EMCNetState::Disconnected) GMCGameScreens.Disconnect.Reason = Words(TEXT("disconnect.endOfStream"));
	if (bOnTheWay) { GMCGameScreens.Kind = FMCGameScreens::EKind::None; GMCGameScreens.bJoinFailed = true; GMCBootStatus.Empty(); GMCBootState = EMCBootState::Menu; }
}
void UMCConnection::Leave(const FMCRichText& Why) { Disconnect(MCTextString(Why)); GMCGameScreens.Disconnect.Reason = Why; }

void UMCConnection::Broken(const TCHAR* What)
{
	const FString Why = With(TEXT("disconnect.genericReason"), FString(TEXT("Internal Exception: ")) + What), Link = BugReportLink; Leave(MCPlainText(Why));
	const FDateTime Now = FDateTime::Now(); const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("debug"));
	FString Text = TEXT("---- MCUnreal: a server sent something that cannot be read ----\n"); if (!Link.IsEmpty()) Text += TEXT("The server takes reports at ") + Link + TEXT("\n");
	Text += FString::Printf(TEXT("\nTime: %s\nPacket error: %s\n"), *Now.ToString(TEXT("%Y-%m-%d %H:%M:%S")), *Why);
	const bool bSaved = FFileHelper::SaveStringToFile(Text, *(Dir / Now.ToString(TEXT("disconnect-%Y-%m-%d_%H.%M.%S-client.txt")))); GMCGameScreens.Disconnect.ReportDir = bSaved ? Dir : FString(); GMCGameScreens.Disconnect.BugReportLink = Link;
}

// ---- every frame ----

void UMCConnection::TickConnection()
{
	if (State == EMCNetState::Disconnected || bConnecting) return;
	const double Now = FPlatformTime::Seconds(), Passed = LastTick > 0 ? Now - LastTick : 0; LastTick = Now;
	GMCServerPacks.TickDownloads(this); if (State == EMCNetState::Disconnected) return;

	if (State == EMCNetState::Play)
	{
		TickDebug(Now);
		if (Now >= NextLook) // the options four times a second: what has rested since the last look and is new goes out, so dragging a slider is one packet
		{
			NextLook = Now + 0.25; TArray<uint8> Set = OptionsNow(); if (Set != ToldOptions && Set == SeenOptions) SendOptions(MCWire::Out::Options); SeenOptions = MoveTemp(Set);
		}
		if (Now - LastChunksTaken > 1) SendChunksTaken(); // some servers send chunks without the frame around them and would wait forever for an answer
	}

	Rate.Seconds += FMath::Min(Passed, 0.25); Rate.ChartSeconds += FMath::Min(Passed, 0.25);
	if (Rate.Seconds >= 1) { Rate.Sent = FMath::Lerp((float)Rate.SentNow, Rate.Sent, 0.75f); Rate.Got = FMath::Lerp((float)Rate.GotNow, Rate.Got, 0.75f); Rate.Seconds = 0; Rate.SentNow = Rate.GotNow = 0; }
	for (; Rate.ChartSeconds >= 0.05; Rate.ChartSeconds -= 0.05) { GMCChartBandwidth.LogSample(&Rate.Bytes); Rate.Bytes = 0; }

	const int32 Before = InBuf.Num(); Transport.PollReceived(InBuf); const int32 New = InBuf.Num() - Before; Crypto.Decrypt(InBuf.GetData() + Before, New);
	if (New > 0 || Passed > 5) LastHeard = Now; // a frame that took so long says nothing about the server
	else if (Now - LastHeard > SilenceAllowed && Transport.IsConnected() && !GMCGameScreens.Disconnect.bLeaving && GMCServerPacks.ServerKey != MCOwnWorldKey()) { Leave(Words(TEXT("disconnect.timeout"))); GMCGameScreens.Disconnect.bBackToServerList = true; return; }

	if (State == EMCNetState::Login && MCShadow_Waits()) { LastHeard = Now; return; }
	ReadFrames();
	if (State != EMCNetState::Disconnected && !bConnecting && !Transport.IsConnected() && InAt >= InBuf.Num()) Disconnect(TEXT("connection closed by server"));
}

// The size of a packet (three times seven bits at most), then the packet. Once packing is on: its size when unpacked, 0 for one that was too small to pack.
void UMCConnection::ReadFrames()
{
	static TArray<FArrived> Batch; const int32 Mine = Attempt; // the buffers stay for the next time
	// While flying whole rows of far chunks come at once: what takes longer than 3 ms waits for the next picture, in its order. Not when much has piled up, and not while a world is being entered
	const double Until = State == EMCNetState::Play && GMCBootState == EMCBootState::Playing && InBuf.Num() - InAt < 4 << 20 ? FPlatformTime::Seconds() + 0.003 : MAX_dbl; bool bLater = false;
	while (Attempt == Mine)
	{
		int32 Num = 0, Bytes = 0, At = InAt; const TCHAR* Wrong = nullptr; const int32 Most = State != EMCNetState::Play ? 1 : Until < MAX_dbl ? 24 : 64; // before playing a packet may change how the next one is read
		while (Num < Most && Bytes < LongestPacket * 2 && !Wrong)
		{
			const uint8* const Here = InBuf.GetData() + At; const int32 Left = InBuf.Num() - At; int32 Size = 0, Head = 0; bool bWhole = false;
			while (Head < 3 && Head < Left && !bWhole) { Size |= (Here[Head] & 127) << 7 * Head; bWhole = Here[Head++] < 128; }
			if (!bWhole) { if (Head == 3) Wrong = TEXT("the length of a packet is too long"); break; }
			if (Size == 0) { Wrong = TEXT("a packet without anything in it"); break; }
			if (Size > Left - Head) break; // the rest is still on its way
			if (Batch.Num() <= Num) Batch.AddDefaulted(); FArrived& F = Batch[Num]; F.bGood = true; F.Want = 0;
			FMCReader R(Here + Head, Size); if (bPackedIn) { F.Want = R.ReadVarInt(); if (F.Want < 0 || F.Want > LongestPacket) { Wrong = TEXT("a packet says that it is larger than any may be"); break; } }
			F.From = R.Here(); F.Size = R.Remaining(); At += Head + Size; F.End = At; Bytes += FMath::Max(F.Want, F.Size); ++Num;
		}
		if (Num > 1 && Bytes > 32768) ParallelFor(Num, [](int32 I) { Batch[I].Unpack(); }, EParallelForFlags::Unbalanced); else for (int32 I = 0; I < Num; ++I) Batch[I].Unpack();
		for (int32 I = 0; I < Num && Attempt == Mine; ++I)
		{
			FArrived& F = Batch[I]; if (!F.bGood) { Broken(TEXT("a packet cannot be unpacked")); return; }
			Dispatch(F.From, F.Size); if (F.Data.Max() > 1 << 19) F.Data.Empty(); if (I + 1 < Num && FPlatformTime::Seconds() > Until) { At = F.End; Num = I + 1; Wrong = nullptr; bLater = true; }
		}
		if (Attempt != Mine) return; // the connection has ended or is another one now
		Rate.Bytes += At - InAt; InAt = At; if (Wrong) { Broken(Wrong); return; }
		if (!Num || bLater || FPlatformTime::Seconds() > Until) break;
	}
	if (InAt >= InBuf.Num()) { InBuf.Reset(); InAt = 0; } else if (InAt > 65536) { InBuf.RemoveAt(0, InAt, EAllowShrinking::No); InAt = 0; }
	if (!InBuf.Num() && InBuf.Max() > 8 << 20) InBuf.Empty();
}

void UMCConnection::Dispatch(const uint8* Data, int32 Size)
{
	FMCReader R(Data, Size); const uint8 Id = (uint8)R.ReadVarInt(); ++Rate.GotNow;
	if (State == EMCNetState::Login) { ReadLogin(Id, R); return; } MCShadow_Give(Data, Size); if (State == EMCNetState::Configuration) { ReadSetup(Id, R); return; }
	if (State != EMCNetState::Play) return;
	UE_LOG(LogMCNoise, Log, TEXT("RXCB 0x%02X (%d bytes remain)"), Id, R.Remaining()); ReadPlay(Id, R);
	if (R.Eof()) return; static uint8 Told3[256] = {}; if (Told3[Id] < 3) { ++Told3[Id]; UE_LOG(LogMCUnreal, Log, TEXT("PACKET 0x%02X: %d bytes were not read"), Id, R.Remaining()); } // a value read in a wrong way shows up like this
}

void UMCConnection::SendFramed(TArray<uint8>&& Payload)
{
	++Rate.SentNow; const int32 Size = Payload.Num();
	FMCWriter W;
	if (bPackedOut && Size >= Threshold)
	{
		uLongf Room = compressBound(Size); TArray<uint8> Small; Small.SetNumUninitialized(Room); if (compress2(Small.GetData(), &Room, Payload.GetData(), Size, Z_DEFAULT_COMPRESSION) != Z_OK) return;
		W.Data.Reserve(Room + 8); W.WriteVarInt(SevenBits(Size) + Room); W.WriteVarInt(Size); W.WriteBytes(Small.GetData(), Room);
	}
	else { W.Data.Reserve(Size + 6); W.WriteVarInt(Size + bPackedOut); if (bPackedOut) W.WriteVarInt(0); W.WriteBytes(Payload); }
	Crypto.Encrypt(W.Data.GetData(), W.Data.Num()); Transport.SendRaw(W.Data.GetData(), W.Data.Num());
}

// ---- login ----

void UMCConnection::SetOptions(uint8 Options, bool bIn, bool bOut)
{
	if (Options & MCWire::Packed) { if (Threshold < 0) Threshold = 256; bPackedIn |= bIn; bPackedOut |= bOut; }
	if (Options & MCWire::Secret) { if (bIn) Crypto.EnableInbound(); if (bOut) Crypto.EnableOutbound(); UE_LOG(LogMCUnreal, Log, TEXT("Encryption on, %s"), bIn ? TEXT("inbound") : TEXT("outbound")); }
}

void UMCConnection::SendKey() { GMCConnectStatusKey = TEXT("connect.encrypting"); Send(FMCPacket(MCWire::LoginOut::Key).Num(Crypto.PublicKeyDer().Num()).Bytes(Crypto.PublicKeyDer()).Bytes(Crypto.Integrity())); }

void UMCConnection::ReadLogin(uint8 Id, FMCReader& R)
{
	using namespace MCWire;
	switch (Id)
	{
	case LoginIn::Leave: Leave(MCStatus_ComponentFromJson(R.ReadUtf(262144))); break;
	case LoginIn::Threshold: Threshold = R.ReadVarInt(); break; // counts from when the options say so
	case LoginIn::CookieAsk: GiveCookie(R, LoginOut::Cookie); break;
	case LoginIn::Question: GMCConnectStatusKey = TEXT("connect.negotiating"); Send(FMCPacket(LoginOut::Answer).Num(R.ReadVarInt()).Yes(false)); R.Skip(R.Remaining()); break; // from server mods; "I do not know that"
	case LoginIn::Options: { const uint8 O = R.ReadUByte(); SetOptions(O, true, false); Send(FMCPacket(LoginOut::OptionsSet)); SetOptions(O, false, true); break; } // the answer still goes out the old way
	case LoginIn::Key:
	{
		const int64 Salt = R.ReadLong(); const FString Server = R.ReadUtf(80); const int32 Size = R.ReadVarInt(); const TArray<uint8> TheirKey = Size > 0 && Size <= 128 ? R.ReadBytes(Size) : TArray<uint8>(); const bool bAccount = R.ReadBool();
		GMCConnectStatusKey = TEXT("connect.authorizing"); if (!Crypto.Exchange(Username, Protocol, Salt, bAccount, Server, TheirKey)) { Broken(TEXT("the keys do not fit together")); break; }
		if (!bAccount) { SendKey(); break; }
		// The account service hears first that this player is about to join, then the server asks it. On a LAN server a missing account is no obstacle: it decides itself.
		const auto Mine = [Me = TWeakObjectPtr<UMCConnection>(this), Now = Attempt] { UMCConnection* C = Me.Get(); return C && C->Attempt == Now && C->State == EMCNetState::Login ? C : nullptr; };
		MCAccount_FetchServiceKeys([Mine, bLan = MCLan_IsLanServer(ServerHost, ServerPort)]
		{
			if (UMCConnection* C = Mine()) MCAccount_JoinServer(C->Crypto.AuthDigest(), [Mine, bLan](const FString& Error)
			{
				UMCConnection* Still = Mine(); if (!Still) return;
				if (Error.IsEmpty() || bLan) Still->SendKey(); else Still->Leave(MCPlainText(With(TEXT("disconnect.loginFailedInfo"), MCLang(*Error))));
			});
		});
		break;
	}
	case LoginIn::Done:
	{
		ProfileId = R.ReadUUID(); const FString Name = R.ReadUtf(64); for (int32 N = R.ReadCount(3); N > 0; --N) { R.SkipUtf(); R.SkipUtf(); if (R.ReadBool()) R.SkipUtf(); } R.ReadUUID(); const uint8 O = R.ReadUByte();
		UE_LOG(LogMCUnreal, Log, TEXT("LOGIN: %s (%s), options %d"), *Name, *ProfileId.ToString(), O); GMCConnectStatusKey = TEXT("connect.joining"); State = EMCNetState::Configuration;
		SetOptions(O, true, false); Send(FMCPacket(LoginOut::Ready)); SetOptions(O, false, true);
		Send(FMCPacket(SetupOut::Channel).Text(TEXT("minecraft:brand")).Text(TEXT("mcunreal"))); Send(FMCPacket(SetupOut::Channel).Text(TEXT("minecraft:mod_list")).Num(0)); SendOptions(SetupOut::Options); MCShadow_Join(ProfileId, Name); break;
	}
	default: UE_LOG(LogMCUnreal, Warning, TEXT("LOGIN: nobody knows packet 0x%02X"), Id);
	}
}

// ---- setup: before the world and between two of them ----

void UMCConnection::ReadSetup(uint8 Id, FMCReader& R)
{
	using namespace MCWire;
	switch (Id)
	{
	case SetupIn::Leave: { FNbtTag Why; FMCNbt_ReadTag(R, Why); Leave(MCHud_Text(Why)); break; }
	case SetupIn::Done: if (MCShadow_InSetup()) break; SetupDone(); break; // the mods may still have something to say in this part; MCShadow.cpp goes on then
	case SetupIn::Alive: { FMCPacket P(SetupOut::Alive); P.W.WriteLong(R.ReadLong()); Send(P); break; }
	case SetupIn::Ping: if (MCShadow_InSetup()) break; /* it means "have you said everything?": the mods answer it */ SendPong(SetupOut::Pong, R.ReadInt()); break;
	case SetupIn::Registry: ReadRegistry(R); break;
	case SetupIn::Tags: GMCTags.Read(R); break;
	case SetupIn::Commands: GMCCommandTree.Read(R); break;
	case SetupIn::Features: EnabledFeatures.Reset(); for (int32 N = R.ReadCount(); N > 0; --N) EnabledFeatures.Add(R.ReadUtf()); GMCMinecartImprovements = HasEnabledFeature(TEXT("minecraft:minecart_improvements")); break;
	case SetupIn::KnownPacks: // the server names the packs it has; the ones that are ours too need not be sent
	{
		static const TSet<FString> Ours = { TEXT("core"), TEXT("minecart_improvements"), TEXT("redstone_experiments"), TEXT("trade_rebalance") }; TArray<FString> Same;
		for (int32 N = R.ReadCount(3); N > 0; --N) { const FString Space = R.ReadUtf(), Pack = R.ReadUtf(), Version = R.ReadUtf(); if (Space == TEXT("minecraft") && Version == MC_VERSION_NAME && Ours.Contains(Pack)) Same.Add(Pack); }
		FMCPacket P(SetupOut::KnownPacks); P.Num(Same.Num()); for (const FString& Pack : Same) P.Text(TEXT("minecraft")).Text(Pack).Text(MC_VERSION_NAME); Send(P); break;
	}
	case SetupIn::Conduct: if (const FString Text = R.ReadUtf(); !bConductSeen) AskConduct(Text); break;
	case SetupIn::ChatReset: GMCHud.bKeepChat = false; break;
	case SetupIn::Shaders: ReadShaders(R); break;
	case SetupIn::PackAdd: PackPush(R); break;
	case SetupIn::PackRemove: PackPop(R); break;
	case SetupIn::ReportDetails: ReadReportDetails(R); break;
	case SetupIn::Links: ReadLinks(R); break;
	case SetupIn::CookieAsk: GiveCookie(R, SetupOut::Cookie); break;
	case SetupIn::CookieKeep: KeepCookie(R); break;
	case SetupIn::Channel: ReadChannel(R); break;
	case SetupIn::Transfer: Moved(R); break;
	case SetupIn::DialogClose: GMCGameScreens.ClearDialog(); break;
	case SetupIn::Dialog: if (FMCDialogData D; FMCDialogData::FromServer(R, &Registries, D, false)) GMCGameScreens.ShowDialog(MoveTemp(D)); break;
	default: UE_LOG(LogMCUnreal, Warning, TEXT("SETUP: nobody knows packet 0x%02X"), Id);
	}
}

void UMCConnection::ReadRegistry(FMCReader& R)
{
	const FString Name = R.ReadUtf(); const int32 N = R.ReadCount(2); auto& To = Registries.FindOrAdd(Name); To.Reset(N); bRegistriesNew = true;
	for (int32 I = 0; I < N && !R.Eof(); ++I) { auto& E = To.AddDefaulted_GetRef(); E.Key = R.ReadUtf(); if (R.ReadBool() && !FMCNbt_ReadTag(R, E.Value)) break; } // the place in the list is its number; without data it is the game's own
	UE_LOG(LogMCUnreal, Log, TEXT("RegistryData %s: %d entries"), *Name, To.Num());
}

void UMCConnection::ReadShaders(FMCReader& R) { TArray<FString> On; for (int32 N = R.ReadCount(); N > 0; --N) On.Add(R.ReadUtf()); MCPostEffects::SetActive(On); }
void UMCConnection::ReadReportDetails(FMCReader& R) { CustomReportDetails.Reset(); for (int32 N = FMath::Min(R.ReadCount(2), 32); N > 0; --N) { auto& D = CustomReportDetails.AddDefaulted_GetRef(); D.Key = R.ReadUtf(384); D.Value = R.ReadUtf(12288); } }
void UMCConnection::SetupDone() { if (State != EMCNetState::Configuration) return; Send(FMCPacket(MCWire::SetupOut::Done)); State = EMCNetState::Play; UE_LOG(LogMCUnreal, Log, TEXT("SETUP done, playing")); SendOptions(MCWire::Out::Options); }
void UMCConnection::ReadChannel(FMCReader& R)
{
	const FString Name = R.ReadUtf(); if (Name == TEXT("minecraft:brand")) ServerBrand = R.ReadUtf(); else if (Name == TEXT("mcunreal:debug")) GMCServerDebug.Read(*this, R); // the second is from the helper of the own world
	else if (FString Problem; MCMods_Hears(Name, R, State == EMCNetState::Play, [this](const TCHAR* Channel, const TArray<uint8>& Data) { if (MCShadow_Speaks()) return; /* the mods answer for themselves */ FMCPacket P(MCWire::SetupOut::Channel); P.Text(Channel); P.W.Data.Append(Data); Send(P); }, [this](FMCReader& Whole) { ReadChannel(Whole); }, Problem) && !Problem.IsEmpty()) { Leave(MCPlainText(Problem)); if (MCMods_WantsAgain()) MCMods_StartAgain(FString::Printf(TEXT("%s:%d"), *ServerHost, ServerPort)); return; }
	R.Skip(R.Remaining());
}
void UMCConnection::ReadLinks(FMCReader& R)
{
	static const TCHAR* const Kinds[] = { TEXT("report_bug"), TEXT("community_guidelines"), TEXT("support"), TEXT("status"), TEXT("feedback"), TEXT("community"), TEXT("website"), TEXT("forums"), TEXT("news"), TEXT("announcements") };
	ServerLinks.Reset(); BugReportLink.Reset();
	for (int32 N = R.ReadCount(2); N > 0; --N)
	{
		FMCDialogButton& B = ServerLinks.AddDefaulted_GetRef(); int32 Kind = -1; // one of the kinds that the game has words for, or words of the server
		if (R.ReadBool()) { Kind = R.ReadVarInt(); if (Kind >= 0 && Kind < UE_ARRAY_COUNT(Kinds)) B.Label = Words(*(FString(TEXT("known_server_link.")) + Kinds[Kind])); } else { FNbtTag T; if (!FMCNbt_ReadTag(R, T)) { ServerLinks.Pop(); break; } B.Label = MCHud_Text(T); }
		B.Act.Does = FMCAction::OpenUrl; B.Act.Text = R.ReadUtf(); if (Kind == 0 && BugReportLink.IsEmpty()) BugReportLink = B.Act.Text;
	}
	UE_LOG(LogMCUnreal, Log, TEXT("SERVER LINKS: %d entries"), ServerLinks.Num());
}

void UMCConnection::KeepCookie(FMCReader& R) { FString Key = R.ReadUtf(); FMCReader P = R.Part(R.ReadVarInt()); Cookies.Add(MoveTemp(Key), P.ReadBytes(5120)); }
void UMCConnection::GiveCookie(FMCReader& R, uint8 Id) { const FString Key = R.ReadUtf(); const TArray<uint8>* C = Cookies.Find(Key); FMCPacket P(Id); P.Text(Key).Yes(C != nullptr); if (C) P.Num(C->Num()).Bytes(*C); Send(P); }
void UMCConnection::Moved(FMCReader& R)
{
	const FString Host = R.ReadUtf(); const uint16 Port = (uint16)R.ReadVarInt(); Leave(Words(TEXT("disconnect.transfer"))); bMovedHere = true; ConnectToServer(Host, Port, Username);
}

// The rules of a server: asked once, and again when the text is another one.
void UMCConnection::AskConduct(const FString& Text)
{
	bConductSeen = true; ConductHash = (int32)(FCrc::StrCrc32(*Text) | 1); const FMCServerEntry* E = EntryOf(ServerHost, ServerPort); if (E && E->AcceptedCoC == ConductHash) Send(FMCPacket(MCWire::SetupOut::ConductAccept)); else MCMenu_OpenCodeOfConduct(Text);
}
void UMCConnection::ResolveCodeOfConduct(bool bAccepted, bool bRemember)
{
	if (FMCServerEntry* E = EntryOf(ServerHost, ServerPort)) { E->AcceptedCoC = bAccepted && bRemember ? ConductHash : 0; MCMenu_SaveServerList(); }
	if (bAccepted) Send(FMCPacket(MCWire::SetupOut::ConductAccept)); else Leave(Words(TEXT("multiplayer.disconnect.code_of_conduct")));
}

// ---- packs of the server ----

static void AskForPack(const TArray<uint8>& Id, const FString& Url, const FString& Hash, bool bMust, const FNbtTag& Why)
{
	const FString Base = bMust ? TEXT("multiplayer.requiredTexturePrompt.") : TEXT("multiplayer.texturePrompt."); FMCConfirmScreen& Ask = GMCGameScreens.RulesDiscard; GMCServerPacks.AddPromptRequest(Id, Url, Hash, bMust);
	Ask.Title = Words(*(Base + TEXT("line1"))); FMCRichText Text = Words(*(Base + TEXT("line2"))); if (bMust) for (FMCTextRun& T : Text) { T.bBold = T.bHasColor = true; T.Color = 0xFFFF55; }
	if (Why.Type != ENbtType::End) { FString Before, After; MCLang(TEXT("multiplayer.texturePrompt.serverPrompt")).Replace(TEXT("%1$s"), TEXT("%s")).Replace(TEXT("%2$s"), TEXT("%s")).Split(TEXT("%s"), &Before, &After); After.RemoveFromEnd(TEXT("%s")); Text.Append(MCPlainText(After)); Text.Append(MCText_Read(Why)); } // "%s ... %s": what we say, what the server says
	Ask.Message = Text; Ask.Open(GMCGameScreens.OptGuiW, GMCGameScreens.OptGuiH); Ask.YesText = Words(bMust ? TEXT("gui.proceed") : TEXT("gui.yes")); Ask.NoText = Words(bMust ? TEXT("menu.disconnect") : TEXT("gui.no"));
	Ask.Callback = [](bool bYes)
	{
		GMCServerPacks.ResolvePrompt(bYes);
		for (FMCServerEntry& E : GMCServerList) if (FString::Printf(TEXT("%s:%d"), *E.Host, E.Port) == GMCServerPacks.ServerKey) { E.PackStatus = GMCServerPacks.GetStatus(GMCServerPacks.ServerKey); MCMenu_SaveServerList(); break; }
	};
	GMCGameScreens.Kind = FMCGameScreens::EKind::GameRulesDiscard; if (GMCBootState == EMCBootState::Joining) GMCConnectStatusKey = Base + TEXT("line1"); // while joining, the menu draws this line instead
}
void UMCConnection::PackPush(FMCReader& R)
{
	const TArray<uint8> Id = R.ReadBytes(16); const FString Url = R.ReadUtf(), Hash = R.ReadUtf(); const bool bMust = R.ReadBool(); FNbtTag Why; if (R.ReadBool()) FMCNbt_ReadTag(R, Why);
	if (!Url.StartsWith(TEXT("http://")) && !Url.StartsWith(TEXT("https://"))) { SendResourcePackAction(Id, MCPackSays::BadAddress); return; }
	const EMCServerPackStatus Says = (EMCServerPackStatus)GMCServerPacks.GetStatus(GMCServerPacks.ServerKey);
	if (Says == EMCServerPackStatus::Prompt || (bMust && Says == EMCServerPackStatus::Disabled)) AskForPack(Id, Url, Hash, bMust, Why); else GMCServerPacks.Push(this, Id, Url, Hash);
}
void UMCConnection::PackPop(FMCReader& R) { if (!R.ReadBool()) { GMCServerPacks.Pop(nullptr); return; } const TArray<uint8> Id = R.ReadBytes(16); GMCServerPacks.Pop(&Id); }
void UMCConnection::SendResourcePackAction(const TArray<uint8>& PackId, int32 Action) { Send(FMCPacket(State == EMCNetState::Configuration ? (uint8)MCWire::SetupOut::Pack : (uint8)MCWire::Out::Pack).Bytes(PackId).Num(Action)); }

// ---- the player's options, as far as servers want to know them ----

static TAutoConsoleVariable<int32> CVarRenderDistance(TEXT("mc.renderdistance"), 12, TEXT("Render distance in chunks."));
int32 MCSettled(int32 Now, FMCSettle& S)
{
	const double T = FPlatformTime::Seconds(); if (S.Raw == MIN_int32) S.Used = Now; if (S.Raw != Now) { S.Raw = Now; S.At = T; }
	if (T - S.At >= 0.6) S.Used = Now; return S.Used; // dragging a slider does not throw the world away on the way
}
int32 MCRenderDistanceOption()
{
	static FMCSettle S; const int32 Now = FMath::Clamp(CVarRenderDistance.GetValueOnAnyThread(), 2, 32); if (IsInGameThread()) return MCSettled(Now, S); return S.Used == MIN_int32 ? Now : S.Used;
}

TArray<uint8> UMCConnection::OptionsNow() const
{
	const auto Num = [](const TCHAR* Name) { return (int32)GMCOptions.Get(Name); }; const auto On = [](const TCHAR* Name) { return GMCOptions.Get(Name) != 0; };
	FMCWriter W; W.WriteUtf(MCLang_Code()); W.WriteByte((int8)MCRenderDistanceOption()); W.WriteVarInt(Num(TEXT("chatVisibility"))); W.WriteBool(On(TEXT("chatColors"))); W.WriteByte((int8)MCModelPartsMask()); W.WriteVarInt(Num(TEXT("mainHand")));
	W.WriteBool(false); W.WriteBool(On(TEXT("allowServerListing"))); W.WriteVarInt(Num(TEXT("particles"))); return MoveTemp(W.Data); // false: no filter for bad words asked for
}
void UMCConnection::SendOptions(uint8 Id) { ToldOptions = OptionsNow(); SendPlayPacket(Id, ToldOptions); }
