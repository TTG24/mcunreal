#include "Sound/MCSoundManager.h"
#include "Net/MCRegistryData.h"
#include "Sound/MCSoundLoops.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCHud.h"
#include "Gui/MCTooltip.h"
#include "Net/MCConnection.h"
#include "Gui/MCWorldRepair.h" // MCRichArgs
#include "Player/MCActions.h"
#include "Player/MCHand.h"
#include "Player/MCPhysics.h"
#include "Util/MCDice.h"
#include "Entity/MCEntitySignals.h"
#include "World/MCParticles.h"
#include "World/MCBlockRegistry.h"
#include "World/MCWorldEvents.h"
#include "World/MCWorldManager.h"
#include "mcunreal.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
void MCSoundRoom_Tick(const FVector& Ear); // MCSoundRoom.cpp, ULTRA

// ------------------------------------------------------------------ mcblocksounds.bin

namespace
{
	struct FBlockSoundData
	{
		TArray<FMCBlockSounds> Sets; TArray<FMCBlockSoundState> States;
		FBlockSoundData()
		{
			TArray<uint8> B; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblocksounds.bin");
			if (!FFileHelper::LoadFileToArray(B, *Path) || B.Num() < 8 || FMemory::Memcmp(B.GetData(), "MBS1", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot read %s"), *Path); return; }
			int32 At = 4;
			auto Raw = [&](void* Out, int32 N) { if (At + N > B.Num()) { FMemory::Memzero(Out, N); At = B.Num(); return; } FMemory::Memcpy(Out, B.GetData() + At, N); At += N; };
			auto Str = [&] { uint16 N = 0; Raw(&N, 2); N = (uint16)FMath::Min<int32>(N, B.Num() - At); const FString S = FString::ConstructFromPtrSize((const UTF8CHAR*)B.GetData() + At, N); At += N; return S; };
			int32 N = 0; Raw(&N, 4);
			for (int32 i = 0; i < N && At < B.Num(); ++i) { FMCBlockSounds& S = Sets.AddDefaulted_GetRef(); Raw(&S.Volume, 4); Raw(&S.Pitch, 4); S.Break = Str(); S.Step = Str(); S.Place = Str(); S.Hit = Str(); S.Fall = Str(); }
			Raw(&N, 4);
			for (int32 i = 0; i < N && At < B.Num(); ++i) { FMCBlockSoundState& S = States.AddDefaulted_GetRef(); Raw(&S.Set, 2); Raw(&S.Flags, 1); Raw(&S.FallKind, 1); Raw(&S.FallReduction, 4); }
			UE_LOG(LogMCUnreal, Log, TEXT("SOUND: %d block sound sets, %d states"), Sets.Num(), States.Num());
		}
		static const FBlockSoundData& Get() { static const FBlockSoundData D; return D; }
	};
}

const FMCBlockSoundState& MCBlockSound_State(uint32 StateId) { static const FMCBlockSoundState None; const FBlockSoundData& D = FBlockSoundData::Get(); return D.States.IsValidIndex((int32)StateId) ? D.States[StateId] : None; }
const FMCBlockSounds& MCBlockSound_Set(uint32 StateId) { static const FMCBlockSounds None; const FBlockSoundData& D = FBlockSoundData::Get(); const uint16 S = MCBlockSound_State(StateId).Set; if (!D.Sets.IsValidIndex(S)) return None;
	static TMap<int32, FMCBlockSounds> Own; static int32 Version = -1; static bool bAny = false; // the sets that a data pack brings (BlockSoundSet.DIRECT_CODEC)
	if (Version != MCReg_Version())
	{
		static const TArray<FString> Names = [] { TArray<FString> N; FFileHelper::LoadFileToStringArray(N, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcblocksoundsets.txt"))); return N; }(); Version = MCReg_Version(); Own.Reset();
		for (int32 i = 0; i < Names.Num(); ++i) if (const FNbtTag* T = Names[i].IsEmpty() ? nullptr : MCReg_Find(TEXT("block_sound_set"), Names[i]))
		{
			const auto Snd = [T](const TCHAR* K) { FString E = MCReg_Sound(T, K); E.RemoveFromStart(TEXT("minecraft:")); return E; }; FMCBlockSounds& X = Own.Add(i); X.Volume = (float)MCReg_Num(T, TEXT("volume"), 1.0); X.Pitch = (float)MCReg_Num(T, TEXT("pitch"), 1.0);
			X.Break = Snd(TEXT("break_sound")); X.Step = Snd(TEXT("step_sound")); X.Place = Snd(TEXT("place_sound")); X.Hit = Snd(TEXT("hit_sound")); X.Fall = Snd(TEXT("fall_sound"));
		}
		bAny = Own.Num() > 0;
	}
	if (bAny) if (const FMCBlockSounds* X = Own.Find(S)) return *X; return D.Sets[S];
}

// ------------------------------------------------------------------ shared state

namespace
{
	FMCDice Rng;
	bool bSeeded = false;
	TWeakObjectPtr<UMCConnection> Conn;
	FVector Cam = FVector::ZeroVector;
	int32 Ticks = 0;
	TMap<FIntVector, FMCSoundPtr> Jukeboxes;
	struct FMCParrotParty
	{
		FIntVector Jukebox = FIntVector::ZeroValue;
		bool bHasJukebox = false, bParty = false;            // jukebox != null + partyParrot
	};
	TMap<int32, FMCParrotParty> GMCParrotParty;
	struct FPending { FIntVector A, B; int32 Until; FString Event; };
	TArray<FPending> Placements;
	float CrystalIntensity = 0.0f; int32 LastCrystal = 0;

	FVector Centre(const FIntVector& P) { return FVector(P.X + 0.5, P.Y + 0.5, P.Z + 0.5); }
	const FMCBlockState* StateOf(uint32 Id) { return GMCBlockRegistry.GetState(Id); }
	bool PropIs(const FMCBlockState& S, const TCHAR* Key, const TCHAR* Value) { const FString* V = S.Props.Find(Key); return V && *V == Value; }

	class FEntityBound : public FMCSoundInstance // EntityBoundSoundInstance
	{
	public:
		int32 Eid;
		FEntityBound(const FString& E, EMCSoundSource S, float V, float P, int64 Seed, int32 InEid) : FMCSoundInstance(E, S, V, P, Seed), Eid(InEid) { bTicking = true; Follow(); }
		bool Follow() { FVector D; bool bSilent; return MCSound_Entity(Eid, Pos, D, bSilent); }
		virtual bool CanPlay() const override { FVector P, D; bool bSilent = false; MCSound_Entity(Eid, P, D, bSilent); return !bSilent; }
		virtual void Tick() override { if (!Follow()) bStopped = true; }
	};
}

FMCDice& MCSound_Random() { if (!bSeeded) { bSeeded = true; Rng.Start((int32)FPlatformTime::Cycles()); } return Rng; }
UMCConnection* MCSound_Connection() { return Conn.Get(); }
FString MCSound_Type(const FString& T) { return T.StartsWith(TEXT("minecraft:")) ? T.Mid(10) : T; }

bool MCSound_Entity(int32 Eid, FVector& Pos, FVector& Delta, bool& bSilent)
{
	const UMCConnection* C = Conn.Get(); if (!C) return false;
	bSilent = false;
	if (Eid == C->JoinGamePlayerId) { Pos = GMCPlayer.Pos; Delta = GMCPlayer.Delta; return true; }
	const FMCEntityRecord* E = C->EntityStore.Find(Eid); if (!E) return false;
	Pos = E->GetRenderPos(); Delta = E->Delta;
	if (const FMCMetaValue* V = E->Metadata.Find(4)) bSilent = V->IntVal != 0;
	return true;
}

// ------------------------------------------------------------------ basic calls

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);
namespace MCSoundManager
{
float Rand() { return MCSound_Random().Unit(); }
float RandPitch(float Range) { const float A = Rand(), B = Rand(); return (A - B) * Range + 1.0f; }

void Play(const FString& Event, EMCSoundSource Source, const FVector& Pos, float Volume, float Pitch, bool bDistanceDelay)
{
	const FMCSoundRef S = MakeShared<FMCSoundInstance>(Event, Source, Volume, Pitch, MCSound_Random().Long());
	S->Pos = Pos;
	const double D2 = FVector::DistSquared(Cam, Pos);
	if (bDistanceDelay && D2 > 100.0) FMCSoundEngine::Get().PlayDelayed(S, (int32)(FMath::Sqrt(D2) / 40.0 * 20.0));
	else FMCSoundEngine::Get().Play(S);
}

void PlayPlayer(const FString& Event, float Volume, float Pitch) { Play(Event, EMCSoundSource::Players, GMCPlayer.Pos, Volume, Pitch); }

void PlayUi(const FString& Event, float Pitch, float Volume)
{
	const FMCSoundRef S = MakeShared<FMCSoundInstance>(Event, EMCSoundSource::Ui, Volume, Pitch, MCSound_Random().Long());
	S->bRelative = true; S->bLinear = false;
	FMCSoundEngine::Get().Play(S);
}

void PreviewVolume(const FString& Category, float Volume)
{
	static const TMap<FString, TPair<const TCHAR*, EMCSoundSource>> Samples = {
		{ TEXT("record"), { TEXT("block.note_block.guitar"), EMCSoundSource::Records } }, { TEXT("weather"), { TEXT("entity.lightning_bolt.thunder"), EMCSoundSource::Weather } },
		{ TEXT("block"), { TEXT("block.grass.place"), EMCSoundSource::Blocks } }, { TEXT("hostile"), { TEXT("entity.zombie.ambient"), EMCSoundSource::Hostile } },
		{ TEXT("neutral"), { TEXT("entity.cow.ambient"), EMCSoundSource::Neutral } }, { TEXT("player"), { TEXT("entity.generic.eat"), EMCSoundSource::Players } },
		{ TEXT("ambient"), { TEXT("ambient.cave"), EMCSoundSource::Ambient } }, { TEXT("ui"), { TEXT("ui.button.click"), EMCSoundSource::Ui } } };
	static FMCSoundPtr Active; static FString Last;
	if (Last != Category) { Last = Category; if (Active) FMCSoundEngine::Get().Stop(Active); }
	const TPair<const TCHAR*, EMCSoundSource>* E = Samples.Find(Category);
	if (!E || (Active && FMCSoundEngine::Get().IsActive(Active))) return;
	const FMCSoundRef S = MakeShared<FMCSoundInstance>(E->Key, E->Value, Volume, 1.0f, MCSound_Random().Long());
	S->bRelative = true; S->bLinear = false; Active = S;
	FMCSoundEngine::Get().Play(S);
}

void PlayOnEntity(int32 Eid, const FString& Event, EMCSoundSource Source, float Volume, float Pitch, int64 Seed)
{
	FVector P, D; bool bSilent; if (!MCSound_Entity(Eid, P, D, bSilent)) return;
	FMCSoundEngine::Get().Play(MakeShared<FEntityBound>(Event, Source, Volume, Pitch, Seed, Eid));
}

EMCSoundSource SourceOf(const FString& TypeName)
{
	static const TSet<FString> Hostile = { TEXT("blaze"), TEXT("bogged"), TEXT("breeze"), TEXT("cave_spider"), TEXT("creaking"), TEXT("creeper"), TEXT("drowned"), TEXT("elder_guardian"), TEXT("enderman"), TEXT("endermite"),
		TEXT("ender_dragon"), TEXT("evoker"), TEXT("frostbite"), TEXT("ghast"), TEXT("giant"), TEXT("guardian"), TEXT("hoglin"), TEXT("husk"), TEXT("illusioner"), TEXT("magma_cube"), TEXT("parched"), TEXT("phantom"), TEXT("piglin"),
		TEXT("piglin_brute"), TEXT("pillager"), TEXT("ravager"), TEXT("shulker"), TEXT("shulker_bullet"), TEXT("silverfish"), TEXT("skeleton"), TEXT("slime"), TEXT("spider"), TEXT("stray"), TEXT("vex"), TEXT("vindicator"), TEXT("warden"),
		TEXT("witch"), TEXT("wither"), TEXT("wither_skeleton"), TEXT("zoglin"), TEXT("zombie"), TEXT("zombie_villager"), TEXT("zombified_piglin") };
	const FString T = MCSound_Type(TypeName);
	if (Hostile.Contains(T)) return EMCSoundSource::Hostile;
	if (T == TEXT("experience_orb") || T == TEXT("item")) return EMCSoundSource::Ambient;
	if (T == TEXT("lightning_bolt")) return EMCSoundSource::Weather;
	return T == TEXT("player") ? EMCSoundSource::Players : EMCSoundSource::Neutral;
}

// ------------------------------------------------------------------ packets

void OnServerSound(const FString& Event, int32 Source, double X, double Y, double Z, float Volume, float Pitch, int64 Seed)
{
	const FMCSoundRef S = MakeShared<FMCSoundInstance>(Event, (EMCSoundSource)FMath::Clamp(Source, 0, (int32)EMCSoundSource::Num - 1), Volume, Pitch, Seed);
	S->Pos = FVector(X, Y, Z); FMCSoundEngine::Get().Play(S);
}

static void BlockSound(const FString& Event, const FIntVector& At, float V, float P) { if (!Event.IsEmpty()) Play(Event, EMCSoundSource::Blocks, Centre(At), V, P); }
void BlockBreak(const FIntVector& At, uint32 State) { const FMCBlockSounds& S = MCBlockSound_Set(State); BlockSound(S.Break, At, (S.Volume + 1.0f) / 2.0f, S.Pitch * 0.8f); }
void BlockPlace(const FIntVector& At, uint32 State) { const FMCBlockSounds& S = MCBlockSound_Set(State); BlockSound(S.Place, At, (S.Volume + 1.0f) / 2.0f, S.Pitch * 0.8f); }

void BlockHit(const FIntVector& At, uint32 State) { const FMCBlockSounds& S = MCBlockSound_Set(State); BlockSound(S.Hit, At, (S.Volume + 1.0f) / 8.0f, S.Pitch * 0.5f); }
void PlayInHead(const FString& Event, float V, float P) { const FMCSoundRef S = MakeShared<FMCSoundInstance>(Event, EMCSoundSource::Ambient, V, P, MCSound_Random().Long()); S->bRelative = true; S->bLinear = false; FMCSoundEngine::Get().Play(S); }
void PlayFromAfar(const FString& Event, EMCSoundSource Source, const FVector& From, float V) { Play(Event, Source, Cam + (From - Cam).GetSafeNormal() * 2.0, V, 1.0f); } // two blocks away, in its direction

static void Party(const FIntVector& At, bool bDance) // parrots within three blocks of the jukebox dance, or stop
{
	UMCConnection* C = Conn.Get(); if (!C) return; const FBox3d Near(FVector(At) - 3.0, FVector(At) + 4.0);
	for (const auto& E : C->EntityStore.Entities) if (MCSound_Type(E.Value.TypeName) == TEXT("parrot"))
	{
		const FVector2f Size = FMCGameplayData::Get().EntitySize(E.Value.TypeName); const FVector Half(Size.X / 2, 0, Size.X / 2); if (!Near.Intersect(FBox3d(E.Value.Pos - Half, E.Value.Pos + Half + FVector(0, Size.Y, 0)))) continue;
		FMCParrotParty& P = GMCParrotParty.FindOrAdd(E.Key); P.Jukebox = At; P.bHasJukebox = true; P.bParty = bDance;
	}
}
static void Silence(const FIntVector& At) { FMCSoundPtr S; if (Jukeboxes.RemoveAndCopyValue(At, S)) FMCSoundEngine::Get().Stop(S); }
void EndJukebox(const FIntVector& At) { Silence(At); Party(At, false); }
void StartJukebox(const FIntVector& At, int32 SongId)
{
	const FString Song = MCEntity_RegistryName(TEXT("minecraft:jukebox_song"), SongId).Replace(TEXT("minecraft:"), TEXT("")); if (Song.IsEmpty()) return; const FNbtTag* Data = MCReg_At(TEXT("jukebox_song"), SongId);
	FString Event = MCReg_Sound(Data, TEXT("sound_event")); if (Event.IsEmpty()) Event = TEXT("music_disc.") + Song; Silence(At);
	const FMCSoundRef S = MakeShared<FMCSoundInstance>(Event, EMCSoundSource::Records, 4.0f, 1.0f, MCSound_Random().Long()); S->Pos = Centre(At); Jukeboxes.Add(At, S); FMCSoundEngine::Get().Play(S);
	GMCHud.Titles.SetActionBar(MCRichArgs(TEXT("record.nowPlaying"), { Data ? MCReg_Text(Data, TEXT("description")) : MCPlainText(MCLang(*(TEXT("jukebox_song.minecraft.") + Song))) }), true); Party(At, true);
}
void OnLevelEvent(int32 Type, int32 Data, int32 X, int32 Y, int32 Z, bool bGlobal, uint32 StateAtPos) { const FIntVector At(X, Y, Z); if (bGlobal) MCWorldEvents::HappenEverywhere(Type, At); else MCWorldEvents::Happen(Type, At, Data, StateAtPos); }

void OnBlockUpdate(int32 X, int32 Y, int32 Z, uint32 OldState, uint32 NewState)
{
	if (OldState == NewState || Placements.Num() == 0) return;
	const FIntVector At(X, Y, Z);
	const int32 I = Placements.IndexOfByPredicate([&](const FPending& P) { return P.A == At || P.B == At; }); if (I == INDEX_NONE) return;
	const FString Event = Placements[I].Event; Placements.RemoveAt(I); if (NewState == 0) return;
	if (Event.IsEmpty()) BlockPlace(At, NewState);
	else { const FMCBlockSounds& S = MCBlockSound_Set(NewState); BlockSound(Event, At, (S.Volume + 1.0f) / 2.0f, S.Pitch * 0.8f); } // SolidBucketItem
}

void ExpectPlacement(const FIntVector& Clicked, int32 Face, const FString& Event)
{
	static const FIntVector Dirs[] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
	Placements.Add({ Clicked, Clicked + Dirs[FMath::Clamp(Face, 0, 5)], Ticks + 40, Event });
}

void OnEntityAdded(const FMCEntityRecord& E) { MCSoundLoops::EntityAdded(E); }

void OnEntityEvent(UMCConnection& C, int32 Eid, uint8 Event) { Conn = &C; MCEntitySignals::Happen(C, Eid, Event); }

void OnOwnHurt(const FString& DamageType)
{
	static const TSet<FString> Burning = { TEXT("campfire"), TEXT("fireball"), TEXT("hot_floor"), TEXT("in_fire"), TEXT("lava"), TEXT("on_fire"), TEXT("sulfur_cube_hot"), TEXT("unattributed_fireball") };
	const FString T = MCSound_Type(DamageType);
	if (const FNbtTag* D = MCReg_Find(TEXT("damage_type"), DamageType))
	{
		const FString E = MCReg_Str(D, TEXT("effects")); PlayPlayer(E == TEXT("burning") ? TEXT("entity.player.hurt_on_fire") : E == TEXT("drowning") ? TEXT("entity.player.hurt_drown") : E == TEXT("freezing") ? TEXT("entity.player.hurt_freeze") : E == TEXT("poking") ? TEXT("entity.player.hurt_sweet_berry_bush") : TEXT("entity.player.hurt"), 1.0f, RandPitch()); return;
	}
	PlayPlayer(Burning.Contains(T) ? TEXT("entity.player.hurt_on_fire") : T == TEXT("drown") ? TEXT("entity.player.hurt_drown") : T == TEXT("freeze") ? TEXT("entity.player.hurt_freeze")
		: T == TEXT("sweet_berry_bush") ? TEXT("entity.player.hurt_sweet_berry_bush") : TEXT("entity.player.hurt"), 1.0f, RandPitch());
}

void OnTakeItem(const FMCEntityRecord* Item, bool bCollectorSilent) // handleTakeItemEntity
{
	if (!Item || bCollectorSilent) return;
	if (const FMCMetaValue* V = Item->Metadata.Find(4)) if (V->IntVal != 0) return;
	const float A = Rand(), B = Rand();
	if (Item->TypeName.EndsWith(TEXT("experience_orb"))) Play(TEXT("entity.experience_orb.pickup"), EMCSoundSource::Players, Item->GetRenderPos(), 0.1f, (A - B) * 0.35f + 0.9f);
	else Play(TEXT("entity.item.pickup"), EMCSoundSource::Players, Item->GetRenderPos(), 0.2f, (A - B) * 1.4f + 2.0f);
}

void OnGameEvent(int32 Type, float Param) // handleGameEvent
{
	const FVector& P = GMCPlayer.Pos;
	if (Type == 6) Play(TEXT("entity.arrow.hit_player"), EMCSoundSource::Players, FVector(P.X, P.Y + GMCPlayer.CamEye, P.Z), 0.18f, 0.45f);
	else if (Type == 9) Play(TEXT("entity.puffer_fish.sting"), EMCSoundSource::Neutral, P);
	else if (Type == 10 && FMath::FloorToInt32(Param + 0.5f) == 1) Play(TEXT("entity.elder_guardian.curse"), EMCSoundSource::Hostile, P);
}

// ------------------------------------------------------------------ predicted block use

static FString WoodSet(const FString& Block) // BlockSetType / WoodType -> prefix of its sound events
{
	if (Block.StartsWith(TEXT("cherry"))) return TEXT("cherry_wood");
	if (Block.StartsWith(TEXT("crimson")) || Block.StartsWith(TEXT("warped"))) return TEXT("nether_wood");
	if (Block.StartsWith(TEXT("bamboo"))) return TEXT("bamboo_wood");
	if (Block.Contains(TEXT("copper"))) return TEXT("copper");
	return TEXT("wooden");
}

bool BlockUse(const FIntVector& At, uint32 State)
{
	const FMCBlockState* S = StateOf(State); if (!S) return false;
	const FString& N = S->Name;
	if (N.EndsWith(TEXT("_door")) || N.EndsWith(TEXT("_trapdoor")) || N.EndsWith(TEXT("_fence_gate")))
	{
		if (N.StartsWith(TEXT("iron_"))) return false;
		const TCHAR* Do = PropIs(*S, TEXT("open"), TEXT("true")) ? TEXT("close") : TEXT("open");
		FString Set = WoodSet(N); const bool bGate = N.EndsWith(TEXT("_fence_gate"));
		const FString Event = bGate ? (Set == TEXT("wooden") ? FString(TEXT("block.fence_gate.")) : TEXT("block.") + Set + TEXT("_fence_gate.")) : TEXT("block.") + Set + (N.EndsWith(TEXT("_trapdoor")) ? TEXT("_trapdoor.") : TEXT("_door."));
		Play(Event + Do, EMCSoundSource::Blocks, Centre(At), 1.0f, Rand() * 0.1f + 0.9f); return true;
	}
	if (N.EndsWith(TEXT("_button")))
	{
		if (PropIs(*S, TEXT("powered"), TEXT("true"))) return false;
		const FString Set = N == TEXT("stone_button") || N == TEXT("polished_blackstone_button") ? FString(TEXT("stone")) : WoodSet(N);
		Play(TEXT("block.") + Set + TEXT("_button.click_on"), EMCSoundSource::Blocks, Centre(At)); return true;
	}
	if (N == TEXT("comparator")) { Play(TEXT("block.comparator.click"), EMCSoundSource::Blocks, Centre(At), 0.3f, PropIs(*S, TEXT("mode"), TEXT("subtract")) ? 0.5f : 0.55f); return true; }
	if (N == TEXT("candle") || N.EndsWith(TEXT("_candle")) || N == TEXT("candle_cake") || N.EndsWith(TEXT("_candle_cake")))
	{
		if (PropIs(*S, TEXT("lit"), TEXT("true"))) { Play(TEXT("block.candle.extinguish"), EMCSoundSource::Blocks, Centre(At), 1.0f, 1.0f); return true; }
		return false;
	}
	return false; // a lever is heard through the server, also by the player who pulled it
}

// ------------------------------------------------------------------ time

static void TickOwnPlayer(UMCConnection& C)
{
	FMCPlayerPhysics& P = GMCPlayer;
	auto StateAt = [&](const FIntVector& B) { return C.GetBlockStateAt(B.X, B.Y, B.Z); };
	auto Step = [&](const FMCBlockSounds& S, float V, float Pitch) { if (!S.Step.IsEmpty()) PlayPlayer(S.Step, S.Volume * V, S.Pitch * Pitch); };
	auto Swim = [&](float Speed, float Factor) { PlayPlayer(TEXT("entity.player.swim"), FMath::Min(1.0f, Speed * Factor), RandPitch(0.4f)); };
	for (const FMCPlayerPhysics::FStepSound& E : P.StepSounds)
	{
		if (E.bSwim) { Swim(E.SwimSpeed, 0.35f); continue; }
		const uint32 On = StateAt(E.At);
		if (P.bInWater) { Swim(E.SwimSpeed, 0.35f); Step(MCBlockSound_Set(On), 0.05f, 0.8f); }
		else
		{
			const uint32 Above = StateAt(E.At + FIntVector(0, 1, 0)); const uint8 F = MCBlockSound_State(Above).Flags;
			if (F & 2) { Step(MCBlockSound_Set(Above), 0.15f, 1.0f); Step(MCBlockSound_Set(On), 0.05f, 0.8f); }
			else Step(MCBlockSound_Set((F & 1) ? Above : On), 0.15f, 1.0f);
		}
		if ((MCBlockSound_State(On).Flags & 4) && Ticks >= LastCrystal + 20) // playAmethystStepSound
		{
			CrystalIntensity = FMath::Min(1.0f, CrystalIntensity * FMath::Pow(0.997f, (float)(Ticks - LastCrystal)) + 0.07f);
			PlayPlayer(TEXT("block.amethyst_block.chime"), 0.1f + CrystalIntensity * 1.2f, 0.5f + CrystalIntensity * Rand() * 1.2f); LastCrystal = Ticks;
		}
	}
	P.StepSounds.Reset();
	if (P.SplashSpeed >= 0.0f)
	{
		const float V = FMath::Min(1.0f, P.SplashSpeed * 0.2f);
		PlayPlayer(V < 0.25f ? TEXT("entity.player.splash") : TEXT("entity.player.splash.high_speed"), V, RandPitch(0.4f)); P.SplashSpeed = -1.0f;
	}
	if (P.LandedFall > 0.0 && !P.bSpectator)
	{
		const uint32 On = StateAt(P.LandedOn); const FMCBlockSoundState& S = MCBlockSound_State(On);
		auto Damage = [&](double Dist, double Mod)
		{
			if (P.bMayFly) return false;
			const int32 Dmg = FMath::FloorToInt32((Dist + 1.0e-6 - P.AttrSafeFall) * Mod * P.AttrFallDamageMult); if (Dmg <= 0) return false;
			PlayPlayer(Dmg > 4 ? TEXT("entity.player.big_fall") : TEXT("entity.player.small_fall"));
			const uint32 Under = StateAt(FIntVector(FMath::FloorToInt32(P.Pos.X), FMath::FloorToInt32(P.Pos.Y - (double)0.2f), FMath::FloorToInt32(P.Pos.Z)));
			if (Under != 0) { const FMCBlockSounds& B = MCBlockSound_Set(Under); if (!B.Fall.IsEmpty()) PlayPlayer(B.Fall, B.Volume * 0.5f, B.Pitch * 0.75f); }
			return true;
		};
		const double D = P.LandedFall;
		switch (S.FallKind)
		{
		case 1: Damage(D, 0.2); break;
		case 2: PlayPlayer(TEXT("block.honey_block.slide")); if (Damage(D, 0.2)) { const FMCBlockSounds& B = MCBlockSound_Set(On); if (!B.Fall.IsEmpty()) PlayPlayer(B.Fall, B.Volume * 0.5f, B.Pitch * 0.75f); } break;
		case 3: break;
		case 4: Damage(D + 2.5, 2.0); break;
		case 5: if (D >= 4.0 && !P.bMayFly) PlayPlayer(D < 7.0 ? TEXT("entity.player.small_fall") : TEXT("entity.player.big_fall")); break;
		default: Damage(D * (1.0 - S.FallReduction), 1.0); break;
		}
	}
	P.LandedFall = 0.0;
}

void Tick(UMCConnection* C, bool bInPlay)
{
	++Ticks; Conn = bInPlay ? C : nullptr;
	Placements.RemoveAll([](const FPending& P) { return Ticks > P.Until; });
	if (bInPlay && C)
		for (auto It = GMCParrotParty.CreateIterator(); It; ++It)
		{
			FMCEntityRecord* R = C->EntityStore.Find(It.Key());
			if (!R) { It.RemoveCurrent(); continue; } // entity removed
			if (It.Value().bHasJukebox)
			{
				const FIntVector& J = It.Value().Jukebox;
				const FMCBlockState* S = StateOf(C->GetBlockStateAt(J.X, J.Y, J.Z));
				if (FVector::DistSquared(Centre(J), R->Pos) >= 3.46 * 3.46 || !S || S->Name != TEXT("jukebox"))
				{
					It.Value().bParty = false; It.Value().bHasJukebox = false;
				}
			}
			if (!It.Value().bParty) It.RemoveCurrent();
		}
	UMCWorldManager* WM = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (bInPlay && C && GMCPlayer.bValid) { TickOwnPlayer(*C); MCBlockAmbience::Tick(*C, WM, MCSound_Random()); }
	MCSoundLoops::Tick(C, WM, bInPlay && C);
	FMCSoundEngine::Get().Tick();
}

void Frame(const FVector& Camera, float Yaw, float Pitch) // ListenerTransform from the camera
{
	Cam = Camera;
	const double Y = FMath::DegreesToRadians((double)Yaw), X = FMath::DegreesToRadians((double)Pitch);
	const FVector Fwd(-FMath::Sin(Y) * FMath::Cos(X), -FMath::Sin(X), FMath::Cos(Y) * FMath::Cos(X)), Up(-FMath::Sin(Y) * FMath::Sin(X), FMath::Cos(X), FMath::Cos(Y) * FMath::Sin(X));
	FMCSoundEngine::Get().SetListener(Camera, Fwd, Up); MCSoundRoom_Tick(Camera);
}

void StopAll()
{
	Jukeboxes.Reset(); Placements.Reset(); GMCParrotParty.Reset(); Conn = nullptr;
	MCSoundLoops::Reset(); FMCSoundEngine::Get().StopAll();
}
}

bool MCParrot_IsParty(int32 Eid) { const FMCParrotParty* P = GMCParrotParty.Find(Eid); return P && P->bParty; }
