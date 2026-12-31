#include "Net/MCPlay.h"
#include "Entity/MCEyeHeight.h"
#include "Gui/MCChat.h"
#include "Gui/MCDeathScreen.h"
#include "Gui/MCDebugCharts.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCMenuRules.h"
#include "Gui/MCRichText.h"
#include "Gui/MCScreen.h"
#include "Gui/MCServerDebug.h"
#include "Gui/MCTooltip.h"
#include "Gui/MCWorldMenu.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Net/MCCommandTree.h"
#include "Net/MCGameRulePackets.h"
#include "Net/MCRecipeBook.h"
#include "Net/MCRecipeSync.h"
#include "Net/MCRegistryData.h"
#include "Net/MCServerPacks.h"
#include "Net/MCSignedChat.h"
#include "Net/MCTagStore.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Render/MCEnter.h"
#include "Render/MCPostEffects.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCAmbientParticles.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCParticles.h"

using C = UMCConnection;
using R = FMCReader;
extern bool GMCLevelLoadClientLoaded;
bool GMCDoLimitedCrafting = false;

static FMCRichText Words(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }

// ---- the names of what the server numbers ----

static TMap<FString, TArray<FString>> RegistryNames;
int32 MCEntity_RegistryNum(const TCHAR* Registry) { const TArray<FString>* All = RegistryNames.Find(Registry); return All ? All->Num() : 0; }
FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id)
{
	if (Id < -1) return MCReg_DirectName(Registry, Id); const TArray<FString>* All = RegistryNames.Find(Registry); return All && All->IsValidIndex(Id) ? (*All)[Id] : FString(); // below -1: written in place, not from a registry
}

// ---- where the player is ----

void UMCConnection::Place(FMCPlacement& P)
{
	if (GMCPlayer.bValid) { ClientPos = GMCPlayer.Pos; ClientYaw = GMCPlayer.YRot; ClientPitch = GMCPlayer.XRot; }
	P.Settle(ClientPos, GMCPlayer.Delta, ClientYaw, ClientPitch); GMCPlayer.Place(P.Pos, P.Speed); ClientPos = P.Pos; GMCPlayer.YRot = ClientYaw = P.Turn; GMCPlayer.XRot = ClientPitch = P.Tilt;
}
void UMCConnection::MoveOwnPlayer(const FVector& To) { GMCPlayer.Pos = ClientPos = To; OnTeleport.Broadcast(To.X, To.Y, To.Z, GMCPlayer.YRot, GMCPlayer.XRot); }
void UMCConnection::SetClientTransform(double X, double Y, double Z, float Yaw, float Pitch, bool bOnGround) { ClientPos = FVector(X, Y, Z); ClientYaw = Yaw; ClientPitch = Pitch; bClientOnGround = bOnGround; bPlaced = true; }

bool UMCConnection::TickSendPosition()
{
	if (!bPlaced || !IsInPlay()) return false;
	const auto Over = [this](bool bSaid) { Send(FMCPacket(MCWire::Out::TickEnd)); return bSaid; }; // every tick, also without anything to say
	if (GMCPlayer.CameraEntityId && GMCPlayer.CameraEntityId != JoinGamePlayerId) return Over(false);

	constexpr double Notices = 2e-4; constexpr int32 AtLeastEvery = 20;
	const bool bGoes = ++Told.Quiet >= AtLeastEvery || FVector::DistSquared(ClientPos, Told.Pos) > Notices * Notices, bTurns = ClientYaw != Told.Yaw || ClientPitch != Told.Pitch, bWall = bClientHorizontalCollision;
	if (!bGoes && !bTurns && bClientOnGround == Told.bGround && bWall == Told.bWall) return Over(false);

	FMCPacket P(bGoes ? bTurns ? MCWire::Out::MoveBoth : MCWire::Out::MovePlace : bTurns ? MCWire::Out::MoveTurn : MCWire::Out::MoveGround);
	if (bGoes) { P.Place(ClientPos); Told.Pos = ClientPos; Told.Quiet = 0; } if (bTurns) { P.Real(ClientYaw, ClientPitch); Told.Yaw = ClientYaw; Told.Pitch = ClientPitch; }
	Send(P.Byte((bClientOnGround ? 1 : 0) + (bWall ? 2 : 0))); Told.bGround = bClientOnGround; Told.bWall = bWall; return Over(true);
}

