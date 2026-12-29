// See MCParticles.h. Java: c264 client/particle/{Particle,SingleQuadParticle,ParticleEngine,ParticleGroup,TrackingEmitter}.java, ClientLevel.java, ClientExplosionTracker.java.
#include "World/MCParticles.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Render/MCUltraFx.h"
#include "Entity/MCGpuModels.h"
#include "Render/MCAtlasLayout.h"
#include "Render/MCSectionGraph.h"

#include "Entity/MCEntityActor.h"
#include "Entity/MCEntityShadow.h" // MCEntityShadow_Build / FMCShadowQuad: the flying icon's ground shadow (ItemPickupParticleGroup.java:44)
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h" // Q485b: MCEntity_EyeHeight — EntityTypes eye height table
#include "Entity/MCVisualCtx.h" // MCVis_Quad: shadow quads into the item mesh map
#include "World/MCEnvironment.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h" // UWorld definition (W->GetSubsystem / GetFirstPlayerController / SpawnActor at MCParticles.cpp:447,466,474; MCEntityHitboxes.cpp:6 precedent)
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCBuffer.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCPhysics.h"
#include "ProceduralMeshComponent.h"
#include "Sound/MCSoundLoops.h"
#include "Sound/MCSoundManager.h"
#include "World/MCBlockRegistry.h"
#include "Player/MCActions.h"
#include "World/MCModels.h"
#include "World/MCWorldManager.h"

void MCPart_RegisterDrips(mcp::FRegister Reg);
void MCPart_RegisterSmoke(mcp::FRegister Reg);
void MCPart_RegisterWater(mcp::FRegister Reg);
void MCPart_RegisterMagic(mcp::FRegister Reg);
void MCPart_RegisterBlocks(mcp::FRegister Reg);
void MCPart_RegisterBlasts(mcp::FRegister Reg);
void MCPart_RegisterFireworks(mcp::FRegister Reg);
void MCPart_Add(mcp::Particle* P) { MCParticles::AddRaw(P); }
mcp::Particle* MCPart_Terrain(mcp::ClientLevel& level, double X, double Y, double Z, double XA, double YA, double ZA, uint32 State, int32 BlockX, int32 BlockY, int32 BlockZ);

using namespace mcp;

namespace
{
	TWeakObjectPtr<UMCConnection> GConn; TWeakObjectPtr<UMCWorldManager> GWM; ClientLevel GLevel; Camera GCam;
	int32 FloorI(double V) { return FMath::FloorToInt32(V); }

	// ------------------------------------------------------------------ data files
	struct FType { FString Name; bool bOverride = false; SpriteSet Sprites; ParticleProvider Provider = nullptr; };
	struct FLook { const TextureAtlasSprite* Sprite = nullptr; uint8 Flags = 0, Tint = 0; int32 Color = 0xFFFFFF, Dust = 0; };
	struct FData
	{
		TMap<FString, TextureAtlasSprite> Particle; TextureAtlasSprite Missing; TArray<TextureAtlasSprite> Tex; TArray<const TextureAtlasSprite*> TexPtr; TMap<const TextureAtlasSprite*, FString> TexNames;
		TArray<FType> Types; TMap<FString, int32> Ids; TArray<FLook> Looks; TArray<TArray<const TextureAtlasSprite*, TInlineAllocator<2>>> Items;
	};
	void LoadLooks(FData& D)
	{
		TArray<uint8> B; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/");
		if (!FFileHelper::LoadFileToArray(B, *(Dir + TEXT("mcparticlelooks.bin"))) || B.Num() < 16 || FMemory::Memcmp(B.GetData(), "MCT1", 4) != 0) { UE_LOG(LogMCUnreal, Error, TEXT("PARTICLES: no mcparticlelooks.bin (run Tools/java/run_dump_particles.sh)")); return; }
		// where the item sprites sit: names in mcitemmodels.bin, rectangles in mcitemsprites.bin
		TMap<FString, FVector4f> ItemRect; TArray<uint8> IM, IS;
		if (FFileHelper::LoadFileToArray(IM, *(Dir + TEXT("mcitemmodels.bin"))) && FFileHelper::LoadFileToArray(IS, *(Dir + TEXT("mcitemsprites.bin"))))
		{
			int32 H[3]; FMemory::Memcpy(H, IS.GetData(), 12); const uint16* R = reinterpret_cast<const uint16*>(IS.GetData() + 12); int32 O = 8;
			for (int32 i = 0; i < H[2]; ++i, R += 4) { const int32 N = IM[O++]; const FString Name(FUTF8ToTCHAR((const ANSICHAR*)&IM[O], N)); O += N; ItemRect.Add(Name, FVector4f((float)R[0] / H[0], (float)R[1] / H[1], (float)(R[0] + R[2]) / H[0], (float)(R[1] + R[3]) / H[1])); }
		}
		TMap<FString, int32> Tiles; for (int32 i = 0; i < GMCBlockRegistry.Tiles.Num(); ++i) Tiles.Add(GMCBlockRegistry.Tiles[i].Key, i);
		int32 O = 4; auto I32 = [&] { int32 V; FMemory::Memcpy(&V, &B[O], 4); O += 4; return V; }; auto U16 = [&] { uint16 V; FMemory::Memcpy(&V, &B[O], 2); O += 2; return V; }; auto Rgb = [&] { const int32 V = B[O] << 16 | B[O + 1] << 8 | B[O + 2]; O += 3; return V; };
		int32 Lost = 0; const int32 NS = I32(); D.Tex.SetNum(NS); D.TexPtr.Init(&D.Missing, NS);
		for (int32 i = 0; i < NS; ++i)
		{
			const int32 N = B[O++]; const FString Name(FUTF8ToTCHAR((const ANSICHAR*)&B[O], N)); O += N; TextureAtlasSprite& S = D.Tex[i]; D.TexNames.Add(&S, Name);
			const bool bItem = Name.StartsWith(TEXT("item/")); const int32* T = Tiles.Find(Name); const FVector4f* R = ItemRect.Find(Name);
			if (T && !(bItem && R)) { S.Atlas = ETexture::Blocks; MCAtlas().FrameUV((uint16)*T, 0, S.U0, S.V0, S.U1, S.V1); }
			else if (R) { S.Atlas = ETexture::Items; S.U0 = R->X; S.V0 = R->Y; S.U1 = R->Z; S.V1 = R->W; }
			else { ++Lost; continue; }
			D.TexPtr[i] = &S;
		}
		auto Of = [&](uint16 I) -> const TextureAtlasSprite* { return D.TexPtr.IsValidIndex(I) ? D.TexPtr[I] : nullptr; };
		D.Looks.SetNum(I32()); for (FLook& L : D.Looks) { L.Sprite = Of(U16()); L.Flags = B[O++]; L.Tint = B[O++]; L.Color = Rgb(); L.Dust = Rgb(); }
		D.Items.SetNum(I32()); for (auto& It : D.Items) for (int32 N = B[O++]; N > 0; --N) It.Add(Of(U16()));
		if (Lost) UE_LOG(LogMCUnreal, Warning, TEXT("PARTICLES: %d block or item sprites are in no atlas"), Lost);
	}
	FData& Data()
	{
		static FData D; static bool bLoaded = false; if (bLoaded) return D;
		bLoaded = true; TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/mcparticles.txt"))); const float Size = 512.0f;
		TArray<FString> W, Sp;
		for (int32 Pass = 0; Pass < 2; ++Pass) for (const FString& L : Lines) // the map must not grow while types point into it
		{
			L.ParseIntoArray(W, TEXT(" "));
			if (Pass == 0 && W.Num() == 8 && W[0] == TEXT("S"))
			{
				const int32 X = FCString::Atoi(*W[2]), Y = FCString::Atoi(*W[3]), Wd = FCString::Atoi(*W[4]), Ht = FCString::Atoi(*W[5]); TextureAtlasSprite S; S.Frames = FCString::Atoi(*W[6]); S.bTranslucent = W[7] == TEXT("1");
				S.U0 = X / Size; S.V0 = Y / Size; S.U1 = (X + Wd) / Size; S.V1 = (Y + Ht) / Size; S.FrameV = Ht / Size; D.Particle.Add(W[1], S);
			}
			else if (Pass == 1 && W.Num() == 4 && W[0] == TEXT("T"))
			{
				FType T; T.Name = W[1]; T.bOverride = W[2] == TEXT("1"); if (W[3] != TEXT("-")) { W[3].ParseIntoArray(Sp, TEXT(",")); for (const FString& N : Sp) if (const TextureAtlasSprite* S = D.Particle.Find(N)) T.Sprites.Sprites.Add(S); }
				if (!T.Sprites.Sprites.Num()) T.Sprites.Sprites.Add(&D.Missing);
				const FString Key = T.Name; D.Ids.Add(Key, D.Types.Add(MoveTemp(T))); // the arguments may be evaluated right to left: T is empty after the move
			}
		}
		LoadLooks(D);
		auto Reg = [&D = D](const TCHAR* Name, ParticleProvider P) { if (const int32* I = D.Ids.Find(Name)) D.Types[*I].Provider = P; else UE_LOG(LogMCUnreal, Warning, TEXT("PARTICLES: unknown type %s"), Name); };
		MCPart_RegisterDrips(Reg); MCPart_RegisterSmoke(Reg); MCPart_RegisterWater(Reg); MCPart_RegisterMagic(Reg); MCPart_RegisterBlocks(Reg); MCPart_RegisterBlasts(Reg); MCPart_RegisterFireworks(Reg);
		FString None; for (const FType& T : D.Types) if (!T.Provider) None += T.Name + TEXT(" ");
		UE_LOG(LogMCUnreal, Log, TEXT("PARTICLES: %d types, %d sprites, %d block states, without a provider: %s"), D.Types.Num(), D.Particle.Num(), D.Looks.Num(), None.IsEmpty() ? TEXT("none") : *None);
		return D;
	}
	const FLook& Look(uint32 State) { static const FLook None; const FData& D = Data(); return D.Looks.IsValidIndex((int32)State) ? D.Looks[(int32)State] : None; }

