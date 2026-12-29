// See MCParticles.h. First what a mote asks about the world, then their life, then the ways they come into the world, then drawing.
#include "World/MCParticles.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityShadow.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCGpuModels.h"
#include "Entity/MCVisualCtx.h"
#include "GameFramework/PlayerController.h"
#include "MCUnreal.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Player/MCActions.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCSectionGraph.h"
#include "Render/MCUltraFx.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "World/MCEnvironment.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"
using namespace MCDice;

FRandomStream& MCDice::Stream() { static FRandomStream S((int32)FPlatformTime::Cycles()); return S; }
float MCDice::Bell() { float X, Y, S; do { X = Swing(1); Y = Swing(1); S = X * X + Y * Y; } while (S >= 1 || S == 0); return X * FMath::Sqrt(-2 * FMath::Loge(S) / S); }

// ---------------------------------------------------------------------- kinds, pictures and block looks: files made from the player's own copy

namespace
{
	TWeakObjectPtr<UMCConnection> GConn; TWeakObjectPtr<UMCWorldManager> GOurWorld; FVector GEye = FVector::ZeroVector;

	enum EForm : uint8 { FormNone, FormState, FormItem, FormDust, FormDust2, FormColor, FormEffect, FormPower, FormRoll, FormDelay, FormSignal, FormTrail, FormGeyser, FormSteam, FormRadius, FormPop }; // what a server writes behind the number of the kind
	struct FListed { FString Name; bool bAnyway = false; FMCMoteFilm Film; const FMCMoteKind* Kind = nullptr; EForm Form = FormNone; };
	struct FBlockLook { const FMCMotePicture* Picture = nullptr; uint8 Flags = 0, TintBy = 0; int32 Color = 0xFFFFFF, Dust = 0xFFFFFF; }; // TintBy: 0 none, 1 Color, 2 grass, 3 leaves, 4 dry leaves, 5 water, 6 grass of the block below
	enum : uint8 { LookCrumbles = 1, LookUnseen = 2, LookPiston = 4, LookAir = 8 };

	EForm FormOf(const FString& N)
	{
		static const TMap<FString, EForm> Of = { { TEXT("block"), FormState }, { TEXT("block_marker"), FormState }, { TEXT("falling_dust"), FormState }, { TEXT("dust_pillar"), FormState }, { TEXT("block_crumble"), FormState }, { TEXT("item"), FormItem }, { TEXT("dust"), FormDust },
			{ TEXT("dust_color_transition"), FormDust2 }, { TEXT("entity_effect"), FormColor }, { TEXT("tinted_leaves"), FormColor }, { TEXT("flash"), FormColor }, { TEXT("effect"), FormEffect }, { TEXT("instant_effect"), FormEffect }, { TEXT("dragon_breath"), FormPower },
			{ TEXT("sculk_charge"), FormRoll }, { TEXT("shriek"), FormDelay }, { TEXT("vibration"), FormSignal }, { TEXT("trail"), FormTrail }, { TEXT("geyser"), FormGeyser }, { TEXT("geyser_plume"), FormGeyser }, { TEXT("geyser_base"), FormSteam }, { TEXT("geyser_poof"), FormSteam }, { TEXT("current_down"), FormRadius }, { TEXT("bubble_column_up"), FormPop } };
		const EForm* F = Of.Find(N); return F ? *F : FormNone;
	}

	struct FBytes // little-endian numbers and names
	{
		TArray<uint8> B; int32 At = 0; bool Load(const TCHAR* File) { return FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/") + File)); }
		template <class T> T Get() { T V{}; if (At + (int32)sizeof(T) <= B.Num()) FMemory::Memcpy(&V, &B[At], sizeof(T)); At += sizeof(T); return V; }
		FString Name() { const int32 N = Get<uint8>(); if (At + N > B.Num()) return FString(); FString S(FUTF8ToTCHAR((const ANSICHAR*)B.GetData() + At, N)); At += N; return S; }
		int32 Rgb() { const int32 R = Get<uint8>(), G = Get<uint8>(); return R << 16 | G << 8 | Get<uint8>(); }
	};

	struct FLibrary
	{
		TMap<FString, FMCMotePicture> Own; FMCMotePicture Missing; TArray<FMCMotePicture> Shared; TArray<FString> SharedNames; TArray<const FMCMotePicture*> SharedOf; // SharedOf: null-safe
		TArray<FListed> Kinds; TMap<FString, int32> Numbers; TArray<FBlockLook> Blocks; TArray<TArray<const FMCMotePicture*, TInlineAllocator<2>>> Items;

