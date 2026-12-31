#include "Net/MCShadow.h"
#include "Engine/Engine.h"
#include "Entity/MCModShapes.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiOps.h"
#include "Gui/MCGuiSheet.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCScreen.h"
#include "HAL/RunnableThread.h"
#include "MCUnreal.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Net/MCProtocol.h"
#include "Net/MCStacks.h"
#include "Player/MCPhysics.h"
#include "Player/MCUnrealPlayerController.h"
#include "Player/MCOptions.h"
#include "Sound/MCModSounds.h"
#include "World/MCModModels.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <Winsock2.h>
#include <ws2tcpip.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace
{
constexpr int32 HeadBytes = 64, MostBytes = 3840 * 2160 * 4, LongestWord = 1 << 23; const TCHAR* const Shown = TEXT("shadow:picture");

struct FView { int32 W = 0, H = 0, Top = 0, Rows = 0; TArray<uint8> Px; }; // rows from Top hold something, the others nothing
struct FWord { uint8 What = 0; TArray<uint8> Rest; };

class FLine // the line to the hidden game: one thread hears, one speaks
{
	struct FEar : FRunnable { FLine* L; virtual uint32 Run() override { L->Hear(); return 0; } } Ear; struct FMouth : FRunnable { FLine* L; virtual uint32 Run() override { L->Speak(); return 0; } } Mouth; TUniquePtr<FRunnableThread> EarThread, MouthThread;
	SOCKET Door = INVALID_SOCKET, S = INVALID_SOCKET; HANDLE File = INVALID_HANDLE_VALUE, Map = nullptr, Job = nullptr, Proc = nullptr; HDESK Desk = nullptr; const uint8* Seen = nullptr; FCriticalSection InLock, OutLock; TArray<FWord> In; TArray<uint8> Out; FEvent* Wake = FPlatformProcess::GetSynchEventFromPool(); TUniquePtr<FView> View; FString Secret;

	static inline int32 Which = 0; bool Get(void* To, int32 N) { for (char* P = (char*)To; N > 0; ) { const int32 Got = recv(S, P, N, 0); if (Got <= 0) { Why = Got ? WSAGetLastError() : 0; return false; } P += Got; N -= Got; } return true; }
	void Hear()
	{
		S = accept(Door, nullptr, nullptr); if (S == INVALID_SOCKET) return; const int32 One = 1; setsockopt(S, IPPROTO_TCP, TCP_NODELAY, (const char*)&One, sizeof One); bool bKnown = false;
		while (!bEnds)
		{
			uint8 Head[4]; if (!Get(Head, 4)) break; const int32 N = Head[0] << 24 | Head[1] << 16 | Head[2] << 8 | Head[3]; if (N < 1 || N > LongestWord) break; FWord W; if (!Get(&W.What, 1)) break; W.Rest.SetNumUninitialized(N - 1); if (N > 1 && !Get(W.Rest.GetData(), N - 1)) break;
			if (!bKnown) { const FUTF8ToTCHAR Said((const ANSICHAR*)W.Rest.GetData(), W.Rest.Num()); bKnown = W.What == 'A' && FString::ConstructFromPtrSize(Said.Get(), Said.Length()) == Secret; if (!bKnown) break; bUp = true; continue; } // nobody else on this computer may speak here
			if (W.What == 'F') { Look(W.Rest); continue; } FScopeLock Lock(&InLock); In.Add(MoveTemp(W));
		}
		bUp = false; bGone = true;
	}
	void Look(const TArray<uint8>& Word) // a new picture: brought into the order of our textures here, so that the game has nothing to do with it
	{
		FMCReader R(Word); const int32 W = R.ReadInt(), H = R.ReadInt(), At = R.ReadInt(), Top = R.ReadInt(), Rows = R.ReadInt(); if (!Seen || W <= 0 || H <= 0 || Rows < 0 || Top < 0 || Top + Rows > H || At < 0 || (int64)At + (int64)W * Rows * 4 > HeadBytes + MostBytes) return;
		TUniquePtr<FView> V = MakeUnique<FView>(); V->W = W; V->H = H; V->Top = Top; V->Rows = Rows; V->Px.SetNumUninitialized(W * Rows * 4); const uint32* From = (const uint32*)(Seen + At); uint32* To = (uint32*)V->Px.GetData();
		for (int32 I = 0, N = W * Rows; I < N; ++I) { const uint32 C = From[I], A = C >> 24; if (!A) { To[I] = 0; continue; } uint32 Red = C & 255, Green = C >> 8 & 255, Blue = C >> 16 & 255; if (A < 255) { Red = FMath::Min(Red * 255 / A, 255u); Green = FMath::Min(Green * 255 / A, 255u); Blue = FMath::Min(Blue * 255 / A, 255u); } To[I] = Blue | Green << 8 | Red << 16 | A << 24; } // it was drawn over nothing, so its colours carry their share already
		FScopeLock Lock(&InLock); View = MoveTemp(V);
	}
	void Speak()
	{
		TArray<uint8> Now; while (!bEnds) { Wake->Wait(200); { FScopeLock Lock(&OutLock); if (!bUp) continue; Swap(Now, Out); } for (int32 At = 0; At < Now.Num(); ) { const int32 N = send(S, (const char*)Now.GetData() + At, Now.Num() - At, 0); if (N <= 0) return; At += N; } Now.Reset(); }
	}
public:
	bool Dead() const { return bGone || (Proc && WaitForSingleObject(Proc, 0) == WAIT_OBJECT_0); } // also when it ends before it has said a word
	int32 Why = -1; FString Ending() const { DWORD Code = 0; GetExitCodeProcess(Proc, &Code); return FString::Printf(TEXT("line %d, program %s"), Why, Code == STILL_ACTIVE ? TEXT("still runs") : *FString::Printf(TEXT("code %u"), Code)); }
	FThreadSafeBool bUp = false, bGone = false, bEnds = false;

	bool Start(const FString& Args)
	{
		WSADATA Data; WSAStartup(MAKEWORD(2, 2), &Data); Door = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT); // without the first flag nobody can speak while somebody listens
		 sockaddr_in A{}; A.sin_family = AF_INET; A.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int32 Size = sizeof A;
		if (Door == INVALID_SOCKET || bind(Door, (sockaddr*)&A, sizeof A) || listen(Door, 1) || getsockname(Door, (sockaddr*)&A, &Size)) return false; Secret = FGuid::NewGuid().ToString(EGuidFormats::Digits) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString Home_ = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ModClient")), Picture = Home_ / FString::Printf(TEXT("picture%d.bin"), FPlatformProcess::GetCurrentProcessId() % 1000 * 10 + ++Which); TArray<FString> Old; IFileManager::Get().FindFiles(Old, *(Home_ / TEXT("picture*.bin")), true, false); for (const FString& O : Old) IFileManager::Get().Delete(*(Home_ / O), false, true, true); IFileManager::Get().MakeDirectory(*FPaths::GetPath(Picture), true); File = CreateFileW(*Picture, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
		if (File == INVALID_HANDLE_VALUE || !(Map = CreateFileMappingW(File, nullptr, PAGE_READWRITE, 0, HeadBytes + MostBytes, nullptr)) || !(Seen = (const uint8*)MapViewOfFile(Map, FILE_MAP_READ, 0, 0, 0))) return false;
		Job = CreateJobObjectW(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limit{}; Limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(Job, JobObjectExtendedLimitInformation, &Limit, sizeof Limit); // it ends with us, however we end
		FString Java; if (!FParse::Value(FCommandLine::Get(), TEXT("-mcjava="), Java)) { FString World; if (!MCMenu_ServerFiles(Java, World)) return false; } wchar_t Name[] = L"MCUnrealMods"; Desk = CreateDesktopW(Name, nullptr, nullptr, 0, GENERIC_ALL, nullptr); // a desktop that nobody ever sees: no window, no change of the focus
		FString Line = FString::Printf(TEXT("\"%s\" -Dmcunreal.shadow=%d -Dmcunreal.shadow.key=%s \"-Dmcunreal.shadow.picture=%s\" \"@%s\""), *Java, ntohs(A.sin_port), *Secret, *Picture, *Args); STARTUPINFOW Si{}; Si.cb = sizeof Si; Si.lpDesktop = Name; PROCESS_INFORMATION Pi{}; const FString Home = FPaths::GetPath(Args);
		if (!CreateProcessW(nullptr, Line.GetCharArray().GetData(), nullptr, nullptr, false, CREATE_NO_WINDOW | CREATE_SUSPENDED | BELOW_NORMAL_PRIORITY_CLASS | CREATE_DEFAULT_ERROR_MODE, nullptr, *Home, &Si, &Pi)) { UE_LOG(LogMCUnreal, Warning, TEXT("SHADOW: Java cannot be started: %d"), GetLastError()); return false; }
		AssignProcessToJobObject(Job, Pi.hProcess); ResumeThread(Pi.hThread); CloseHandle(Pi.hThread); Proc = Pi.hProcess; Ear.L = Mouth.L = this; EarThread.Reset(FRunnableThread::Create(&Ear, TEXT("MCShadowEar"))); MouthThread.Reset(FRunnableThread::Create(&Mouth, TEXT("MCShadowMouth"))); return true;
	}
	~FLine()
	{
		bEnds = true; if (S != INVALID_SOCKET) shutdown(S, SD_BOTH); if (Door != INVALID_SOCKET) closesocket(Door); Wake->Trigger(); if (EarThread) EarThread->WaitForCompletion(); if (MouthThread) MouthThread->WaitForCompletion(); if (S != INVALID_SOCKET) closesocket(S);
		if (Job) CloseHandle(Job); if (Proc) CloseHandle(Proc); if (Desk) CloseDesktop(Desk); if (Seen) UnmapViewOfFile(Seen); if (Map) CloseHandle(Map); if (File != INVALID_HANDLE_VALUE) CloseHandle(File); FPlatformProcess::ReturnSynchEventToPool(Wake);
	}
	void Say(uint8 What, const uint8* Rest = nullptr, int32 Size = 0) { FScopeLock Lock(&OutLock); const int32 N = Size + 1; const uint8 Head[5] = { (uint8)(N >> 24), (uint8)(N >> 16), (uint8)(N >> 8), (uint8)N, What }; Out.Append(Head, 5); if (Size) Out.Append(Rest, Size); Wake->Trigger(); }
	TArray<FWord> Heard() { FScopeLock Lock(&InLock); return MoveTemp(In); } TUniquePtr<FView> Picture() { FScopeLock Lock(&InLock); return MoveTemp(View); }
};
TUniquePtr<FLine> Line; double Since = 0; bool bReady = false, bJoined = false, bSetup = false, bTakes = false, bList = false; FString Page; FIntPoint Told(0, 0), PicSize(0, 0), Filled(0, 0); int32 ToldScale = 0; FVector2D ToldMouse(-1, -1); double Notch = 1; UTexture2D* Tex = nullptr;

struct FOut { FMCWriter W; uint8 What; explicit FOut(uint8 In) : What(In) {} FOut& I(int32 V) { W.WriteInt(V); return *this; } FOut& D(double V) { W.WriteDouble(V); return *this; } FOut& F(float V) { W.WriteFloat(V); return *this; } ~FOut() { if (Line) Line->Say(What, W.Data.GetData(), W.Data.Num()); } };

struct FKeyOf { FKey Key; int32 Code; int32 Letter; }; // Code: the number of the key's place, as Minecraft counts; Letter: what it types, for Ctrl+C and the like
const TArray<FKeyOf>& Keyboard()
{
	static const TArray<FKeyOf> All = []
	{
		TArray<FKeyOf> K; for (int32 I = 0; I < 26; ++I) K.Add({ FKey(*FString::Chr('A' + I)), 4 + I, 'a' + I }); const FKey Digits[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero }; for (int32 I = 0; I < 10; ++I) K.Add({ Digits[I], 30 + I, I == 9 ? '0' : '1' + I });
		const FKey F[] = { EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6, EKeys::F7, EKeys::F8, EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12 }; for (int32 I = 0; I < 12; ++I) K.Add({ F[I], 58 + I, 0 }); const FKey Pad[] = { EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine, EKeys::NumPadZero, EKeys::Decimal }; for (int32 I = 0; I < 11; ++I) K.Add({ Pad[I], 89 + I, 0 });
		K.Append({ { EKeys::Enter, 40, 13 }, { EKeys::Escape, 41, 27 }, { EKeys::BackSpace, 42, 8 }, { EKeys::Tab, 43, 9 }, { EKeys::SpaceBar, 44, ' ' }, { EKeys::Hyphen, 45, '-' }, { EKeys::Equals, 46, '=' }, { EKeys::LeftBracket, 47, '[' }, { EKeys::RightBracket, 48, ']' }, { EKeys::Backslash, 49, '\\' }, { EKeys::Semicolon, 51, ';' }, { EKeys::Apostrophe, 52, '\'' }, { EKeys::Tilde, 53, '`' }, { EKeys::Comma, 54, ',' },
			{ EKeys::Period, 55, '.' }, { EKeys::Slash, 56, '/' }, { EKeys::CapsLock, 57, 0 }, { EKeys::Insert, 73, 0 }, { EKeys::Home, 74, 0 }, { EKeys::PageUp, 75, 0 }, { EKeys::Delete, 76, 127 }, { EKeys::End, 77, 0 }, { EKeys::PageDown, 78, 0 }, { EKeys::Right, 79, 0 }, { EKeys::Left, 80, 0 }, { EKeys::Down, 81, 0 }, { EKeys::Up, 82, 0 }, { EKeys::Divide, 84, '/' }, { EKeys::Multiply, 85, '*' }, { EKeys::Subtract, 86, '-' }, { EKeys::Add, 87, '+' },
			{ EKeys::LeftControl, 224, 0 }, { EKeys::LeftShift, 225, 0 }, { EKeys::LeftAlt, 226, 0 }, { EKeys::RightControl, 228, 0 }, { EKeys::RightShift, 229, 0 }, { EKeys::RightAlt, 230, 0 } }); return K;
	}(); return All;
}
TMap<FString, FString> ModKeys; // the keys of mods, as the hidden game has them
double PageUntil = 0; // its last word comes when the page is closed already
TSet<int32> OwnKeys, OwnButtons, Held; // which keys mods wait for in the world; what was told to be down
int32 With(const APlayerController& P) { int32 M = 0; if (P.IsInputKeyDown(EKeys::LeftShift)) M |= 1; if (P.IsInputKeyDown(EKeys::RightShift)) M |= 2; if (P.IsInputKeyDown(EKeys::LeftControl)) M |= 64; if (P.IsInputKeyDown(EKeys::RightControl)) M |= 128; if (P.IsInputKeyDown(EKeys::LeftAlt)) M |= 256; if (P.IsInputKeyDown(EKeys::RightAlt)) M |= 512; return M; }

void SetPage(const FString& Now)
{
	using E = FMCGameScreens::EKind; if (Now == Page) return; Page = Now; UE_LOG(LogMCUnreal, Log, TEXT("SHADOW: %s"), Page.IsEmpty() ? TEXT("no page of a mod") : *(TEXT("page ") + Page)); if (Page.IsEmpty()) { if (GMCGameScreens.Kind == E::ModPage) GMCGameScreens.Close(); return; }
	if (GMCScr.Kind != MC_SCR_CLOSED) MCScreen_Close(false, GMCGameScreens.Conn); GMCGameScreens.Open(E::ModPage); // the mod's own page for a container instead of our plain one
}
void Pack(UMCConnection& C, const TArray<uint8>& B) // what the hidden game wants to send. It plays along, so most of it is ours to say; what mods say goes through
{
	using namespace MCWire; if (B.Num() < 1) return; const uint8 Id = B[0]; const TArray<uint8> Body(B.GetData() + 1, B.Num() - 1);
	if (Id == (bSetup ? (uint8)SetupOut::Channel : (uint8)Out::Channel)) { static TSet<FString> Names; FMCReader N(Body); const FString Name = N.ReadUtf(); if (bool bHad = false; Names.Add((bSetup ? TEXT("s ") : TEXT("p ")) + Name, &bHad), !bHad) UE_LOG(LogMCUnreal, Log, TEXT("SHADOW: mods say %s%s"), *Name, bSetup ? (C.IsInSetup() ? TEXT(" (setup)") : TEXT(" (setup, too late)")) : C.IsInPlay() ? TEXT("") : TEXT(" (too early)")); }
	if (bSetup) { if (Id == SetupOut::Done) { bSetup = false; C.SetupDone(); return; } if (!C.IsInSetup()) return; if (Id == SetupOut::Pong) { C.SendConfigPacket(Id, Body); return; } if (Id != SetupOut::Channel) return; FMCReader R(Body); static const TSet<FString> Ours = { TEXT("minecraft:brand"), TEXT("minecraft:mod_list") }; if (!Ours.Contains(R.ReadUtf())) C.SendConfigPacket(Id, Body); return; }
	if (Id == Out::SetupTaken) { bSetup = true; return; } if (!C.IsInPlay()) return; static const TSet<uint8> Always = { Out::Channel, Out::Command, Out::Chat }; // on one of its pages everything goes but what we say ourselves: where the player is, what they do with their hands, and the answers that the server waits for only once
	static const TSet<uint8> Ours = { Out::PlaceTaken, Out::Attack, Out::CommandSigned, Out::ChunksTaken, Out::Request, Out::TickEnd, Out::Options, Out::Cookie, Out::DebugWants, Out::Interact, Out::Alive, Out::MovePlace, Out::MoveBoth, Out::MoveTurn, Out::MoveGround, Out::MoveVehicle, Out::Abilities, Out::Dig, Out::SelfAct, Out::Keys, Out::Loaded, Out::Pong, Out::Punch, Out::Pack, Out::HeldSlot, Out::UseOn, Out::Use, Out::PingAsk };
	if (Always.Contains(Id) || (PageUntil > FPlatformTime::Seconds() && !Ours.Contains(Id))) C.SendPlayPacket(Id, Body);
}
}

