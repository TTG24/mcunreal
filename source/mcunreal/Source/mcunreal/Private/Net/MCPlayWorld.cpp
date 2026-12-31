#include "Net/MCPlay.h"
#include "Gui/MCHud.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCDeathScreen.h"
#include "MCMem.h"
#include "MCUnreal.h"
#include "Render/MCGameTestMarkers.h"
#include "Net/MCServerPacks.h"
#include "Player/MCActions.h"
#include "Player/MCPhysics.h"
#include "Sound/MCSoundManager.h"
#include "World/MCAmbientParticles.h"
#include "World/MCBlockFx.h"
#include "World/MCEnvironment.h"
#include "World/MCMapStore.h"
#include "World/MCParticles.h"
#include "World/MCSpecialBlocks.h"
#include "World/MCWorldManager.h"
#include "World/Motes/MCMote.h"

using C = UMCConnection;
using R = FMCReader;
extern bool GMCDoLimitedCrafting;

namespace
{
FString SoundName(const UMCConnection& Conn, FMCReader& In) // a number of the registry, or 0 and the sound itself
{
	const int32 Id = In.ReadVarInt(); if (Id == 0) { FString Name = In.ReadUtf(); if (In.ReadBool()) In.Skip(4); return Name; }
	const auto* All = Conn.Registries.Find(TEXT("minecraft:sound_event")); return All && All->IsValidIndex(Id - 1) ? (*All)[Id - 1].Key : FString(MCBlockFx::SoundName(Id - 1));
}
FIntPoint ColumnOf(FMCReader& In) { const uint64 P = In.ReadULong(); return FIntPoint((int32)(uint32)P, (int32)(P >> 32)); }
}

// ---- blocks: what the server says, and what the player has done ahead of it ----

void UMCConnection::ServerBlock(const FIntVector& P, uint32 Said)
{
	const uint32 Was = GetBlockStateAt(P.X, P.Y, P.Z); OnBlockUpdated.ExecuteIfBound(P.X, P.Y, P.Z, Said); // first the world: what follows reads the new state
	if (!MCBlockFx::IsMovingPiston(Was)) MCSoundManager::OnBlockUpdate(P.X, P.Y, P.Z, Was, Said); // a block that a piston sets down makes no sound of its own
	MCBlockFx::StateChanged(P.X, P.Y, P.Z, Said);
}
void UMCConnection::RetainKnownServerState(const FIntVector& P, uint32 Known) { FGuessed& G = Guesses.FindOrAdd(P, { 0, Known, GMCPlayer.Pos }); G.At = Guess; }
bool UMCConnection::Guessed(const FIntVector& P, uint32 Said) { FGuessed* G = Guesses.Find(P); if (G) G->State = Said; return G != nullptr; }
void UMCConnection::EndGuesses(int32 UpTo)
{
	for (auto It = Guesses.CreateIterator(); It; ++It)
	{
		if (It->Value.At > UpTo) continue; const FIntVector P = It->Key; const FGuessed G = It->Value; It.RemoveCurrent(); const uint32 Here = GetBlockStateAt(P.X, P.Y, P.Z); if (Here == G.State) continue;
		UE_LOG(LogMCUnreal, Log, TEXT("PREDICTION: (%d,%d,%d) was guessed as %u, the server says %u"), P.X, P.Y, P.Z, Here, G.State); ServerBlock(P, G.State);
		if (GuessAtTeleport >= UpTo || !MCAct_CollidesWithState(G.State, P, GMCPlayer.Bounds())) continue; // the player stands in a block that never went away: back to where they began
		constexpr double Edge = 3e7; GMCPlayer.Pos = GMCPlayer.PrevPos = FVector(FMath::Clamp(G.Stood.X, -Edge, Edge), G.Stood.Y, FMath::Clamp(G.Stood.Z, -Edge, Edge));
	}
}