		FLibrary()
		{
			TArray<FString> Lines, W; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcparticles.txt"))); constexpr float Sheet = 512;
			for (const FString& L : Lines) if (L.ParseIntoArray(W, TEXT(" ")); W.Num() == 8 && W[0] == TEXT("S")) // a picture: name, x, y, width, height, frames, see-through
			{
				FMCMotePicture P; const FVector2f A(FCString::Atof(*W[2]), FCString::Atof(*W[3])), D(FCString::Atof(*W[4]), FCString::Atof(*W[5])); P.Lo = A / Sheet; P.Hi = (A + D) / Sheet; P.Frames = FCString::Atoi(*W[6]); P.FrameStep = D.Y / Sheet; P.bSoft = W[7] == TEXT("1"); Own.Add(W[1], P);
			}
			FString Unknown;
			for (const FString& L : Lines) if (L.ParseIntoArray(W, TEXT(" ")); W.Num() == 4 && W[0] == TEXT("T")) // a kind: name, shown at any distance, its pictures
			{
				FListed K; K.Name = W[1]; K.bAnyway = W[2] == TEXT("1"); K.Kind = MCMote_Kind(K.Name); K.Form = FormOf(K.Name); if (!K.Kind) Unknown += K.Name + TEXT(" ");
				TArray<FString> Names; W[3].ParseIntoArray(Names, TEXT(",")); for (const FString& N : Names) if (const FMCMotePicture* P = Own.Find(N)) K.Film.Add(P); if (!K.Film.Num()) K.Film.Add(&Missing);
				Numbers.Add(K.Name, Kinds.Num()); Kinds.Add(MoveTemp(K));
			}
			ReadLooks(); UE_LOG(LogMCUnreal, Log, TEXT("PARTICLES: %d kinds, %d pictures, %d block states, unknown: %s"), Kinds.Num(), Own.Num(), Blocks.Num(), Unknown.IsEmpty() ? TEXT("none") : *Unknown);
		}
		void ReadLooks()
		{
			FBytes F, IM, IS; if (!F.Load(TEXT("mcparticlelooks.bin")) || F.Get<uint32>() != 0x3154434D) { UE_LOG(LogMCUnreal, Error, TEXT("PARTICLES: mcparticlelooks.bin is missing")); return; } // "MCT1"
			TMap<FString, FBox2f> ItemAt; if (IM.Load(TEXT("mcitemmodels.bin")) && IS.Load(TEXT("mcitemsprites.bin")))
			{
				const float Wd = IS.Get<int32>(), Ht = IS.Get<int32>(); IM.At = 8;
				for (int32 N = IS.Get<int32>(); N > 0; --N) { const FString Name = IM.Name(); const float X = IS.Get<uint16>(), Y = IS.Get<uint16>(), W = IS.Get<uint16>(), H = IS.Get<uint16>(); ItemAt.Add(Name, FBox2f(FVector2f(X / Wd, Y / Ht), FVector2f((X + W) / Wd, (Y + H) / Ht))); }
			}
			const int32 N = F.Get<int32>(); int32 Lost = 0; Shared.SetNum(N); SharedOf.Init(&Missing, N); for (int32 I = 0; I < N; ++I) SharedNames.Add(F.Name());
			for (int32 I = 0; I < N; ++I)
			{
				const FBox2f* Item = ItemAt.Find(SharedNames[I]); FMCMotePicture& P = Shared[I]; const bool bPreferItem = Item && SharedNames[I].StartsWith(TEXT("item/"));
				if (!bPreferItem && PlaceBlock(I)) SharedOf[I] = &P; else if (Item) { P.Sheet = FMCMotePicture::Items; P.Lo = Item->Min; P.Hi = Item->Max; SharedOf[I] = &P; } else ++Lost;
			}
			auto Next = [&]() -> const FMCMotePicture* { const int32 I = F.Get<uint16>(); return SharedOf.IsValidIndex(I) ? SharedOf[I] : nullptr; };
			Blocks.SetNum(F.Get<int32>()); for (FBlockLook& L : Blocks) { L.Picture = Next(); L.Flags = F.Get<uint8>(); L.TintBy = F.Get<uint8>(); L.Color = F.Rgb(); L.Dust = F.Rgb(); }
			Items.SetNum(F.Get<int32>()); for (auto& I : Items) for (int32 C = F.Get<uint8>(); C > 0; --C) I.Add(Next()); if (Lost) UE_LOG(LogMCUnreal, Warning, TEXT("PARTICLES: %d pictures are in no sheet"), Lost);
		}
		bool PlaceBlock(int32 I) { const int32 Tile = MCAtlas().Find(SharedNames[I]); if (Tile < 0) return false; FMCMotePicture& P = Shared[I]; P.Sheet = FMCMotePicture::Blocks; MCAtlas().FrameUV((uint16)Tile, 0, P.Lo.X, P.Lo.Y, P.Hi.X, P.Hi.Y); return true; }
		const FBlockLook& Look(uint32 State) const { static const FBlockLook None; return Blocks.IsValidIndex((int32)State) ? Blocks[(int32)State] : None; }
	};
	FLibrary& Library() { static FLibrary L; return L; }

	const FMCPhysWorld& Solid()
	{
		static const FMCPhysWorld W = [] { FMCPhysWorld N; N.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C = GConn.Get(); return C ? C->GetBlockStateAt(X, Y, Z) : 0; }; N.IsChunkLoaded = [](int32 CX, int32 CZ) { const UMCConnection* C = GConn.Get(); return C && C->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); }; return N; }();
		return W;
	}
	FIntVector Cell(const FVector& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); }
	const FMCPhysState& PhysAt(const FVector& P) { return FMCPhysicsData::Get().State(MCMoteWorld::State(P)); }
	int32 Colour(const FBlockLook& L, const FVector& P)
	{
		if (L.TintBy < 2) return L.TintBy ? L.Color : 0xFFFFFF; const UMCWorldManager* WM = GOurWorld.Get(); const auto Biomes = MCBiomeColors(); if (!WM || !Biomes) return 0xFFFFFF;
		FIntVector C = Cell(P); if (L.TintBy == 6) --C.Y; const int32 Here = WM->GetBiomeId(C.X, C.Y, C.Z); FIntVector Sum(0);
		for (int32 I = 0; I < 25; ++I) // the average of 5 x 5 blocks
		{
			const int32 X = C.X + I % 5 - 2, Z = C.Z + I / 5 - 2, Id = FMath::Max(WM->GetBiomeId(X, C.Y, Z), -1), B = Id < 0 ? Here : Id; FColor K(145, 189, 89);
			if (Biomes->Grass.IsValidIndex(B)) K = L.TintBy == 3 ? Biomes->Foliage[B] : L.TintBy == 4 ? Biomes->Dry[B] : L.TintBy == 5 ? Biomes->Water[B] : MCBiome_GrassAt(*Biomes, B, X, Z); Sum += FIntVector(K.R, K.G, K.B);
		}
		return Sum.X / 25 << 16 | Sum.Y / 25 << 8 | Sum.Z / 25;
	}
}

