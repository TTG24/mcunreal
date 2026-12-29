#include "Render/MCWeather.h"
#include "Algo/Count.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCGpuModels.h"
#include "MCUltra.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "Player/MCUnrealPlayerController.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCChunkActor.h"
#include "Render/MCLook.h"
#include "Render/MCTextureUtil.h"
#include "Render/MCUltraFx.h"
#include "Sound/MCSoundManager.h"
#include "Util/MCDice.h"
#include "World/MCBlockRegistry.h"
#include "World/MCClimate.h"
#include "World/MCEnvironment.h"
#include "World/MCParticles.h"
#include "World/MCWorldManager.h"
#include "World/Motes/MCMote.h"

namespace
{
enum { Rain, Snow, Bolt, Kinds }; UMaterialInterface *Skins[Kinds] = {}, *PaleRain = nullptr;
UMaterialInterface* Skin(const TCHAR* Name, const TCHAR* Picture, bool bPale = false) // Pale: for the realistic look, in which blue stripes would stand out
{
	TArray<uint8> Png, Px, Turned; int32 W = 0, H = 0; if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Picture + TEXT(".png"))) || !MCDecodePngToBGRA(Png, W, H, Px)) return nullptr; if (bPale) for (int32 I = 0; I < Px.Num(); I += 4) { static const uint8 Grey[] = { 226, 214, 204 }; for (int32 K = 0; K < 3; ++K) Px[I + K] = (uint8)(Px[I + K] / 5 + Grey[K] * 4 / 5); Px[I + 3] = (uint8)(Px[I + 3] * 0.55f); }
	for (int32 Y = H - 1; Y >= 0; --Y) Turned.Append(&Px[(int64)Y * W * 4], W * 4); UTexture2D* T = MCCreateTextureFromBGRA(*FString::Printf(TEXT("%s%s"), Picture, bPale ? TEXT("_look") : TEXT("")), MCVecTexPathFromCVar(), Turned.GetData(), W, H, false, bPale ? nullptr : &Png); if (T && !bPale && T->SRGB) { T->SRGB = false; T->CompressionSettings = TC_VectorDisplacementmap; T->UpdateResource(); } /* the colours as they are in the file, like every other picture of the world: decoded once more the rain was too dark */ UMaterialInterface* M = T ? MCMakeWorldMaterial(Name, T, true, true, true) : nullptr; if (auto* D = Cast<UMaterialInstanceDynamic>(M)) D->SetScalarParameterValue(TEXT("Veil"), 1); return M;
}
struct FSheet // rectangles around the eye
{
	FMCModelMesh M; void Quad(const FVector (&P)[4], const FVector2D (&Uv)[4], const FVector2D& Light, const FColor& C) { const int32 B = M.P.Num(); for (int32 I = 0; I < 4; ++I) { M.P.Add(FVector(P[I].X, P[I].Z, P[I].Y) * 100); M.UV.Add(Uv[I]); M.N.Add(FVector::UpVector); M.L.Add(Light); M.C.Add(C); } for (const int32 I : { 0, 1, 2, 2, 3, 0 }) M.T.Add(B + I); }
	void Show(UProceduralMeshComponent* Mesh, UMaterialInterface* Mat) { if (!Mesh) return; if (!M.P.Num() || !Mat) { Mesh->ClearMeshSection(0); return; } if (MCGpuModels::On()) { Mesh->ClearMeshSection(0); MCGpuModels::Mesh(M, Mat, Mesh->GetComponentLocation(), 1); return; } Mesh->CreateMeshSection(0, M.P, M.T, M.N, M.UV, M.L, {}, {}, M.C, TArray<FProcMeshTangent>(), false); Mesh->SetMaterial(0, Mat); }
};
const AMCUnrealPlayerController* Viewer(const UWorld* W) { return W ? Cast<AMCUnrealPlayerController>(W->GetFirstPlayerController()) : nullptr; }
FVector EyeOf(const AMCUnrealPlayerController& C) { return FVector(C.McX, C.McY + 1.62, C.McZ); }
FIntVector Cell(const FVector& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); }
int32 Reach() { return (int32)GMCOptions.Get(TEXT("weatherRadius")); }
bool Steams(uint32 State) // rain on it turns to smoke
{
	static TMap<uint32, bool> Known; if (const bool* K = Known.Find(State)) return *K; const FMCBlockState* S = GMCBlockRegistry.GetState(State); const FString* Lit = S && S->Name.EndsWith(TEXT("campfire")) ? S->Props.Find(TEXT("lit")) : nullptr; return Known.Add(State, S && (S->Name == TEXT("lava") || S->Name == TEXT("magma_block") || (Lit && *Lit == TEXT("true"))));
}
void Drop(const FVector& At, bool bSteam)
{
	static const FMCMoteSpec Splash(TEXT("rain")), Steam(TEXT("smoke")), Dot(TEXT("white_ash")); if (bSteam || !MCLook_On()) { MCParticles::Add(bSteam ? Steam : Splash, At); return; } FMCMote M, Pale; if (!MCParticles::Make(Splash, At, FVector::ZeroVector, M) || !MCParticles::Make(Dot, At, FVector::ZeroVector, Pale)) return;
	static const FMCMoteKind Soft = [] { FMCMoteKind K = *MCMote_Kind(TEXT("rain")); K.Look = EMCMoteLook::Soft; return K; }(); M.Kind = &Soft; M.Picture = Pale.Picture; M.Film = Pale.Film; M.Tint = FVector3f(0.67f, 0.73f, 0.87f); M.Alpha = 0.55f; MCParticles::Put(MoveTemp(M));
}
}

