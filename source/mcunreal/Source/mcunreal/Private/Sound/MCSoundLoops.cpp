#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "Entity/MCEntityStore.h"
#include "Gui/MCGameScreens.h"   // GMCGameScreens.Kind == LevelLoading gates the song start (MusicManager.java:58)
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h" // GMCOptions.Get("musicFrequency"), MusicManager.MusicFrequency (MusicManager.java:156-168)
#include "Player/MCPhysics.h"
#include "Render/MCWeather.h"
#include "World/MCBlockRegistry.h" // GMCBlockRegistry.GetState for the minecart rail check
#include "World/MCEnvironment.h"
#include "World/MCWorldManager.h"
#include "mcunreal.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

extern bool GMCMinecartImprovements; // MINECART_IMPROVEMENTS world flag (MCEntityStore.cpp:19), same as MCVehicleVisual.cpp:14

namespace
{
	int64 Seed() { return MCSound_Random().NextLong(); }
	const FMCMetaValue* Meta(int32 Eid, int32 Key) { const UMCConnection* C = MCSound_Connection(); const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; return E ? E->Metadata.Find(Key) : nullptr; }
	int32 MetaInt(int32 Eid, int32 Key) { const FMCMetaValue* V = Meta(Eid, Key); return V ? V->IntVal : 0; }

	class FLoop : public FMCSoundInstance // AbstractTickableSoundInstance
	{
	public:
		int32 Eid = -1; FVector Delta = FVector::ZeroVector;
		FLoop(const TCHAR* E, EMCSoundSource S, float V = 1.0f) : FMCSoundInstance(E, S, V, 1.0f, ::Seed()) { bTicking = true; bLooping = true; }
		bool Follow() { bool bSilent; if (MCSound_Entity(Eid, Pos, Delta, bSilent)) return true; bStopped = true; return false; }
		virtual bool CanPlay() const override { if (Eid < 0) return true; FVector P, D; bool bSilent = false; MCSound_Entity(Eid, P, D, bSilent); return !bSilent; }
	};