FMCMoteSpec::FMCMoteSpec(const TCHAR* Name) { FString N(Name); N.RemoveFromStart(TEXT("minecraft:")); const int32* I = Library().Numbers.Find(N); Type = I ? *I : -1; }
FString MCParticles::SpriteName(uint32 State) { const FLibrary& L = Library(); const FMCMotePicture* P = L.Look(State).Picture; return P && P != &L.Missing ? L.SharedNames[(int32)(P - L.Shared.GetData())] : FString(); }
void MCParticles_AtlasChanged() { FLibrary& L = Library(); for (int32 I = 0; I < L.Shared.Num(); ++I) if (L.Shared[I].Sheet == FMCMotePicture::Blocks) L.PlaceBlock(I); }

namespace MCMoteWorld
{
	uint32 State(const FVector& P) { const FIntVector C = Cell(P); return Solid().GetState(C.X, C.Y, C.Z); }
	bool IsAir(uint32 S) { return !S || (Library().Look(S).Flags & LookAir); } bool IsAir(const FVector& P) { return IsAir(State(P)); }
	bool Crumbles(uint32 S) { return Library().Look(S).Flags & LookCrumbles; } bool Unseen(uint32 S) { return Library().Look(S).Flags & LookUnseen; } bool Piston(uint32 S) { return Library().Look(S).Flags & LookPiston; }
	bool Is(uint32 S, const TCHAR* Name) { const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B && B->Name == Name; }
	int32 Fluid(const FVector& P) { return PhysAt(P).Fluid; }
	bool FluidSource(const FVector& P) { const FMCPhysState& S = PhysAt(P); return S.Fluid && S.Amount == 8 && !S.Falling; }
	float FluidTop(const FVector& P) { const FMCPhysState& S = PhysAt(P); return !S.Fluid ? 0 : PhysAt(P + FVector(0, 1, 0)).Fluid == S.Fluid ? 1.0f : S.Amount / 9.0f; }
	double SolidTop(const FVector& P)
	{
		const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = PhysAt(P); const FMCVoxelShape& V = D.Shape(S.Collision); if (V.IsEmpty()) return -1;
		const FIntVector C = Cell(P); const FVector Off = S.Has(MCPHYS_COLLISION_OFFSET) ? FMCPhysicsData::ShapeOffset(S, C.X, C.Z) : FVector::ZeroVector, In = P - FVector(C) - Off;
		const int32 X = Algo::UpperBound(V.C[0], In.X) - 1, Z = Algo::UpperBound(V.C[2], In.Z) - 1; for (int32 Y = V.C[1].Num() - 2; Y >= 0; --Y) if (V.IsFull(X, Y, Z)) return V.C[1][Y + 1] + Off.Y; return -1;
	}
	int32 Light(const FVector& P)
	{
		const FIntVector C = Cell(P); const UMCWorldManager* WM = GOurWorld.Get(); if (!WM || !Solid().IsChunkLoaded(C.X >> 4, C.Z >> 4)) return 240 << 16; // nothing there yet: daylight
		const FMCRenderState& S = FMCModelStore::Get().State(WM->GetStateId(C.X, C.Y, C.Z)); if (S.Flags & FMCRenderState::Emissive) return 240 << 16 | 240;
		return FMath::Max<int32>(WM->GetBlockLight(C.X, C.Y, C.Z), S.LightEmission) << 4 | (FMCEnvironment::Get().HasSkyLight() ? (int32)WM->GetSkyLight(C.X, C.Y, C.Z) : 0) << 20;
	}
	FVector Bump(const FVector& P, float Width, const FVector& Way) { const double H = Width / 2; return FMCPlayerPhysics::CollideBox(Solid(), FBox3d(P - FVector(H, 0, H), P + FVector(H, Width, H)), Way); }
	bool Entity(int32 Id, FVector& P) { FVector Speed; bool bSilent; return MCSound_Entity(Id, P, Speed, bSilent); }
	bool Player(const FVector& P, double Within, FVector& At, FVector& Speed)
	{
		double Best = Within * Within; bool bAny = false; auto See = [&](const FVector& Q, const FVector& V) { if (const double D = FVector::DistSquared(P, Q); D < Best) { Best = D; At = Q; Speed = V; bAny = true; } };
		if (!GMCPlayer.bSpectator) See(GMCPlayer.Pos, GMCPlayer.Delta); if (const UMCConnection* C = GConn.Get()) for (const auto& E : C->EntityStore.Entities) if (E.Value.TypeName.EndsWith(TEXT(":player"))) See(E.Value.GetRenderPos(), E.Value.Delta);
		return bAny;
	}
	int32 BlockTint(uint32 S, const FVector& P) { return Colour(Library().Look(S), P); } int32 DustTint(uint32 S, const FVector& P) { const FBlockLook& L = Library().Look(S); return L.TintBy > 1 ? Colour(L, P) : L.Dust; }
	const FMCMotePicture* Picture(uint32 S) { const FMCMotePicture* P = Library().Look(S).Picture; return P ? P : &Library().Missing; }
	const FMCMotePicture* ItemPicture(int32 Id) { const FLibrary& L = Library(); const FMCMotePicture* P = L.Items.IsValidIndex(Id) && L.Items[Id].Num() ? L.Items[Id][Int(0, L.Items[Id].Num() - 1)] : nullptr; return P ? P : &L.Missing; }
	void Sound(const FVector& P, const TCHAR* Name, EMCSoundSource Source, float Volume, float Pitch, bool bLate) { MCSoundManager::Play(Name, Source, P, Volume, Pitch, bLate); }
}

// ---------------------------------------------------------------------- their life

namespace
{
	constexpr int32 Crowd = 16384; // more than this never fly at once
	TArray<FMCMote> Flying[(int32)EMCMoteGroup::Num], Coming; TMap<const FMCMoteKind*, int32> Alive; uint32 NextId = 0; // Alive: only of kinds with a limit
	struct FCloud { int32 Eid, Left; FMCMoteSpec Spec; float Width, Height; }; TArray<FCloud> Clouds;
	struct FBang { FVector At; float Radius; int32 Blocks; TArray<FMCExplosionParticle> Kinds; }; TArray<FBang> Bangs;

