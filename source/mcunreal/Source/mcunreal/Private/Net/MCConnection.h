// MCConnection.h: the talk with a server, from the first hello to the last word. MCConnection.cpp: the line itself, login and setup. MCPlay*.cpp: what comes in while playing. MCPacketsOut.cpp: what goes out.
#pragma once

#include "CoreMinimal.h"
#include "Net/MCCrypto.h"
#include "UObject/NoExportTypes.h"
#include "MCTransport.h"
#include "MCBuffer.h"
#include "MCChunk.h"
#include "MCProtocol.h"
#include "MCDialog.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHudState.h"
#include "MCConnection.generated.h"

UENUM()
enum class EMCNetState : uint8 { Disconnected, Handshake, Login, Configuration, Play };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMCJoinedGame, const FString&, SpawnInfo);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FOnMCTeleport, double, X, double, Y, double, Z, float, Yaw, float, Pitch);
DECLARE_DELEGATE_OneParam(FMCOnChunk, FMCChunk&&);
DECLARE_DELEGATE_TwoParams(FMCOnChunkForgotten, int32, int32);
DECLARE_DELEGATE(FMCOnLevelDropped);
DECLARE_DELEGATE_FourParams(FMCOnBlockUpdated, int32, int32, int32, uint32);
DECLARE_DELEGATE_FourParams(FMCOnLightUpdated, int32, int32, const TArray<FMCSectionLight>&, const TArray<FMCSectionLight>&);
using FMCEntityMetaMap = TMap<int32, FMCMetaValue>;
DECLARE_MULTICAST_DELEGATE_OneParam(FMCOnEntitySpawn, const FMCEntityRecord&);
DECLARE_DELEGATE_ThreeParams(FMCOnEntityPosition, int32, const FVector&, float);
DECLARE_DELEGATE_OneParam(FMCOnEntityTeleport, const FMCEntityRecord&);
DECLARE_DELEGATE_OneParam(FMCOnEntityRemove, int32);
DECLARE_DELEGATE_TwoParams(FMCOnEntityData, int32, const FMCEntityMetaMap&);
DECLARE_DELEGATE_TwoParams(FMCOnEntityHeadRot, int32, float);

struct FMCSettle { int32 Raw = MIN_int32, Used = MIN_int32; double At = 0.0; }; int32 MCSettled(int32 Now, FMCSettle& S); // game thread: a value counts once it stood still for 600 ms
int32 MCRenderDistanceOption();                    // the player's, in chunks

struct FMCPacket // one that goes out: its number, then what it says. Packet(Id).Num(3).Yes(true)
{
	FMCWriter W;
	explicit FMCPacket(int32 Id) { W.WriteVarInt(Id); }
	template<typename... T> FMCPacket& Num(T... V) { (W.WriteVarInt((int32)V), ...); return *this; }
	template<typename... T> FMCPacket& Byte(T... V) { (W.WriteByte((int8)V), ...); return *this; }
	template<typename... T> FMCPacket& Yes(T... V) { (W.WriteBool(V), ...); return *this; }
	template<typename... T> FMCPacket& Real(T... V) { (W.WriteFloat((float)V), ...); return *this; }
	template<typename... T> FMCPacket& Exact(T... V) { (W.WriteDouble(V), ...); return *this; }
	FMCPacket& Place(const FVector& V) { return Exact(V.X, V.Y, V.Z); }
	FMCPacket& Block(int32 X, int32 Y, int32 Z) { W.WriteULong(FMCPacked::Block(X, Y, Z)); return *this; }
	FMCPacket& Text(const FString& S, int32 Most = MAX_int32) { W.WriteUtf(S, Most); return *this; }
	FMCPacket& Bytes(const TArray<uint8>& B) { W.WriteBytes(B); return *this; }
};

struct FMCPlacement // where to, how fast and which way; each may be counted from where one is now
{
	enum : int32 { X = 1, Y = 2, Z = 4, Yaw = 8, Pitch = 16, SpeedX = 32, SpeedY = 64, SpeedZ = 128, SpeedTurns = 256 };
	FVector Pos, Speed; float Turn = 0, Tilt = 0; int32 From = 0;
	explicit FMCPlacement(FMCReader& R) { Pos = R.ReadVec(); Speed = R.ReadVec(); Turn = R.ReadFloat(); Tilt = R.ReadFloat(); From = R.ReadInt(); }
	void Settle(const FVector& NowPos, const FVector& NowSpeed, float NowTurn, float NowTilt);
};