	bool BeeAngry(int32 Eid) { const FMCMetaValue* V = Meta(Eid, 19); return V && V->LongVal > 0 && V->LongVal > FMCEnvironment::Get().GetGameTime(); }
	class FBee : public FLoop // BeeSoundInstance and its two kinds
	{
	public:
		bool bAngry, bSwitched = false;
		FBee(int32 InEid, bool bInAngry) : FLoop(bInAngry ? TEXT("entity.bee.loop_aggressive") : TEXT("entity.bee.loop"), EMCSoundSource::Neutral, 0.0f), bAngry(bInAngry) { Eid = InEid; bCanStartSilent = true; Follow(); }
		virtual void Tick() override
		{
			if (!bStopped && BeeAngry(Eid) != bAngry) { FMCSoundEngine::Get().QueueTicking(MakeShared<FBee>(Eid, !bAngry)); bSwitched = true; }
			if (bSwitched || !Follow()) { bStopped = true; return; }
			const float H = (float)FMath::Sqrt(Delta.X * Delta.X + Delta.Z * Delta.Z);
			if (H < 0.01f) { Pitch = 0.0f; Volume = 0.0f; return; }
			const bool bBaby = MetaInt(Eid, 16) != 0; const float Lo = bBaby ? 1.1f : 0.7f, Hi = bBaby ? 1.5f : 1.1f;
			Pitch = FMath::Lerp(Lo, Hi, FMath::Clamp(H, Lo, Hi)); Volume = FMath::Lerp(0.0f, 1.2f, FMath::Clamp(H, 0.0f, 0.5f));
		}
	};
	bool MCSnd_CartOffRail(const FVector& Pos) // !isOnRails() && getBehavior() instanceof NewMinecartBehavior; NewMinecartBehavior = GMCMinecartImprovements (MCEntityStore.cpp:19)
	{
		if (!GMCMinecartImprovements) return false;
		// NewMinecartBehavior.tick client branch (:60-61): onRails = BaseRailBlock.isRail(getCurrentBlockPosOrRailBelow()).
		const int32 XT = FMath::FloorToInt32(Pos.X), ZT = FMath::FloorToInt32(Pos.Z), Below = FMath::FloorToInt32(Pos.Y - 0.1 - 1.0e-5); // AbstractMinecart.java:298-302
		const UMCConnection* Conn = MCSound_Connection();
		auto IsRailAt = [&](int32 YY) // BaseRailBlock.isRail :36-38 = the four rail blocks (MCVehicleVisual.cpp:21-23)
		{
			const FMCBlockState* S = Conn ? GMCBlockRegistry.GetState(Conn->GetBlockStateAt(XT, YY, ZT)) : nullptr;
			return S && (S->Name == TEXT("rail") || S->Name == TEXT("powered_rail") || S->Name == TEXT("detector_rail") || S->Name == TEXT("activator_rail"));
		};
		return !IsRailAt(Below) && !IsRailAt(FMath::FloorToInt32(Pos.Y)); // :303-305
	}
	class FMinecart : public FLoop // MinecartSoundInstance
	{
	public:
		float PitchAcc = 0.0f; // private pitch = 0.0F (MinecartSoundInstance.java:16)
		FMinecart(int32 InEid) : FLoop(TEXT("entity.minecart.riding"), EMCSoundSource::Neutral, 0.0f) { Eid = InEid; bCanStartSilent = true; Follow(); }
		virtual void Tick() override
		{
			if (!Follow()) return;
			const float H = (float)FMath::Sqrt(Delta.X * Delta.X + Delta.Z * Delta.Z); // speed = getDeltaMovement().horizontalDistance() (:47)
			const bool bOffRail = MCSnd_CartOffRail(Pos); // :48
			if (H >= 0.01f && GMC264TickRateManager.RunsNormally() && !bOffRail) // :49 runsNormally = TickRateManager (:32-34)
			{
				PitchAcc = FMath::Clamp(PitchAcc + 0.0025f, 0.0f, 1.0f); // :50 PITCH_DELTA
				Pitch = PitchAcc; Volume = FMath::Lerp(0.0f, 0.7f, FMath::Clamp(H, 0.0f, 0.5f)); // :51 Mth.lerp(clamp(speed,0,0.5), 0, 0.7)
			}
			else { PitchAcc = 0.0f; Pitch = 0.0f; Volume = 0.0f; } // :52-55
		}
	};
	class FGuardian : public FLoop // GuardianAttackSoundInstance
	{
	public:
		int32 Time = 0, Target = 0, Duration;
		FGuardian(int32 InEid, bool bElder) : FLoop(TEXT("entity.guardian.attack"), EMCSoundSource::Hostile), Duration(bElder ? 60 : 80) { Eid = InEid; bLinear = false; Target = MetaInt(Eid, 17); Follow(); }
		virtual void Tick() override
		{
			if (!Follow()) return;
			const int32 T = MetaInt(Eid, 17); if (T != Target) { Target = T; Time = 0; } else if (T != 0 && Time < Duration) ++Time;
			const float S = (float)Time / Duration; Volume = S * S; Pitch = 0.7f + 0.5f * S;
		}
	};
	class FSniffer : public FLoop // SnifferSoundInstance
	{
	public:
		FSniffer(int32 InEid) : FLoop(TEXT("entity.sniffer.digging"), EMCSoundSource::Neutral) { Eid = InEid; bLooping = false; Follow(); }
		virtual void Tick() override { const int32 S = MetaInt(Eid, 18); if (S == 4 || S == 5) Follow(); else bStopped = true; }
	};
	class FElytra : public FLoop // ElytraOnPlayerSoundInstance
	{
	public:
		int32 Time = 0;
		FElytra() : FLoop(TEXT("item.elytra.flying"), EMCSoundSource::Players, 0.1f) { Pos = GMCPlayer.Pos; }
		virtual void Tick() override
		{
			++Time;
			if (!MCSound_Connection() || (Time > 20 && !GMCPlayer.bFallFlying)) { bStopped = true; return; }
			Pos = GMCPlayer.Pos;
			const float Speed = (float)GMCPlayer.Delta.SizeSquared(); Volume = Speed >= 1.0e-7f ? FMath::Clamp(Speed / 4.0f, 0.0f, 1.0f) : 0.0f;
			if (Time < 20) Volume = 0.0f; else if (Time < 40) Volume *= (Time - 20) / 20.0f;
			Pitch = Volume > 0.8f ? 1.0f + (Volume - 0.8f) : 1.0f;
		}
	};
	class FUnderLiquid : public FLoop // UnderLiquidAmbientSoundInstance
	{
	public:
		int32 Fade = 0;
		FUnderLiquid() : FLoop(TEXT("ambient.underwater.loop"), EMCSoundSource::Ambient) { bRelative = true; }
		virtual void Tick() override
		{
			if (!MCSound_Connection() || Fade < 0) { bStopped = true; return; }
			if (GMCPlayer.bEyeInWater) ++Fade; else Fade -= 2;
			Fade = FMath::Min(Fade, 40); Volume = FMath::Clamp(Fade / 40.0f, 0.0f, 1.0f);
		}
	};
	class FUnderAddition : public FLoop // SubSound
	{
	public:
		FUnderAddition(const TCHAR* E) : FLoop(E, EMCSoundSource::Ambient) { bRelative = true; bLooping = false; }
		virtual void Tick() override { if (!MCSound_Connection() || !GMCPlayer.bEyeInWater) bStopped = true; }
	};
	class FRiding : public FLoop // RidingEntitySoundInstance, RidingMinecartSoundInstance
	{
	public:
		int32 RideId; static int32 CurrentRide; bool bUnder, bCart; float Min, Max, Amp;
		FRiding(const TCHAR* E, int32 InEid, bool bInUnder, bool bInCart, float InMax, float InAmp) : FLoop(E, EMCSoundSource::Neutral, 0.0f), RideId(CurrentRide), bUnder(bInUnder), bCart(bInCart), Min(0.0f), Max(InMax), Amp(InAmp) { Eid = InEid; bLinear = false; bCanStartSilent = true; Follow(); }
		virtual void Tick() override
		{
			const FVector Was = Pos;
			if (GMCHud.Vehicle != Eid || RideId != CurrentRide || !Follow()) { bStopped = true; return; }
			bool bEntityUnder = GMCPlayer.bEyeInWater;
			if (!bCart) if (const UMCConnection* C = MCSound_Connection()) { const FMCPhysState& S = FMCPhysicsData::Get().State(C->GetBlockStateAt(FMath::FloorToInt32(Pos.X), FMath::FloorToInt32(Pos.Y + 0.6), FMath::FloorToInt32(Pos.Z))); bEntityUnder = S.Fluid == 1; }
			if (bUnder != bEntityUnder) { Volume = Min; Pos = Was; return; }
			const float Speed = bCart ? (float)FMath::Sqrt(Delta.X * Delta.X + Delta.Z * Delta.Z) : (float)Delta.Size();
			Volume = Speed >= 0.01f && !(bCart && MCSnd_CartOffRail(Pos)) ? Amp * FMath::Lerp(Min, Max, FMath::Clamp(Speed, 0.0f, 1.0f)) : Min; // RidingEntitySoundInstance.java:76-80, RidingMinecartSoundInstance.java:41-43
		}
	};
	int32 FRiding::CurrentRide = 0;
	class FBiomeLoop : public FLoop // BiomeAmbientSoundsHandler.LoopSoundInstance
	{
	public:
		int32 Fade = 0, Dir = 0;
		FBiomeLoop(const FString& E) : FLoop(*E, EMCSoundSource::Ambient) { bRelative = true; }
		virtual void Tick() override { if (Fade < 0 || !MCSound_Connection()) bStopped = true; Fade += Dir; Volume = FMath::Clamp(Fade / 40.0f, 0.0f, 1.0f); }
	};