	void Move(FMCMote& M)
	{
		const FMCMoteKind& K = *M.Kind; M.V.Y -= M.Fall; const FVector Want = M.V; const double Far = Want.SizeSquared();
		if (!M.bBlocked)
		{
			const FVector Got = K.bGhost || Far == 0 || Far > 10000 ? Want : MCMoteWorld::Bump(M.P, M.Box, Want); M.P += Got; M.bGrounded = Want.Y < 0 && Got.Y != Want.Y; if (Got.X != Want.X) M.V.X = 0; if (Got.Z != Want.Z) M.V.Z = 0;
			if (FMath::Abs(Want.Y) >= 1e-5 && FMath::Abs(Got.Y) < 1e-5) M.bBlocked = true; // it lies: from now on it costs nothing
		}
		const double Side = M.Keep * (K.bSpreads && M.P.Y == M.Was.Y ? 1.1 : 1.0) * (M.bGrounded ? K.Rub : 1.0); M.V *= FVector(Side, M.Keep, Side);
	}
	void Live(FMCMote& M)
	{
		const FMCMoteKind& K = *M.Kind; M.Was = M.P; M.TurnWas = M.Turn; if (++M.Age > M.Life) { M.bDead = true; return; } if (K.Fly) K.Fly(M); else Move(M);
		if (K.Film == EMCFilm::Play) M.Picture = (*M.Film)[FMath::Clamp((int32)((int64)M.Age * (M.Film->Num() - 1) / FMath::Max(M.Life, 1)), 0, M.Film->Num() - 1)]; if (K.Step) K.Step(M);
	}
	void Swarm(FCloud& C) // around the middle of the entity, thrown outwards and up
	{
		FVector P; if (!MCMoteWorld::Entity(C.Eid, P)) { C.Left = 0; return; } --C.Left; const FVector Size(C.Width, C.Height, C.Width);
		for (int32 I = 0; I < 16; ++I) if (const FVector D = Swing3(1); D.SizeSquared() <= 1) MCParticles::Add(C.Spec, P + FVector(0, C.Height / 2, 0) + D * Size / 4, D + FVector(0, 0.2, 0));
	}
	template <class T, class F> const T* Lot(const TArray<T>& From, F Weight) // one of them, by weight
	{
		int32 Sum = 0; for (const T& X : From) Sum += Weight(X); if (Sum <= 0) return nullptr; int32 N = Int(0, Sum - 1); for (const T& X : From) if ((N -= Weight(X)) < 0) return &X; return nullptr;
	}
	void Bang()
	{
		int32 All = 0; for (const FBang& B : Bangs) All += B.Blocks;
		for (int32 I = FMath::Min(All, 512); I > 0; --I)
		{
			const FBang* B = Lot(Bangs, [](const FBang& X) { return X.Blocks; }); const FMCExplosionParticle* K = B ? Lot(B->Kinds, [](const FMCExplosionParticle& X) { return X.Weight; }) : nullptr; if (!K) continue;
			const FVector Way = Stream().GetUnitVector(); const float Out = FMath::Pow(Unit(), 1.0f / 3.0f); const FVector Local = Way * Out * B->Radius; // evenly within the ball; close to the middle it is thrown harder
			if (MCMoteWorld::IsAir(B->At + Local)) MCParticles::Add(K->Particle, B->At + Local * K->Scaling, Way * (0.5f * Unit() * Unit() / (Out + 0.1f) + 0.3f) * K->Speed);
		}
		Bangs.Reset();
	}
	bool Full(const FMCMoteKind& K) { return K.Most && Alive.FindRef(&K) >= K.Most; }
}

bool MCParticles::Make(const FMCMoteSpec& Spec, const FVector& Pos, const FVector& Vel, FMCMote& M)
{
	const FLibrary& L = Library(); if (!L.Kinds.IsValidIndex(Spec.Type) || !GConn.IsValid()) return false; const FListed& Of = L.Kinds[Spec.Type]; const FMCMoteKind* K = Of.Kind; if (!K || Full(*K)) return false;
	M.Kind = K; M.Film = &Of.Film; M.Picture = Of.Film[K->Film == EMCFilm::One ? Int(0, Of.Film.Num() - 1) : 0]; M.P = M.Was = M.Home = Pos; M.Fall = K->Fall; M.Keep = K->Keep; M.Box = K->Box; M.Size = Range(0.1f, 0.2f); M.Life = (int32)(4 / Range(0.1f, 1));
	if (K->Start) K->Start(M, { Spec, Vel }); M.Was = M.P; M.TurnWas = M.Turn; return !M.bDead;
}
void MCParticles::Put(FMCMote&& M) { if (!M.Kind || Full(*M.Kind)) return; if (M.Kind->Most) ++Alive.FindOrAdd(M.Kind); M.Id = ++NextId; Coming.Add(MoveTemp(M)); }

void MCParticles::Tick(UWorld* W, UMCConnection* C)
{
	if (GConn.Get() != C) { Clear(); GConn = C; } GOurWorld = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; if (!C) return; Bang();
	for (TArray<FMCMote>& G : Flying) { for (FMCMote& M : G) Live(M); G.RemoveAll([](const FMCMote& M) { if (M.bDead && M.Kind->Most) --Alive.FindOrAdd(M.Kind); return M.bDead; }); }
	for (int32 I = 0, N = Clouds.Num(); I < N; ++I) { FCloud Now = Clouds[I]; Swarm(Now); Clouds[I].Left = Now.Left; } Clouds.RemoveAll([](const FCloud& X) { return X.Left <= 0; });
	TArray<FMCMote> New = MoveTemp(Coming); Coming.Reset();
	for (FMCMote& M : New) // the last quarter of the room fills up more and more slowly
	{
		TArray<FMCMote>& G = Flying[(int32)M.Kind->Group]; const float Room = 4.0f * (Crowd - G.Num()) / Crowd; if (Room >= 1 || Unit() < Room * FMath::Max(Room, 0.0f)) G.Add(MoveTemp(M)); else if (M.Kind->Most) --Alive.FindOrAdd(M.Kind);
	}
}
void MCParticles::Clear() { for (auto& G : Flying) G.Reset(); Coming.Reset(); Clouds.Reset(); Bangs.Reset(); Alive.Reset(); }
int32 MCParticles::Count(EMCMoteGroup G) { return Flying[(int32)G].Num(); }
int32 MCParticles::Count() { int32 N = 0; for (const auto& G : Flying) N += G.Num(); return N; }