	const FMCPhysWorld& PhysWorld()
	{
		static FMCPhysWorld W; if (!W.GetState)
		{
			W.GetState = [](int32 X, int32 Y, int32 Z) -> uint32 { const UMCConnection* C = GConn.Get(); return C ? C->GetBlockStateAt(X, Y, Z) : 0; };
			W.IsChunkLoaded = [](int32 CX, int32 CZ) { const UMCConnection* C = GConn.Get(); return C && C->Chunks.Contains(((int64)CX << 32) | (uint32)CZ); };
		}
		return W;
	}
	int32 BiomeColor(int32 Kind, int32 X, int32 Y, int32 Z) // ClientLevel.calculateBlockTint, blend radius 2
	{
		const UMCWorldManager* WM = GWM.Get(); const auto Colors = MCBiomeColors(); if (!WM || !Colors) return 0xFFFFFF; int32 R = 0, G = 0, B = 0;
		for (int32 DZ = -2; DZ <= 2; ++DZ) for (int32 DX = -2; DX <= 2; ++DX)
		{
			int32 Id = WM->GetBiomeId(X + DX, Y, Z + DZ); if (Id < 0) Id = WM->GetBiomeId(X, Y, Z); FColor C(145, 189, 89);
			if (Colors->Grass.IsValidIndex(Id)) C = Kind == 2 ? MCBiome_GrassAt(*Colors, Id, X + DX, Z + DZ) : Kind == 3 ? Colors->Foliage[Id] : Kind == 4 ? Colors->Dry[Id] : Colors->Water[Id];
			R += C.R; G += C.G; B += C.B;
		}
		return (R / 25) << 16 | (G / 25) << 8 | (B / 25);
	}
	int32 TintOf(const FLook& L, double X, double Y, double Z) { return L.Tint == 0 ? 0xFFFFFF : L.Tint == 1 ? L.Color : L.Tint == 6 ? BiomeColor(2, FloorI(X), FloorI(Y) - 1, FloorI(Z)) : BiomeColor(L.Tint, FloorI(X), FloorI(Y), FloorI(Z)); }

	// ------------------------------------------------------------------ ParticleEngine
	using FOwned = TUniquePtr<Particle>;
	struct FEmitter { int32 Eid, Life, LifeTime; ParticleOptions Options; float W, H; RandomSource Random; };
	struct FBlast { FVector Center; float Radius; int32 Blocks; TArray<FMCExplosionParticle> Particles; };
	TArray<FOwned> Groups[(int32)ParticleRenderType::Num]; TArray<FOwned> ToAdd; TArray<FEmitter> Emitters; int32 Limits[(int32)ParticleLimit::Num] = {}; TArray<FBlast> Blasts;
	RandomSource& EngineRandom() { static RandomSource R; static bool b = false; if (!b) { b = true; R.SetSeed((int32)(FPlatformTime::Cycles() * 31u + 7u)); } return R; }

	void EmitterTick(FEmitter& E)
	{
		FVector P, D; bool bSilent; if (!MCSound_Entity(E.Eid, P, D, bSilent)) { E.Life = E.LifeTime; return; }
		for (int32 i = 0; i < 16; ++i)
		{
			const double XA = E.Random.NextFloat() * 2.0f - 1.0f; const double YA = E.Random.NextFloat() * 2.0f - 1.0f; const double ZA = E.Random.NextFloat() * 2.0f - 1.0f;
			if (XA * XA + YA * YA + ZA * ZA > 1.0) continue;
			MCParticles::Add(E.Options, FVector(P.X + E.W * (XA / 4.0), P.Y + E.H * (0.5 + YA / 4.0), P.Z + E.W * (ZA / 4.0)), FVector(XA, YA + 0.2, ZA));
		}
		++E.Life;
	}