	// ------------------------------------------------------------------ mcaudioenv.json

	struct FMusic { FString Sound; int32 Min = 0, Max = 0; bool bReplace = false; };
	struct FAddition { FString Sound; double Chance = 0.0; };
	struct FAudio // the audio attributes of a dimension type or a biome
	{
		bool bAmbient = false, bMusic = false, bVolume = false;
		FString Loop, Mood; int32 MoodDelay = 6000, MoodExtent = 8; double MoodOffset = 2.0; TArray<FAddition> Additions;
		TOptional<FMusic> Default, Creative, Underwater; TSharedPtr<FJsonValue> Volume; // music_volume: a number or {modifier, argument}
	};
	struct FAudioEnv
	{
		TMap<FString, FAudio> Biomes, Dims;
		FAudioEnv()
		{
			FString Text; const FString Path = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcaudioenv.json"); TSharedPtr<FJsonObject> Root;
			if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root) { UE_LOG(LogMCUnreal, Error, TEXT("SOUND: cannot read %s"), *Path); return; }
			Read(*Root, TEXT("biomes"), CoreBiomes); Read(*Root, TEXT("dimension_types"), CoreDims); Biomes = CoreBiomes; Dims = CoreDims;
		}
		TMap<FString, FAudio> CoreBiomes, CoreDims; // mcaudioenv.json
		static FAudioEnv& Self() { static FAudioEnv E; return E; }
		void Sync(const FJsonObject& Raw) // the audio attributes of the registry entries, brought into the shape of mcaudioenv.json
		{
			Biomes = CoreBiomes; Dims = CoreDims;
			for (const TCHAR* Kind : { TEXT("biomes"), TEXT("dimension_types") })
			{
				const TSharedPtr<FJsonObject>* All = nullptr; if (!Raw.TryGetObjectField(Kind, All)) continue; const TSharedPtr<FJsonObject> Out = MakeShared<FJsonObject>(), Root = MakeShared<FJsonObject>();
				for (const auto& KV : (*All)->Values)
				{
					const TSharedPtr<FJsonObject>*O = nullptr, *Attr = nullptr; const TSharedPtr<FJsonObject> One = MakeShared<FJsonObject>(); if (!KV.Value->TryGetObject(O)) continue;
					if ((*O)->TryGetObjectField(TEXT("attributes"), Attr)) for (const TCHAR* K : { TEXT("ambient_sounds"), TEXT("background_music"), TEXT("music_volume") })
					{
						TSharedPtr<FJsonValue> V = (*Attr)->TryGetField(FString(TEXT("minecraft:audio/")) + K); const TSharedPtr<FJsonObject>*M = nullptr, *Adds = nullptr; if (!V) continue;
						if (FCString::Strcmp(K, TEXT("music_volume")) == 0) { One->SetField(K, V); continue; }
						if (V->Type == EJson::Object && V->TryGetObject(M) && (*M)->HasField(TEXT("modifier"))) V = (*M)->TryGetField(TEXT("argument")); if (!V) continue;
						if (V->Type == EJson::Object && V->TryGetObject(M) && (*M)->TryGetObjectField(TEXT("additions"), Adds)) (*M)->SetArrayField(TEXT("additions"), { MakeShared<FJsonValueObject>(*Adds) }); // a list of one may be written without the list
						One->SetField(K, V);
					}
					Out->SetObjectField(FString(KV.Key), One);
				}
				Root->SetObjectField(Kind, Out); Read(*Root, Kind, FCString::Strcmp(Kind, TEXT("biomes")) == 0 ? Biomes : Dims);
			}
		}
		static void Read(const FJsonObject& Root, const TCHAR* Key, TMap<FString, FAudio>& Out)
		{
			const TSharedPtr<FJsonObject>* All = nullptr; if (!Root.TryGetObjectField(Key, All)) return;
			for (const auto& KV : (*All)->Values)
			{
				const TSharedPtr<FJsonObject>* O = nullptr; if (!KV.Value->TryGetObject(O)) continue;
				FAudio& A = Out.Add(FString(KV.Key)); ReadOne(**O, A);
			}
		}
		static FString Event(const FJsonObject& O, const TCHAR* K) { FString S; const TSharedPtr<FJsonObject>* D = nullptr; if (!O.TryGetStringField(K, S) && O.TryGetObjectField(K, D)) (*D)->TryGetStringField(TEXT("sound_id"), S); return S; } // SoundEvent.CODEC: a name, or the event itself
		static void ReadOne(const FJsonObject& In, FAudio& A)
		{
			const FJsonObject* O = &In; const TSharedPtr<FJsonObject>* S = nullptr;
			{
				if (O->TryGetObjectField(TEXT("ambient_sounds"), S))
				{
					A.bAmbient = true; A.Loop = Event(**S, TEXT("loop")); const TSharedPtr<FJsonObject>* M = nullptr;
					if ((*S)->TryGetObjectField(TEXT("mood"), M)) { A.Mood = Event(**M, TEXT("sound")); (*M)->TryGetNumberField(TEXT("tick_delay"), A.MoodDelay); (*M)->TryGetNumberField(TEXT("block_search_extent"), A.MoodExtent); (*M)->TryGetNumberField(TEXT("offset"), A.MoodOffset); }
					const TArray<TSharedPtr<FJsonValue>>* L = nullptr;
					if ((*S)->TryGetArrayField(TEXT("additions"), L)) for (const TSharedPtr<FJsonValue>& V : *L) { const TSharedPtr<FJsonObject>* D = nullptr; if (V->TryGetObject(D)) { FAddition& X = A.Additions.AddDefaulted_GetRef(); X.Sound = Event(**D, TEXT("sound")); (*D)->TryGetNumberField(TEXT("tick_chance"), X.Chance); } }
				}
				if (O->TryGetObjectField(TEXT("background_music"), S))
				{
					A.bMusic = true;
					auto Music = [&](const TCHAR* K, TOptional<FMusic>& To) { const TSharedPtr<FJsonObject>* M = nullptr; if (!(*S)->TryGetObjectField(K, M)) return; FMusic X; X.Sound = Event(**M, TEXT("sound")); (*M)->TryGetNumberField(TEXT("min_delay"), X.Min); (*M)->TryGetNumberField(TEXT("max_delay"), X.Max); (*M)->TryGetBoolField(TEXT("replace_current_music"), X.bReplace); To = X; };
					Music(TEXT("default"), A.Default); Music(TEXT("creative"), A.Creative); Music(TEXT("underwater"), A.Underwater);
				}
				if (const TSharedPtr<FJsonValue> V = O->TryGetField(TEXT("music_volume"))) { A.bVolume = true; A.Volume = V; }
			}
		}
		static float Volume() // MUSIC_VOLUME: dimension, biome, timelines
		{
			const FAudioEnv& E = Self(); const FMCEnvironment& Env = FMCEnvironment::Get(); const TCHAR* K = TEXT("minecraft:audio/music_volume"); FVector4f V(1.0f, 0, 0, 0); const FAudio *D = E.Dims.Find(Env.DimensionType()), *B = E.Biomes.Find(Env.BiomeName());
			if (D && D->bVolume) V = FMCEnvironment::ApplyRaw(D->Volume, K, V); if (B && B->bVolume) V = FMCEnvironment::ApplyRaw(B->Volume, K, V); return FMath::Clamp(Env.AfterTimelines(K, V).X, 0.0f, 1.0f);
		}
		// The biome's value replaces the dimension's one, attribute by attribute; a timeline's replaces both.
		static const FAudio& Of(bool FAudio::* Has)
		{
			const FAudioEnv& E = Self(); static const FAudio None; const FMCEnvironment& Env = FMCEnvironment::Get(); const bool bMusicAttr = Has == &FAudio::bMusic;
			if (const TSharedPtr<FJsonValue> V = Env.TimelineValue(bMusicAttr ? TEXT("minecraft:audio/background_music") : TEXT("minecraft:audio/ambient_sounds")))
			{
				static TSharedPtr<FJsonValue> Read[2]; static FAudio Timed[2]; const int32 I = bMusicAttr ? 1 : 0; // read again only when the keyframe changes
				if (Read[I] != V) { Read[I] = V; Timed[I] = FAudio(); const TSharedRef<FJsonObject> One = MakeShared<FJsonObject>(); One->SetField(bMusicAttr ? TEXT("background_music") : TEXT("ambient_sounds"), V); const TSharedPtr<FJsonObject>*M = nullptr, *Adds = nullptr; if (V->TryGetObject(M) && (*M)->TryGetObjectField(TEXT("additions"), Adds)) (*M)->SetArrayField(TEXT("additions"), { MakeShared<FJsonValueObject>(*Adds) }); ReadOne(*One, Timed[I]); }
				return Timed[I];
			}
			if (const FAudio* B = E.Biomes.Find(Env.BiomeName())) if (B->*Has) return *B;
			if (const FAudio* D = E.Dims.Find(Env.DimensionType())) if (D->*Has) return *D;
			return None;
		}
	};

	// ------------------------------------------------------------------ MusicManager

	struct FMusicManager
	{
		FMCSoundPtr Current; float Gain = 1.0f; int32 Delay = 100;
		bool ToastShown = false; // MusicManager.toastShown (MusicManager.java:25)
		static int32 Between(int32 A, int32 B) { return A >= B ? A : A + MCSound_Random().NextIntBound(B - A + 1); }
		static int32 MaxFrequency() { const int32 F = (int32)GMCOptions.Get(TEXT("musicFrequency")); return F == 1 ? 12000 : F == 2 ? 0 : 24000; } // MusicFrequency: DEFAULT 20*1200 / FREQUENT 10*1200 / CONSTANT 0*1200 ticks (MusicManager.java:156-168)
		static int32 NextDelay(const FMusic* M) // MusicFrequency.getNextSongDelay (MusicManager.java:172-184)
		{
			const int32 MaxF = MaxFrequency();
			if (!M) return MaxF;      // music == null, :173-175
			if (MaxF == 0) return 100; // CONSTANT, :177-179
			return Between(FMath::Min(M->Min, MaxF), FMath::Min(M->Max, MaxF)); // Mth.nextInt(min, max) inclusive, :181-183
		}

		static bool Situational(bool bInPlay, FMusic& Out) // Minecraft.getSituationalMusic
		{
			if (!bInPlay) { Out = { TEXT("music.menu"), 20, 600, true }; return true; }
			if (FMCEnvironment::Get().LevelId() == TEXT("minecraft:the_end") && GMCHud.Boss.Music()) { Out = { TEXT("music.dragon"), 0, 0, true }; return true; }
			const FAudio& A = FAudioEnv::Of(&FAudio::bMusic); const UMCConnection* C = MCSound_Connection();
			const TOptional<FMusic>& M = GMCPlayer.bEyeInWater && A.Underwater ? A.Underwater : C && C->IsInstabuild() && GMCPlayer.bMayFly && A.Creative ? A.Creative : A.Default;
			if (!M) return false; Out = *M; Out.Sound.RemoveFromStart(TEXT("minecraft:")); return true;
		}
		bool Fade(float V, const FMusic* M)
		{
			if (Gain < V) { Gain += FMath::Clamp(Gain, 5.0e-4f, 0.005f); if (Gain > V) Gain = V; }
			else { Gain = 0.03f * V + 0.97f * Gain; if (FMath::Abs(Gain - V) < 1.0e-4f || Gain < V) Gain = V; }
			Gain = FMath::Clamp(Gain, 0.0f, 1.0f);
			if (Gain <= 1.0e-4f) { FMCSoundEngine::Get().Stop(Current); Current = nullptr; GMCHud.Toasts.HideNowPlayingToast(); Delay = NextDelay(M) + 100; return false; } // stopPlaying: currentMusic = null + hideNowPlayingToast, MusicManager.java:102-110
			FMCSoundEngine::Get().SetGain(EMCSoundSource::Music, Gain); return true;
		}
		void Tick(bool bInPlay)
		{
			FMusic M; const bool bAny = Situational(bInPlay, M); const float V = bInPlay ? FAudioEnv::Volume() : 1.0f;
			if (Current && Gain != V && !Fade(V, bAny ? &M : nullptr)) return;
			if (!bAny) { Delay = FMath::Max(Delay, 100); return; }
			FMCSoundEngine& E = FMCSoundEngine::Get();
			if (Current)
			{
				if (M.bReplace && M.Sound != Current->Event) { E.Stop(Current); Delay = Between(0, M.Min / 2); }
				if (!E.IsActive(Current)) { Current = nullptr; Delay = FMath::Min(Delay, NextDelay(&M)); }
			}
			Delay = FMath::Min(Delay, M.Max);
			// MusicManager.java:58: !(gui.screen() instanceof LevelLoadingScreen) short-circuits, so nextSongDelay is not decremented while the loading screen is up
			if (!Current && GMCGameScreens.Kind != FMCGameScreens::EKind::LevelLoading && --Delay <= 0)
			{
				const FMCSoundRef S = MakeShared<FMCSoundInstance>(M.Sound, EMCSoundSource::Music, 1.0f, 1.0f, Seed()); S->bRelative = true; S->bLinear = false;
				switch (E.Play(S)) // MusicManager.startPlaying, MusicManager.java:71-86
				{
				case EMCPlayResult::Started: GMCHud.Toasts.ShowNowPlayingToast(); ToastShown = true; Current = S; break; // :72-76
				case EMCPlayResult::StartedSilently: ToastShown = false; Current = S; break; // :77-80
				default: GMCHud.Toasts.HideNowPlayingToast(); Current = nullptr; break; // NOT_STARTED: hideNowPlayingToast, currentMusic = null, :81-84
				}
				Delay = MAX_int32; // nextSongDelay = Integer.MAX_VALUE, :86
			}
		}
	} Music;

	// MusicManager.getCurrentMusicTranslationKey (MusicManager.java:147-149): the sound's short language key, e.g. "music.menu"
}
FString MCSoundLoops::CurrentSong() { return Music.Current ? Music.Current->Event : FString(); }
// MusicManager.stopPlaying (MusicManager.java:102-110): stop the current song, hide the toast, then
// nextSongDelay = getNextSongDelay(situational) + 100 (:109). Called by ClientboundRespawnPacket on a
// dimension change (ClientPacketListener.handleRespawn :1221-1223).
void MCSoundLoops::SyncEnvironment(const TSharedPtr<FJsonObject>& Raw) { if (Raw) FAudioEnv::Self().Sync(*Raw); }