// ---------------------------------------------------------------------- ways into the world

void MCParticles::Add(const FMCMoteSpec& Spec, const FVector& P, const FVector& V, bool bAnyway, bool bImportant)
{
	const FLibrary& L = Library(); if (!L.Kinds.IsValidIndex(Spec.Type)) return; const FListed& K = L.Kinds[Spec.Type];
	static const TMap<FString, const TCHAR*> Fire = { { TEXT("large_smoke"), TEXT("large_smoke") }, { TEXT("campfire_cosy_smoke"), TEXT("campfire_smoke") }, { TEXT("campfire_signal_smoke"), TEXT("campfire_smoke") }, { TEXT("lava"), TEXT("lava") } };
	if (const TCHAR* const* Real = Fire.Find(K.Name)) MCUltraFx_Particle(*Real, P, V); // real smoke and sparks, only on Realistic
	if (!bAnyway && !K.bAnyway)
	{
		int32 Less = (int32)GMCOptions.Get(TEXT("particles")); if (Less == 2 && bImportant && Unit() < 0.1f) Less = 1; if (Less == 2 || (Less == 1 && Unit() < 1 / 3.0f) || FVector::DistSquared(GEye, P) > 1024) return; // All, Decreased, Minimal; within 32 blocks
	}
	FMCMote M; if (Make(Spec, P, V, M)) Put(MoveTemp(M));
}
void MCParticles::Add(const FString& Kind, const FVector& P, const FVector& V) { Add(FMCMoteSpec(*Kind), P, V); }

void MCParticles::Emitter(int32 Eid, const FMCMoteSpec& Spec, int32 Ticks)
{
	const UMCConnection* C = GConn.Get(); if (!C) return; const FMCEntityRecord* E = C->EntityStore.Find(Eid); const FVector2f S = E ? FMCGameplayData::Get().EntitySize(E->TypeName) : FVector2f(0.6f, GMCPlayer.Height());
	FCloud N{ Eid, Ticks, Spec, S.X, S.Y }; Swarm(N); if (N.Left > 0) Clouds.Add(N);
}

namespace
{
	struct FOutline { const FMCVoxelShape* Shape; FVector Off; explicit FOutline(uint32 State, const FIntVector& At) { const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = D.State(State); Shape = &D.Outline(State); Off = S.Has(MCPHYS_OUTLINE_OFFSET) ? FMCPhysicsData::ShapeOffset(S, At.X, At.Z) : FVector::ZeroVector; }
		FVector Lo() const { return FVector(Shape->C[0][0], Shape->C[1][0], Shape->C[2][0]) + Off; } FVector Hi() const { return FVector(Shape->C[0].Last(), Shape->C[1].Last(), Shape->C[2].Last()) + Off; } };
	void Crumb(uint32 State, const FVector& P, const FVector& V, float Weaker = 1)
	{
		static const FMCMoteSpec Kind(TEXT("block")); FMCMoteSpec S = Kind; S.State = State; FMCMote M; if (!MCParticles::Make(S, P, V, M)) return;
		if (Weaker != 1) { M.V = (M.V - FVector(0, 0.1, 0)) * Weaker + FVector(0, 0.1, 0); M.Size *= 0.6f; M.Box *= 0.6f; } MCParticles::Put(MoveTemp(M));
	}
	int32 CrumbBox(uint32 State, const FIntVector& At, const FVector& Lo, const FVector& Hi, TFunctionRef<bool(const FVector&)> Inside) // a grid of crumbs a quarter of a block apart, at least two in each direction; how many
	{
		const FVector Size = Hi - Lo; FIntVector N; for (int32 A = 0; A < 3; ++A) N[A] = FMath::Clamp(FMath::CeilToInt32(Size[A] * 4 - 1e-6), 2, 4); int32 Made = 0;
		for (int32 I = 0; I < N.X * N.Y * N.Z; ++I) { const FVector Share = (FVector(I % N.X, I / N.X % N.Y, I / N.X / N.Y) + 0.5) / FVector(N), P = Lo + Share * Size; if (Inside(P)) { Crumb(State, FVector(At) + P, Share - 0.5); ++Made; } }
		return Made;
	}
}
void MCParticles::DestroyBlock(const FIntVector& At, uint32 State)
{
	if (MCMoteWorld::IsAir(State) || !MCMoteWorld::Crumbles(State)) return; const FOutline O(State, At); const FMCVoxelShape& S = *O.Shape; if (S.IsEmpty()) return;
	const int32 Made = CrumbBox(State, At, O.Lo(), O.Hi(), [&](const FVector& P) { const FVector Q = P - O.Off; return S.IsFull(Algo::UpperBound(S.C[0], Q.X) - 1, Algo::UpperBound(S.C[1], Q.Y) - 1, Algo::UpperBound(S.C[2], Q.Z) - 1); });
	if (Made >= 12) return; // a thin shape slips through the grid: then every part of it gives its own
	for (int32 X = 0; X + 1 < S.C[0].Num(); ++X) for (int32 Y = 0; Y + 1 < S.C[1].Num(); ++Y) for (int32 Z = 0; Z + 1 < S.C[2].Num(); ++Z) if (S.IsFull(X, Y, Z)) CrumbBox(State, At, FVector(S.C[0][X], S.C[1][Y], S.C[2][Z]) + O.Off, FVector(S.C[0][X + 1], S.C[1][Y + 1], S.C[2][Z + 1]) + O.Off, [](const FVector&) { return true; });
}
void MCParticles::HitBlock(const FIntVector& At, int32 Face, uint32 State) // one small crumb just before the side that is hit
{
	if (MCMoteWorld::IsAir(State) || MCMoteWorld::Unseen(State) || !MCMoteWorld::Crumbles(State)) return; const FOutline O(State, At); if (O.Shape->IsEmpty()) return;
	const FVector Lo = O.Lo(), Hi = O.Hi(); FVector P; for (int32 A = 0; A < 3; ++A) P[A] = Range(Lo[A] + 0.1f, Hi[A] - 0.1f); const int32 Axis = Face < 2 ? 1 : Face < 4 ? 2 : 0; P[Axis] = Face & 1 ? Hi[Axis] + 0.1 : Lo[Axis] - 0.1; Crumb(State, FVector(At) + P, FVector::ZeroVector, 0.2f);
}
void MCParticles::Brush(const FVector& At, int32 Face, uint32 State, const FVector& View, bool bRightArm) // dust to the side the brush sweeps to
{
	if (MCMoteWorld::Unseen(State) || !MCMoteWorld::Crumbles(State)) return; FVector Side(View.Z, 0, -View.X); // on the floor and the ceiling: across the view
	if (Face >= 2 && Face < 6) { static const FVector Along[] = { FVector(1, 0, -0.1), FVector(-1, 0, 0.1), FVector(-0.1, 0, -1), FVector(0.1, 0, 1) }; Side = Along[Face - 2]; }
	FMCMoteSpec S(TEXT("block")); S.State = State; for (int32 N = Int(7, 11); N > 0; --N) Add(S, At, Side * FVector(Unit(), 0, Unit()) * (bRightArm ? 3 : -3));
}
void MCParticles::Explosion(const FVector& At, float Radius, int32 Blocks, const TArray<FMCExplosionParticle>& Kinds) { MCUltraFx_Explosion(At, Radius); if (Kinds.Num()) Bangs.Add({ At, Radius, Blocks, Kinds }); }