	class FItemPickup : public MeshParticle // ItemPickupParticle
	{
	public:
		int32 Target, Life = 0; int32 ItemId = 0, Count = 1; float Age = 0, Offs = 0; FVector2D Light = FVector2D(240, 240); FVector To, ToO;
		FItemPickup(ClientLevel& L, const FVector& P, const FVector& V, int32 T) : MeshParticle(L, P.X, P.Y, P.Z, V.X, V.Y, V.Z), Target(T) { Aim(); ToO = To; }
		void Aim() { FVector P, D; bool bSilent; if (!MCSound_Entity(Target, P, D, bSilent)) return; const UMCConnection* C = GConn.Get(); const FMCEntityRecord* E = C ? C->EntityStore.Find(Target) : nullptr; const float Eye = E ? MCEntity_EyeHeight(*E) : GMCPlayer.EyeHeight(); // getEyeHeight (Entity.java:3588); Q485b MCEyeHeight.cpp table replaces EntitySize.Y * 0.85f
			To = FVector(P.X, (P.Y + P.Y + Eye) / 2.0, P.Z); }
		void tick() override { if (++Life == 3) remove(); ToO = To; Aim(); }
		ParticleRenderType getGroup() const override { return ParticleRenderType::ITEM_PICKUP; }
		void extractMesh(FMCItemMeshes& Out, const Camera& Cam, float Pt) override
		{
			float T = (Life + Pt) / 3.0f; T *= T; const FVector WPos = FMath::Lerp(FVector(x, y, z), FMath::Lerp(ToO, To, (double)Pt), (double)T); const FVector A = WPos - Cam.Position;
			FMCPose P; P.Translate(A.X, A.Y, A.Z); MCItemEntity_Emit(ItemId, Count, Age, Offs, Light, P, Out);
			// ItemPickupParticleGroup.java:44 extractShadow(state, level): every flying icon carries the item entity's
			// small ground shadow — ItemEntityRenderer.java:27-28 radius 0.15 / strength 0.75, entityShadows option gate
			// (EntityRenderer.java:285); distanceToCameraSq from camera.position (:43, ItemPickupParticleGroup.java).
			if (GMCOptions.Get(TEXT("entityShadows")) >= 0.5) if (const UMCWorldManager* WM = GWM.Get())
			{
				const UMCConnection* C = GConn.Get(); TArray<FMCShadowQuad> Sq;
				MCEntityShadow_Build(WPos, 0.15f, 0.75f, FVector::DistSquared(WPos, Cam.Position),
					[&](int32 X, int32 Y, int32 Z) -> uint32 { return C ? C->GetBlockStateAt(X, Y, Z) : 0; },
					[&](int32 X, int32 Y, int32 Z) -> int32 { return FMath::Max<int32>((int32)WM->GetBlockLight(X, Y, Z), FMCEnvironment::Get().HasSkyLight() ? (int32)WM->GetSkyLight(X, Y, Z) : 0); }, Sq);
				FMCModelMesh& SM = Out.FindOrAdd(TEXT("misc/shadow|a"));
				for (FMCShadowQuad& S : Sq)
				{
					// Same edge cut as AMCEntityActor::Shadow (MCEntityActor.cpp:569-573): shadow.png is clamped at its
					// edge, only the part of the quad inside 0..1 shows; quads are camera-relative like the icon (A).
					FVector2D Lo = S.UV[0], Hi = S.UV[0]; const FVector P0 = S.P[0]; for (int32 K = 1; K < 4; ++K) { Lo = FVector2D::Min(Lo, S.UV[K]); Hi = FVector2D::Max(Hi, S.UV[K]); }
					if (Hi.X <= 0 || Hi.Y <= 0 || Lo.X >= 1 || Lo.Y >= 1 || Hi.X <= Lo.X || Hi.Y <= Lo.Y) continue;
					const FVector2D U0 = S.UV[0]; double DX = 0, DZ = 0; for (int32 K = 1; K < 4; ++K) { if (S.UV[K].X != U0.X) DX = (S.P[K].X - P0.X) / (S.UV[K].X - U0.X); if (S.UV[K].Y != U0.Y) DZ = (S.P[K].Z - P0.Z) / (S.UV[K].Y - U0.Y); }
					for (int32 K = 0; K < 4; ++K) { S.UV[K].X = FMath::Clamp(S.UV[K].X, 0.0, 1.0); S.UV[K].Y = FMath::Clamp(S.UV[K].Y, 0.0, 1.0); S.P[K] = FVector(P0.X + (S.UV[K].X - U0.X) * DX + A.X, P0.Y + 0.004 + A.Y, P0.Z + (S.UV[K].Y - U0.Y) * DZ + A.Z); }
					MCVis_Quad(SM, S.P, S.UV, FVector(0, 1, 0), FColor(255, 255, 255, (uint8)(FMath::Clamp(S.Alpha, 0.0f, 1.0f) * 255.0f)), FVector2D(240, 240), false);
				}
			}
		}
	};
}

// ---------------------------------------------------------------------- options

int32 mcp::TypeId(const FString& Name) { const int32* I = Data().Ids.Find(Name.StartsWith(TEXT("minecraft:")) ? Name.Mid(10) : Name); return I ? *I : -1; }
int32 mcp::TypeCount() { return Data().Types.Num(); }
ParticleOptions::ParticleOptions(const TCHAR* Name) : Type(TypeId(Name)) {}

bool MCParticles::Read(FMCReader& R, ParticleOptions& O, UMCConnection& Conn)
{
	O = ParticleOptions(); O.Type = R.ReadVarInt(); const TArray<FType>& Ts = Data().Types; if (!Ts.IsValidIndex(O.Type)) return false;
	enum EForm : uint8 { None, State, Item, Dust, Dust2, Color, Effect, Power, Roll, Delay, Vibration, Trail, Geyser, GeyserBase, Radius, Pop };
	static TArray<EForm> Forms; if (!Forms.Num())
	{
		static const TMap<FString, EForm> M = { { TEXT("block"), State }, { TEXT("block_marker"), State }, { TEXT("falling_dust"), State }, { TEXT("dust_pillar"), State }, { TEXT("block_crumble"), State }, { TEXT("item"), Item }, { TEXT("dust"), Dust }, { TEXT("dust_color_transition"), Dust2 },
			{ TEXT("entity_effect"), Color }, { TEXT("tinted_leaves"), Color }, { TEXT("flash"), Color }, { TEXT("effect"), Effect }, { TEXT("instant_effect"), Effect }, { TEXT("dragon_breath"), Power }, { TEXT("sculk_charge"), Roll }, { TEXT("shriek"), Delay }, { TEXT("vibration"), Vibration }, { TEXT("trail"), Trail },
			{ TEXT("geyser"), Geyser }, { TEXT("geyser_plume"), Geyser }, { TEXT("geyser_base"), GeyserBase }, { TEXT("geyser_poof"), GeyserBase }, { TEXT("current_down"), Radius }, { TEXT("bubble_column_up"), Pop } };
		for (const FType& T : Ts) { const EForm* F = M.Find(T.Name); Forms.Add(F ? *F : None); }
	}
	switch (Forms[O.Type])
	{
	case State: O.State = (uint32)R.ReadVarInt(); break;
	case Item: O.ItemId = R.ReadVarInt(); R.ReadVarInt(); return FMCEntityStore::SkipDataComponentPatch(R, Conn.EntityStore.Registries);
	case Dust: O.Color = R.ReadInt(); O.Scale = R.ReadFloat(); break;
	case Dust2: O.Color = R.ReadInt(); O.ToColor = R.ReadInt(); O.Scale = R.ReadFloat(); break;
	case Color: O.Color = R.ReadInt(); break;
	case Effect: O.Color = R.ReadInt(); O.Power = R.ReadFloat(); break;
	case Power: O.Power = R.ReadFloat(); break;
	case Roll: O.Roll = R.ReadFloat(); break;
	case Delay: O.Delay = R.ReadVarInt(); break;
	case Vibration:
		if (R.ReadVarInt() == 0) { const int64 P = R.ReadLong(); O.Target = FVector((double)(P >> 38) + 0.5, (double)(int64)(((uint64)P << 52)) / 4503599627370496.0 + 0.5, (double)((int64)((uint64)P << 26) >> 38) + 0.5); }
		else { O.TargetEntity = R.ReadVarInt(); O.TargetYOffset = R.ReadFloat(); }
		O.Duration = R.ReadVarInt(); break;
	case Trail: { const double X = R.ReadDouble(), Y = R.ReadDouble(), Z = R.ReadDouble(); O.Target = FVector(X, Y, Z); O.Color = R.ReadInt(); O.Duration = R.ReadVarInt(); break; }
	case Geyser: O.WaterBlocks = R.ReadInt(); break;
	case GeyserBase: O.WaterBlocks = R.ReadInt(); O.BaseScale = R.ReadFloat(); break;
	case Radius: O.Radius = R.ReadFloat(); break;
	case Pop: O.PopChance = R.ReadFloat(); break;
	default: break;
	}
	return true;
}

// ---------------------------------------------------------------------- ClientLevel