UCLASS()
class UMCConnection : public UObject
{
	GENERATED_BODY()

public:
	UMCConnection() { EntityStore.Registries = &Registries; }

	// ---- the line ----
	bool ConnectToServer(const FString& Host, uint16 Port, const FString& Username);
	void Disconnect(const FString& Reason);        // for the log; the page says what Leave was given
	void Leave(const FMCRichText& Why);            // and this is what the player reads
	void TickConnection();                         // every frame
	void SetupDone(); bool IsInSetup() const { return State == EMCNetState::Configuration; } bool IsInPlay() const { return State == EMCNetState::Play; }
	bool IsConnected() const { return State != EMCNetState::Disconnected; }
	const FString& GetUsername() const { return Username; }
	FGuid GetProfileId() const { return ProfileId; }
	float GetAverageSentPackets() const { return Rate.Sent; }
	float GetAverageReceivedPackets() const { return Rate.Got; }
	void ResolveCodeOfConduct(bool bAccepted, bool bRemember);

	// ---- out ----
	enum EPlayerCommand : uint8 { CMD_STOP_SLEEPING, CMD_START_SPRINTING, CMD_STOP_SPRINTING, CMD_START_RIDING_JUMP, CMD_STOP_RIDING_JUMP, CMD_OPEN_INVENTORY, CMD_START_FALL_FLYING };
	void Send(FMCPacket& P) { SendFramed(MoveTemp(P.W.Data)); }
	void Send(FMCPacket&& P) { SendFramed(MoveTemp(P.W.Data)); }
	void SendPlayPacket(uint8 Id, const TArray<uint8>& Body) { Send(FMCPacket(Id).Bytes(Body)); }
	void SendConfigPacket(uint8 Id, const TArray<uint8>& Body) { SendPlayPacket(Id, Body); }
	void SendResourcePackAction(const TArray<uint8>& PackId, int32 Action);
	void SendMovePlayerRot(float Yaw, float Pitch, bool bOnGround);
	void SendPlayerCommand(EPlayerCommand Action, int32 Data = 0); // Data: how strong a horse jumps, 0 to 100
	void SendPlayerInput(uint8 Keys);
	void SendPlayerAbilities(bool bFlying);
	void SendPlayerAction(uint8 Action, int32 X, int32 Y, int32 Z, int8 Face, int32 Sequence);
	void SendUseItemsOn(int32 X, int32 Y, int32 Z, int8 Face, uint8 Hand, float InX, float InY, float InZ, bool bInside, bool bBorder, int32 Sequence);
	void SendUseItem(uint8 Hand, int32 Sequence, float Yaw, float Pitch);
	void SendInteract(int32 Eid, uint8 Hand, double X, double Y, double Z, bool bShift);
	void SendAttack(int32 Eid);
	void SendPunch();
	void SendSetCarriedItem(int16 Slot);
	void SendContainerClick(int32 Menu, int32 StateId, int32 Slot, int8 Button, int32 Input, const TArray<TPair<int32, FMCHudState::FSlot>>& Changed, const FMCHudState::FSlot& Carried);
	void SendContainerClose(int32 Menu);
	void SendContainerButtonClick(int32 Menu, int32 Button);
	void SendContainerSlotStateChanged(int32 Slot, int32 Menu, bool bEnabled);
	void SendSetCreativeModeSlot(int16 Slot, const FMCHudState::FSlot& Stack);
	void SendRenameItem(const FString& Name);
	void SendSelectTrade(int32 Trade);
	void SendSetBeacon(int32 First, int32 Second);  // 1 + the number of the effect, 0 none
	void SendChat(const FString& Message);
	void SendChatCommand(const FString& Command, bool bUnattended = false);
	void SendEditBook(int32 Slot, const TArray<FString>& Pages, bool bSign, const FString& Title);
	void SendSignUpdate(int32 X, int32 Y, int32 Z, bool bFront, const TArray<FString>& Lines);
	void SendSeenAdvancements(const FString& Tab, bool bClosed);
	void SendPlayerLoaded();
	void SendPingRequest(int64 Time);
	void SendClientCommand(int32 What);
	void QueryEntityTag(int32 Eid, TFunction<void(const FNbtTag*)> Then);
	void QueryBlockEntityTag(int32 X, int32 Y, int32 Z, TFunction<void(const FNbtTag*)> Then);