void MCSoundLoops::StopPlaying()
{
	if (Music.Current)
	{
		FMCSoundEngine::Get().Stop(Music.Current);
		Music.Current = nullptr;
		GMCHud.Toasts.HideNowPlayingToast();
	}
	FMusic M;
	const bool bAny = FMusicManager::Situational(true, M); // respawn happens in play, so bInPlay = true
	Music.Delay = FMusicManager::NextDelay(bAny ? &M : nullptr) + 100;
}
// MusicManager.setMinutesBetweenSongs (MusicManager.java:151-154): the musicFrequency option changed, so nextSongDelay is
// redrawn at once from the situational music. gameMusicFrequency itself is read live by MaxFrequency() (:194).
// The callback fires from Options.java:995 via the musicFrequency option; bInPlay follows Minecraft.getSituationalMusic
// (menu music when no level is loaded).
void MCSoundLoops::SetMusicFrequency()
{
	FMusic M;
	const bool bAny = FMusicManager::Situational(MCSound_Connection() != nullptr, M);
	Music.Delay = FMusicManager::NextDelay(bAny ? &M : nullptr); // :153, no +100 (that is stopPlaying :109)
}
namespace
{

	// MusicManager.showNowPlayingToastIfNeeded (MusicManager.java:89-94)
}
void MCSoundLoops::MusicToastIfNeeded() { if (!Music.ToastShown) { GMCHud.Toasts.ShowNowPlayingToast(); Music.ToastShown = true; } }
namespace
{