uint32 ClientLevel::getBlockState(double X, double Y, double Z) const { return PhysWorld().GetState(FloorI(X), FloorI(Y), FloorI(Z)); }
bool ClientLevel::isAirState(uint32 S) const { return S == 0 || (Look(S).Flags & 8) != 0; }
bool ClientLevel::isAir(double X, double Y, double Z) const { return isAirState(getBlockState(X, Y, Z)); }
int32 ClientLevel::getFluid(double X, double Y, double Z) const { return FMCPhysicsData::Get().State(getBlockState(X, Y, Z)).Fluid; }
bool ClientLevel::isFluidSource(double X, double Y, double Z) const { const FMCPhysState& S = FMCPhysicsData::Get().State(getBlockState(X, Y, Z)); return S.Fluid != 0 && S.Amount == 8 && !S.Falling; }
float ClientLevel::getFluidHeight(double X, double Y, double Z) const
{
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& S = D.State(getBlockState(X, Y, Z)); if (!S.Fluid) return 0.0f;
	return D.State(getBlockState(X, FMath::FloorToDouble(Y) + 1.0, Z)).Fluid == S.Fluid ? 1.0f : S.Amount / 9.0f;
}
double ClientLevel::getCollisionTop(double X, double Y, double Z) const // VoxelShape.max(Y, x, z): highest full cell in the column
{
	const uint32 Id = getBlockState(X, Y, Z); const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& St = D.State(Id); const FMCVoxelShape& S = D.Shape(St.Collision); if (S.IsEmpty()) return -INFINITY;
	const FVector Off = St.Has(MCPHYS_COLLISION_OFFSET) ? FMCPhysicsData::ShapeOffset(St, FloorI(X), FloorI(Z)) : FVector::ZeroVector; const double FX = X - FloorI(X) - Off.X, FZ = Z - FloorI(Z) - Off.Z;
	auto Find = [](const TArray<double>& C, double V) { int32 I = 0; while (I < C.Num() && !(V < C[I])) ++I; return I - 1; }; const int32 IX = Find(S.C[0], FX), IZ = Find(S.C[2], FZ);
	for (int32 Iy = S.C[1].Num() - 2; Iy >= 0; --Iy) if (S.IsFull(IX, Iy, IZ)) return S.C[1][Iy + 1] + Off.Y;
	return -INFINITY;
}
bool ClientLevel::hasChunkAt(double X, double Z) const { return PhysWorld().IsChunkLoaded(FloorI(X) >> 4, FloorI(Z) >> 4); }
int32 ClientLevel::getLightCoords(double X, double Y, double Z) const
{
	const UMCWorldManager* WM = GWM.Get(); if (!WM) return FULL_SKY; const int32 IX = FloorI(X), IY = FloorI(Y), IZ = FloorI(Z);
	const FMCRenderState& S = FMCModelStore::Get().State(WM->GetStateId(IX, IY, IZ)); if (S.Flags & FMCRenderState::Emissive) return FULL_BRIGHT;
	return FMath::Max<int32>(WM->GetBlockLight(IX, IY, IZ), S.LightEmission) << 4 | (FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(IX, IY, IZ) : 0) << 20;
}
FVector ClientLevel::collide(const FVector& M, const AABB& B) const { return FMCPlayerPhysics::CollideBox(PhysWorld(), FBox3d(FVector(B.minX, B.minY, B.minZ), FVector(B.maxX, B.maxY, B.maxZ)), M); }
void ClientLevel::playLocalSound(double X, double Y, double Z, const TCHAR* Sound, EMCSoundSource Source, float Volume, float Pitch, bool bDelay) const { MCSoundManager::Play(Sound, Source, FVector(X, Y, Z), Volume, Pitch, bDelay); }
bool ClientLevel::getNearestPlayer(double X, double Y, double Z, double Dist, FVector& Pos, FVector& Delta) const
{
	const FVector At(X, Y, Z); double Best = Dist < 0 ? MAX_dbl : Dist * Dist; bool b = false;
	auto Try = [&](const FVector& P, const FVector& D) { const double S = FVector::DistSquared(P, At); if (S < Best) { Best = S; Pos = P; Delta = D; b = true; } };
	if (!GMCPlayer.bSpectator) Try(GMCPlayer.Pos, GMCPlayer.Delta);
	if (const UMCConnection* C = GConn.Get()) for (const auto& KV : C->EntityStore.Entities) if (KV.Value.TypeName.EndsWith(TEXT(":player"))) Try(KV.Value.GetRenderPos(), KV.Value.Delta);
	return b;
}
bool ClientLevel::getEntityPosition(int32 Id, FVector& Pos) const { FVector D; bool bSilent; return MCSound_Entity(Id, Pos, D, bSilent); }
void ClientLevel::addParticle(const ParticleOptions& O, double X, double Y, double Z, double XD, double YD, double ZD) { MCParticles::Add(O, FVector(X, Y, Z), FVector(XD, YD, ZD)); }
void ClientLevel::addAlwaysVisibleParticle(const ParticleOptions& O, double X, double Y, double Z, double XD, double YD, double ZD) { MCParticles::Add(O, FVector(X, Y, Z), FVector(XD, YD, ZD), false, true); }
RandomSource& ClientLevel::getRandom() const { return MCSound_Random(); }
FString MCParticles::SpriteName(uint32 State) { return Data().TexNames.FindRef(Look(State).Sprite); }
const TextureAtlasSprite* ClientLevel::getParticleSprite(uint32 S) const { const TextureAtlasSprite* T = Look(S).Sprite; return T ? T : &Data().Missing; }
bool ClientLevel::shouldSpawnTerrainParticles(uint32 S) const { return (Look(S).Flags & 1) != 0; }
bool ClientLevel::isInvisibleShape(uint32 S) const { return (Look(S).Flags & 2) != 0; }
bool ClientLevel::isMovingPiston(uint32 S) const { return (Look(S).Flags & 4) != 0; }
bool ClientLevel::isBlock(uint32 S, const TCHAR* Name) const { const FMCBlockState* B = GMCBlockRegistry.GetState(S); return B && B->Name == Name; }
bool ClientLevel::hasParticleTint(uint32 S) const { return Look(S).Tint != 0; }
int32 ClientLevel::getParticleTint(uint32 S, double X, double Y, double Z) const { return TintOf(Look(S), X, Y, Z); }
int32 ClientLevel::getDustColor(uint32 S, double X, double Y, double Z) const { const FLook& L = Look(S); return L.Tint >= 2 ? TintOf(L, X, Y, Z) : L.Dust; }
const TextureAtlasSprite* ClientLevel::getItemSprite(int32 Id, RandomSource& R) const { const FData& D = Data(); if (!D.Items.IsValidIndex(Id) || !D.Items[Id].Num()) return &D.Missing; const TextureAtlasSprite* S = D.Items[Id][R.NextIntBound(D.Items[Id].Num())]; return S ? S : &D.Missing; }

// ---------------------------------------------------------------------- Particle

Particle::Particle(ClientLevel& L, double X, double Y, double Z) : level(L)
{
	random.SetSeed(EngineRandom().NextInt()); setSize(0.2f, 0.2f); setPos(X, Y, Z); xo = X; yo = Y; zo = Z;
	lifetime = (int32)(4.0f / (random.NextFloat() * 0.9f + 0.1f));
}
Particle::Particle(ClientLevel& L, double X, double Y, double Z, double XA, double YA, double ZA) : Particle(L, X, Y, Z)
{
	xd = XA + (random.NextFloat() * 2.0f - 1.0f) * 0.4f; yd = YA + (random.NextFloat() * 2.0f - 1.0f) * 0.4f; zd = ZA + (random.NextFloat() * 2.0f - 1.0f) * 0.4f;
	const float A = random.NextFloat(), B = random.NextFloat(); const double Speed = (A + B + 1.0f) * 0.15f, DD = FMath::Sqrt(xd * xd + yd * yd + zd * zd);
	xd = xd / DD * Speed * 0.4f; yd = yd / DD * Speed * 0.4f + 0.1f; zd = zd / DD * Speed * 0.4f;
}
void Particle::tick()
{
	xo = x; yo = y; zo = z; if (age++ >= lifetime) { remove(); return; }
	yd -= 0.04 * gravity; move(xd, yd, zd);
	if (speedUpWhenYMotionIsBlocked && y == yo) { xd *= 1.1; zd *= 1.1; }
	xd *= friction; yd *= friction; zd *= friction; if (onGround) { xd *= 0.7f; zd *= 0.7f; }
}
void Particle::setSize(float W, float H)
{
	if (W == bbWidth && H == bbHeight) return;
	bbWidth = W; bbHeight = H; const double X0 = (bb.minX + bb.maxX - W) / 2.0, Z0 = (bb.minZ + bb.maxZ - W) / 2.0; bb = { X0, bb.minY, Z0, X0 + W, bb.minY + H, Z0 + W };
}
void Particle::setPos(double X, double Y, double Z) { x = X; y = Y; z = Z; const float W = bbWidth / 2.0f, H = bbHeight; bb = { X - W, Y, Z - W, X + W, Y + H, Z + W }; }
void Particle::move(double XA, double YA, double ZA)
{
	if (stoppedByCollision) return;
	const double OX = XA, OY = YA, OZ = ZA; const double Sq = XA * XA + YA * YA + ZA * ZA;
	if (hasPhysics && Sq != 0.0 && Sq < 10000.0) { const FVector M = level.collide(FVector(XA, YA, ZA), bb); XA = M.X; YA = M.Y; ZA = M.Z; }
	if (XA != 0.0 || YA != 0.0 || ZA != 0.0) { bb = bb.move(XA, YA, ZA); setLocationFromBoundingbox(); }
	if (FMath::Abs(OY) >= 1.0e-5f && FMath::Abs(YA) < 1.0e-5f) stoppedByCollision = true;
	onGround = OY != YA && OY < 0.0; if (OX != XA) xd = 0.0; if (OZ != ZA) zd = 0.0;
}
int32 Particle::getLightCoords(float) { return level.hasChunkAt(x, z) ? level.getLightCoords(x, y, z) : FULL_SKY; }

