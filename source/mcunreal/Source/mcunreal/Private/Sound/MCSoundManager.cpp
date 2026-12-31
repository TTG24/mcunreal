#include "Sound/MCSoundManager.h"
#include "Net/MCMods.h"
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
			TArray<uint8> B; const FString Path = MCMods_Table(TEXT("mcblocksounds.bin"));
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
	static TMap<int32, FMCBlockSounds> Own; static int32 Version = -1; static bool bAny = false; // the sets that a data pack brings
	if (Version != MCReg_Version())
	{
		static const TArray<FString> Names = [] { TArray<FString> N; FFileHelper::LoadFileToStringArray(N, *(MCMods_Table(TEXT("mcblocksoundsets.txt")))); return N; }(); Version = MCReg_Version(); Own.Reset();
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
	struct FPlaced { FIntVector At, Beside; int32 Until; FString Event; }; // a block the player has just put somewhere
	TWeakObjectPtr<UMCConnection> Conn; FVector Ear(0); int32 Ticks = 0; TMap<FIntVector, FMCSoundPtr> Jukeboxes; TMap<int32, FIntVector> Dancers; /* parrots, and the jukebox each hears */ TArray<FPlaced> Placements;

	FVector Centre(const FIntVector& P) { return FVector(P) + FVector(0.5); } const FMCBlockState* StateOf(uint32 Id) { return GMCBlockRegistry.GetState(Id); } bool Is(const FMCBlockState& S, const TCHAR* Key, const TCHAR* Value) { const FString* V = S.Props.Find(Key); return V && *V == Value; }

	class FEntityBound : public FMCSoundInstance
	{
	public:
		int32 Eid;
		FEntityBound(const FString& E, EMCSoundSource S, float V, float P, int64 Seed, int32 InEid) : FMCSoundInstance(E, S, V, P, Seed), Eid(InEid) { bTicking = true; Follow(); }
		bool Follow() { FVector D; bool bSilent; return MCSound_Entity(Eid, Pos, D, bSilent); }
		virtual bool CanPlay() const override { FVector P, D; bool bSilent = false; MCSound_Entity(Eid, P, D, bSilent); return !bSilent; }
		virtual void Tick() override { if (!Follow()) bStopped = true; }
	};
}

FMCDice& MCSound_Random() { static FMCDice D((int32)FPlatformTime::Cycles()); return D; }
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
	const double D2 = FVector::DistSquared(Ear, Pos);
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