void MCParticles::PickupItem(int32 ItemEid, int32 Taker)
{
	const UMCConnection* C = GConn.Get(); const FMCEntityRecord* E = C ? C->EntityStore.Find(ItemEid) : nullptr; FVector To; if (!E || !E->TypeName.EndsWith(TEXT(":item")) || !MCMoteWorld::Entity(Taker, To)) return;
	const FMCMetaValue* Stack = nullptr; for (const auto& V : E->Metadata) if (V.Value.SerializerId == 7) Stack = &V.Value; if (!Stack || Stack->ItemCount <= 0) return; // 7: an item
	static const FMCMoteKind Kind = [] { FMCMoteKind K; K.Group = EMCMoteGroup::Items; K.Fly = [](FMCMote& M)
	{
		FMCMoteMore& X = *M.More; X.AimWas = X.Aim; FVector P; if (!MCMoteWorld::Entity(X.Taker, P)) return; const UMCConnection* Cn = GConn.Get(); const FMCEntityRecord* Who = Cn ? Cn->EntityStore.Find(X.Taker) : nullptr; X.Aim = P + FVector(0, (Who ? MCEntity_EyeHeight(*Who) : GMCPlayer.EyeHeight()) / 2, 0);
	}; return K; }();
	FMCMote M; M.Kind = &Kind; M.P = M.Was = E->GetRenderPos(); M.Life = 2; M.More = MakeShared<FMCMoteMore>(); FMCMoteMore& X = *M.More; X.Taker = Taker; X.Item = Stack->ItemId; X.Count = Stack->ItemCount; X.ItemAge = E->Anim.AgeTicks + 1.0f; X.ItemBob = E->Anim.BobOffset;
	const int32 L = MCMoteWorld::Light(M.P + FVector(0, 0.2, 0)); X.Light = FVector2D(L & 255, L >> 16); Kind.Fly(M); X.AimWas = X.Aim; Put(MoveTemp(M));
}