	// ------------------------------------------------------------------ ambience of the own player

	TArray<TSharedRef<FBiomeLoop>> BiomeLoops; FString PreviousLoop; float Moodiness = 0.0f;
	bool bWasUnder = false, bWasBubble = false, bFirst = true, bWasGliding = false; int32 LastVehicle = -1;

	void Relative(const FString& E) // SimpleSoundInstance.forAmbientAddition
	{
		const FMCSoundRef S = MakeShared<FMCSoundInstance>(E, EMCSoundSource::Ambient, 1.0f, 1.0f, Seed()); S->bRelative = true; S->bLinear = false; FMCSoundEngine::Get().Play(S);
	}

	void TickBiome(UMCWorldManager* WM)
	{
		FMCSoundEngine& En = FMCSoundEngine::Get(); FMCWeaRandom& R = MCSound_Random(); const FAudio& A = FAudioEnv::Of(&FAudio::bAmbient);
		BiomeLoops.RemoveAll([](const TSharedRef<FBiomeLoop>& L) { return L->bStopped; });
		if (A.Loop != PreviousLoop)
		{
			PreviousLoop = A.Loop;
			for (const auto& L : BiomeLoops) { L->Fade = FMath::Min(L->Fade, 40); L->Dir = -1; }
			if (!A.Loop.IsEmpty())
			{
				FString Name = A.Loop; Name.RemoveFromStart(TEXT("minecraft:"));
				const TSharedRef<FBiomeLoop>* Old = BiomeLoops.FindByPredicate([&](const TSharedRef<FBiomeLoop>& L) { return L->Event == Name; });
				const TSharedRef<FBiomeLoop> L = Old ? *Old : MakeShared<FBiomeLoop>(Name);
				if (!Old) { BiomeLoops.Add(L); En.Play(L); }
				L->Fade = FMath::Max(0, L->Fade); L->Dir = 1;
			}
		}
		for (const FAddition& X : A.Additions) if (R.NextDouble() < X.Chance) Relative(X.Sound);
		if (A.Mood.IsEmpty() || !WM) return;
		const int32 Span = A.MoodExtent * 2 + 1; const FVector Eye(GMCPlayer.Pos.X, GMCPlayer.Pos.Y + GMCPlayer.CamEye, GMCPlayer.Pos.Z);
		const int32 X = FMath::FloorToInt32(Eye.X + R.NextIntBound(Span) - A.MoodExtent), Y = FMath::FloorToInt32(Eye.Y + R.NextIntBound(Span) - A.MoodExtent), Z = FMath::FloorToInt32(Eye.Z + R.NextIntBound(Span) - A.MoodExtent);
		const int32 Sky = WM->GetSkyLight(X, Y, Z);
		if (Sky > 0) Moodiness -= Sky / 15.0f * 0.001f; else Moodiness -= (float)((int32)WM->GetBlockLight(X, Y, Z) - 1) / A.MoodDelay;
		if (Moodiness < 1.0f) { Moodiness = FMath::Max(Moodiness, 0.0f); return; }
		const FVector D = FVector(X + 0.5, Y + 0.5, Z + 0.5) - Eye; const double L = D.Size();
		MCSoundManager::Play(A.Mood, EMCSoundSource::Ambient, Eye + D / L * (L + A.MoodOffset)); Moodiness = 0.0f;
	}

