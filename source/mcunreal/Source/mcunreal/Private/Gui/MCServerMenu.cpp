#include "Gui/MCServerMenu.h"
#include "Gui/MCChat.h"
#include "Gui/MCLoadingScreens.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCNarrator.h"
#include "Gui/MCQuickPlay.h"
#include "Gui/MCRichText.h"
#include "Gui/MCWorldRepair.h"
#include "HAL/IConsoleManager.h"
#include "MCUnreal.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Net/MCLanFinder.h"
#include "Net/MCPing.h"
#include "Net/MCReport.h"
#include "Net/MCServerAddress.h"
#include "Net/MCServerPinger.h"
#include "Player/MCOptions.h"

TArray<FMCServerEntry> GMCServerList; FMCServerListScreen GMCMenuServerScreen; FMCLanFinder GMCLanFinder; FMCManageServerScreen GMCMenuAddScreen; FMCDirectJoinScreen GMCMenuDirect; bool GMCMenuJoinedLan = false;
namespace
{
using FScreen = FMCServerListScreen; using FRow = FScreen::FEntry; using EKind = FScreen::EKind; constexpr int32 UsualPort = 25565, MostHidden = 16; FMCServerPinger Pinger; FMCOldPinger OldPinger; // OldPinger: for servers from the time before the answers of today
FString File() { return FPaths::ProjectSavedDir() / TEXT("MCServerList.ini"); } FString Pictures() { return FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures/gui"); }
bool Split(const FString& Address, FString& Host, int32& Port, int32 IfNone = UsualPort) { uint16 P = 0; MCServerAddress_Parse(Address, Host, P); Port = Address.Contains(TEXT(":")) || Host == TEXT("server.invalid") ? P : IfNone; return !Host.IsEmpty(); }
void Load()
{
	GMCServerList.Reset(); FConfigFile F; if (FPaths::FileExists(File())) F.Read(*File()); for (int32 I = 0;; ++I)
	{
		const FConfigSection* S = F.FindSection(*FString::Printf(TEXT("Server%d"), I)); if (!S) break; FMCServerEntry E; E.Name = TEXT("Server"); FString Host; int32 Port = UsualPort, Hidden = 0, Packs = 2; S->GetString(TEXT("Name"), E.Name); S->GetString(TEXT("Host"), Host); S->GetInt(TEXT("Port"), Port); S->GetInt(TEXT("AcceptedCoC"), E.AcceptedCoC); S->GetInt(TEXT("Hidden"), Hidden); S->GetInt(TEXT("PackStatus"), Packs); S->GetString(TEXT("Icon"), E.Icon);
		Split(Host, E.Host, E.Port, Port); E.bHidden = Hidden != 0; E.PackStatus = (uint8)FMath::Clamp(Packs, 0, 2); E.Icon = FPaths::GetCleanFilename(E.Icon); if (!E.Icon.StartsWith(TEXT("servericon_"))) E.Icon.Reset(); GMCServerList.Add(MoveTemp(E));
	}
	UE_LOG(LogMCUnreal, Log, TEXT("SERVERS: %d in %s"), GMCServerList.Num(), *File());
}
int32 Kept() { const int32 I = GMCServerList.IndexOfByPredicate([](const FMCServerEntry& E) { return E.bHidden; }); return I < 0 ? GMCServerList.Num() : I; } // how many stand in the list
FRow* RowOf(const FString& Address) { return GMCMenuServerScreen.Servers.FindByPredicate([&](const FRow& R) { return R.Kind == EKind::Online && R.Address == Address; }); } const FRow* Chosen() { const FScreen& S = GMCMenuServerScreen; return S.Servers.IsValidIndex(S.Selected) ? &S.Servers[S.Selected] : nullptr; }
int32 ChosenServer() { const FRow* R = Chosen(); return R && R->Kind == EKind::Online ? GMCMenuServerScreen.Selected : -1; } // its place in GMCServerList: the kept ones are the first rows
FMCTextRun Piece(const FString& Text, int32 Color) { FMCTextRun R; R.Text = Text; R.bHasColor = true; R.Color = Color; return R; } constexpr int32 Gray = 0xAAAAAA, Dark = 0x555555; FMCRichText Count(int32 On, int32 Of) { return { Piece(LexToString(On), Gray), Piece(TEXT("/"), Dark), Piece(LexToString(Of), Gray) }; }
FString KeepIcon(const TArray<uint8>& Png) // a picture that a server sends is stored once, under a name made from what is in it
{
	static const uint8 Mark[] = { 0x89, 'P', 'N', 'G' }; auto Big = [&Png](int32 At) { return Png[At] << 24 | Png[At + 1] << 16 | Png[At + 2] << 8 | Png[At + 3]; }; if (Png.Num() < 24 || FMemory::Memcmp(Png.GetData(), Mark, 4) || Big(16) != 64 || Big(20) != 64) return FString(); uint32 Sum = 2166136261u; for (const uint8 B : Png) Sum = (Sum ^ B) * 16777619u; const FString Name = FString::Printf(TEXT("servericon_%08X.png"), Sum), Path = Pictures() / Name; return FPaths::FileExists(Path) || FFileHelper::SaveArrayToFile(Png, *Path) ? Name : FString();
}
void Answered(const FString& Address, const FMCServerStatus& S)
{
	FRow* R = RowOf(Address); if (!R) return; R->PlayerCount.Reset(); R->PlayerNames.Reset(); if (!S.bOk)
	{
		R->Motd = { Piece(MCLang(TEXT("multiplayer.status.cannot_connect")), 0xFF0000) }; R->Version.Reset(); R->Protocol = 0; R->Ping = -1; R->State = S.bUnreachable ? FScreen::Silent : FScreen::Asking; OldPinger.Ping(Address, [Address](const FMCOldServer& Old) { FRow* Now = RowOf(Address); if (!Now || !Old.bOk) return; Now->State = FScreen::OtherVersion; Now->Version = MCRichText_FromLegacy(Old.Version, FMCTextRun()); Now->Motd = MCRichText_FromLegacy(Old.Motd, FMCTextRun()); Now->PlayerCount = Count(Old.Players, Old.MaxPlayers); }); return;
	}
	R->Motd = S.Description; R->Ping = S.PingMs; R->Protocol = S.bHasVersion ? S.VersionProtocol : 0; R->Version = MCPlainText(S.bHasVersion ? S.VersionName : MCLang(TEXT("multiplayer.status.old"))); R->State = S.PingMs < 0 ? FScreen::Asking : R->Protocol == MC264::ProtocolVersion ? FScreen::Answered : FScreen::OtherVersion; if (!S.bHasPlayers) R->PlayerCount = { Piece(MCLang(TEXT("multiplayer.status.unknown")), Dark) };
	else { R->PlayerCount = Count(S.OnlinePlayers, S.MaxPlayers); for (const FMCStatusSample& P : S.Sample) R->PlayerNames.Add(MCPlainText(P.Name.IsEmpty() ? MCLang(TEXT("multiplayer.status.anonymous_player")) : P.Name)); if (const int32 More = S.OnlinePlayers - S.Sample.Num(); More > 0) R->PlayerNames.Add(MCPlainText(MCLang(TEXT("multiplayer.status.and_more"), { LexToString(More) }))); }
	if (!S.Favicon.Num()) return; const FString Icon = KeepIcon(S.Favicon); R->IconKey = Icon.IsEmpty() ? FString() : Pictures() / Icon; const int32 I = (int32)(R - GMCMenuServerScreen.Servers.GetData()); if (GMCServerList.IsValidIndex(I) && GMCServerList[I].Icon != Icon) { GMCServerList[I].Icon = Icon; MCMenu_SaveServerList(); }
}
void AddLan(TArray<FRow>& To) { for (const FMCLanWorld& W : GMCLanFinder.All()) { FRow R; R.Kind = EKind::Lan; R.Motd = MCPlainText(W.Motd); R.Address = GMCOptions.Get(TEXT("hideServerAddress")) != 0 ? MCLang(TEXT("selectServer.hiddenAddress")) : W.Address; To.Add(MoveTemp(R)); } }
void Fill(bool bAskAll) // the rows, from the servers that are kept and the worlds in the network; one that has answered is not asked again
{
	FScreen& S = GMCMenuServerScreen; Pinger.Cancel(); const FString Was = Chosen() ? Chosen()->Address : FString(); const TArray<FRow> Before = MoveTemp(S.Servers); S.Servers.Reset(); for (int32 I = 0; I < Kept(); ++I)
	{
		const FMCServerEntry& E = GMCServerList[I]; const FString At = E.Address(); const FRow* Old = bAskAll ? nullptr : Before.FindByPredicate([&](const FRow& O) { return O.Kind == EKind::Online && O.Address == At && O.State >= FScreen::Silent; }); FRow& R = S.Servers.Add_GetRef(Old ? *Old : FRow()); R.Name = E.Name; if (Old) continue; R.Address = At; R.Motd = MCPlainText(MCLang(TEXT("multiplayer.status.pinging"))); if (E.Icon.Len() && FPaths::FileExists(Pictures() / E.Icon)) R.IconKey = Pictures() / E.Icon; Pinger.Ping(At, [At](const FMCServerStatus& Now) { Answered(At, Now); });
	}
	FRow Head; Head.Kind = EKind::Searching; S.Servers.Add(Head); AddLan(S.Servers); S.Selected = Was.IsEmpty() ? -1 : S.Servers.IndexOfByPredicate([&](const FRow& R) { return R.Address == Was; }); S.ScrollToSelected();
}
void LookAround() // worlds in the network come and go
{
	if (!GMCLanFinder.News()) return; FScreen& S = GMCMenuServerScreen; const int32 First = S.Servers.IndexOfByPredicate([](const FRow& R) { return R.Kind == EKind::Searching; }) + 1, Had = S.Servers.Num() - First; S.Servers.SetNum(First); AddLan(S.Servers); if (!S.Servers.IsValidIndex(S.Selected)) S.Selected = -1; for (int32 I = First + Had; I < S.Servers.Num(); ++I) if (S.Sees(I)) GMCNarrator.SaySystemQueued(MCLang(TEXT("multiplayer.lan.server_found"), { MCLang(TEXT("lanServer.title")) + TEXT(" ") + MCTextString(S.Servers[I].Motd) }));
}
void Join(const FString& Host, int32 Port, const FString& Typed, const FString& Name, bool bQuick = false)
{
	GMCMenuJoinedLan = false; if (!bQuick) MCQuickPlay_JoinOver(); UE_LOG(LogMCUnreal, Log, TEXT("SERVERS: joining %s:%d"), *Host, Port); GMCBootStatus = FString::Printf(TEXT("Connecting to %s:%d..."), *Host, Port); GMCBootOwnWorld = false; MCReport_ThirdParty(Typed); MCQuickPlayLog_SetWorldData(EMCQuickPlayType::Multiplayer, Typed, Name); MCMenu_RequestConnect(Host, Port);
}
FString NameFor(const FString& Host, int32 Port) // of a server that is joined by its address; a new one is remembered, the oldest forgotten
{
	if (const FMCServerEntry* E = GMCServerList.FindByPredicate([&](const FMCServerEntry& O) { return O.Host == Host && O.Port == Port; })) return E->Name; FMCServerEntry E; E.Name = MCLang(TEXT("selectServer.defaultName")); E.Host = Host; E.Port = Port; E.bHidden = true; const int32 At = Kept(); GMCServerList.Insert(E, At); GMCServerList.SetNum(FMath::Min(GMCServerList.Num(), At + MostHidden)); MCMenu_SaveServerList(); return E.Name;
}
void JoinChosen()
{
	const FRow* R = Chosen(); if (!R) return; FString Host; int32 Port; if (const int32 I = ChosenServer(); GMCServerList.IsValidIndex(I)) { const FMCServerEntry E = GMCServerList[I]; if (E.Host.Len()) Join(E.Host, E.Port, E.Port == UsualPort || E.Host.Contains(TEXT(":")) ? E.Host : E.Address(), E.Name); return; }
	if (R->Kind != EKind::Lan) return; int32 I = 0; for (int32 K = 0; K < GMCMenuServerScreen.Selected; ++K) I += GMCMenuServerScreen.Servers[K].Kind == EKind::Lan; const TArray<FMCLanWorld> All = GMCLanFinder.All(); if (All.IsValidIndex(I) && Split(All[I].Address, Host, Port)) { Join(Host, Port, All[I].Address, All[I].Motd); GMCMenuJoinedLan = true; }
}
void Add(const FMCManageServerScreen::FServer& N, int32 At = -1) // At: the one that is changed; a hidden one with this address comes into the list
{
	FMCServerEntry E; if (GMCServerList.IsValidIndex(At)) E = GMCServerList[At]; if (!Split(N.Address, E.Host, E.Port)) return; E.Name = N.Name; E.PackStatus = (uint8)N.Packs; if (At >= 0) GMCServerList[At] = E; else { if (const int32 I = GMCServerList.IndexOfByPredicate([&](const FMCServerEntry& O) { return O.bHidden && O.Host == E.Host && O.Port == E.Port; }); I >= 0) { FMCServerEntry Old = GMCServerList[I]; Old.Name = E.Name; Old.bHidden = false; E = Old; GMCServerList.RemoveAt(I); } GMCServerList.Insert(E, Kept()); } MCMenu_SaveServerList();
}
void Moved() { TArray<FMCServerEntry> Now; for (const FRow& R : GMCMenuServerScreen.Servers) if (R.Kind == EKind::Online) if (const int32 I = GMCServerList.IndexOfByPredicate([&](const FMCServerEntry& E) { return E.Address() == R.Address; }); I >= 0) { Now.Add(GMCServerList[I]); GMCServerList.RemoveAt(I); } Now.Append(GMCServerList); GMCServerList = MoveTemp(Now); MCMenu_SaveServerList(); }
}
void MCMenu_SaveServerList()
{
	FConfigFile F; for (int32 I = 0; I < GMCServerList.Num(); ++I) { const FMCServerEntry& E = GMCServerList[I]; FConfigSection S; auto Put = [&S](const TCHAR* Key, const FString& Value) { S.Add(FName(Key), FConfigValue(Value)); }; Put(TEXT("Name"), E.Name); Put(TEXT("Host"), E.Host); Put(TEXT("Port"), LexToString(E.Port)); if (E.AcceptedCoC) Put(TEXT("AcceptedCoC"), LexToString(E.AcceptedCoC)); if (E.bHidden) Put(TEXT("Hidden"), TEXT("1")); if (E.PackStatus != 2) Put(TEXT("PackStatus"), LexToString((int32)E.PackStatus)); if (E.Icon.Len()) Put(TEXT("Icon"), E.Icon); F.Add(FString::Printf(TEXT("Server%d"), I), MoveTemp(S)); }
	F.Dirty = true; if (!F.Write(*File())) UE_LOG(LogMCUnreal, Error, TEXT("SERVERS: could not be saved in %s"), *File());
}
void MCMenu_EnterServerList() { GMCMenuScreen = EMCMenuScreen::ServerList; if (!GMCServerList.Num()) Load(); GMCLanFinder.Begin(); Fill(true); }
void MCServerMenu_Leave() { Pinger.Cancel(); GMCMenuAddScreen.bOpen = GMCMenuDirect.bOpen = false; GMCMenuScreen = EMCMenuScreen::Title; }
void MCServerMenu_Tick(bool bShown) { if (!bShown) { GMCLanFinder.End(); return; } GMCLanFinder.Begin(); Pinger.Tick(); OldPinger.Tick(); LookAround(); }
void MCMenu_JoinAddress(const FString& Address) { if (!GMCServerList.Num()) Load(); FString Host; int32 Port; Split(Address, Host, Port); Join(Host, Port, Address, NameFor(Host, Port), true); }
void MCServerMenu_AskDirect() { Pinger.Cancel(); GMCMenuDirect.Open([](const FString* Address) { FString Host; int32 Port; if (Address && Split(*Address, Host, Port)) Join(Host, Port, *Address, NameFor(Host, Port)); else Fill(false); }); }
void MCServerMenu_Do(FMCServerListScreen::EAction What)
{
	using A = FMCServerListScreen::EAction; const int32 I = ChosenServer(); const bool bOne = GMCServerList.IsValidIndex(I); switch (What)
	{
	case A::Join: JoinChosen(); break; case A::DirectConnect: MCServerMenu_AskDirect(); break; case A::Refresh: Fill(true); break; case A::SwapUp: case A::SwapDown: Moved(); break; case A::Back: case A::Close: MCServerMenu_Leave(); break; case A::Add: Pinger.Cancel(); GMCMenuAddScreen.Open(TEXT("manageServer.add.title"), {}, [](const FMCManageServerScreen::FServer* N) { if (N) Add(*N); Fill(false); }); break;
	case A::Edit: if (bOne) { Pinger.Cancel(); const FMCServerEntry& E = GMCServerList[I]; GMCMenuAddScreen.Open(TEXT("manageServer.edit.title"), { E.Name, E.Address(), E.PackStatus }, [I](const FMCManageServerScreen::FServer* N) { if (N) Add(*N, I); Fill(false); }); } break;
	case A::Delete: if (bOne) MCWorldRepair_Confirm(MCPlainText(MCLang(TEXT("selectServer.deleteQuestion"))), MCPlainText(MCLang(TEXT("selectServer.deleteWarning"), { GMCServerList[I].Name })), TEXT("selectServer.deleteButton"), TEXT("gui.cancel"), [I](bool bYes) { if (bYes && GMCServerList.IsValidIndex(I)) { GMCServerList.RemoveAt(I); MCMenu_SaveServerList(); } Fill(false); }); break; default: break;
	}
}
bool MCLan_IsLanServer(const FString& Host, int32 Port) { const FString At = FString::Printf(TEXT("%s:%d"), *Host, Port); return GMCLanFinder.All().ContainsByPredicate([&](const FMCLanWorld& W) { return W.Address == At; }); }

static FAutoConsoleCommand SelectCmd(TEXT("MCMenuSelect"), TEXT("MCMenuSelect <row> - chooses a row of the server list."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { if (A.Num()) { GMCMenuServerScreen.Selected = FCString::Atoi(*A[0]); GMCMenuServerScreen.ScrollToSelected(); } }));
static FAutoConsoleCommand JoinCmd(TEXT("MCMenuJoin"), TEXT("MCMenuJoin - joins the chosen server."), FConsoleCommandDelegate::CreateStatic(&JoinChosen));
static FAutoConsoleCommand AddCmd(TEXT("MCMenuAdd"), TEXT("MCMenuAdd <name> <host[:port]> - keeps a server in the list."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& A) { if (A.Num() < 2) return; if (!GMCServerList.Num()) Load(); Add({ A[0], A[1], 2 }); if (GMCMenuScreen == EMCMenuScreen::ServerList) Fill(false); }));