void UMCConnection::DropLevel()
{
	MCSoundManager::StopAll(); MCParticles::Clear(); MCAmbientParticles::Clear(); MCGameTestMarkers::Clear(); FMCEnvironment::Get().SetRain(0); FMCEnvironment::Get().SetThunder(0);
	Guesses.Reset(); LostVehicle = -1; Question = -1; OnAnswer = nullptr; OnLevelDropped.ExecuteIfBound();
	for (const int64 Key : Chunks.Keys()) { const int32 X = (int32)(Key >> 32), Z = (int32)Key; OnChunkForgotten.ExecuteIfBound(X, Z); MCSpecial::ForgetChunk(X, Z); }
	TArray<int32> All; EntityStore.Entities.GetKeys(All); for (const int32 Eid : All) { EntityStore.Remove(Eid); OnEntityRemove.ExecuteIfBound(Eid); }
}

void UMCConnection::SendChunksTaken() { LastChunksTaken = FPlatformTime::Seconds(); Send(FMCPacket(MCWire::Out::ChunksTaken).Real(0.007 / ChunkCost)); } // chunks a tick: as many as fit into 7 ms

// ---- the readers ----

static void NewLight(C& Conn, R& In)
{
	const int32 X = In.ReadVarInt(), Z = In.ReadVarInt(); const FMCChunk* Chunk = Conn.Chunks.Find(C::ChunkKey(X, Z)); TArray<FMCSectionLight> Sky, Block; MCChunk_ReadLight(In, Chunk ? Chunk->Sections.Num() : 24, Sky, Block); Conn.OnLightUpdated.ExecuteIfBound(X, Z, Sky, Block);
}

static void NewBiomes(C& Conn, R& In)
{
	for (int32 N = In.ReadCount(9); N > 0; --N)
	{
		const FIntPoint At = ColumnOf(In); R Sections = In.Part(In.ReadVarInt()); FMCChunk* Chunk = Conn.Chunks.Find(C::ChunkKey(At.X, At.Y)); if (!Chunk) continue;
		for (FMCSection& B : Chunk->Biomes) { if (Sections.Eof()) break; B = MCChunk_ReadSection(Sections, true); }
		Conn.OnChunkReceived.ExecuteIfBound(FMCChunk(*Chunk)); // built anew, the colours of grass and water have changed
	}
}

static void Explosion(C& Conn, R& In) // the middle, how far, how many blocks; a cloud, a sound and flying bits, if any
{
	const FVector At = In.ReadVec(); const float Far = In.ReadFloat(); const int32 Blocks = In.ReadInt(); FMCMoteSpec Cloud; const bool bCloud = In.ReadBool(); if (bCloud && !MCParticles::Read(In, Cloud, Conn)) return;
	if (In.ReadBool()) { const FString Name = SoundName(Conn, In); const float Up = MCSoundManager::Rand(), Down = MCSoundManager::Rand(); MCSoundManager::Play(Name, EMCSoundSource::Blocks, At, 4, 0.7f + (Up - Down) * 0.14f); }
	if (bCloud) MCParticles::Add(Cloud, At, FVector(1, 0, 0));
	TArray<FMCExplosionParticle> Bits; for (int32 N = In.ReadCount(4); N > 0; --N) { FMCExplosionParticle& B = Bits.AddDefaulted_GetRef(); if (!MCParticles::Read(In, B.Particle, Conn)) return; B.Scaling = In.ReadFloat(); B.Speed = In.ReadFloat(); B.Weight = In.ReadVarInt(); }
	MCParticles::Explosion(At, Far, Blocks, Bits);
}

static void WorldTime(C& Conn, R& In) // how old the world is, then its clocks: which, how far, how fast
{
	FMCEnvironment& Env = FMCEnvironment::Get(); Env.SetTimeFromServer(In.ReadLong()); const auto* Names = Conn.Registries.Find(TEXT("minecraft:world_clock"));
	for (int32 N = In.ReadCount(10); N > 0; --N)
	{
		const int32 Id = In.ReadVarInt(); const int64 Ticks = In.ReadVarLong(); const float Part = In.ReadFloat(), Speed = In.ReadFloat();
		Env.SetClock(Names && Names->IsValidIndex(Id) ? (*Names)[Id].Key : FString(Id ? TEXT("minecraft:the_end") : TEXT("minecraft:overworld")), Ticks, Part, Speed);
	}
}