	void TickWater(UMCConnection& C)
	{
		FMCSoundEngine& En = FMCSoundEngine::Get(); FMCWeaRandom& R = MCSound_Random(); const FMCPlayerPhysics& P = GMCPlayer;
		if (P.bEyeInWater != bWasUnder && !P.bSpectator) // LocalPlayer.updateIsUnderwater
		{
			MCSoundManager::Play(P.bEyeInWater ? TEXT("ambient.underwater.enter") : TEXT("ambient.underwater.exit"), EMCSoundSource::Ambient, P.Pos);
			if (P.bEyeInWater) En.Play(MakeShared<FUnderLiquid>());
		}
		bWasUnder = P.bEyeInWater;
		if (P.bEyeInWater) // UnderwaterAmbientSoundHandler
		{
			const float X = R.NextFloat();
			const TCHAR* E = X < 1.0e-4f ? TEXT("ambient.underwater.loop.additions.ultra_rare") : X < 0.001f ? TEXT("ambient.underwater.loop.additions.rare") : X < 0.01f ? TEXT("ambient.underwater.loop.additions") : nullptr;
			if (E) En.Play(MakeShared<FUnderAddition>(E));
		}
		// BubbleColumnAmbientSoundHandler: the body's box, 0.4 shorter at both ends
		const double H = P.Pose == EMCPose::Standing ? 1.8 : P.Pose == EMCPose::Crouching ? 1.5 : 0.6; uint8 Found = MCSP_NONE;
		const double Y0 = P.Pos.Y + (double)0.4f + 1.0e-6, Y1 = P.Pos.Y + H - (double)0.4f - 1.0e-6;
		if (Y1 >= Y0) for (int32 X = FMath::FloorToInt32(P.Pos.X - 0.3); X <= FMath::FloorToInt32(P.Pos.X + 0.3) && !Found; ++X) for (int32 Y = FMath::FloorToInt32(Y0); Y <= FMath::FloorToInt32(Y1) && !Found; ++Y) for (int32 Z = FMath::FloorToInt32(P.Pos.Z - 0.3); Z <= FMath::FloorToInt32(P.Pos.Z + 0.3) && !Found; ++Z)
		{
			const uint8 S = FMCPhysicsData::Get().State(C.GetBlockStateAt(X, Y, Z)).Special; if (S == MCSP_BUBBLE_UP || S == MCSP_BUBBLE_DOWN) Found = S;
		}
		if (Found && !bWasBubble && !bFirst && !P.bSpectator) MCSoundManager::PlayPlayer(Found == MCSP_BUBBLE_DOWN ? TEXT("block.bubble_column.whirlpool_inside") : TEXT("block.bubble_column.upwards_inside"));
		bWasBubble = Found != MCSP_NONE; bFirst = false;
	}