bool UMCWeatherSubsystem::ShouldCreateSubsystem(UObject* Outer) const { const UWorld* W = Cast<UWorld>(Outer); return W && W->IsGameWorld() && Super::ShouldCreateSubsystem(Outer); }
UProceduralMeshComponent* UMCWeatherSubsystem::Mesh(int32 I) const { TArray<UProceduralMeshComponent*> All; if (Home.IsValid()) Home->GetComponents(All); return All.IsValidIndex(I) ? All[I] : nullptr; }
bool UMCWeatherSubsystem::Ready()
{
	if (!bPictures) { bPictures = true; Skins[Rain] = Skin(TEXT("MC_WeatherRainMat"), TEXT("mcwea_rain")); PaleRain = Skin(TEXT("MC_WeatherRainLookMat"), TEXT("mcwea_rain"), true); Skins[Snow] = Skin(TEXT("MC_WeatherSnowMat"), TEXT("mcwea_snow")); Skins[Bolt] = Skin(TEXT("MC_WeatherBoltMat"), TEXT("mcwea_white")); }
	if (Home.IsValid()) return true; AActor* A = GetWorld()->SpawnActor<AActor>(); if (!A) return false; USceneComponent* Root = NewObject<USceneComponent>(A); A->SetRootComponent(Root); Root->RegisterComponent(); for (int32 I = 0; I < Kinds; ++I) { UProceduralMeshComponent* M = NewObject<UProceduralMeshComponent>(A); M->SetupAttachment(Root); M->SetCastShadow(false); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->RegisterComponent(); } Home = A; return true;
}
void UMCWeatherSubsystem::Strike(const FMCEntityRecord& Thing)
{
	if (!Thing.TypeName.EndsWith(TEXT("lightning_bolt"))) return; FBolt B; B.At = Thing.Pos; B.Shape = (int64)FMath::Rand() << 32 | FMath::Rand(); B.Flashes = FMath::RandRange(1, 3); Bolts.Add(B); MCUltraFx_Bolt(B.At, B.Shape);
}
void UMCWeatherSubsystem::Tick(float Seconds)
{
	constexpr float Beat = 0.05f; Super::Tick(Seconds); const AMCUnrealPlayerController* PC = Viewer(GetWorld()); if (!PC || !Ready()) { for (int32 I = 0; I < Kinds; ++I) if (UProceduralMeshComponent* M = Mesh(I)) M->ClearMeshSection(0); return; }
	if (UMCConnection* C = PC->Connection; C && Heard != C) { Heard = C; C->OnEntitySpawn.AddUObject(this, &UMCWeatherSubsystem::Strike); } const FVector Eye = EyeOf(*PC); Home->SetActorLocation(FVector(Eye.X, Eye.Z, Eye.Y) * 100); Rest = FMath::Min(Rest + Seconds, 4 * Beat); while (Rest >= Beat) { Rest -= Beat; Step(); }
	DrawColumns(Rest / Beat); DrawBolts(); FMCEnvironment::Get().SkyFlashTime = GMCOptions.Get(TEXT("hideLightningFlashes")) != 0 ? 0 : Flash;
}
void UMCWeatherSubsystem::Step() // twenty times a second
{
	Flash = FMath::Max(Flash - 1, 0); if (!GMC264TickRateManager.RunsNormally()) return; auto Boom = [](const FBolt& B, const TCHAR* Name, float Volume, float Pitch) { MCSoundManager::OnServerSound(Name, 3, B.At.X, B.At.Y, B.At.Z, Volume, Pitch + FMath::FRand() * 0.2f, FMath::Rand()); };
	for (int32 I = Bolts.Num(); I-- > 0; )
	{
		FBolt& B = Bolts[I]; if (B.Life == 2) { Boom(B, TEXT("minecraft:entity.lightning_bolt.thunder"), 10000, 0.8f); Boom(B, TEXT("minecraft:entity.lightning_bolt.impact"), 2, 0.5f); } --B.Life; if (B.Life < 0 && B.Flashes && B.Life < -FMath::RandHelper(10)) { --B.Flashes; B.Life = 1; B.Shape = (int64)FMath::Rand() << 32 | FMath::Rand(); } if (B.Life >= 0) Flash = 2; else if (!B.Flashes) Bolts.RemoveAt(I); // it flashes up to three times more, each time in another shape
	}
	const float Level = FMCEnvironment::Get().RainLevel(1); Columns.Reset(); if (Level <= 0) return; Gather(); Splash(Level);
}
void UMCWeatherSubsystem::Splash(float Level) // drops on the ground, and the sound of rain where one of them fell
{
	const AMCUnrealPlayerController* PC = Viewer(GetWorld()); const UMCWorldManager* Map = GetWorld()->GetSubsystem<UMCWorldManager>(); if (!PC || !Map) return; const FVector Eye = EyeOf(*PC); const FIntVector Me = Cell(Eye); const int32 Far = Reach(), Setting = (int32)GMCOptions.Get(TEXT("particles")), Bottom = FMCEnvironment::Get().MinY(); enum { All, Fewer, Fewest };
	const int32 Count = (int32)(0.225f * FMath::Square(2 * Far + 1) * Level * Level) / (Setting == Fewer ? 2 : 1); FIntVector Last; bool bAny = false; for (int32 I = 0; I < Count && !(bAny && Setting == Fewest); ++I)
	{
		const int32 X = Me.X + FMath::RandRange(-Far, Far), Z = Me.Z + FMath::RandRange(-Far, Far), Y = Map->GetMotionHeight(X, Z); if (Y <= Bottom || FMath::Abs(Y - Me.Y) > 10 || MCClimate::At(X, Y, Z) != EMCFalls::Rain) continue; bAny = true; Last = FIntVector(X, Y - 1, Z); if (Setting == Fewest) break;
		FVector At(X + FMath::FRand(), Y - 0.5, Z + FMath::FRand()); At.Y = Y - 1 + FMath::Max(MCMoteWorld::SolidTop(At), (double)MCMoteWorld::FluidTop(At)); if (FVector::DistSquared(At, Eye) <= 32 * 32) Drop(At, Steams(Map->GetStateId(X, Y - 1, Z)));
	}
	if (!bAny || FMath::RandHelper(3) >= Quiet++) return; Quiet = 0; const bool bRoof = Last.Y > Me.Y + 1 && Map->GetMotionHeight(Me.X, Me.Z) > Me.Y; const FVector At = FVector(Last) + FVector(0.5); // softer from under a roof
	MCSoundManager::OnServerSound(bRoof ? TEXT("minecraft:weather.rain.above") : TEXT("minecraft:weather.rain"), 3, At.X, At.Y, At.Z, bRoof ? 0.1f : 0.2f, bRoof ? 0.5f : 1, FMath::Rand());
}
void UMCWeatherSubsystem::Gather() // the columns around the player: once a tick is enough for what they stand on
{
	const AMCUnrealPlayerController* PC = Viewer(GetWorld()); const UMCWorldManager* Map = GetWorld()->GetSubsystem<UMCWorldManager>(); if (!PC || !Map) return; const FIntVector Me = Cell(EyeOf(*PC)); const int32 Far = Reach(); const bool bSky = FMCEnvironment::Get().HasSkyLight();
	for (int32 Z = Me.Z - Far; Z <= Me.Z + Far; ++Z) for (int32 X = Me.X - Far; X <= Me.X + Far; ++X)
	{
		const int32 Ground = Map->GetMotionHeight(X, Z); FColumn C; C.X = X; C.Z = Z; C.Low = FMath::Max(Me.Y - Far, Ground); C.High = FMath::Max(Me.Y + Far, Ground); if (Ground < 0 || C.High == C.Low) continue; const EMCFalls Falls = MCClimate::At(X, Me.Y, Z); C.bSnow = Falls == EMCFalls::Snow; if (!C.bSnow && Falls != EMCFalls::Rain) continue;
		const int32 Y = FMath::Max(Me.Y, Ground); C.Light = FVector2D(Map->GetBlockLight(X, Y, Z), bSky ? Map->GetSkyLight(X, Y, Z) : 0); if (C.bSnow) C.Light = FVector2D((int32)(C.Light.X * 3 + 15) / 4, (int32)(C.Light.Y * 3 + 15) / 4); C.Light *= 16; // snow is a little brighter than its place
		const uint32 A = (uint32)X * (uint32)X * 3121u + (uint32)X * 45238971u, B = (uint32)Z * (uint32)Z * 418711u + (uint32)Z * 13761u; FMCDice Dice((int32)(A ^ B)); if (!C.bSnow) { C.Speed = 3 + Dice.Unit(); C.Shift = (float)((A + B) & 255); } else { C.Ux = Dice.Fine(); C.Vx = (float)Dice.Bell() * 0.01f; C.Uy = Dice.Fine(); C.Vy = (float)Dice.Bell() * 0.001f; } Columns.Add(C); // every column falls in its own way, always the same
	}
	static double Told = 0; if (const double Now = FPlatformTime::Seconds(); Now - Told > 2) { Told = Now; const int32 Flakes = Algo::CountIf(Columns, [](const FColumn& C) { return C.bSnow; }); UE_LOG(LogMCNoise, Log, TEXT("WEA cols: rain=%d snow=%d"), Columns.Num() - Flakes, Flakes); }
}
void UMCWeatherSubsystem::DrawColumns(float Partial)
{
	const AMCUnrealPlayerController* PC = Viewer(GetWorld()); const FMCEnvironment& Env = FMCEnvironment::Get(); const float Level = Env.RainLevel(Partial); FSheet Sheets[2]; if (PC && Level > 0)
	{
		const FVector Eye = EyeOf(*PC); const FIntVector Me = Cell(Eye); const int64 Time = Env.GetGameTime(); const double Far = Reach(); for (const FColumn& C : Columns)
		{
			const FVector2D Out(C.X - Me.X, C.Z - Me.Z); if (Out.IsZero()) continue; const FVector2D Side = FVector2D(-Out.Y, Out.X).GetSafeNormal() / 2, Mid(C.X + 0.5 - Eye.X, C.Z + 0.5 - Eye.Z); const double Edge = FMath::Min(Mid.SizeSquared() / (Far * Far), 1.0); const FColor Ink(255, 255, 255, (uint8)FMath::RoundToInt32(255 * FMath::Clamp(FMath::Lerp(C.bSnow ? 0.8 : 1.0, 0.5, Edge) * Level, 0.0, 1.0))); // turned to the eye, fainter with distance
			const double Ticks = (Time & 0x1FFFF) + Partial, U = C.bSnow ? FMath::Frac(C.Ux + Ticks * C.Vx) : 0, V = C.bSnow ? C.Uy + Ticks * C.Vy - ((Time & 511) + Partial) / 512 : -FMath::Fmod((Ticks + C.Shift) / 32 * C.Speed, 32.0); const double From = C.Low * 0.25 + V, To = C.High * 0.25 + V; // the picture is four blocks high and repeats
			for (double Row = FMath::FloorToDouble(From); Row < To; ++Row) for (int32 Half = 0; Half < (U > 0 ? 2 : 1); ++Half)
			{
				const double Va = FMath::Max(From, Row), Vb = FMath::Min(To, Row + 1), Top = C.High - (Va - From) * 4 - Eye.Y, Low = C.High - (Vb - From) * 4 - Eye.Y, Sa = Half ? 1 - U : 0, Sb = Half || U <= 0 ? 1 : 1 - U, Ua = Half ? 0 : U, Ub = Ua + Sb - Sa; const FVector2D A = Mid + Side * (2 * Sa - 1), B = Mid + Side * (2 * Sb - 1);
				Sheets[C.bSnow].Quad({ FVector(A.X, Top, A.Y), FVector(B.X, Top, B.Y), FVector(B.X, Low, B.Y), FVector(A.X, Low, A.Y) }, { FVector2D(Ua, Va - Row), FVector2D(Ub, Va - Row), FVector2D(Ub, Vb - Row), FVector2D(Ua, Vb - Row) }, C.Light, Ink);
			}
		}
	}
	Sheets[Rain].Show(Mesh(Rain), MCLook_On() && PaleRain ? PaleRain : Skins[Rain]); Sheets[Snow].Show(Mesh(Snow), Skins[Snow]);
}
void UMCWeatherSubsystem::DrawBolts()
{
	const AMCUnrealPlayerController* PC = Viewer(GetWorld()); FSheet Sheet; if (PC && !MCUltra_DrawsBolts()) for (const FBolt& B : Bolts)
	{
		constexpr int32 Joints = 9; constexpr double High = 16; const FVector O = B.At - EyeOf(*PC); FMCDice Dice(B.Shape); auto Bend = [&Dice](const FVector2D& P, int32 By) { const double X = Dice.Below(2 * By + 1) - By; return P + FVector2D(X, Dice.Below(2 * By + 1) - By); }; // eight pieces of sixteen blocks
		auto Piece = [&](int32 I, const FVector2D& Low, const FVector2D& Top, bool bTrunk) // four square tubes in each other
		{
			for (int32 Layer = 0; Layer < 4; ++Layer) { const double R = 0.1 + Layer * 0.2, Rl = R * (bTrunk ? 0.9 + I * 0.1 : 1), Rt = R * (bTrunk ? 1 + I * 0.1 : 1); static const FVector2D Corner[] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } }; for (int32 S = 0; S < 4; ++S) { auto At = [&](const FVector2D& P, double Radius, int32 C, int32 J) { const FVector2D Q = P + Corner[C & 3] * Radius; return O + FVector(Q.X, J * High, Q.Y); }; const FVector2D Mid(0.5, 0.5); Sheet.Quad({ At(Low, Rl, S, I), At(Top, Rt, S, I + 1), At(Top, Rt, S + 1, I + 1), At(Low, Rl, S + 1, I) }, { Mid, Mid, Mid, Mid }, FVector2D(240, 240), FColor(115, 115, 128, 77)); } }
		};
		FVector2D Trunk[Joints]; Trunk[0] = FVector2D::ZeroVector; for (int32 I = 1; I < Joints; ++I) Trunk[I] = Bend(Trunk[I - 1], 5); for (int32 I = 0; I + 1 < Joints; ++I) Piece(I, Trunk[I], Trunk[I + 1], true); for (const int32 Fork : { 7, 6 }) { FVector2D P = Trunk[Fork]; for (int32 I = Fork - 1; I >= Fork - 3; --I) { const FVector2D Next = Bend(P, 15); Piece(I, Next, P, false); P = Next; } } // two forks that end in the air
	}
	Sheet.Show(Mesh(Bolt), Skins[Bolt]);
}