SingleQuadParticle::SingleQuadParticle(ClientLevel& L, double X, double Y, double Z, const TextureAtlasSprite* S) : Particle(L, X, Y, Z), sprite(S) { quadSize = 0.1f * (random.NextFloat() * 0.5f + 0.5f) * 2.0f; }
SingleQuadParticle::SingleQuadParticle(ClientLevel& L, double X, double Y, double Z, double XA, double YA, double ZA, const TextureAtlasSprite* S) : Particle(L, X, Y, Z, XA, YA, ZA), sprite(S) { quadSize = 0.1f * (random.NextFloat() * 0.5f + 0.5f) * 2.0f; }

struct mcp::QuadParticleRenderState { FMCModelMesh Mesh[6]; FVector Shift = FVector::ZeroVector; int64 Time = 0; }; // atlas * 2 + translucent; Shift: camera - mesh origin, Unreal axes and units

void SingleQuadParticle::extract(QuadParticleRenderState& State, const Camera& Cam, float Pt)
{
	FQuat Q = Cam.Rotation; if (getFacingCameraMode() == FacingCameraMode::LOOKAT_Y) { Q = FQuat(0, Q.Y, 0, Q.W); Q.Normalize(); }
	if (roll != 0.0f) Q = Q * rotationZ(lerpf(Pt, oRoll, roll));
	extractRotatedQuad(State, Cam, Q, Pt);
}
void SingleQuadParticle::extractRotatedQuad(QuadParticleRenderState& State, const Camera& Cam, const FQuat& Q, float Pt) { extractRotatedQuad(State, Q, (float)(lerp(Pt, xo, x) - Cam.Position.X), (float)(lerp(Pt, yo, y) - Cam.Position.Y), (float)(lerp(Pt, zo, z) - Cam.Position.Z), Pt); }
void SingleQuadParticle::extractRotatedQuad(QuadParticleRenderState& State, const FQuat& Q, float PX, float PY, float PZ, float Pt)
{
	const Layer La = getLayer(); const bool bTr = La == Layer::TRANSLUCENT_LAYER || (La == Layer::BY_SPRITE && sprite->bTranslucent); if (alpha < 0.1f) return; // particle.fsh discards
	const float S = getQuadSize(Pt), U0 = getU0(), U1 = getU1(); float V0 = getV0(), V1 = getV1(); if (sprite->Frames > 1) { const float F = (float)(((State.Time % sprite->Frames) + sprite->Frames) % sprite->Frames) * sprite->FrameV; V0 += F; V1 += F; }
	const int32 L = getLightCoords(Pt); auto As8 = [](float V) { return (uint8)(int32)FMath::Floor(clampf(V, 0.0f, 1.0f) * 255.0f); }; // ARGB.as8BitChannel
	FMCModelMesh& M = State.Mesh[(int32)sprite->Atlas * 2 + (bTr ? 1 : 0)]; const int32 B = M.P.Num(); const FColor C(As8(rCol), As8(gCol), As8(bCol), bTr ? As8(alpha) : 255); const FVector2D Lt(L & 255, L >> 16 & 255);
	const FVector N = Q.RotateVector(FVector(0, 0, 1)); static const float Cx[4] = { 1, 1, -1, -1 }, Cy[4] = { -1, 1, 1, -1 };
	for (int32 k = 0; k < 4; ++k)
	{
		const FVector P = Q.RotateVector(FVector(Cx[k], Cy[k], 0)) * S + FVector(PX, PY, PZ);
		M.P.Add(FVector(P.X, P.Z, P.Y) * 100.0 + State.Shift); M.N.Add(FVector(N.X, N.Z, N.Y)); M.UV.Add(FVector2D(Cx[k] > 0 ? U1 : U0, 1.0 - (Cy[k] > 0 ? V0 : V1))); M.C.Add(C); M.L.Add(Lt);
	}
	M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
}

RisingParticle::RisingParticle(ClientLevel& L, double X, double Y, double Z, double XD, double YD, double ZD, const TextureAtlasSprite* S) : SingleQuadParticle(L, X, Y, Z, XD, YD, ZD, S)
{
	friction = 0.96f; xd = xd * 0.01f + XD; yd = yd * 0.01f + YD; zd = zd * 0.01f + ZD;
	auto J = [this] { const float A = random.NextFloat(), B = random.NextFloat(); return (A - B) * 0.05f; }; x += J(); y += J(); z += J();
	lifetime = (int32)(8.0 / (random.NextFloat() * 0.8 + 0.2)) + 4;
}
BaseAshSmokeParticle::BaseAshSmokeParticle(ClientLevel& L, double X, double Y, double Z, float DirX, float DirY, float DirZ, double XA, double YA, double ZA, float Scale, const SpriteSet& Sp, float ColorRandom, int32 MaxLife, float Grav, bool bPhysics) : SingleQuadParticle(L, X, Y, Z, 0.0, 0.0, 0.0, Sp.first()), sprites(Sp)
{
	friction = 0.96f; gravity = Grav; speedUpWhenYMotionIsBlocked = true; xd *= DirX; yd *= DirY; zd *= DirZ; xd += XA; yd += YA; zd += ZA;
	rCol = gCol = bCol = random.NextFloat() * ColorRandom; quadSize *= 0.75f * Scale; lifetime = FMath::Max((int32)(MaxLife / (random.NextFloat() * 0.8 + 0.2) * Scale), 1); setSpriteFromAge(Sp); hasPhysics = bPhysics;
}
float BaseAshSmokeParticle::getQuadSize(float A) { return quadSize * clampf((age + A) / lifetime * 32.0f, 0.0f, 1.0f); }
void BaseAshSmokeParticle::tick() { SingleQuadParticle::tick(); setSpriteFromAge(sprites); }
SimpleAnimatedParticle::SimpleAnimatedParticle(ClientLevel& L, double X, double Y, double Z, const SpriteSet& Sp, float Grav) : SingleQuadParticle(L, X, Y, Z, Sp.first()), sprites(Sp) { friction = 0.91f; gravity = Grav; }
void SimpleAnimatedParticle::setColor(int32 C) { setColor((C >> 16 & 255) / 255.0f, (C >> 8 & 255) / 255.0f, (C & 255) / 255.0f); }
void SimpleAnimatedParticle::setFadeColor(int32 C) { fadeR = (C >> 16 & 255) / 255.0f; fadeG = (C >> 8 & 255) / 255.0f; fadeB = (C & 255) / 255.0f; hasFade = true; }
void SimpleAnimatedParticle::tick()
{
	SingleQuadParticle::tick(); setSpriteFromAge(sprites); if (age <= lifetime / 2) return;
	setAlpha(1.0f - ((float)age - lifetime / 2) / lifetime); if (hasFade) { rCol += (fadeR - rCol) * 0.2f; gCol += (fadeG - gCol) * 0.2f; bCol += (fadeB - bCol) * 0.2f; }
}

