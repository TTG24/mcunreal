// MCOwnServer.cpp, see MCOwnServer.h.
#include "Net/MCOwnServer.h"
#include "Net/MCConnection.h"
#include "MCUnreal.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCToasts.h"
#include "Gui/MCTooltip.h"       // MCLang
#include "Net/MCLanShare.h"
#include "Net/MCServerPacks.h"   // MCOwnWorldPort
#include "Player/MCOptions.h"
#include "Async/Async.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"
#include <atomic>
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
	struct FOwnLink // shared with its thread, which ends when the socket is closed
	{
		FCriticalSection Lock; SOCKET Sock = INVALID_SOCKET; std::atomic<bool> bStop{ false }, bHave{ false }; std::atomic<int32> Serial{ 0 }; // Serial: how often a connection was made
		MCOwnServer::FState State; TArray<FString> News; // under the lock
	};
	TSharedPtr<FOwnLink, ESPMode::ThreadSafe> GOwnLink;
	int32 GOwnSentPause = -1; FString GOwnSentOptions; int32 GOwnMode = -1; int32 GOwnSerial = 0, GOwnFar = 0, GOwnSentFar = -1; double GOwnSaidAt = 0.0; // GOwnSent*: what this connection was told; a new server knows nothing of what the one before was told

	bool OwnLinkSend(SOCKET S, int32 Type, const FString& Text) // RconClient.java: length, id, type, text, two zeros
	{
		const FTCHARToUTF8 U(*Text); const int32 Head[3] = { U.Length() + 10, 1, Type }; TArray<uint8> B; B.Append((const uint8*)Head, 12); B.Append((const uint8*)U.Get(), U.Length()); B.AddZeroed(2);
		return send(S, (const char*)B.GetData(), B.Num(), 0) == B.Num();
	}
	bool OwnLinkRead(SOCKET S, FString& Out)
	{
		const auto Fill = [S](uint8* To, int32 N) { for (int32 Have = 0; Have < N;) { const int32 R = recv(S, (char*)To + Have, N - Have, 0); if (R <= 0) return false; Have += R; } return true; };
		int32 Size = 0; if (!Fill((uint8*)&Size, 4) || Size < 10 || Size > 65536) return false;
		TArray<uint8> B; B.SetNumUninitialized(Size); if (!Fill(B.GetData(), Size)) return false;
		Out = FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData() + 8, Size - 10); return true;
	}
	void OwnLinkTake(FOwnLink& L, const FString& Line)
	{
		if (!Line.StartsWith(TEXT("@state "))) { if (Line.StartsWith(TEXT("@"))) { FScopeLock K(&L.Lock); L.News.Add(Line); } return; }
		MCOwnServer::FState S; TArray<FString> W; Line.Mid(7).ParseIntoArrayWS(W);
		for (const FString& P : W)
		{
			FString K, V; if (!P.Split(TEXT("="), &K, &V)) continue; const int32 N = FCString::Atoi(*V);
			if (K == TEXT("paused")) S.bPaused = N != 0; else if (K == TEXT("saving")) S.bSaving = N != 0; else if (K == TEXT("lan")) S.bLan = N != 0; else if (K == TEXT("port")) S.Port = N;
			else if (K == TEXT("commands")) S.bCommands = N != 0; else if (K == TEXT("guests")) S.bGuests = N != 0; else if (K == TEXT("force")) S.bForce = N != 0; else if (K == TEXT("mode")) S.Mode = N;
			else if (K == TEXT("difficulty")) S.Difficulty = N; else if (K == TEXT("locked")) S.bLocked = N != 0; else if (K == TEXT("motd")) S.Motd = FGenericPlatformHttp::UrlDecode(V.Replace(TEXT("+"), TEXT(" ")));
			else if (K == TEXT("view")) S.View = N; else if (K == TEXT("sim")) S.Sim = N; else if (K == TEXT("far")) S.Far = N;
		}
		FScopeLock K(&L.Lock); L.State = S; L.bHave = true;
	}
	void OwnLinkRun(const TSharedRef<FOwnLink, ESPMode::ThreadSafe> L, int32 Port)
	{
		WSADATA Wsa; WSAStartup(MAKEWORD(2, 2), &Wsa);
		while (!L->bStop)
		{
			const SOCKET S = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); sockaddr_in A = {}; A.sin_family = AF_INET; A.sin_addr.s_addr = htonl(INADDR_LOOPBACK); A.sin_port = htons((uint16)Port);
			const BOOL bNow = 1; setsockopt(S, IPPROTO_TCP, TCP_NODELAY, (const char*)&bNow, sizeof(bNow)); FString Line;
			if (connect(S, (const sockaddr*)&A, sizeof(A)) == 0 && OwnLinkSend(S, 3, TEXT("test")) && OwnLinkRead(S, Line) && OwnLinkSend(S, 2, TEXT("@link")) && OwnLinkRead(S, Line))
			{
				++L->Serial; OwnLinkTake(*L, Line); { FScopeLock K(&L->Lock); L->Sock = L->bStop ? INVALID_SOCKET : S; }
				while (!L->bStop && OwnLinkRead(S, Line)) OwnLinkTake(*L, Line);
			}
			{ FScopeLock K(&L->Lock); L->Sock = INVALID_SOCKET; L->bHave = false; closesocket(S); }
			for (int32 i = 0; i < 10 && !L->bStop; ++i) FPlatformProcess::Sleep(0.05f);
		}
	}
	bool OwnLinkSay(const FString& Command) { if (!GOwnLink) return false; FScopeLock K(&GOwnLink->Lock); return GOwnLink->Sock != INVALID_SOCKET && OwnLinkSend(GOwnLink->Sock, 2, Command); } // the answer is read and dropped by the thread
	void OwnLinkClose()
	{
		if (!GOwnLink) return; GOwnLink->bStop = true; { FScopeLock K(&GOwnLink->Lock); if (GOwnLink->Sock != INVALID_SOCKET) shutdown(GOwnLink->Sock, SD_BOTH); }
		GOwnLink.Reset(); GOwnSentPause = -1; GOwnSentOptions.Empty(); GOwnMode = -1; GOwnSerial = 0; GOwnSentFar = -1; GMCLanShare.bIsOpen = false; GMCLanShare.Port = -1;
	}
	void OwnChunkToast(const FString& Line) // SystemToast.onChunkLoadFailure / onChunkSaveFailure (:177-193)
	{
		TArray<FString> W; Line.ParseIntoArrayWS(W); if (W.Num() < 3) return; const bool bLoad = W[0] == TEXT("@chunkload");
		FMCRichText Title = MCPlainText(MCLang(bLoad ? TEXT("chunk.toast.loadFailure") : TEXT("chunk.toast.saveFailure")).Replace(TEXT("%s"), *FString::Printf(TEXT("[%s, %s]"), *W[1], *W[2]))); for (FMCTextRun& R : Title) { R.bHasColor = true; R.Color = 0xFF5555; }
		GMCHud.Toasts.AddSystemToast(bLoad ? MCToastId::ChunkLoadFailure : MCToastId::ChunkSaveFailure, Title, MCPlainText(MCLang(TEXT("chunk.toast.checkLog"))), -1);
	}
}