// ---- into a world ----

void UMCConnection::ReadSpawn(FMCReader& In) // the same for joining and for coming back
{
	FMCEnvironment& Env = FMCEnvironment::Get();
	if (bRegistriesNew)
	{
		bRegistriesNew = false; Env.SyncRegistries(Registries); MCReg_Sync(Registries); RegistryNames.Reset();
		for (const auto& Reg : Registries) { TArray<FString>& Names = RegistryNames.Add(Reg.Key); Names.Reserve(Reg.Value.Num()); for (const auto& E : Reg.Value) Names.Add(E.Key); }
	}
	if (const TArray<FString>* Biomes = RegistryNames.Find(TEXT("minecraft:worldgen/biome"))) MCBiomeColors_Build(*Biomes);
	const FString Type = MCEntity_RegistryName(TEXT("minecraft:dimension_type"), In.ReadVarInt()); JoinGameSpawnDimension = In.ReadUtf(); Env.SetDimensionType(Type.IsEmpty() ? FString(TEXT("minecraft:overworld")) : Type, JoinGameSpawnDimension);
	JoinGameGameType = (uint8)In.ReadVarInt(); JoinGamePrevType = In.ReadVarInt() - 1; Env.bFlatWorld = In.ReadBool(); GMCPlayer.bSpectator = JoinGameGameType == MCWire::Spectator; bInstabuild = JoinGameGameType == MCWire::Creative; // what else they may do follows in its own packet
	GMCHand.Dim = JoinGameSpawnDimension; GMCHand.Recovery = {}; if (In.ReadBool()) { GMCHand.Recovery.bSet = true; GMCHand.Recovery.Dim = In.ReadUtf(); GMCHand.Recovery.Pos = In.ReadBlock(); } // where they died last
	PortalCooldown = In.ReadVarInt(); JoinGameSeaLevel = In.ReadVarInt();
	UE_LOG(LogMCNoise, Log, TEXT("SPAWNINFO %s mode %d before %d flat %d death %s %s sea %d, %d bytes left"), *JoinGameSpawnDimension, JoinGameGameType, JoinGamePrevType, Env.bFlatWorld, *GMCHand.Recovery.Dim, *GMCHand.Recovery.Pos.ToString(), JoinGameSeaLevel, In.Remaining());
}

static void LookAhead() { GMCPlayer.Pose = EMCPose::Standing; GMCPlayer.YRot = -180; GMCPlayer.XRot = 0; GMCPlayer.Delta = FVector::ZeroVector; GMCPlayer.bLookFromServer = true; }