bool MCParticles::Read(FMCReader& R, FMCMoteSpec& O, UMCConnection& Conn)
{
	O = FMCMoteSpec(); O.Type = R.ReadVarInt(); const FLibrary& L = Library(); if (!L.Kinds.IsValidIndex(O.Type)) return false;
	switch (L.Kinds[O.Type].Form)
	{
	case FormState: O.State = (uint32)R.ReadVarInt(); break;
	case FormItem: O.ItemId = R.ReadVarInt(); R.ReadVarInt(); return FMCEntityStore::SkipDataComponentPatch(R, Conn.EntityStore.Registries);
	case FormDust2: O.Color = R.ReadInt(); O.ToColor = R.ReadInt(); O.Scale = R.ReadFloat(); break;
	case FormDust: O.Color = R.ReadInt(); O.Scale = R.ReadFloat(); break;
	case FormEffect: O.Color = R.ReadInt(); O.Power = R.ReadFloat(); break;
	case FormColor: O.Color = R.ReadInt(); break;
	case FormPower: O.Power = R.ReadFloat(); break;
	case FormRoll: O.Roll = R.ReadFloat(); break;
	case FormRadius: O.Radius = R.ReadFloat(); break;
	case FormPop: O.PopChance = R.ReadFloat(); break;
	case FormDelay: O.Delay = R.ReadVarInt(); break;
	case FormSteam: O.WaterBlocks = R.ReadInt(); O.BaseScale = R.ReadFloat(); break;
	case FormGeyser: O.WaterBlocks = R.ReadInt(); break;
	case FormTrail: { double At[3]; for (double& A : At) A = R.ReadDouble(); O.Target = FVector(At[0], At[1], At[2]); O.Color = R.ReadInt(); O.Duration = R.ReadVarInt(); break; }
	case FormSignal:
		if (R.ReadVarInt()) { O.TargetEntity = R.ReadVarInt(); O.TargetYOffset = R.ReadFloat(); }
		else { const int64 B = R.ReadLong(); O.Target = FVector((double)(B >> 38), (double)(B << 52 >> 52), (double)(B << 26 >> 38)) + 0.5; } // a block: 26 bits x, 26 bits z, 12 bits y
		O.Duration = R.ReadVarInt(); break;
	default: break;
	}
	return true;
}
void MCParticles::Packet(FMCReader& R, UMCConnection& Conn)
{
	GConn = &Conn; FMCMoteSpec O; if (!Read(R, O, Conn)) return; const bool bAnyway = R.ReadBool(), bImportant = R.ReadBool(); double At[3]; for (double& A : At) A = R.ReadDouble(); float F[6]; for (float& X : F) X = R.ReadFloat(); // place, how far around it, speed
	const FVector P(At[0], At[1], At[2]), Around(F[0], F[1], F[2]), Speed(F[3], F[4], F[5]); const int32 N = R.ReadVarInt(), Way = R.ReadVarInt(); if (!N) { Add(O, P, Speed * Around, bAnyway, bImportant); return; } // none: one, and the first three numbers are its direction
	for (int32 I = FMath::Min(N, Crowd); I > 0; --I) // Way 0: a cloud, thicker in the middle, flying anywhere; 1 and 2: evenly in a box, 2 at different speeds
	{
		const FVector Bells(Bell(), Bell(), Bell()), Evens(Unit(), Unit(), Unit()); Add(O, P + (Way ? Evens : Bells) * Around, Way == 0 ? Speed * FVector(Bell(), Bell(), Bell()) : Way == 1 ? Speed : Speed * FVector(Unit(), Unit(), Unit()), bAnyway, bImportant);
	}
}

// ---------------------------------------------------------------------- drawing

void FMCMoteDraw::Quad(const FMCMote& M, const FQuat& Q, const FVector& At, float Pt)
{
	const FMCMoteKind& K = *M.Kind; const FMCMotePicture& Pic = *M.Picture; if (M.Alpha < 0.1f) return; const bool bSoft = K.Look == EMCMoteLook::Soft || (K.Look == EMCMoteLook::AsPicture && Pic.bSoft); const float T = M.T(Pt); float Size = M.Size;
	switch (K.Grow) { case EMCGrow::Pop: Size *= FMath::Clamp(T * 32, 0.0f, 1.0f); break; case EMCGrow::Half: Size *= 1 - T * T / 2; break; case EMCGrow::Away: Size *= 1 - T * T; break; case EMCGrow::Swell: Size *= 1 - FMath::Square(1 - T); break; case EMCGrow::Fade: Size *= 1 - T / 1.5f; break; default: break; }
	FVector2f Lo = Pic.Lo, Hi = Pic.Hi; if (K.Step && K.Look == EMCMoteLook::AsPicture && M.More) { const FVector2f D = Hi - Lo; Lo += D * M.More->Uv; Hi = Lo + D / 4; } // crumbs show a quarter of the picture
	if (Pic.Frames > 1) { const float Down = (float)(Time % Pic.Frames) * Pic.FrameStep; Lo.Y += Down; Hi.Y += Down; }
	int32 L = K.Glow == EMCGlow::Bright ? 240 << 16 | 240 : K.Glow == EMCGlow::Own ? (int32)M.D : MCMoteWorld::Light(M.P); if (K.Glow == EMCGlow::Lit) L |= 240; else if (K.Glow == EMCGlow::Brighter || K.Glow == EMCGlow::Late) L = (L & 0xFF0000) | FMath::Min((L & 255) + (int32)(240 * FMath::Clamp(K.Glow == EMCGlow::Late ? FMath::Pow(M.T(), 4) : T, 0.0f, 1.0f)), 240);
	auto Byte = [](float V) { return (uint8)(FMath::Clamp(V, 0.0f, 1.0f) * 255); }; const FColor C(Byte(M.Tint.X), Byte(M.Tint.Y), Byte(M.Tint.Z), bSoft ? Byte(M.Alpha) : 255); FMCModelMesh& Out = Mesh[Pic.Sheet * 2 + bSoft]; const int32 B = Out.P.Num();
	auto Real = [](const FVector& V) { return FVector(V.X, V.Z, V.Y); }; const FVector X = Q.RotateVector(FVector(Size, 0, 0)), Y = Q.RotateVector(FVector(0, Size, 0)), N = Real(Q.RotateVector(FVector::ZAxisVector));
	for (int32 I = 0; I < 4; ++I) { const bool bRight = I < 2, bUp = I == 1 || I == 2; Out.P.Add(Real(At + (bRight ? X : -X) + (bUp ? Y : -Y)) * 100 + Shift); Out.N.Add(N); Out.UV.Add(FVector2D(bRight ? Hi.X : Lo.X, 1 - (bUp ? Lo.Y : Hi.Y))); Out.C.Add(C); Out.L.Add(FVector2D(L & 255, L >> 16)); }
	Out.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
}