bool MCShadow_Wanted() { static const bool b = FString(FCommandLine::Get()).Contains(TEXT("-mcmodclient=")); return b; }
bool MCShadow_Waits() { constexpr double Long = 45; return Line && !bReady && FPlatformTime::Seconds() - Since < Long; } // who joins has to wait for it: the mods must hear a server from its first word
bool MCShadow_Speaks() { return bReady && Line && Line->bUp; }
static double SetupUntil = 0; bool MCShadow_InSetup() { if (!bJoined || !bSetup || !MCShadow_Speaks()) return false; constexpr double Long = 15; SetupUntil = FPlatformTime::Seconds() + Long; return true; }
bool MCShadow_TakesPages() { return bTakes && bJoined && MCShadow_Speaks(); }
void MCShadow_OpenInventory()
{
	FMCWriter W; for (int32 I = 0; I < 46; ++I) { const FMCHudState::FSlot& S = GMCHudState.Inventory[I]; W.WriteVarInt(FMath::Max(S.Count, 0)); if (S.Count <= 0) continue; W.WriteVarInt(S.ItemId); if (S.Ext.Patch.Num()) W.WriteBytes(S.Ext.Patch); else { W.WriteVarInt(0); W.WriteVarInt(0); } } // what lies there now
	Line->Say('I', W.Data.GetData(), W.Data.Num()); Line->Say('E');
}
bool MCShadow_HasList() { return bList && MCShadow_Speaks(); }
void MCShadow_OpenList() { if (Line) Line->Say('Y'); }
void MCShadow_KeysChanged() { if (!MCShadow_Speaks()) return; for (auto& K : ModKeys) if (const FMCKeyMapping* M = GMCOptions.FindKey(K.Key); M && M->Key != K.Value) { K.Value = M->Key; const FTCHARToUTF8 U(*(K.Key + TEXT("\t") + M->Key)); Line->Say('R', (const uint8*)U.Get(), U.Length()); } }
bool MCShadow_Page() { return !Page.IsEmpty(); }
void MCShadow_Start()
{
	if (!MCShadow_Wanted() || Line) return; FString Args; FParse::Value(FCommandLine::Get(), TEXT("-mcmodclient="), Args); Args = FPaths::ConvertRelativePathToFull(Args); if (!FPaths::FileExists(Args)) { UE_LOG(LogMCUnreal, Warning, TEXT("SHADOW: %s is not there"), *Args); return; } Since = FPlatformTime::Seconds(); Line = MakeUnique<FLine>(); if (!Line->Start(Args)) { Line.Reset(); UE_LOG(LogMCUnreal, Warning, TEXT("SHADOW: could not be started")); }
}
void MCShadow_Stop() { Line.Reset(); MCModShapes::Forget(true); MCModModels::Forget(); bReady = bJoined = false; SetPage(FString()); }
void MCShadow_Join(const FGuid& Who, const FString& Name)
{
	UE_LOG(LogMCUnreal, Log, TEXT("SHADOW: %s"), MCShadow_Speaks() ? TEXT("joins too") : TEXT("is not there, the mods' own half is missing in this world")); if (!MCShadow_Speaks()) return; FMCWriter W; W.WriteUUID(Who); const FTCHARToUTF8 U(*Name); W.WriteBytes((const uint8*)U.Get(), U.Length()); Line->Say('J', W.Data.GetData(), W.Data.Num()); bJoined = bSetup = true;
}
void MCShadow_Left() { if (!bJoined) return; bJoined = false; if (Line) Line->Say('L'); SetPage(FString()); MCModShapes::Forget(); MCModSounds::StopAll(); }
void MCShadow_Give(const uint8* Packet, int32 Size) { if (bJoined && Line) Line->Say('D', Packet, Size); }
void MCShadow_Type(TCHAR C) { if (Line) FOut('C').I(C); }
void MCShadow_Wheel(double By) { if (Line) FOut('W').D(0).D(By); }