bool MCOwnServer::IsPaper() { static const bool b = FParse::Param(FCommandLine::Get(), TEXT("mcpaper")); return b; }
void MCOwnServer::Far(int32 Radius) { GOwnFar = Radius; }
bool MCOwnServer::Linked() { return GOwnLink && GOwnLink->bHave; }
MCOwnServer::FState MCOwnServer::State() { if (!GOwnLink) return FState(); FScopeLock K(&GOwnLink->Lock); return GOwnLink->State; }
bool MCOwnServer::Saving() { return Linked() && State().bSaving; }
bool MCOwnServer::Say(const FString& Command) { return OwnLinkSay(Command); }
FString MCOwnServer::Call(const FString& Command) { return MCLocalConsole(MCOwnWorldPort() + 1, "test", FTCHARToUTF8(*Command).Get()); }

void MCOwnServer::Frame(bool bInOwnWorld, bool bPause)
{
	if (IsPaper()) return;
	if (!bInOwnWorld) { OwnLinkClose(); return; }
	if (!GOwnLink) { GOwnLink = MakeShared<FOwnLink, ESPMode::ThreadSafe>(); Async(EAsyncExecution::Thread, [L = GOwnLink.ToSharedRef(), Port = MCOwnWorldPort() + 1] { OwnLinkRun(L, Port); }); }
	if (!GOwnLink->bHave) { GOwnSentPause = -1; GOwnSentOptions.Empty(); GOwnSentFar = -1; return; } // said again after a new connection
	if (const int32 Serial = GOwnLink->Serial; Serial != GOwnSerial) { GOwnSerial = Serial; GOwnSentPause = -1; GOwnSentOptions.Empty(); GOwnSentFar = -1; }
	if (GOwnSentPause != (bPause ? 1 : 0) && OwnLinkSay(bPause ? TEXT("@pause 1") : TEXT("@pause 0"))) GOwnSentPause = bPause ? 1 : 0; // IntegratedServer.tickServer asks Minecraft.isPaused()
	const FString Options = FString::Printf(TEXT("@options %d %d %.3f %d"), MCRenderDistanceOption(), (int32)GMCOptions.Get(TEXT("simulationDistance")), GMCOptions.Get(TEXT("entityDistanceScaling")), GMCOptions.Get(TEXT("syncChunkWrites")) != 0.0 ? 1 : 0); // :164-175, :460-466
	const double Now = FPlatformTime::Seconds(); if (Options != GOwnSentOptions && OwnLinkSay(Options)) { GOwnSentOptions = Options; GOwnSaidAt = Now; }
	if (GOwnFar != GOwnSentFar && OwnLinkSay(FString::Printf(TEXT("@far %d"), GOwnFar))) { GOwnSentFar = GOwnFar; GOwnSaidAt = Now; }
	const FState S = State();
	if (S.Far >= 0 && Now - GOwnSaidAt > 3.0 && (S.Far != GOwnSentFar || S.View != MCRenderDistanceOption() || S.Sim != (int32)GMCOptions.Get(TEXT("simulationDistance")))) // what the world really uses against what the options say
	{
		UE_LOG(LogMCUnreal, Warning, TEXT("OPTIONS: the own server works with distance %d, simulation %d, far %d; wanted %d, %d, %d: said again"), S.View, S.Sim, S.Far, MCRenderDistanceOption(), (int32)GMCOptions.Get(TEXT("simulationDistance")), GOwnFar);
		GOwnSentOptions.Empty(); GOwnSentFar = -1; GOwnSaidAt = Now;
	}
 GMCLanShare.bIsOpen = S.bLan; GMCLanShare.Port = S.Port; // also after /publish and /unpublish
	if (GOwnMode >= 0 && GOwnMode != S.Mode && GMCGameScreens.Kind == FMCGameScreens::EKind::WorldOptions) GMCGameScreens.WorldOptions.DefaultGameModeChanged(S.Mode); GOwnMode = S.Mode; // IntegratedServer.setDefaultGameType (:431-436)
	TArray<FString> News; { FScopeLock K(&GOwnLink->Lock); News = MoveTemp(GOwnLink->News); GOwnLink->News.Reset(); } for (const FString& N : News) OwnChunkToast(N);
}