void PreviewVolume(const FString& Category, float Volume) // while a slider is moved one hears something of that kind
{
	struct FKind { const TCHAR *Name, *Event; EMCSoundSource Source; }; using S = EMCSoundSource; static const FKind Kinds[] = { { TEXT("record"), TEXT("block.note_block.guitar"), S::Records }, { TEXT("weather"), TEXT("entity.lightning_bolt.thunder"), S::Weather }, { TEXT("block"), TEXT("block.grass.place"), S::Blocks }, { TEXT("hostile"), TEXT("entity.zombie.ambient"), S::Hostile }, { TEXT("neutral"), TEXT("entity.cow.ambient"), S::Neutral }, { TEXT("player"), TEXT("entity.generic.eat"), S::Players }, { TEXT("ambient"), TEXT("ambient.cave"), S::Ambient }, { TEXT("ui"), TEXT("ui.button.click"), S::Ui } };
	static FMCSoundPtr Now; static FString Of; FMCSoundEngine& Engine = FMCSoundEngine::Get(); if (Of != Category) { Of = Category; Engine.Stop(Now); Now = nullptr; } const FKind* K = nullptr; for (const FKind& X : Kinds) if (Category == X.Name) K = &X; if (!K || Engine.IsActive(Now)) return;
	const FMCSoundRef New = MakeShared<FMCSoundInstance>(K->Event, K->Source, Volume, 1.0f, MCSound_Random().Long()); New->bRelative = true; New->bLinear = false; Now = New; Engine.Play(New);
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
void PlayFromAfar(const FString& Event, EMCSoundSource Source, const FVector& From, float V) { Play(Event, Source, Ear + (From - Ear).GetSafeNormal() * 2, V, 1.0f); } // two blocks away, in its direction

static void Party(const FIntVector& At, bool bDance) // parrots within three blocks of the jukebox dance, or stop
{
	UMCConnection* C = Conn.Get(); if (!C) return; const FBox3d Near(FVector(At) - 3.0, FVector(At) + 4.0);
	for (const auto& E : C->EntityStore.Entities) if (MCSound_Type(E.Value.TypeName) == TEXT("parrot"))
	{
		const FVector2f Size = FMCGameplayData::Get().EntitySize(E.Value.TypeName); const FVector Half(Size.X / 2, 0, Size.X / 2); if (!Near.Intersect(FBox3d(E.Value.Pos - Half, E.Value.Pos + Half + FVector(0, Size.Y, 0)))) continue;
		if (bDance) Dancers.Add(E.Key, At); else Dancers.Remove(E.Key);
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
	const int32 I = Placements.IndexOfByPredicate([&](const FPlaced& P) { return P.At == At || P.Beside == At; }); if (I == INDEX_NONE) return;
	const FString Event = Placements[I].Event; Placements.RemoveAt(I); if (NewState == 0) return;
	if (Event.IsEmpty()) BlockPlace(At, NewState);
	else { const FMCBlockSounds& S = MCBlockSound_Set(NewState); BlockSound(Event, At, (S.Volume + 1.0f) / 2.0f, S.Pitch * 0.8f); }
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
	static const TSet<FString> Hot = { TEXT("campfire"), TEXT("fireball"), TEXT("hot_floor"), TEXT("in_fire"), TEXT("lava"), TEXT("on_fire"), TEXT("sulfur_cube_hot"), TEXT("unattributed_fireball") }; const FNbtTag* Data = MCReg_Find(TEXT("damage_type"), DamageType); const FString Type = MCSound_Type(DamageType); FString How = Data ? MCReg_Str(Data, TEXT("effects")) : Hot.Contains(Type) ? TEXT("burning") : Type == TEXT("drown") ? TEXT("drowning") : Type == TEXT("freeze") ? TEXT("freezing") : Type == TEXT("sweet_berry_bush") ? TEXT("poking") : TEXT("");
	static const TMap<FString, const TCHAR*> Ends = { { TEXT("burning"), TEXT("_on_fire") }, { TEXT("drowning"), TEXT("_drown") }, { TEXT("freezing"), TEXT("_freeze") }, { TEXT("poking"), TEXT("_sweet_berry_bush") } }; const TCHAR* const* End = Ends.Find(How); PlayPlayer(FString(TEXT("entity.player.hurt")) + (End ? *End : TEXT("")), 1, RandPitch());
}

void OnTakeItem(const FMCEntityRecord* Item, bool bCollectorSilent)
{
	if (!Item || bCollectorSilent) return;
	if (const FMCMetaValue* V = Item->Metadata.Find(4)) if (V->IntVal != 0) return;
	const float A = Rand(), B = Rand();
	if (Item->TypeName.EndsWith(TEXT("experience_orb"))) Play(TEXT("entity.experience_orb.pickup"), EMCSoundSource::Players, Item->GetRenderPos(), 0.1f, (A - B) * 0.35f + 0.9f);
	else Play(TEXT("entity.item.pickup"), EMCSoundSource::Players, Item->GetRenderPos(), 0.2f, (A - B) * 1.4f + 2.0f);
}

void OnGameEvent(int32 Type, float Param)
{
	const FVector& P = GMCPlayer.Pos;
	if (Type == 6) Play(TEXT("entity.arrow.hit_player"), EMCSoundSource::Players, FVector(P.X, P.Y + GMCPlayer.CamEye, P.Z), 0.18f, 0.45f);
	else if (Type == 9) Play(TEXT("entity.puffer_fish.sting"), EMCSoundSource::Neutral, P);
	else if (Type == 10 && FMath::FloorToInt32(Param + 0.5f) == 1) Play(TEXT("entity.elder_guardian.curse"), EMCSoundSource::Hostile, P);
}

// ------------------------------------------------------------------ predicted block use

static FString WoodSet(const FString& Block)
{
	if (Block.StartsWith(TEXT("cherry"))) return TEXT("cherry_wood");
	if (Block.StartsWith(TEXT("crimson")) || Block.StartsWith(TEXT("warped"))) return TEXT("nether_wood");
	if (Block.StartsWith(TEXT("bamboo"))) return TEXT("bamboo_wood");
	if (Block.Contains(TEXT("copper"))) return TEXT("copper");
	return TEXT("wooden");
}

bool BlockUse(const FIntVector& At, uint32 State) // levers and most others are heard through the server, by the player too
{
	const FMCBlockState* S = StateOf(State); if (!S) return false; const FString& N = S->Name; const auto Say = [&](const FString& Event, float Volume = 1, float Pitch = 1) { Play(TEXT("block.") + Event, EMCSoundSource::Blocks, Centre(At), Volume, Pitch); return true; }; const FString Yes = TEXT("true"); if (N == TEXT("comparator")) return Say(TEXT("comparator.click"), 0.3f, Is(*S, TEXT("mode"), TEXT("subtract")) ? 0.5f : 0.55f);
	if (N.EndsWith(TEXT("candle")) || N.EndsWith(TEXT("candle_cake"))) return Is(*S, TEXT("lit"), *Yes) && Say(TEXT("candle.extinguish")); if (N.EndsWith(TEXT("_button"))) return !Is(*S, TEXT("powered"), *Yes) && Say((N.Contains(TEXT("stone_")) ? FString(TEXT("stone")) : WoodSet(N)) + TEXT("_button.click_on"));
	for (const TCHAR* Kind : { TEXT("_trapdoor"), TEXT("_door"), TEXT("_fence_gate") }) if (N.EndsWith(Kind) && !N.StartsWith(TEXT("iron_"))) { const FString Set = WoodSet(N); return Say((Set == TEXT("wooden") && Kind[1] == 'f' ? FString(TEXT("fence_gate")) : Set + Kind) + (Is(*S, TEXT("open"), *Yes) ? TEXT(".close") : TEXT(".open")), 1, 0.9f + Rand() * 0.1f); } return false;
}

// ---- twenty times a second ----

static void TickOwnPlayer(UMCConnection& C) // what the player's own feet make; the server does not send that back
{
	FMCPlayerPhysics& P = GMCPlayer; enum : uint8 { Through = 1, Both = 2, Chimes = 4 }; const auto At = [&C](const FIntVector& B) { return C.GetBlockStateAt(B.X, B.Y, B.Z); }; const auto Of = [](const FString& Event, const FMCBlockSounds& S, float V, float Pitch) { if (!Event.IsEmpty()) PlayPlayer(Event, S.Volume * V, S.Pitch * Pitch); }; const auto Tread = [&](uint32 On, bool bSoft) { const FMCBlockSounds& S = MCBlockSound_Set(On); Of(S.Step, S, bSoft ? 0.05f : 0.15f, bSoft ? 0.8f : 1); }; const auto Land = [&](uint32 On) { const FMCBlockSounds& S = MCBlockSound_Set(On); Of(S.Fall, S, 0.5f, 0.75f); };
	for (const auto& Step : P.StepSounds)
	{
		const bool bWet = Step.bSwim || P.bInWater; if (bWet) PlayPlayer(TEXT("entity.player.swim"), FMath::Min(1.0f, Step.SwimSpeed * 0.35f), RandPitch(0.4f)); if (Step.bSwim) continue; const uint32 On = At(Step.At), Over = At(Step.At + FIntVector(0, 1, 0)); const uint8 Lies = bWet ? 0 : MCBlockSound_State(Over).Flags; // carpets, snow, plants that one walks through
		if (Lies & Both) Tread(Over, false); if (bWet || Lies & Both) Tread(On, true); else Tread(Lies & Through ? Over : On, false);
		static float Hum = 0; static int32 Last = 0; if (MCBlockSound_State(On).Flags & Chimes && Ticks >= Last + 20) { Hum = FMath::Min(1.0f, Hum * FMath::Pow(0.997f, (float)(Ticks - Last)) + 0.07f); Last = Ticks; PlayPlayer(TEXT("block.amethyst_block.chime"), 0.1f + 1.2f * Hum, 0.5f + 1.2f * Hum * Rand()); } // louder the longer one walks on it
	}
	P.StepSounds.Reset(); if (P.SplashSpeed >= 0) { const float V = FMath::Min(1.0f, P.SplashSpeed / 5); PlayPlayer(V < 0.25f ? TEXT("entity.player.splash") : TEXT("entity.player.splash.high_speed"), V, RandPitch(0.4f)); P.SplashSpeed = -1; }
	const double Deep = P.LandedFall; P.LandedFall = 0; if (Deep <= 0 || P.bSpectator) return; enum EOnto : uint8 { Ground, Soft, Honey, Slime, Tip, Powder }; const uint32 On = At(P.LandedOn); const FMCBlockSoundState& S = MCBlockSound_State(On); if (S.FallKind == Slime) return; if (S.FallKind == Honey) PlayPlayer(TEXT("block.honey_block.slide"));
	const auto Hurt = [](bool bBadly) { PlayPlayer(bBadly ? TEXT("entity.player.big_fall") : TEXT("entity.player.small_fall")); }; if (S.FallKind == Powder) { if (Deep >= 4 && !P.bMayFly) Hurt(Deep >= 7); return; }
	const double Times = S.FallKind == Tip ? 2 : S.FallKind == Ground ? 1 : 0.2, Counts = S.FallKind == Tip ? Deep + 2.5 : S.FallKind == Ground ? Deep * (1 - S.FallReduction) : Deep; const int32 Damage = P.bMayFly ? 0 : FMath::FloorToInt32((Counts + 1e-6 - P.AttrSafeFall) * Times * P.AttrFallDamageMult); if (Damage <= 0) return;
	Hurt(Damage > 4); const FVector Under = P.Pos - FVector(0, 0.2, 0); if (const uint32 Is = At(FIntVector(FMath::FloorToInt32(Under.X), FMath::FloorToInt32(Under.Y), FMath::FloorToInt32(Under.Z)))) Land(Is); if (S.FallKind == Honey) Land(On);
}

void Tick(UMCConnection* C, bool bInPlay)
{
	++Ticks; Conn = bInPlay ? C : nullptr;
	Placements.RemoveAll([](const FPlaced& P) { return Ticks > P.Until; }); if (bInPlay && C) for (auto It = Dancers.CreateIterator(); It; ++It) { const FMCEntityRecord* Bird = C->EntityStore.Find(It->Key); const FIntVector& Box = It->Value; const FMCBlockState* S = StateOf(C->GetBlockStateAt(Box.X, Box.Y, Box.Z)); if (!Bird || !S || S->Name != TEXT("jukebox") || FVector::Dist(Centre(Box), Bird->Pos) >= 3.46) It.RemoveCurrent(); }
	UMCWorldManager* WM = C && C->GetWorld() ? C->GetWorld()->GetSubsystem<UMCWorldManager>() : nullptr;
	if (bInPlay && C && GMCPlayer.bValid) { TickOwnPlayer(*C); MCBlockAmbience::Tick(*C, WM, MCSound_Random()); }
	MCSoundLoops::Tick(C, WM, bInPlay && C);
	FMCSoundEngine::Get().Tick();
}

void Frame(const FVector& Camera, float Yaw, float Pitch)
{
	Ear = Camera;
	const double Y = FMath::DegreesToRadians((double)Yaw), X = FMath::DegreesToRadians((double)Pitch);
	const FVector Fwd(-FMath::Sin(Y) * FMath::Cos(X), -FMath::Sin(X), FMath::Cos(Y) * FMath::Cos(X)), Up(-FMath::Sin(Y) * FMath::Sin(X), FMath::Cos(X), FMath::Cos(Y) * FMath::Sin(X));
	FMCSoundEngine::Get().SetListener(Camera, Fwd, Up); MCSoundRoom_Tick(Camera);
}

void StopAll()
{
	Jukeboxes.Reset(); Placements.Reset(); Dancers.Reset(); Conn = nullptr;
	MCSoundLoops::Reset(); FMCSoundEngine::Get().StopAll();
}
}

bool MCParrot_IsParty(int32 Eid) { return Dancers.Contains(Eid); }