// ---------------------------------------------------------------------- engine

ClientLevel& MCParticles::Level() { return GLevel; }
Particle* MCParticles::Create(const ParticleOptions& O, const FVector& P, const FVector& V)
{
	const FData& D = Data(); if (!D.Types.IsValidIndex(O.Type) || !D.Types[O.Type].Provider || !GConn.IsValid()) return nullptr; const FType& T = D.Types[O.Type];
	Particle* N = T.Provider(O, T.Sprites, GLevel, P.X, P.Y, P.Z, V.X, V.Y, V.Z, EngineRandom()); if (!N) return nullptr;
	const int32 L = (int32)N->getParticleLimit(); if (L && Limits[L] >= 1000) { delete N; return nullptr; }
	AddRaw(N); return N;
}
void MCParticles::AddRaw(Particle* P) { if (!P) return; const int32 L = (int32)P->getParticleLimit(); if (L) { if (Limits[L] >= 1000) { delete P; return; } ++Limits[L]; } ToAdd.Add(FOwned(P)); }
void MCParticles::Add(const ParticleOptions& O, const FVector& P, const FVector& V, bool bOverride, bool bAlwaysShow) // ClientLevel.doAddParticle :925-956
{
	static const int32 Fire[4] = { TypeId(TEXT("large_smoke")), TypeId(TEXT("campfire_cosy_smoke")), TypeId(TEXT("campfire_signal_smoke")), TypeId(TEXT("lava")) }; if (O.Type == Fire[0]) MCUltraFx_Particle(TEXT("large_smoke"), P, V); else if (O.Type == Fire[1] || O.Type == Fire[2]) MCUltraFx_Particle(TEXT("campfire_smoke"), P, V); else if (O.Type == Fire[3]) MCUltraFx_Particle(TEXT("lava"), P, V); // our own, ULTRA only
	const FData& D = Data(); if (!D.Types.IsValidIndex(O.Type)) return;
	int32 Level = (int32)GMCOptions.Get(TEXT("particles")); // options.particles: 0 ALL, 1 DECREASED, 2 MINIMAL
	if (bAlwaysShow && Level == 2 && GLevel.getRandom().NextIntBound(10) == 0) Level = 1; // calculateParticleLevel :960-962 alwaysShow upgrades MINIMAL
	if (Level == 1 && GLevel.getRandom().NextIntBound(3) == 0) Level = 2; // :964-966 DECREASED drops to MINIMAL 2 of 3 times
	if (bOverride || D.Types[O.Type].bOverride) Create(O, P, V); // :939-940 overrideLimiter spawns regardless of level and distance
	else if (FVector::DistSquared(GCam.Position, P) <= 1024.0 && Level != 2) Create(O, P, V); // :941-944 within 32 blocks, not under MINIMAL
}
void MCParticles::Add(const FString& Type, const FVector& P, const FVector& V) { ParticleOptions O; O.Type = TypeId(Type); if (O.Type >= 0) Add(O, P, V); }
void MCParticles::Emitter(int32 Eid, const ParticleOptions& O, int32 LifeTime)
{
	const UMCConnection* C = GConn.Get(); if (!C) return; const FMCEntityRecord* E = C->EntityStore.Find(Eid); const FVector2f S = E ? FMCGameplayData::Get().EntitySize(E->TypeName) : FVector2f(0.6f, GMCPlayer.Height());
	FEmitter& N = Emitters.AddDefaulted_GetRef(); N = { Eid, 0, LifeTime, O, S.X, S.Y, RandomSource() }; N.Random.SetSeed(EngineRandom().NextInt()); FEmitter First = N; EmitterTick(First); Emitters.Last() = First;
}
void MCParticles::DestroyBlock(const FIntVector& At, uint32 State)
{
	if (GLevel.isAirState(State) || !GLevel.shouldSpawnTerrainParticles(State)) return;
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& PS = D.State(State); const FMCVoxelShape& S = D.Outline(State); if (S.IsEmpty()) return; const FVector Off = PS.Has(MCPHYS_OUTLINE_OFFSET) ? FMCPhysicsData::ShapeOffset(PS, At.X, At.Z) : FVector::ZeroVector;
	// VoxelShape.forAllBoxes: DiscreteVoxelShape merges the cells to boxes, z first, then x, then y
	const int32 NX = S.C[0].Num() - 1, NY = S.C[1].Num() - 1, NZ = S.C[2].Num() - 1; TArray<bool> F; F.SetNum(NX * NY * NZ); auto Cell = [&](int32 X, int32 Y, int32 Z) -> bool& { return F[(X * NY + Y) * NZ + Z]; };
	for (int32 X = 0; X < NX; ++X) for (int32 Y = 0; Y < NY; ++Y) for (int32 Z = 0; Z < NZ; ++Z) Cell(X, Y, Z) = S.IsFull(X, Y, Z);
	auto Strip = [&](int32 Z0, int32 Z1, int32 X, int32 Y) { if (X >= NX || Y >= NY) return false; for (int32 Z = Z0; Z < Z1; ++Z) if (!Cell(X, Y, Z)) return false; return true; };
	auto Box = [&](int32 X0, int32 Y0, int32 Z0, int32 X1, int32 Y1, int32 Z1)
	{
		const double x1 = S.C[0][X0] + Off.X, y1 = S.C[1][Y0] + Off.Y, z1 = S.C[2][Z0] + Off.Z; const double Wx = FMath::Min(1.0, S.C[0][X1] + Off.X - x1), Wy = FMath::Min(1.0, S.C[1][Y1] + Off.Y - y1), Wz = FMath::Min(1.0, S.C[2][Z1] + Off.Z - z1);
		const int32 Cx = FMath::Max(2, FMath::CeilToInt32(Wx / 0.25)), Cy = FMath::Max(2, FMath::CeilToInt32(Wy / 0.25)), Cz = FMath::Max(2, FMath::CeilToInt32(Wz / 0.25));
		for (int32 X = 0; X < Cx; ++X) for (int32 Y = 0; Y < Cy; ++Y) for (int32 Z = 0; Z < Cz; ++Z)
		{
			const double Rx = (X + 0.5) / Cx, Ry = (Y + 0.5) / Cy, Rz = (Z + 0.5) / Cz;
			AddRaw(MCPart_Terrain(GLevel, At.X + Rx * Wx + x1, At.Y + Ry * Wy + y1, At.Z + Rz * Wz + z1, Rx - 0.5, Ry - 0.5, Rz - 0.5, State, At.X, At.Y, At.Z));
		}
	};
	for (int32 Y = 0; Y < NY; ++Y) for (int32 X = 0; X < NX; ++X)
	{
		int32 Start = -1;
		for (int32 Z = 0; Z <= NZ; ++Z)
		{
			if (Z < NZ && Cell(X, Y, Z)) { if (Start < 0) Start = Z; continue; }
			if (Start < 0) continue;
			int32 X1 = X, Y1 = Y; auto Clear = [&](int32 CX, int32 CY) { for (int32 K = Start; K < Z; ++K) Cell(CX, CY, K) = false; }; Clear(X, Y);
			while (Strip(Start, Z, X1 + 1, Y)) { Clear(X1 + 1, Y); ++X1; }
			auto Rect = [&](int32 CY) { for (int32 K = X; K <= X1; ++K) if (!Strip(Start, Z, K, CY)) return false; return true; };
			while (Rect(Y1 + 1)) { for (int32 K = X; K <= X1; ++K) Clear(K, Y1 + 1); ++Y1; }
			Box(X, Y, Start, X1 + 1, Y1 + 1, Z); Start = -1;
		}
	}
}
void MCParticles::Brush(const FVector& At, int32 Face, uint32 State, const FVector& View, bool bRightArm) // BrushItem.java:67-70, :100-140
{
	if (GLevel.isInvisibleShape(State) || !GLevel.shouldSpawnTerrainParticles(State)) return;
	static const double Side[4][2] = { { 1.0, -0.1 }, { -1.0, 0.1 }, { -0.1, -1.0 }, { 0.1, 1.0 } }; // DustParticlesDelta.fromDirection: north, south, west, east
	const double XD = Face >= 2 && Face < 6 ? Side[Face - 2][0] : View.Z, ZD = Face >= 2 && Face < 6 ? Side[Face - 2][1] : -View.X; const int32 Flip = bRightArm ? 1 : -1;
	RandomSource& R = MCSound_Random(); const int32 Num = 7 + R.NextIntBound(5); ParticleOptions O(TEXT("block")); O.State = State;
	for (int32 i = 0; i < Num; ++i)
	{
		const double VX = XD * Flip * 3.0 * R.NextDouble(), VZ = ZD * Flip * 3.0 * R.NextDouble();
		Add(O, FVector(At.X - (Face == 4 ? 1.0e-6f : 0.0f), At.Y, At.Z - (Face == 2 ? 1.0e-6f : 0.0f)), FVector(VX, 0.0, VZ));
	}
}
void MCParticles::HitBlock(const FIntVector& At, int32 Face, uint32 State)
{
	if (GLevel.isAirState(State) || GLevel.isInvisibleShape(State) || !GLevel.shouldSpawnTerrainParticles(State)) return;
	const FMCPhysicsData& D = FMCPhysicsData::Get(); const FMCPhysState& PS = D.State(State); const FMCVoxelShape& S = D.Outline(State); if (S.IsEmpty()) return; const FVector Off = PS.Has(MCPHYS_OUTLINE_OFFSET) ? FMCPhysicsData::ShapeOffset(PS, At.X, At.Z) : FVector::ZeroVector;
	RandomSource& R = MCSound_Random(); FVector P; const FVector Mn = FVector(S.C[0][0], S.C[1][0], S.C[2][0]) + Off, Mx = FVector(S.C[0].Last(), S.C[1].Last(), S.C[2].Last()) + Off;
	for (int32 a = 0; a < 3; ++a) P[a] = At[a] + R.NextDouble() * (Mx[a] - Mn[a] - 0.2f) + 0.1f + Mn[a];
	static const int32 Ax[6] = { 1, 1, 2, 2, 0, 0 }; const int32 A = Ax[FMath::Clamp(Face, 0, 5)]; P[A] = (Face & 1) ? At[A] + Mx[A] + 0.1f : At[A] + Mn[A] - 0.1f;
	if (Particle* N = MCPart_Terrain(GLevel, P.X, P.Y, P.Z, 0, 0, 0, State, At.X, At.Y, At.Z)) AddRaw(N->setPower(0.2f)->scale(0.6f));
}
void MCParticles::Explosion(const FVector& C, float Radius, int32 Blocks, const TArray<FMCExplosionParticle>& Ps) { MCUltraFx_Explosion(C, Radius); if (Ps.Num()) Blasts.Add({ C, Radius, Blocks, Ps }); }
static void TickBlasts() // ClientExplosionTracker.tick
{
	int32 Total = 0; for (const FBlast& B : Blasts) Total += B.Blocks; RandomSource& R = MCSound_Random();
	for (int32 i = 0, N = FMath::Min(Total, 512); i < N; ++i)
	{
		int32 Sel = R.NextIntBound(Total); const FBlast* B = nullptr; for (const FBlast& X : Blasts) if ((Sel -= X.Blocks) < 0) { B = &X; break; } if (!B) continue;
		const float DX = R.NextFloat() * 2.0f - 1.0f; const float DY = R.NextFloat() * 2.0f - 1.0f; const float DZ = R.NextFloat() * 2.0f - 1.0f; const FVector Dir = FVector(DX, DY, DZ).GetSafeNormal(1.0e-10);
		const float Rad = (float)FMath::Pow((double)R.NextFloat(), 1.0 / 3.0) * B->Radius; const FVector Local = Dir * Rad, P = B->Center + Local; if (!GLevel.isAir(P.X, P.Y, P.Z)) continue;
		float Speed = 0.5f / (Rad / B->Radius + 0.1f) * R.NextFloat(); Speed = Speed * R.NextFloat() + 0.3f; int32 W = 0; for (const auto& I : B->Particles) W += I.Weight; if (W <= 0) continue;
		int32 S2 = R.NextIntBound(W); for (const auto& I : B->Particles) if ((S2 -= I.Weight) < 0) { MCParticles::Add(I.Particle, B->Center + Local * I.Scaling, Dir * (Speed * I.Speed)); break; }
	}
	Blasts.Reset();
}
void MCParticles::PickupItem(int32 ItemEid, int32 Taker)
{
	UMCConnection* C = GConn.Get(); const FMCEntityRecord* E = C ? C->EntityStore.Find(ItemEid) : nullptr; FVector P, V; bool bSilent; if (!E || !MCSound_Entity(Taker, P, V, bSilent) || !E->TypeName.EndsWith(TEXT(":item"))) return;
	const FMCMetaValue* S = nullptr; for (const auto& KV : E->Metadata) if (KV.Value.SerializerId == 7) S = &KV.Value; if (!S || S->ItemCount <= 0) return;
	const FVector At = E->GetRenderPos(); FItemPickup* N = new FItemPickup(GLevel, At, E->Delta, Taker); N->ItemId = S->ItemId; N->Count = S->ItemCount; N->Age = E->Anim.AgeTicks + 1.0f; N->Offs = E->Anim.BobOffset; const int32 L = GLevel.getLightCoords(At.X, At.Y + 0.2, At.Z); N->Light = FVector2D(L & 255, L >> 16 & 255); AddRaw(N);
}
void MCParticles::Packet(FMCReader& R, UMCConnection& Conn) // ClientPacketListener.handleParticleEvent
{
	GConn = &Conn; ParticleOptions O; if (!Read(R, O, Conn)) return; const bool bOverride = R.ReadBool(), bAlways = R.ReadBool(); FVector P; P.X = R.ReadDouble(); P.Y = R.ReadDouble(); P.Z = R.ReadDouble();
	FVector D, S; D.X = R.ReadFloat(); D.Y = R.ReadFloat(); D.Z = R.ReadFloat(); S.X = R.ReadFloat(); S.Y = R.ReadFloat(); S.Z = R.ReadFloat(); const int32 N = R.ReadVarInt(), Kind = R.ReadVarInt();
	if (N == 0) { Add(O, P, S * D, bOverride, bAlways); return; }
	RandomSource& Q = MCSound_Random();
	for (int32 i = 0; i < FMath::Min(N, 16384); ++i)
	{
		FVector V, A = S;
		if (Kind) { V.X = Q.NextDouble(); V.Y = Q.NextDouble(); V.Z = Q.NextDouble(); if (Kind == 2) { A.X *= Q.NextDouble(); A.Y *= Q.NextDouble(); A.Z *= Q.NextDouble(); } }
		else { V.X = Q.NextGaussian(); V.Y = Q.NextGaussian(); V.Z = Q.NextGaussian(); A.X *= Q.NextGaussian(); A.Y *= Q.NextGaussian(); A.Z *= Q.NextGaussian(); }
		Add(O, P + V * D, A, bOverride, bAlways);
	}
}