namespace
{
	void DrawItem(const FMCMote& M, FMCMoteDraw& Out, float Pt) // faster and faster to whoever took it, with its shadow
	{
		const FMCMoteMore& X = *M.More; const FVector At = FMath::Lerp(M.P, FMath::Lerp(X.AimWas, X.Aim, (double)Pt), (double)FMath::Square((M.Age + Pt) / 3)); FMCPose P; const FVector Rel = At - Out.Eye; P.Translate(Rel.X, Rel.Y, Rel.Z); MCItemEntity_Emit(X.Item, X.Count, X.ItemAge, X.ItemBob, X.Light, P, *Out.Models);
		if (const UMCWorldManager* WM = GOurWorld.Get()) { FMCModelMesh& Sh = Out.Models->FindOrAdd(TEXT("misc/shadow|a")); const int32 First = Sh.P.Num(); MCEntityShadow_Draw(WM->GetWorld(), At, Out.Eye, 0.15f, 0.75f, Sh); for (int32 I = First; I < Sh.P.Num(); ++I) Sh.P[I] += FVector(Rel.X, Rel.Z, Rel.Y) * 100; }
	}
	UMaterialInterface* Skin(int32 I) // three sheets, each cut out and see-through; the see-through ones with the veil of the fog
	{
		static const TCHAR* Files[] = { TEXT("mcparticles"), TEXT("mcblocks"), TEXT("mcitemsprites") }; static TMap<UMaterialInterface*, UMaterialInterface*> Veiled; const bool bSoft = I & 1; UMaterialInterface* M = MCWorldTextureMaterial(Files[I / 2], bSoft, bSoft); auto* D = bSoft ? Cast<UMaterialInstanceDynamic>(M) : nullptr; if (!D) return M;
		if (UMaterialInterface** V = Veiled.Find(M)) return *V; auto* N = UMaterialInstanceDynamic::Create(D->GetMaterial(), GetTransientPackage()); N->CopyParameterOverrides(D); N->SetScalarParameterValue(TEXT("Veil"), 1.0f); N->AddToRoot(); return Veiled.Add(M, N);
	}
	struct FStage { TWeakObjectPtr<AActor> Actor; TWeakObjectPtr<UProceduralMeshComponent> Quads, Models; bool bUsed[6] = {}; int32 ModelSections = 0; // what stands in the level
		bool Ready(UWorld* W)
		{
			if (Actor.IsValid() && Actor->GetWorld() == W) return true; AActor* A = W->SpawnActor<AActor>(); if (!A) return false; *this = FStage(); Actor = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent();
			for (TWeakObjectPtr<UProceduralMeshComponent>* Slot : { &Quads, &Models }) { UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent(); *Slot = M; } return true;
		} } GStage;
}

void MCParticles::Draw(UWorld* W, float Pt)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return; const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation(); GEye = FVector(Cam.X, Cam.Z, Cam.Y) / 100;
	const int32 Bodies = Count(EMCMoteGroup::Items) + Count(EMCMoteGroup::Guardians); if (!GStage.Actor.IsValid() && !Count(EMCMoteGroup::Quads) && !Bodies) return; if (!GStage.Ready(W)) return;
	const FVector Org = FVector(FMath::Floor(Cam.X / 1600), FMath::Floor(Cam.Y / 1600), FMath::Floor(Cam.Z / 1600)) * 1600; GStage.Actor->SetActorLocation(Org); FMCMoteDraw D; D.Shift = Cam - Org; D.Eye = GEye; D.Time = FMCEnvironment::Get().GetGameTime(); D.Face = FQuat(FVector::YAxisVector, FMath::DegreesToRadians(270 - Rot.Yaw)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Rot.Pitch));
	FQuat Upright(0, D.Face.Y, 0, D.Face.W); Upright.Normalize(); FMCCullFrustum See = MCView_CullFrustum(PC); See.Eye -= See.Fwd * 3.0; // a little behind the eye: a large one must not vanish at the edge
	TArray<TPair<uint64, int32>> Whose[6]; // which corners belong to which mote: DLSS and TSR then know how it moves, without that crumbs leave ghosts
	for (FMCMote& M : Flying[(int32)EMCMoteGroup::Quads])
	{
		if (M.P.ContainsNaN() || M.Was.ContainsNaN() || !See.HasPoint(M.P)) continue; const FMCMoteKind& K = *M.Kind; if (K.Paint) K.Paint(M, Pt); int32 Had[6]; for (int32 I = 0; I < 6; ++I) Had[I] = D.Mesh[I].P.Num();
		if (K.Draw) K.Draw(M, D, Pt); else { FQuat Q = K.bUpright ? Upright : D.Face; if (M.Turn != 0) Q = Q * FQuat(FVector::ZAxisVector, FMath::Lerp(M.TurnWas, M.Turn, Pt)); D.Quad(M, Q, FMath::Lerp(M.Was, M.P, (double)Pt) - D.Eye, Pt); }
		for (int32 I = 0; I < 6; I += 2) if (const int32 N = D.Mesh[I].P.Num() - Had[I]) Whose[I].Emplace((uint64)M.Id | 1ull << 62, N);
	}
	for (int32 I = 0; I < 6; ++I)
	{
		FMCModelMesh& O = D.Mesh[I]; if (MCGpuModels::On()) { if (!(I & 1) && O.P.Num()) MCGpuModels::Each(&Whose[I]); MCGpuModels::Mesh(O, Skin(I), Org, I & 1, false); continue; }
		UProceduralMeshComponent* C = GStage.Quads.Get(); if (!C) break; if (O.P.Num()) { C->CreateMeshSection(I, O.P, O.T, O.N, O.UV, O.L, {}, {}, O.C, TArray<FProcMeshTangent>(), false); if (!GStage.bUsed[I]) C->SetMaterial(I, Skin(I)); } else if (GStage.bUsed[I]) C->ClearMeshSection(I); GStage.bUsed[I] = O.P.Num() > 0;
	}
	if (UProceduralMeshComponent* C = GStage.Models.Get(); C && (Bodies || GStage.ModelSections))
	{
		FMCItemMeshes Ms; D.Models = &Ms; for (const FMCMote& M : Flying[(int32)EMCMoteGroup::Items]) DrawItem(M, D, Pt); for (const FMCMote& M : Flying[(int32)EMCMoteGroup::Guardians]) if (M.Kind->Draw) M.Kind->Draw(M, D, Pt);
		for (auto& X : Ms) for (FVector& P : X.Value.P) P += D.Shift; GStage.ModelSections = MCItemModels::Upload(C, Ms, GStage.ModelSections, 0, MCGpuModels::On() ? &Org : nullptr);
	}
}