void FMCPlay::World(FMCRead* On)
{
	using namespace MCWire;
	static const auto Now = [] { return FMCEnvironment::Get().GetGameTime(); };

	On[In::Chunk] = [](C& Conn, R& In)
	{
		FMCChunk Chunk = MCChunk_Read(In, FMCEnvironment::Get().MinY() >> 4);
		// A server that sends far chunks: those beyond its own distance are kept apart. One that was on its way when the distance was made smaller belongs to nobody: as a normal chunk it would never be forgotten again.
		if (MCFarSender() && !MCTrackedChunk(Chunk.ChunkX - Conn.ViewX, Chunk.ChunkZ - Conn.ViewZ, Conn.JoinGameChunkRadius)) { if (MCFarDistance()) Conn.OnFarChunk.ExecuteIfBound(MoveTemp(Chunk)); }
		else Conn.OnChunkReceived.ExecuteIfBound(MoveTemp(Chunk));
	};
	On[In::Light] = NewLight; On[In::ChunkBiomes] = NewBiomes;
	On[In::ChunkForget] = [](C& Conn, R& In) { const FIntPoint At = ColumnOf(In); Conn.OnChunkForgotten.ExecuteIfBound(At.X, At.Y); MCSpecial::ForgetChunk(At.X, At.Y); MCBlockFx::ForgetChunk(At.X, At.Y); };
	On[In::ChunksBegin] = [](C& Conn, R&) { Conn.ChunksBegan = FPlatformTime::Seconds(); };
	On[In::ChunksDone] = [](C& Conn, R& In)
	{
		if (const int32 N = In.ReadVarInt(); N > 0) // a running mean over up to 50 batches; one slow batch does not throw it far
		{
			const double Each = FMath::Clamp((FPlatformTime::Seconds() - Conn.ChunksBegan) / N, Conn.ChunkCost / 3, Conn.ChunkCost * 3); Conn.ChunkCost += (Each - Conn.ChunkCost) / (Conn.ChunkWeight + 1); Conn.ChunkWeight = FMath::Min(Conn.ChunkWeight + 1, 49);
		}
		Conn.SendChunksTaken();
	};
	On[In::ViewCenter] = [](C& Conn, R& In) { Conn.ViewX = In.ReadVarInt(); Conn.ViewZ = In.ReadVarInt(); };
	On[In::ViewDistance] = [](C& Conn, R& In) { Conn.JoinGameChunkRadius = In.ReadVarInt(); };
	On[In::TickDistance] = [](C& Conn, R& In) { Conn.JoinGameSimulationDistance = In.ReadVarInt(); };

	On[In::BlockNew] = [](C& Conn, R& In) { const FIntVector At = In.ReadBlock(); const uint32 State = (uint32)In.ReadVarInt(); if (!Conn.Guessed(At, State)) Conn.ServerBlock(At, State); };
	On[In::BlocksNew] = [](C& Conn, R& In) // several in one section: its place in 22, 22 and 20 bits, then the state and x, z, y in four bits each
	{
		const int64 Where = In.ReadLong(); const FIntVector Low((int32)(Where >> 42) * 16, (int32)(Where << 44 >> 44) * 16, (int32)(Where << 22 >> 42) * 16); const int32 Count = In.ReadCount();
		for (int32 N = Count; N > 0; --N) { const uint64 V = (uint64)In.ReadVarLong(); const FIntVector At = Low + FIntVector(V >> 8 & 15, V & 15, V >> 4 & 15); if (!Conn.Guessed(At, (uint32)(V >> 12))) Conn.ServerBlock(At, (uint32)(V >> 12)); }
		UE_LOG(LogMCNoise, Log, TEXT("SECTION_BLOCKS_UPDATE from (%d,%d,%d) count=%d"), Low.X, Low.Y, Low.Z, Count);
	};
	On[In::BlockAnswer] = [](C& Conn, R& In) { Conn.EndGuesses(In.ReadVarInt()); };
	On[In::BlockPassing] = [](C&, R& In) { const FIntVector At = In.ReadBlock(); MCBlockFx::AddTransient(At.X, At.Y, At.Z, (uint32)In.ReadVarInt()); };
	On[In::BlockCracks] = [](C&, R& In) { const int32 Eid = In.ReadVarInt(); const FIntVector At = In.ReadBlock(); UMCWorldManager::RecordBlockDestruction(Eid, At.X, At.Y, At.Z, In.ReadUByte()); };
	On[In::BlockData] = [](C&, R& In) { const FIntVector At = In.ReadBlock(); In.ReadVarInt(); FNbtTag Data; FMCNbt_ReadTag(In, Data); MCSpecial::SetData(At.X, At.Y, At.Z, MoveTemp(Data)); };
	On[In::BlockAct] = [](C& Conn, R& In)
	{
		const FIntVector At = In.ReadBlock(); const uint8 What = In.ReadUByte(), How = In.ReadUByte(); In.ReadVarInt(); MCAmbientParticles::BlockEvent(At.X, At.Y, At.Z);
		if (!MCBlockFx::BlockEvent(Conn, At.X, At.Y, At.Z, What, How)) MCSpecial::BlockEvent(At.X, At.Y, At.Z, What, How);
	};
	On[In::TagAnswer] = [](C& Conn, R& In)
	{
		const int32 To = In.ReadVarInt(); FNbtTag Data; FMCNbt_ReadTag(In, Data); if (To != Conn.Question || !Conn.OnAnswer) return;
		const TFunction<void(const FNbtTag*)> Then = MoveTemp(Conn.OnAnswer); Conn.OnAnswer = nullptr; Then(Data.Type == ENbtType::End ? nullptr : &Data);
	};

	On[In::WorldEvent] = [](C& Conn, R& In) { const int32 What = In.ReadInt(); const FIntVector At = In.ReadBlock(); const int32 Value = In.ReadInt(); const bool bEverywhere = In.ReadBool(); MCSoundManager::OnLevelEvent(What, Value, At.X, At.Y, At.Z, bEverywhere, Conn.GetBlockStateAt(At.X, At.Y, At.Z)); };
	On[In::Sound] = [](C& Conn, R& In)
	{
		const FString Name = SoundName(Conn, In); const int32 Source = In.ReadVarInt(); FVector At; for (int32 I = 0; I < 3; ++I) At[I] = In.ReadInt() / 8.0; // in eighths of a block
		const float Volume = In.ReadFloat(), Pitch = In.ReadFloat(); MCSoundManager::OnServerSound(Name, Source, At.X, At.Y, At.Z, Volume, Pitch, In.ReadLong());
	};
	On[In::SoundEntity] = [](C& Conn, R& In)
	{
		const FString Name = SoundName(Conn, In); const int32 Source = In.ReadVarInt(), Eid = In.ReadVarInt(); const float Volume = In.ReadFloat(), Pitch = In.ReadFloat();
		MCSoundManager::PlayOnEntity(Eid, Name, (EMCSoundSource)FMath::Clamp(Source, 0, (int32)EMCSoundSource::Num - 1), Volume, Pitch, In.ReadLong());
	};
	On[In::SoundStop] = [](C&, R& In) { const uint8 Says = In.ReadUByte(); const int32 Source = Says & 1 ? In.ReadVarInt() : -1; FMCSoundEngine::Get().StopBy(Says & 2 ? In.ReadUtf() : FString(), Source); };
	On[In::Particles] = [](C& Conn, R& In) { MCParticles::Packet(In, Conn); };
	On[In::Explosion] = Explosion; On[In::Time] = WorldTime;
	On[In::TickRate] = [](C&, R& In) { GMCPace.TickRate = FMath::Max(In.ReadFloat(), 1.0f); GMCPace.bFrozen = In.ReadBool(); };
	On[In::TickSteps] = [](C&, R& In) { GMCPace.StepsLeft = In.ReadVarInt(); };
	On[In::Map] = [](C&, R& In) { MCMap_Read(In); };

	for (const int32 K : { In::DebugBlock, In::DebugChunk, In::DebugEvent, In::DebugEntity }) On[K] = [](C&, R& In) { In.Skip(In.Remaining()); }; // nobody asked for them
	On[In::TestMark] = [](C&, R& In) { const FIntVector At = In.ReadBlock(); MCGameTestMarkers::Show(At, In.ReadBlock()); };
}