void MCParticles::Tick(UWorld* W, UMCConnection* C)
{
	if (GConn.Get() != C) { Clear(); GConn = C; } GWM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; GLevel.World = W; if (!C) return;
	TickBlasts();
	for (auto& G : Groups)
	{
		for (FOwned& P : G) { P->tick(); if (!P->isAlive()) { if (const int32 L = (int32)P->getParticleLimit()) --Limits[L]; P.Reset(); } }
		G.RemoveAll([](const FOwned& P) { return !P.IsValid(); });
	}
	{ TArray<FEmitter> Es = MoveTemp(Emitters); Emitters.Reset(); for (FEmitter& E : Es) EmitterTick(E); Es.RemoveAll([](const FEmitter& E) { return E.Life >= E.LifeTime; }); Es.Append(Emitters); Emitters = MoveTemp(Es); }
	TArray<FOwned> New = MoveTemp(ToAdd); ToAdd.Reset();
	for (FOwned& P : New) // ParticleGroup.add
	{
		TArray<FOwned>& G = Groups[(int32)P->getGroup()]; const int32 N = G.Num(); bool bRoom = N < 16384; // ParticleGroup.MAX_PARTICLES
		if (bRoom && N >= 12288) { const float Free = (16384 - N) / 4096.0f; bRoom = EngineRandom().NextFloat() < Free * Free; } // ParticleGroup.add:61-66: RESERVOIR_START 12288, freeSpace = (cap - size)/RESERVOIR_SIZE 4096, keep while nextFloat < freeSpace^2
		if (bRoom) G.Add(MoveTemp(P)); else if (const int32 L = (int32)P->getParticleLimit()) --Limits[L];
	}
}