	// ---- the own player ----
	bool bClientHorizontalCollision = false;
	void SetClientTransform(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround);
	bool TickSendPosition();                       // 20 times a second: tells the server what has changed. True: something had
	int32 BeginPredictedAction() { return ++Guess; } // a change of the world that the client makes before the server has said so
	void RetainKnownServerState(const FIntVector& P, uint32 State);
	bool IsInstabuild() const { return bInstabuild; }
	bool IsGameMaster() const { return PermLevel >= 2; }
	int32 PermLevel = 0, PortalCooldown = 0;

	UPROPERTY(BlueprintAssignable)
	FOnMCJoinedGame OnJoinedGame;
	UPROPERTY(BlueprintAssignable)
	FOnMCTeleport OnTeleport;

	FMCOnChunk OnChunkReceived, OnFarChunk;        // Far: beyond the server's distance (World/MCFarChunks.cpp)
	FMCOnChunkForgotten OnChunkForgotten;
	FMCOnLevelDropped OnLevelDropped;
	FMCOnBlockUpdated OnBlockUpdated;
	FMCOnLightUpdated OnLightUpdated;
	FMCOnEntitySpawn OnEntitySpawn;
	FMCOnEntityPosition OnEntityPosition;
	FMCOnEntityTeleport OnEntityTeleport;
	FMCOnEntityRemove OnEntityRemove;
	FMCOnEntityData OnEntityData;
	FMCOnEntityHeadRot OnEntityHeadRot;

	// ---- what the server has said ----
	FMCEntityStore EntityStore;
	FMCEntityRecord Self;                          // the own player as others see them; the place is in GMCPlayer
	TMap<FString, TArray<TPair<FString, FNbtTag>>> Registries;
	FString JoinGameSpawnDimension, ServerBrand, BugReportLink;
	int32 JoinGamePlayerId = 0, JoinGameChunkRadius = 0, JoinGameSimulationDistance = 0, JoinGameSeaLevel = 0, JoinGamePrevType = -1;
	uint8 JoinGameGameType = MCWire::Survival;
	TArray<FMCDialogButton> ServerLinks;
	TArray<FString> CustomChatCompletions;
	TArray<TPair<FString, FString>> CustomReportDetails;
	double PingRttMs = -1;
	bool HasEnabledFeature(const FString& Id) const { return EnabledFeatures.Contains(Id); }

	// The chunks of the world manager; there is no second copy. Empty before there is a world.
	struct FWorldChunks
	{
		static TMap<int64, FMCChunk>* Of;
		FMCChunk* Find(int64 Key) const { return Of ? Of->Find(Key) : nullptr; }
		bool Contains(int64 Key) const { return Of && Of->Contains(Key); }
		int32 Num() const { return Of ? Of->Num() : 0; }
		TArray<int64> Keys() const { TArray<int64> K; if (Of) Of->GetKeys(K); return K; }
	};
	FWorldChunks Chunks;
	static int64 ChunkKey(int32 X, int32 Z) { return (int64)X << 32 | (uint32)Z; }
	uint32 GetBlockStateAt(int32 X, int32 Y, int32 Z) const { const FMCChunk* C = Chunks.Find(ChunkKey(X >> 4, Z >> 4)); return C ? C->GetBlockStateId(X & 15, Y, Z & 15) : 0; } // 0, air, where nothing is loaded

private:
	friend struct FMCPlay;                         // the readers of packets, in MCPlay*.cpp