	void TickRiding(UMCConnection& C)
	{
		FMCSoundEngine& En = FMCSoundEngine::Get();
		if (GMCPlayer.bFallFlying && !bWasGliding) En.Play(MakeShared<FElytra>());
		bWasGliding = GMCPlayer.bFallFlying;
		if (GMCHud.Vehicle == LastVehicle) return;
		const FMCEntityRecord* E = GMCHud.Vehicle >= 0 ? C.EntityStore.Find(GMCHud.Vehicle) : nullptr; if (GMCHud.Vehicle >= 0 && !E) return;
		LastVehicle = GMCHud.Vehicle; if (!E) return;
		++FRiding::CurrentRide; const FString T = MCSound_Type(E->TypeName); const int32 Id = E->Eid;
		if (T.EndsWith(TEXT("minecart"))) { En.Play(MakeShared<FRiding>(TEXT("entity.minecart.inside.underwater"), Id, true, true, 0.75f, 1.0f)); En.Play(MakeShared<FRiding>(TEXT("entity.minecart.inside"), Id, false, true, 0.75f, 1.0f)); }
		else if (T == TEXT("happy_ghast")) En.Play(MakeShared<FRiding>(TEXT("entity.happy_ghast.riding"), Id, false, false, 1.0f, 5.0f));
		else if (T.EndsWith(TEXT("nautilus"))) En.Play(MakeShared<FRiding>(T == TEXT("nautilus") ? TEXT("entity.nautilus.riding") : TEXT("entity.zombie_nautilus.riding"), Id, true, false, 1.0f, 5.0f));
	}

	// ------------------------------------------------------------------ sounds mobs make in their client tick

	struct FMobState { int32 Age = 0, Growl = 100, LastStare = MIN_int32; int32 Creepy = 0, Stared = 0; };
	TMap<int32, FMobState> Mobs;