void MCParticles::Draw(UWorld* W, float Pt)
{
	const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; if (!PC || !PC->PlayerCameraManager) return;
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation(); const FRotator Rot = PC->PlayerCameraManager->GetCameraRotation(); const FVector Fwd = Rot.Vector();
	GCam.Position = FVector(Cam.X, Cam.Z, Cam.Y) / 100.0; GCam.Rotation = rotationY(UE_DOUBLE_PI - FMath::DegreesToRadians(Rot.Yaw - 90.0)) * rotationX(FMath::DegreesToRadians(Rot.Pitch)); // rotationYXZ(PI - yRot, -xRot, 0)
	static TWeakObjectPtr<AActor> Act; static TWeakObjectPtr<UProceduralMeshComponent> Quads, Models; static bool bDrawn[6] = {}; static int32 ModelSections = 0;
	const TArray<FOwned>& Q = Groups[(int32)ParticleRenderType::SINGLE_QUADS]; const int32 NM = Groups[(int32)ParticleRenderType::ITEM_PICKUP].Num() + Groups[(int32)ParticleRenderType::ELDER_GUARDIANS].Num();
	if (!Act.IsValid() || Act->GetWorld() != W)
	{
		if (!Q.Num() && !NM) return;
		AActor* A = W->SpawnActor<AActor>(); if (!A) return; Act = A; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent(); for (bool& b : bDrawn) b = false; ModelSections = 0;
		for (int32 i = 0; i < 2; ++i) { UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false); M->RegisterComponent(); (i ? Models : Quads) = M; }
	}
	const FVector Org(FMath::FloorToDouble(Cam.X / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Y / 1600.0) * 1600.0, FMath::FloorToDouble(Cam.Z / 1600.0) * 1600.0); Act->SetActorLocation(Org);
	TArray<TPair<uint64, int32>> Each[6]; /* who each quad belongs to, so that DLSS and TSR know how it moves: without that the bits of a block were ghosts */ QuadParticleRenderState S; S.Shift = Cam - Org; S.Time = FMCEnvironment::Get().GetGameTime();
	FMCCullFrustum F = MCView_CullFrustum(PC); F.Eye -= F.Fwd * 3.0; // LevelExtractor.java LevelExtractor.java:213
	for (const FOwned& P : Q) if (FMath::IsFinite(P->x) && FMath::IsFinite(P->y) && FMath::IsFinite(P->z) && F.HasPoint(FVector(P->x, P->y, P->z))) // QuadParticleGroup.java:23; vibration and trail particles divide by 0 ticks left in their last tick (VibrationSignalParticle.java:81-86, TrailParticle.java:48-52), and a point that is not a number is outside every frustum
	{
		int32 N0[6]; for (int32 i = 0; i < 6; ++i) N0[i] = S.Mesh[i].P.Num();
		SingleQuadParticle* const Sq = static_cast<SingleQuadParticle*>(P.Get()); Sq->extract(S, GCam, Pt); for (int32 i = 0; i < 6; i += 2) if (S.Mesh[i].P.Num() > N0[i]) Each[i].Emplace((uint64)(UPTRINT)Sq | 1ull << 62, S.Mesh[i].P.Num() - N0[i]);
		for (int32 i = 0; i < 6; ++i) if (S.Mesh[i].P.Num() > N0[i] && S.Mesh[i].P.Last().ContainsNaN()) // the graphics card throws such a quad away; Unreal must not get it, its bounds would be broken
		{
			static int32 Told = 0; if (Told++ < 20) UE_LOG(LogMCUnreal, Warning, TEXT("PARTICLES: not a number: pos %f %f %f old %f %f %f size %f age %d of %d pt %f sprite %f %f"), P->x, P->y, P->z, P->xo, P->yo, P->zo, Sq->getQuadSize(Pt), P->age, P->lifetime, Pt, Sq->getU0(), Sq->getV0());
			for (int32 v = N0[i]; v < S.Mesh[i].P.Num(); ++v) S.Mesh[i].P[v] = S.Shift;
		}
	}
	static const TCHAR* Files[3] = { TEXT("mcparticles"), TEXT("mcblocks"), TEXT("mcitemsprites") };
	static TMap<UMaterialInterface*, UMaterialInterface*> Veiled; const auto Of = [](int32 i) -> UMaterialInterface* // the see-through ones come after water and glass and are not seen behind them (MCChunkActor.cpp, "Veil")
	{
		UMaterialInterface* M = MCWorldTextureMaterial(Files[i / 2], (i & 1) != 0, (i & 1) != 0); auto* D = i & 1 ? Cast<UMaterialInstanceDynamic>(M) : nullptr; if (!D) return M; if (UMaterialInterface** V = Veiled.Find(M)) return *V;
		auto* N = UMaterialInstanceDynamic::Create(D->GetMaterial(), GetTransientPackage()); N->CopyParameterOverrides(D); N->SetScalarParameterValue(TEXT("Veil"), 1.0f); N->AddToRoot(); return Veiled.Add(M, N);
	};
	if (UProceduralMeshComponent* M = Quads.Get()) for (int32 i = 0; i < 6; ++i)
	{
		FMCModelMesh& O = S.Mesh[i]; if (MCGpuModels::On()) { if (!(i & 1) && O.P.Num()) MCGpuModels::Each(&Each[i]); MCGpuModels::Mesh(O, Of(i), Org, i & 1, false); continue; }
		if (!O.P.Num()) { if (bDrawn[i]) { M->ClearMeshSection(i); bDrawn[i] = false; } continue; }
		M->CreateMeshSection(i, O.P, O.T, O.N, O.UV, O.L, {}, {}, O.C, TArray<FProcMeshTangent>(), false); if (!bDrawn[i]) M->SetMaterial(i, Of(i)); bDrawn[i] = true;
	}
	if (UProceduralMeshComponent* M = Models.Get()) if (NM || ModelSections)
	{
		FMCItemMeshes Ms; for (const ParticleRenderType T : { ParticleRenderType::ITEM_PICKUP, ParticleRenderType::ELDER_GUARDIANS }) for (const FOwned& P : Groups[(int32)T]) static_cast<MeshParticle*>(P.Get())->extractMesh(Ms, GCam, Pt);
		for (auto& KV : Ms) for (FVector& P : KV.Value.P) P += S.Shift;
		ModelSections = MCItemModels::Upload(M, Ms, ModelSections, 0, MCGpuModels::On() ? &Org : nullptr);
	}
}
void MCParticles::Clear() { for (auto& G : Groups) G.Reset(); ToAdd.Reset(); Emitters.Reset(); Blasts.Reset(); for (int32& L : Limits) L = 0; }
int32 MCParticles::Count(ParticleRenderType G) { return Groups[(int32)G].Num(); }
int32 MCParticles::Count() { int32 N = 0; for (const auto& G : Groups) N += G.Num(); return N; }

void MCParticles_AtlasChanged() { FData& D = Data(); for (TextureAtlasSprite& S : D.Tex) if (S.Atlas == ETexture::Blocks) { const int32 I = MCAtlas().Find(D.TexNames.FindRef(&S)); if (I >= 0) MCAtlas().FrameUV(I, 0, S.U0, S.V0, S.U1, S.V1); } }