	EMCNetState State = EMCNetState::Disconnected;
	FMCTransport Transport;
	FMCSessionCrypto Crypto;
	FString Username, ServerHost;
	FGuid ProfileId;
	uint16 ServerPort = 0;
	int32 Attempt = 0;                             // counts connections, so that an answer to an old one is not taken for the new one
	bool bConnecting = false, bMovedHere = false;  // looking up and dialling happen on another thread; another server has sent the player here
	TMap<FString, TArray<uint8>> Cookies;

	TArray<uint8> InBuf;                           // what has arrived and is not read yet, from InAt on
	int32 InAt = 0, Threshold = -1;                // packets from this size on are packed
	bool bPackedIn = false, bPackedOut = false;
	TArray<uint8> Unpacked;
	double LastTick = 0, LastHeard = 0;
	struct { int32 SentNow = 0, GotNow = 0; float Sent = 0, Got = 0; double Seconds = 0, ChartSeconds = 0; int64 Bytes = 0; } Rate;

	TArray<uint8> ToldOptions, SeenOptions; double NextLook = 0; // the player's options as the server knows them and as they were at the last look
	int32 ConductHash = 0; bool bConductSeen = false, bWarnedUnsigned = false;
	TArray<FString> EnabledFeatures;
	bool bRegistriesNew = false;

	FVector ClientPos = FVector::ZeroVector; float ClientYaw = 0, ClientPitch = 0; bool bClientOnGround = true, bPlaced = false;
	struct { FVector Pos = FVector::ZeroVector; float Yaw = 0, Pitch = 0; bool bGround = true, bWall = false; int32 Quiet = 0; } Told; // what the last packets said; Quiet: ticks without a place

	int32 Guess = 0, GuessAtTeleport = -1;
	struct FGuessed { int32 At = 0; uint32 State = 0; FVector Stood = FVector::ZeroVector; }; TMap<FIntVector, FGuessed> Guesses; // blocks changed ahead of the server: what it said last about them
	bool bInstabuild = false;
	int32 LostVehicle = -1;                        // the one that carried the player and is gone: a teleport of it still moves the player

	double ChunkCost = 0.002, ChunksBegan = 0, LastChunksTaken = 0; int32 ChunkWeight = 1; // seconds that a chunk takes here: the server sends as many as fit
	int32 ViewX = 0, ViewZ = 0;
	int32 Question = -1; TFunction<void(const FNbtTag*)> OnAnswer;
	bool bAsksTicks = false; // the server tells how long its ticks take

	void SendFramed(TArray<uint8>&& Payload);
	TArray<uint8> OptionsNow() const;
	void SendOptions(uint8 Id);
	void SendChunksTaken();
	void SendPong(uint8 Id, int32 Number);

	void Reset();
	void Dialled(SOCKET S, const FString& Ip, uint16 Port, const FString& Why);
	void ReadFrames();
	void Broken(const TCHAR* What);                // the bytes make no sense: leaves and writes a report
	void Dispatch(const uint8* Data, int32 Size);
	void ReadLogin(uint8 Id, FMCReader& R);
	void ReadSetup(uint8 Id, FMCReader& R);
	void ReadPlay(uint8 Id, FMCReader& R);
	void SetOptions(uint8 Options, bool bIn, bool bOut);
	void SendKey();
	void Moved(FMCReader& R);
	void GiveCookie(FMCReader& R, uint8 Id);
	void KeepCookie(FMCReader& R);
	void ReadChannel(FMCReader& R);
	void ReadLinks(FMCReader& R);
	void ReadReportDetails(FMCReader& R);
	void ReadShaders(FMCReader& R);
	void ReadRegistry(FMCReader& R);
	void AskConduct(const FString& Text);
	void PackPush(FMCReader& R);
	void PackPop(FMCReader& R);

	void DropLevel();                              // sounds, particles, chunks and creatures of the old world go
	void ReadSpawn(FMCReader& R);
	void Place(FMCPlacement& P);
	void MoveOwnPlayer(const FVector& To);
	bool RidesOn(int32 Eid) const;
	bool Guessed(const FIntVector& P, uint32 Said); // true: the player has changed this block ahead, the answer comes later
	void EndGuesses(int32 UpTo);
	void ServerBlock(const FIntVector& P, uint32 Said);
	void TickDebug(double Now);
};