void FMCPlay::Player(FMCRead* On)
{
	using namespace MCWire;
	On[In::Join] = [](C& Conn, R& In)
	{
		Conn.DropLevel(); Conn.bAsksTicks = false; MCPostEffects::SetActive({}); Conn.Self = FMCEntityRecord(); LookAhead(); GMCHud.Reset(false);
		Conn.JoinGamePlayerId = In.ReadInt(); const bool bHardcore = In.ReadBool(); const int32 Worlds = In.ReadCount(); for (int32 N = Worlds; N > 0; --N) In.SkipUtf(); const int32 Most = In.ReadVarInt();
		Conn.JoinGameChunkRadius = In.ReadVarInt(); Conn.JoinGameSimulationDistance = In.ReadVarInt(); const bool bShortF3 = In.ReadBool(); GMCShowDeathScreen = In.ReadBool(); GMCDoLimitedCrafting = In.ReadBool();
		Conn.ReadSpawn(In); const bool bOnline = In.ReadBool(), bSigned = In.ReadBool();
		GMCHud.bHardcore = GMCDeathHardcore = bHardcore; GMCHud.bReducedDebug = bShortF3; GMCHud.bOnline = bOnline; GMCSignedChat.Login(Conn, bOnline, bSigned); GMCServerDebug.Reset();

		UE_LOG(LogMCUnreal, Log, TEXT("=== JOIN GAME ===")); UE_LOG(LogMCUnreal, Log, TEXT("playerId=%d hardcore=%d levels=%d maxPlayers=%d"), Conn.JoinGamePlayerId, bHardcore, Worlds, Most);
		UE_LOG(LogMCUnreal, Log, TEXT("chunkRadius=%d simDistance=%d reducedDebug=%d deathScreen=%d limitedCrafting=%d"), Conn.JoinGameChunkRadius, Conn.JoinGameSimulationDistance, bShortF3, GMCShowDeathScreen, GMCDoLimitedCrafting);
		UE_LOG(LogMCUnreal, Log, TEXT("dimension=%s gameType=%d seaLevel=%d online=%d secureChat=%d"), *Conn.JoinGameSpawnDimension, Conn.JoinGameGameType, Conn.JoinGameSeaLevel, bOnline, bSigned);

		if (!GMCSignedChat.bEnforced && !Conn.bWarnedUnsigned && GMCServerList.ContainsByPredicate([&Conn](const FMCServerEntry& E) { return E.Port == Conn.ServerPort && E.Host == Conn.ServerHost; }))
		{
			Conn.bWarnedUnsigned = true; GMCHud.Toasts.AddSystemToast(MCToastId::UnsecureServerWarning, Words(TEXT("multiplayer.unsecureserver.toast.title")), Words(TEXT("multiplayer.unsecureserver.toast")), 10000);
		}
		Conn.OnJoinedGame.Broadcast(FString::Printf(TEXT("Joined %s as %s (gamemode %d)"), *Conn.JoinGameSpawnDimension, *Conn.Username, Conn.JoinGameGameType)); GMCLevelLoadClientLoaded = false; Conn.SendChunksTaken();
		if (GMCMenuGameRulesApplied.Num()) { FMCWriter W; MCGameRules_Write(W, GMCMenuGameRulesApplied); GMCMenuGameRulesApplied.Reset(); Conn.SendPlayPacket(Out::RulesSet, W.Data); }
		GMCGameScreens.OpenLevelLoad(MCLoadingOther); MCEnter_Loading(0, false, FString(), Conn.JoinGameSpawnDimension);
	};

	static const struct { int32 Id; double FMCPlayerPhysics::* Value; double Fresh; } Traits[] = // the attributes that the client reckons with
	{
		{ 0, &FMCPlayerPhysics::AttrAirDragModifier, 1 }, { 5, &FMCPlayerPhysics::AttrAttackSpeed, 4 }, { 7, &FMCPlayerPhysics::AttrBlockBreakSpeed, 1 }, { 8, &FMCPlayerPhysics::AttrBlockRange, 4.5 }, { 13, &FMCPlayerPhysics::AttrEntityRange, 3 }, { 14, &FMCPlayerPhysics::AttrFallDamageMult, 1 },
		{ 17, &FMCPlayerPhysics::AttrFrictionModifier, 1 }, { 18, &FMCPlayerPhysics::AttrGravity, 0.08 }, { 19, &FMCPlayerPhysics::AttrJumpStrength, 0.42 }, { 24, &FMCPlayerPhysics::AttrMiningEfficiency, 0 }, { 25, &FMCPlayerPhysics::AttrMovementEfficiency, 0 },
		{ 26, &FMCPlayerPhysics::AttrMovementSpeed, 0.1 }, { 29, &FMCPlayerPhysics::AttrSafeFall, 3 }, { 31, &FMCPlayerPhysics::AttrSneakingSpeed, 0.3 }, { 33, &FMCPlayerPhysics::AttrStepHeight, 0.6 }, { 34, &FMCPlayerPhysics::AttrSubmergedMining, 0.2 }, { 37, &FMCPlayerPhysics::AttrWaterEfficiency, 0 },
	};
	enum { Armor = 1, MostAbsorption = 22, MostHealth = 23 };

	On[In::Respawn] = [](C& Conn, R& In) // after death, or through a portal
	{
		enum { KeepsTraits = 1, KeepsWay = 2 }; ++GMCRespawnPackets; const FString From = Conn.JoinGameSpawnDimension; const bool bDied = GMCDeathOpen || GMCPlayer.bDead;
		Conn.ReadSpawn(In); const uint8 Keeps = In.ReadUByte(); const FString& To = Conn.JoinGameSpawnDimension; const bool bElsewhere = From != To; MCPostEffects::SetActive({});
		if (bElsewhere) { UE_LOG(LogMCUnreal, Log, TEXT("DIMENSION %s -> %s: dropping %d chunks"), *From, *To, Conn.Chunks.Num()); Conn.DropLevel(); MCSoundLoops::StopPlaying(); }
		if (GMCScr.Kind != MC_SCR_CLOSED && GMCScr.Kind != MC_SCR_INVENTORY) MCScreen_Close(true, &Conn);
		const auto Touches = [&](const TCHAR* World) { return From.Contains(World) || To.Contains(World); }; GMCLevelLoadClientLoaded = false; GMCGameScreens.OpenLevelLoad(bDied ? MCLoadingOther : Touches(TEXT("the_nether")) ? MCLoadingNetherPortal : Touches(TEXT("the_end")) ? MCLoadingEndPortal : MCLoadingOther);

		const float Portal = GMCHud.Portal, PortalO = GMCHud.PortalO, Yaw = GMCPlayer.YRot, Pitch = GMCPlayer.XRot; const FVector Speed = GMCPlayer.Delta;
		GMCHud.Reset(true); GMCGameScreens.Close(); GMCHud.Portal = Portal; GMCHud.PortalO = PortalO; Conn.Self = FMCEntityRecord(); // a portal shows no page between the worlds, the user wants it so
		if (Keeps & KeepsWay) { GMCPlayer.YRot = Yaw; GMCPlayer.XRot = Pitch; GMCPlayer.Delta = Speed; } else LookAhead();
		if (!(Keeps & KeepsTraits)) { for (const auto& T : Traits) GMCPlayer.*T.Value = T.Fresh; GMCPlayer.AttrScale = 1; }
		if (GMCDeathOpen) { GMCDeathOpen = false; GMCDeathCause.Reset(); GMCDeathScore = 0; MCHudResetState(); }
		GMCPlayer.bValid = false; // stands still until the server says where
	};
	On[In::SetupAgain] = [](C& Conn, R&) // back to the setup, as when a network changes the server behind the same line
	{
		GMCHud.Chat.ShowAll(); Conn.DropLevel(); Conn.bAsksTicks = false; Conn.Self = FMCEntityRecord(); GMCHud.Reset(true); GMCHud.bKeepChat = true; Conn.bConductSeen = false;
		FMCDisconnectScreen& Page = GMCGameScreens.Disconnect; Page.Title = Words(TEXT("connect.reconfiguring")); Page.Reason.Reset(); Page.ReconfigSince = FPlatformTime::Seconds() * 1000; Page.bBackToServerList = GMCServerPacks.ServerKey != MCOwnWorldKey(); GMCGameScreens.bDisconnected = true;
		Conn.Send(FMCPacket(Out::SetupTaken)); Conn.State = EMCNetState::Configuration; UE_LOG(LogMCUnreal, Log, TEXT("START_CONFIGURATION: the server sets everything up once more"));
	};

	// ---- where the player is and what they may do ----
	On[In::SelfPlace] = [](C& Conn, R& In)
	{
		const int32 Id = In.ReadVarInt(); FMCPlacement P(In); if (!GMCPlayer.bPassenger) Conn.Place(P); Conn.bPlaced = true; Conn.GuessAtTeleport = Conn.Guess; const FVector& At = GMCPlayer.Pos; const float Yaw = GMCPlayer.YRot, Pitch = GMCPlayer.XRot;
		Conn.Send(FMCPacket(Out::PlaceTaken).Num(Id).Place(At).Real(Yaw, Pitch)); Conn.OnTeleport.Broadcast(At.X, At.Y, At.Z, Yaw, Pitch);
		UE_LOG(LogMCUnreal, Log, TEXT("Teleport #%d -> (%.1f, %.1f, %.1f) yaw=%.1f pitch=%.1f relatives=0x%X"), Id, At.X, At.Y, At.Z, Yaw, Pitch, P.From);
	};
	On[In::SelfTurn] = [](C& Conn, R& In)
	{
		const float Yaw = In.ReadFloat(); const bool bMore = In.ReadBool(); const float Pitch = In.ReadFloat(); const bool bTilts = In.ReadBool(); GMCPlayer.YRot = Yaw + (bMore ? GMCPlayer.YRot : 0); GMCPlayer.XRot = FMath::Clamp(Pitch + (bTilts ? GMCPlayer.XRot : 0), -90.0f, 90.0f); GMCPlayer.bLookFromServer = true;
		Conn.Send(FMCPacket(Out::MoveTurn).Real(GMCPlayer.YRot, GMCPlayer.XRot).Byte(0));
	};
	On[In::LookAt] = [](C& Conn, R& In) // from the feet or the eyes to a place, or to the feet or the eyes of somebody
	{
		const bool bFromEyes = In.ReadVarInt() == 1; FVector To = In.ReadVec();
		if (In.ReadBool()) { const int32 Eid = In.ReadVarInt(); const bool bEyes = In.ReadVarInt() == 1; if (IsOwn(Conn, Eid)) To = GMCPlayer.Pos + FVector(0, bEyes ? GMCPlayer.EyeHeight() : 0, 0); else if (const FMCEntityRecord* E = Conn.EntityStore.Find(Eid)) To = E->GetRenderPos() + FVector(0, bEyes ? MCEntity_TypeEyeHeight(E->TypeName) : 0, 0); }
		const FVector Way = To - GMCPlayer.Pos - FVector(0, bFromEyes ? GMCPlayer.EyeHeight() : 0, 0);
		GMCPlayer.YRot = (float)FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(Way.Z, Way.X)) - 90); GMCPlayer.XRot = -(float)FMath::RadiansToDegrees(FMath::Atan2(Way.Y, FMath::Sqrt(Way.X * Way.X + Way.Z * Way.Z))); GMCPlayer.bLookFromServer = true;
	};
	On[In::Abilities] = [](C& Conn, R& In) { const uint8 May = In.ReadUByte(); GMCPlayer.bFlying = May & 2; GMCPlayer.bMayFly = May & 4; Conn.bInstabuild = May & 8; GMCPlayer.AbilityFlySpeed = In.ReadFloat(); In.Skip(4); };
	On[In::Attributes] = [](C& Conn, R& In)
	{
		const int32 Eid = In.ReadVarInt(); const bool bMe = IsOwn(Conn, Eid); FMCEntityRecord* E = Who(Conn, Eid);
		for (int32 N = In.ReadCount(10); N > 0; --N)
		{
			const int32 Id = In.ReadVarInt(); double Sum = In.ReadDouble(), Share = 1, Times = 1; // what is added, then what is added as a share of that, then what multiplies all
			for (int32 M = In.ReadCount(10); M > 0; --M)
			{
				const FString Name = In.ReadUtf(); const double By = In.ReadDouble(); const int32 How = In.ReadVarInt(); if (bMe && Name == TEXT("minecraft:sprinting")) continue; // the client knows itself whether it sprints
				if (How == 0) Sum += By; else if (How == 1) Share += By; else Times *= 1 + By;
			}
			const double V = Sum * Share * Times; if (E) E->Attr.Add(Id, V); if (!bMe) { if (Id == MostHealth) GMCHud.MaxHealthOf.Add(Eid, (float)V); continue; }
			if (Id == Armor) GMCHud.Armor = FMath::FloorToInt32(V); else if (Id == MostAbsorption) GMCHud.MaxAbsorption = (float)V; else if (Id == MostHealth) GMCHud.MaxHealth = (float)V;
			for (const auto& T : Traits) if (T.Id == Id) GMCPlayer.*T.Value = V;
		}
	};
	On[In::SpawnPoint] = [](C&, R& In) { GMCHand.Spawn.bSet = true; GMCHand.Spawn.Dim = In.ReadUtf(); GMCHand.Spawn.Pos = In.ReadBlock(); In.Skip(8); };

	// ---- how the player is ----
	On[In::Health] = [](C&, R& In) { GMCHud.SetHealth(In.ReadFloat()); GMCHudState.Food = In.ReadVarInt(); GMCHudState.Saturation = In.ReadFloat(); GMCHudState.bHealthEverArrived = true; };
	On[In::Experience] = [](C&, R& In) { const float Full = In.ReadFloat(); GMCHud.SetXp(GMCHudState.XpProgress, Full); GMCHudState.XpProgress = Full; GMCHudState.XpLevel = In.ReadVarInt(); In.ReadVarInt(); };
	On[In::HeldSlot] = [](C&, R& In) { if (const int32 Slot = In.ReadVarInt(); Slot >= 0 && Slot < 9) { GMCHudState.SelectedSlot = Slot; GMCHudState.bSlotEverArrived = true; } };
	static const auto Eyes = [](int32 Effect, int32 Ticks) { FMCEnvironment::FVisionEffects& V = FMCEnvironment::Get().Effects; switch (Effect) { case 11: V.FireResistance = Ticks; break; case 14: V.Blindness = Ticks; break; case 15: V.NightVision = Ticks; break; case 32: V.Darkness = Ticks; break; } }; // these change what one sees
	On[In::Effect] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(), Id = In.ReadVarInt(), Strength = In.ReadVarInt(), Ticks = In.ReadVarInt(); const uint8 Shown = In.ReadUByte(); if (IsOwn(Conn, Eid)) { MCLang_ApplyEffect(Id, Strength, Ticks, Shown); Eyes(Id, Ticks); } };
	On[In::EffectEnd] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(), Id = In.ReadVarInt(); if (IsOwn(Conn, Eid)) { MCLang_RemoveEffect(Id); Eyes(Id, 0); } };
	On[In::Killed] = [](C& Conn, R& In) { const int32 Eid = In.ReadVarInt(); FNbtTag Why; if (FMCNbt_ReadTag(In, Why) && IsOwn(Conn, Eid)) GMCDeathCause = MCHud_Text(Why); };
	On[In::GameEvent] = [](C& Conn, R& In)
	{
		enum { NoSpawn, RainBegins, RainEnds, Mode, Won, Demo, ArrowHit, Rain, Thunder, Puffer, Guardian, RespawnAtOnce, FewRecipes, ChunksCome };
		const int32 What = In.ReadUByte(); const float V = In.ReadFloat(); FMCEnvironment& Env = FMCEnvironment::Get(); const auto Say = [](const TCHAR* Key) { GMCHud.Chat.Add(Words(Key), FMCChat::System); };
		switch (What)
		{
		case NoSpawn: Say(TEXT("block.minecraft.spawn.not_valid")); break;
		case RainBegins: Env.SetRain(0); break; case RainEnds: Env.SetRain(1); break; // the other way round than it reads: the strength follows in packets of its own
		case Rain: Env.SetRain(V); break; case Thunder: Env.SetThunder(V); break;
		case Mode: Conn.JoinGameGameType = (uint8)FMath::RoundToInt(V); GMCPlayer.bSpectator = Conn.JoinGameGameType == Spectator; Conn.bInstabuild = Conn.JoinGameGameType == Creative; break;
		case Won: GMCGameScreens.OpenWin(); break;
		case Demo: { static const TCHAR* const Hints[] = { TEXT("demo.help.movement"), TEXT("demo.help.jump"), TEXT("demo.help.inventory"), TEXT("demo.day.6") }; const int32 N = (int32)V; if (N == 0) GMCGameScreens.OpenDemoIntro(); else if (N > 100 && N <= 104) Say(Hints[N - 101]); break; }
		case Guardian: MCParticles::Add(TEXT("elder_guardian"), Conn.ClientPos); break;
		case RespawnAtOnce: GMCShowDeathScreen = V == 0; break;
		case FewRecipes: GMCDoLimitedCrafting = V == 1; break;
		case ChunksCome: GMCGameScreens.LevelLoadPacketsReceived(); break;
		}
		MCSoundManager::OnGameEvent(What, V);
	};
	On[In::Statistics] = [](C&, R& In) { GMCGameScreens.Stats.Stats.Read(In); if (GMCGameScreens.Kind == FMCGameScreens::EKind::Stats) GMCGameScreens.Stats.StatsUpdated(); };
	On[In::Difficulty] = [](C&, R& In) { GMCGameScreens.WorldDifficulty = In.ReadVarInt(); GMCGameScreens.WorldDifficultyLocked = In.ReadBool(); };

	// ---- the line, and what the server wants shown ----
	On[In::Alive] = [](C& Conn, R& In) { FMCPacket P(Out::Alive); P.W.WriteLong(In.ReadLong()); Conn.Send(P); };
	On[In::Ping] = [](C& Conn, R& In) { Conn.SendPong(Out::Pong, In.ReadInt()); };
	On[In::Pong] = [](C& Conn, R& In) { Conn.PingRttMs = (double)((int64)(FPlatformTime::Seconds() * 1000) - In.ReadLong()); };
	On[In::Leave] = [](C& Conn, R& In) { FNbtTag Why; FMCNbt_ReadTag(In, Why); In.Skip(In.Remaining()); Conn.Leave(MCHud_Text(Why)); };
	On[In::Transfer] = [](C& Conn, R& In) { Conn.Moved(In); }; On[In::CookieAsk] = [](C& Conn, R& In) { Conn.GiveCookie(In, Out::Cookie); }; On[In::CookieKeep] = [](C& Conn, R& In) { Conn.KeepCookie(In); }; On[In::Channel] = [](C& Conn, R& In) { Conn.ReadChannel(In); };
	On[In::PackAdd] = [](C& Conn, R& In) { Conn.PackPush(In); }; On[In::PackRemove] = [](C& Conn, R& In) { Conn.PackPop(In); }; On[In::Shaders] = [](C& Conn, R& In) { Conn.ReadShaders(In); };
	On[In::Links] = [](C& Conn, R& In) { Conn.ReadLinks(In); }; On[In::ReportDetails] = [](C& Conn, R& In) { Conn.ReadReportDetails(In); };
	On[In::Dialog] = [](C& Conn, R& In) { FMCDialogData D; if (FMCDialogData::FromServer(In, &Conn.Registries, D, true)) GMCGameScreens.ShowDialog(MoveTemp(D)); }; On[In::DialogClose] = [](C&, R&) { GMCGameScreens.ClearDialog(); };
	On[In::RuleValues] = [](C&, R& In) { TMap<FString, FString> V; if (MCGameRules_Read(In, V)) GMCGameScreens.GameRulesValues(V); };
	On[In::DiskFull] = [](C&, R&) { GMCHud.Toasts.AddSystemToast(MCToastId::LowDiskSpace, Words(TEXT("chunk.toast.lowDiskSpace")), Words(TEXT("chunk.toast.lowDiskSpace.description")), 10000); };
	On[In::ServerData] = [](C&, R& In) { In.Skip(In.Remaining()); }; // name and picture for the server list, which asks for them itself
	On[In::Commands] = [](C&, R& In) { GMCCommandTree.Read(In); }; On[In::Tags] = [](C&, R& In) { GMCTags.Read(In); };
	On[In::ChatWords] = [](C& Conn, R& In) // words that the chat suggests. 0: more, 1: fewer, 2: only these
	{
		const int32 How = In.ReadVarInt(); TArray<FString> New; for (int32 N = In.ReadCount(); N > 0; --N) New.Add(In.ReadUtf()); TArray<FString>& All = Conn.CustomChatCompletions;
		if (How == 1) { const TSet<FString> Gone(New); All.RemoveAll([&Gone](const FString& S) { return Gone.Contains(S); }); } else { if (How == 2) All.Reset(); TSet<FString> Has(All); for (FString& S : New) { bool bKnown; Has.Add(S, &bKnown); if (!bKnown) All.Add(MoveTemp(S)); } }
		if (GMCChatOpen && !GMCHud.Chat.Box.Value.StartsWith(TEXT("/"))) GMCHud.Chat.Help.Look();
	};
	On[In::DebugTimes] = [](C&, R& In) { int64 Ns[4] = {}; const int32 N = In.ReadCount(8); for (int32 I = 0; I < N; ++I) { const int64 V = In.ReadLong(); if (I < 4) Ns[I] = V; } if (In.ReadVarInt() == 0) GMCChartTickTime.LogSample(Ns); };
	On[In::TestWords] = [](C&, R& In) { FNbtTag Said; if (!FMCNbt_ReadTag(In, Said)) return; FIntVector Size; const bool bSize = In.ReadBool(); if (bSize) for (int32 I = 0; I < 3; ++I) Size[I] = In.ReadVarInt(); if (GMCGameScreens.Kind == FMCGameScreens::EKind::BlockForm) GMCGameScreens.Form->Told(MCHud_Text(Said), bSize ? &Size : nullptr); };
	On[In::Recipes] = [](C&, R& In) { MCMenu_ReadPropertySets(In); FMCRecipeSync::Read(In); }; // the first takes a copy of the reader: what the slots of furnace, brewing stand and smithing table take
	On[In::RecipesAdd] = [](C& Conn, R& In) { FMCRecipeBook::ReadAdd(In, &Conn.Registries); }; On[In::RecipesRemove] = [](C&, R& In) { FMCRecipeBook::ReadRemove(In); }; On[In::RecipesSettings] = [](C&, R& In) { FMCRecipeBook::ReadSettings(In); };
	On[In::RecipeGhost] = [](C& Conn, R& In) { FMCRecipeBook::ReadGhost(In, &Conn.Registries); if (MCScreen_HasBook(GMCScr.Kind)) GMCScr.Book.ShowGhost(); };
}

// ---- the table ----

void UMCConnection::ReadPlay(uint8 Id, FMCReader& In)
{ MC_MEM("Net");
	static FMCRead On[MCWire::In::Count] = {}; if (!On[MCWire::In::Join]) { FMCPlay::World(On); FMCPlay::Creatures(On); FMCPlay::Player(On); FMCPlay::Menus(On); }
	if (Id == MCWire::In::Suggestions && GMCGameScreens.Kind == FMCGameScreens::EKind::BlockForm) { GMCGameScreens.Form->Answer(In); return; } // for the line of a command block, not for the chat
	if (Id >= MCWire::In::Count || Id == MCWire::In::Bundle) return; // Bundle stands before and after packets that belong into one tick; here they are read in one frame anyway
	if (On[Id]) On[Id](*this, In); else if (!GMCHud.Packet(*this, Id, In)) In.Skip(In.Remaining());
}