	void TickMobs(UMCConnection& C)
	{
		FMCWeaRandom& R = MCSound_Random(); const EMCSoundSource H = EMCSoundSource::Hostile;
		for (auto It = Mobs.CreateIterator(); It; ++It) if (!C.EntityStore.Find(It.Key())) It.RemoveCurrent();
		for (const auto& KV : C.EntityStore.Entities)
		{
			const FMCEntityRecord& E = KV.Value; const FString T = MCSound_Type(E.TypeName);
			const bool bBlaze = T == TEXT("blaze"), bWarden = T == TEXT("warden"), bPhantom = T == TEXT("phantom"), bDragon = T == TEXT("ender_dragon"), bEnderman = T == TEXT("enderman");
			if (!bBlaze && !bWarden && !bPhantom && !bDragon && !bEnderman) continue;
			FMobState& M = Mobs.FindOrAdd(KV.Key); ++M.Age; const FVector P = E.GetRenderPos(); const bool bSilent = MetaInt(KV.Key, 4) != 0;
			auto Pitch = [&] { return MCSoundManager::RandPitch(); };
			if (bBlaze) { if (R.NextIntBound(24) == 0 && !bSilent) { const float V = 1.0f + R.NextFloat(); MCSoundManager::Play(TEXT("entity.blaze.burn"), H, P + FVector(0.5), V, R.NextFloat() * 0.7f + 0.3f); } }
			else if (bWarden)
			{
				const int32 Delay = 40 - FMath::FloorToInt32(FMath::Clamp(MetaInt(KV.Key, 16) / 80.0f, 0.0f, 1.0f) * 30.0f);
				if (M.Age % Delay == 0 && !bSilent) MCSoundManager::Play(TEXT("entity.warden.heartbeat"), H, P, 5.0f, Pitch());
			}
			else if (bPhantom)
			{
				const float A = FMath::Cos((KV.Key * 3 + M.Age) * 7.448451f * (UE_PI / 180.0f) + UE_PI), B = FMath::Cos((KV.Key * 3 + M.Age + 1) * 7.448451f * (UE_PI / 180.0f) + UE_PI);
				if (A > 0.0f && B <= 0.0f && !bSilent) { const float V = 0.95f + R.NextFloat() * 0.05f; MCSoundManager::PlayOnEntity(KV.Key, TEXT("entity.phantom.flap"), H, V, 0.95f + R.NextFloat() * 0.05f, Seed()); }
			}
			else if (bDragon)
			{
				const int32 Phase = MetaInt(KV.Key, 16); const bool bSitting = Phase >= 5 && Phase <= 7; // sitting flaming, scanning, attacking
				if (!bSilent && !bSitting && E.Health() > 0.0f && --M.Growl < 0) { MCSoundManager::Play(TEXT("entity.ender_dragon.growl"), H, P, 2.5f, 0.8f + R.NextFloat() * 0.3f); M.Growl = 200 + R.NextIntBound(200); }
			}
			else
			{
				const int32 Creepy = MetaInt(KV.Key, 17), Stared = MetaInt(KV.Key, 18);
				if (Creepy != M.Creepy && M.Stared && M.Age >= (int64)M.LastStare + 400) { M.LastStare = M.Age; if (!bSilent) MCSoundManager::Play(TEXT("entity.enderman.stare"), H, P + FVector(0.0, 2.55, 0.0), 2.5f); }
				M.Creepy = Creepy; M.Stared = Stared;
			}
		}
	}
}

void MCSoundLoops::EntityAdded(const FMCEntityRecord& E)
{
	const FString T = MCSound_Type(E.TypeName); FMCSoundEngine& En = FMCSoundEngine::Get();
	if (T.EndsWith(TEXT("minecart"))) En.Play(MakeShared<FMinecart>(E.Eid));
	else if (T == TEXT("bee")) En.QueueTicking(MakeShared<FBee>(E.Eid, BeeAngry(E.Eid)));
}
void MCSoundLoops::GuardianAttack(int32 Eid) { const UMCConnection* C = MCSound_Connection(); const FMCEntityRecord* E = C ? C->EntityStore.Find(Eid) : nullptr; if (E) FMCSoundEngine::Get().Play(MakeShared<FGuardian>(Eid, E->TypeName.EndsWith(TEXT("elder_guardian")))); }
float MCSoundLoops::Mood() { return Moodiness; }
void MCSoundLoops::SnifferDig(int32 Eid) { FMCSoundEngine::Get().Play(MakeShared<FSniffer>(Eid)); }

void MCSoundLoops::Tick(UMCConnection* C, UMCWorldManager* WM, bool bInPlay)
{
	if (bInPlay && C && GMCPlayer.bValid) { TickWater(*C); TickBiome(WM); TickRiding(*C); TickMobs(*C); }
	Music.Tick(bInPlay);
}

void MCSoundLoops::TickMusic(bool bInPlay) { Music.Tick(bInPlay); }

void MCSoundLoops::Reset()
{
	BiomeLoops.Reset(); PreviousLoop.Empty(); Moodiness = 0.0f; bWasUnder = bWasBubble = bWasGliding = false; bFirst = true; LastVehicle = -1; Mobs.Reset(); ++FRiding::CurrentRide;
}