void MCShadow_Tick(APlayerController& P, UMCConnection* C)
{
	if (!Line) return; if (Line->Dead()) { UE_LOG(LogMCUnreal, Warning, TEXT("SHADOW: the hidden game has ended (%s)"), *Line->Ending()); static int32 Tries = 0; const bool bAgain = !bReady && ++Tries < 3; const double Begun = Since; MCShadow_Stop(); if (bAgain) { MCShadow_Start(); Since = Begun; } else if (Tries >= 3) GMCHud.Toasts.AddSystemToast(MCToastId::PackLoadFailure, MCPlainText(TEXT("Screens of mods did not start")), FMCRichText(), -1); return; } // it may fail once while it loads
	for (FWord& W : Line->Heard())
	{
		if (W.What == 'V' || W.What == 'v' || W.What == 'X' || W.What == 'p') { if (W.What == 'X' || bJoined) MCModShapes::Hear(W.What, W.Rest); continue; } if (W.What == 'Z' || W.What == 'y' || W.What == 'z') { if (bJoined || W.What == 'Z') MCModSounds::Hear(W.What, W.Rest); continue; } if (W.What == 'N') { MCModModels::Hear(W.Rest); continue; } if (W.What == 'Y') { MCModModels::HearPicture(W.Rest); continue; }
		const FUTF8ToTCHAR U((const ANSICHAR*)W.Rest.GetData(), W.What == 'U' ? 0 : W.Rest.Num()); const FString Text = FString::ConstructFromPtrSize(U.Get(), U.Length());
		if (W.What == 'O') SetPage(Text); else if (W.What == 'P') bTakes = Text == TEXT("1"); else if (W.What == 'G') bList = Text == TEXT("1"); else if (W.What == 'I') { FMCReader R(W.Rest); const FMCRegistries* All = C ? &C->Registries : nullptr; for (int32 I = 0; I < 46; ++I) { FMCHudState::FSlot S; if (!MCStack_Read(R, All, S)) break; GMCHudState.Inventory[I] = MoveTemp(S); } } else if (W.What == 'U') { if (C && bJoined) Pack(*C, W.Rest); }
		else if (W.What == 'H') { bReady = true; OwnKeys.Reset(); OwnButtons.Reset(); TArray<FString> Rows, Q; Text.ParseIntoArrayLines(Rows); for (const FString& R : Rows) { R.ParseIntoArray(Q, TEXT("\t"), false); if (Q.Num() > 4) (Q[3] == TEXT("mouse") ? OwnButtons : OwnKeys).Add(FCString::Atoi(*Q[4])); if (Q.Num() > 6) { FMCKeyMapping* K = GMCOptions.FindKey(Q[0]); if (!K) { K = &GMCOptions.Keys.AddDefaulted_GetRef(); K->Name = Q[0]; } K->Category = Q[1]; K->Title = Q[2]; K->Key = Q[5]; K->DefaultKey = Q[6]; ModKeys.Add(Q[0], Q[5]); } } UE_LOG(LogMCUnreal, Log, TEXT("SHADOW: ready after %.1f s, %d keys of mods"), FPlatformTime::Seconds() - Since, Rows.Num()); }
	}
	if (SetupUntil > 0 && FPlatformTime::Seconds() > SetupUntil) { SetupUntil = 0; if (C && C->IsInSetup()) { UE_LOG(LogMCUnreal, Warning, TEXT("SHADOW: the mods do not answer, going on without them")); C->SetupDone(); } }
	if (!bReady) return; FVector2D Px(1280, 720); if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(Px); const FIntPoint Size(FMath::Clamp((int32)Px.X, 320, 3840), FMath::Clamp((int32)Px.Y, 240, 2160)); const FMCGuiScale Now = MCGui_Scale(Px, Px); if (Size != Told || Now.S != ToldScale) { Told = Size; ToldScale = Now.S; FOut('S').I(Size.X).I(Size.Y).I(Now.S); }
	if (TUniquePtr<FView> V = Line->Picture())
	{
		if (!Tex || PicSize != FIntPoint(V->W, V->H)) { TArray<FColor> None; None.SetNumZeroed(V->W * V->H); MCGuiSheet::Set(Shown, V->W, V->H, None); Tex = MCGuiSheet::File(Shown).T; PicSize = FIntPoint(V->W, V->H); Filled = FIntPoint(0, 0); }
		if (Tex) { if (Filled.Y > 0 && (Filled.X < V->Top || Filled.X + Filled.Y > V->Top + V->Rows)) { TArray<uint8> None; None.SetNumZeroed(V->W * Filled.Y * 4); MCGuiSheet::Send(Tex, 0, Filled.X, V->W, Filled.Y, None.GetData()); } if (V->Rows > 0) MCGuiSheet::Send(Tex, 0, V->Top, V->W, V->Rows, V->Px.GetData()); Filled = FIntPoint(V->Top, V->Rows); }
	}
	const bool bPage = MCShadow_Page(); constexpr double LastWord = 1; if (bPage) PageUntil = FPlatformTime::Seconds() + LastWord; if (bPage && GMCGameScreens.Kind == FMCGameScreens::EKind::None && bJoined) GMCGameScreens.Open(FMCGameScreens::EKind::ModPage); const bool bFree = bJoined && !bPage && !MCGui_AnyScreen(); const int32 M = With(P);
	for (const FKeyOf& K : Keyboard()) { const bool bHears = bPage || (bFree && OwnKeys.Contains(K.Code)); if (bHears && P.WasInputKeyJustPressed(K.Key)) { Held.Add(K.Code); FOut('K').I(K.Code).I(K.Letter).I(M).I(1); } if (Held.Contains(K.Code) && !P.IsInputKeyDown(K.Key)) { Held.Remove(K.Code); FOut('K').I(K.Code).I(K.Letter).I(M).I(0); } }
	static const FKey Buttons[] = { EKeys::LeftMouseButton, EKeys::MiddleMouseButton, EKeys::RightMouseButton, EKeys::ThumbMouseButton, EKeys::ThumbMouseButton2 }; constexpr int32 AsButton = 1000;
	if (bPage) { const FVector2D At(GMCHud.MouseX * ToldScale, GMCHud.MouseY * ToldScale); if (At != ToldMouse) { const FVector2D By = ToldMouse.X < 0 ? FVector2D::ZeroVector : At - ToldMouse; ToldMouse = At; FOut('M').D(At.X).D(At.Y).D(By.X).D(By.Y); } }
	for (int32 I = 0; I < 5; ++I) { const bool bHears = bPage || (bFree && OwnButtons.Contains(I + 1)); if (bHears && P.WasInputKeyJustPressed(Buttons[I])) { Held.Add(AsButton + I); FOut('B').I(I + 1).I(M).I(1); } if (Held.Contains(AsButton + I) && !P.IsInputKeyDown(Buttons[I])) { Held.Remove(AsButton + I); FOut('B').I(I + 1).I(M).I(0); } }
	static double Last = 0; if (const double T = FPlatformTime::Seconds(); bJoined && GMCPlayer.bValid && T - Last > 0.045) { Last = T; const int32 F = (int32)GMCPlayer.bOnGround | (int32)GMCPlayer.bCrouching << 1 | (int32)GMCPlayer.bSprinting << 2 | (int32)(MCGui_AnyScreen() && !bPage) << 3 | (int32)(GMCameraType != 0) << 4; FOut('T').D(GMCPlayer.Pos.X).D(GMCPlayer.Pos.Y).D(GMCPlayer.Pos.Z).F(GMCPlayer.YRot).F(GMCPlayer.XRot).I(F).I(GMCHudState.SelectedSlot); }
}
void MCShadow_Draw(FMCGuiList& L) { const double Scale = ToldScale; if (Tex && Filled.Y > 0 && Scale > 0) L.Texture(Shown, 0, 0, 0, 0, PicSize.X / Scale, PicSize.Y / Scale, PicSize.X / Scale, PicSize.Y / Scale); }
