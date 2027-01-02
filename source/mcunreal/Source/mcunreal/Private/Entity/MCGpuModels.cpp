// MCGpuModels.cpp: see MCGpuModels.h.
#include "Entity/MCGpuModels.h"
#include "Entity/MCSkin3D.h"
#include "Gui/MCProfiler.h"
#include "MCUltra.h"
#include "Render/MCLookLamps.h"
#include "Render/MCLook.h"
#include "Player/MCOptions.h"
#include "MCUnreal.h"
#include "MCModelGpu.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"

static TAutoConsoleVariable<int32> CVarGpuModels(TEXT("mc.render.gpumodels"), 1, TEXT("1: mobs, dropped items, particles and rain are placed by the graphics card and drawn together (module MCTerrainGpu); set at the start"));
bool MCGpuModels::On() { static const bool b = CVarGpuModels.GetValueOnAnyThread() != 0; return b; }

static constexpr int32 GLayers = 3; static FMCGpuModelFrame GFrames[GLayers]; static bool bGOpen[GLayers] = {}; static TWeakObjectPtr<UMCModelGpuComponent> GComps[GLayers];
struct FRun { uint64 Key; int32 First, Num; }; struct FTrail { TArray<uint64> Parts; TArray<FRun> Runs; TArray<uint64> WasParts; TArray<FRun> WasRuns; TArray<FVector3f> WasFresh; FVector WasOrigin = FVector::ZeroVector; }; static FTrail GTrails[GLayers]; // keys of what this frame holds, and the last one
static uint64 GWho = 0; static int32 GNth = 0, GLayer = 0; static uint64 NextKey() { return GWho ? GWho << 16 | (uint32)(GNth++ & 0xffff) : 0; }
static const TArray<TPair<uint64, int32>>* GEach = nullptr; void MCGpuModels::Each(const TArray<TPair<uint64, int32>>* Of) { GEach = Of; }
void MCGpuModels::Who(uint64 Id, int32 Layer) { GWho = FellFor = Id; GNth = 0; GLayer = Layer; }
uint64 MCGpuModels::FellFor = 0; struct FFellOn { FVector3f Up; double When; }; static TMap<uint64, FFellOn> GFell; static constexpr float GFellTime = 7.0f; // seconds
static uint32 PackWay(FVector3f U) { U /= FMath::Max(FMath::Abs(U.X) + FMath::Abs(U.Y) + FMath::Abs(U.Z), 1e-6f); float X = U.X, Y = U.Y; if (U.Z < 0) { X = (1 - FMath::Abs(U.Y)) * (U.X < 0 ? -1.0f : 1.0f); Y = (1 - FMath::Abs(U.X)) * (U.Y < 0 ? -1.0f : 1.0f); } const auto B = [](float V) { return (uint32)FMath::Clamp(FMath::RoundToInt32(V * 127.0f) + 128, 1, 255); }; return B(X) | B(Y) << 8; }
static FVector3f OpenWay(uint32 W) { const float X = ((int32)(W & 255) - 128) / 127.0f, Y = ((int32)(W >> 8 & 255) - 128) / 127.0f, Z = 1 - FMath::Abs(X) - FMath::Abs(Y); FVector3f V(X, Y, Z); if (Z < 0) { V.X = (1 - FMath::Abs(Y)) * (X < 0 ? -1.0f : 1.0f); V.Y = (1 - FMath::Abs(X)) * (Y < 0 ? -1.0f : 1.0f); } return V.GetSafeNormal(); }
static bool GFellAny = false; static FVector3f GFellFrom(0, 1, 0); static double GFellNow = 0, GFellLast = -1e9; static float GFellDt = 0;
static void FellNow() // once a picture: what falls, and from where
{
	static uint64 Frame = 0; bool& bAny = GFellAny; FVector3f& From = GFellFrom; double &Now = GFellNow, &Last = GFellLast; if (Frame != GFrameCounter)
	{
		Frame = GFrameCounter; const double Was = Now; Now = FPlatformTime::Seconds(); GFellDt = (float)FMath::Clamp(Now - Was, 0.0, 0.2); const FVector4f* A = MCUltra_Fx().Air; if (A[0].X + A[0].Y + A[0].Z > 0.01f) Last = Now; bAny = MCUltra_On() && Now - Last < 90.0; if (!bAny) GFell.Reset(); const float Down = A[0].X > A[0].Y ? FMath::Max(A[3].Z, 4.0f) : 3.0f; From = FVector3f(-A[3].X, Down, -A[3].Y).GetSafeNormal(); // the game's axes, y up
		if (GFell.Num() > 4000) for (auto It = GFell.CreateIterator(); It; ++It) if (Now - It->Value.When > 2.0) It.RemoveCurrent();
	}
}
bool MCGpuModels::Falling(FVector3f& From, float& Dt) { FellNow(); From = GFellFrom; Dt = GFellNow - GFellLast < 1.0 ? GFellDt : 0.0f; return GFellAny; }
void MCGpuModels::FellFace(FMCModelMesh& M, const void* Part, const FMCPose& Ps, const FVector& N)
{
	if (M.F.Num() != M.P.Num()) return; const uint32 Way = Fell(Part, Ps); if (!Way) return; float L[3]; for (int32 c = 0; c < 3; ++c) { const FVector Axis(Ps.M[0][c], Ps.M[1][c], Ps.M[2][c]); L[c] = (float)((Axis | N) / FMath::Max(Axis.Size(), 1e-6)); } const uint8 On = FellOn(Way, L); for (int32 I = 0; I < 4; ++I) M.F.Add(On);
}
uint32 MCGpuModels::Fell(const void* Part, const FMCPose& Ps)
{
	FellNow(); const bool bAny = GFellAny; const FVector3f From = GFellFrom; const double Now = GFellNow, Last = GFellLast; if (!bAny || !FellFor) return 0; FVector3f U; for (int32 c = 0; c < 3; ++c) { const FVector3f Axis((float)Ps.M[0][c], (float)Ps.M[1][c], (float)Ps.M[2][c]); U[c] = (Axis | From) / FMath::Max(Axis.Size(), 1e-6f); }
	FFellOn& K = GFell.FindOrAdd(FellFor * 0x9E3779B97F4A7C15ull ^ (uint64)(UPTRINT)Part, FFellOn{ U, Now }); const double Dt = Now - K.When; if (Dt > 0) { K.When = Now; if (Dt > 3.0) K.Up = U; else if (Now - Last < 1.0) K.Up += (U - K.Up) * (1 - FMath::Exp(-(float)Dt / GFellTime)); } return PackWay(K.Up);
}
uint8 MCGpuModels::FellOn(uint32 Way, const float* N) { return Way ? (uint8)FMath::Clamp(FMath::RoundToInt32((OpenWay(Way) | FVector3f(N[0], N[1], N[2])) * 127.0f) + 128, 1, 255) : 0; }
struct FHeadAt { FVector4 X, Y, Z; FVector At; bool bSeen = false; }; static TMap<uint64, FHeadAt> GHeads; bool MCGpuModels::OnHead(uint64 Who, const FVector& S, FVector& Out) { FHeadAt& H = GHeads.FindOrAdd(Who); if (GHeads.Num() > 64) { GHeads.Reset(); return false; } if (!H.bSeen) return false; const FVector4 V(S.X, S.Y, S.Z, 1.0); Out = H.At + FVector(Dot4(H.X, V), Dot4(H.Y, V), Dot4(H.Z, V)); return true; }
struct FFixedPart { int32 First = 0, Quads = 0; }; static TMap<const mcm::PartDef*, FFixedPart> GFixed; static TArray<FMCGpuModelVertex> GNewFixed; static int32 GNumFixed = 0; // boxes by exported part; the exported models stay for ever
// What the rays need to know of a texture: where it has holes. A hat box that is empty, or the square of a dropped item, would else cast the shadow of a whole box
struct FHoles { const FMCSkinMask* Mask = nullptr; }; static FHoles GHoles; static uint32 GSkip = 0;
static bool Hollow(const mcm::PartDef& D)
{
	static TMap<TPair<const mcm::PartDef*, const FMCSkinMask*>, bool> Known; if (!GHoles.Mask) return false; const auto Key = MakeTuple(&D, GHoles.Mask); if (const bool* B = Known.Find(Key)) return *B; const std::string& N = D.Name; bool bOut = false;
	if (N.find("hat") != std::string::npos || N.find("jacket") != std::string::npos || N.find("sleeve") != std::string::npos || N.find("pants") != std::string::npos || N.find("headwear") != std::string::npos)
	{
		int32 All = 0, Open = 0; const FMCSkinMask& M = *GHoles.Mask; for (const mcm::Polygon& G : D.Faces) { float U0 = 1e9f, V0 = 1e9f, U1 = -1e9f, V1 = -1e9f; for (const mcm::Vertex& V : G.V) { U0 = FMath::Min(U0, V.u); U1 = FMath::Max(U1, V.u); V0 = FMath::Min(V0, 1.0f - V.v); V1 = FMath::Max(V1, 1.0f - V.v); } for (int32 y = FMath::RoundToInt32(V0 * M.H); y < FMath::RoundToInt32(V1 * M.H); ++y) for (int32 x = FMath::RoundToInt32(U0 * M.W); x < FMath::RoundToInt32(U1 * M.W); ++x) { ++All; Open += M.Solid(x, y) ? 0 : 1; } }
		bOut = All == 0 || Open * 25 > All;
	}
	return Known.Add(Key, bOut);
}
static uint32 GHue = 0; // the realistic look: colour of the block light where the model stands
static uint32 PackLight(const FVector2D& L) { return (uint32)FMath::Clamp(FMath::RoundToInt32(L.X), 0, 255) | (uint32)FMath::Clamp(FMath::RoundToInt32(L.Y), 0, 255) << 8; }
static uint32 PackColor(const FColor& C) { return (uint32)C.R | (uint32)C.G << 8 | (uint32)C.B << 16 | (uint32)C.A << 24; }

static FMCGpuModelFrame& Frame(int32 Layer)
{
	FMCGpuModelFrame& GFrame = GFrames[Layer]; if (!bGOpen[Layer]) { bGOpen[Layer] = true; const UWorld* W = GWorld; const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr; const FVector Cam = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector; GFrame.Origin = FVector(FMath::RoundToDouble(Cam.X / 25600.0), FMath::RoundToDouble(Cam.Y / 25600.0), FMath::RoundToDouble(Cam.Z / 25600.0)) * 25600.0; }
	return GFrame;
}

static const FFixedPart& Fixed(const mcm::PartDef& D)
{
	if (const FFixedPart* F = GFixed.Find(&D)) return *F; FFixedPart F; F.First = GNumFixed; F.Quads = (int32)D.Faces.size();
	for (const mcm::Polygon& G : D.Faces) { const auto B = [](float V) { return (uint32)(uint8)(int8)FMath::Clamp(FMath::RoundToInt32(V * 127.0f), -127, 127); }; const uint32 N = B(G.Normal[0]) | B(G.Normal[1]) << 8 | B(G.Normal[2]) << 16; for (const mcm::Vertex& V : G.V) { FMCGpuModelVertex& O = GNewFixed.AddDefaulted_GetRef(); O.P = FVector3f(V.x, V.y, V.z); O.N = N; O.UV = FVector2f(V.u, 1.0f - V.v); } }
	GNumFixed += F.Quads * 4; return GFixed.Add(&D, F);
}

static uint32 GFurWool = 0; static int32 GFur = 0; static float GFurStep = 0.0f; // layers of fur on what is made now, and Unreal units between them
static void FurOf(UMaterialInterface* M, const FVector& At, const FVector& Cam) // by the name of the skin; only near by
{
	GFur = 0; if (!MCUltra_On() || FVector::DistSquared(At, Cam) > 1500.0 * 1500.0) return; const FMCOption* O = GMCOptions.Find(TEXT("ultraFur")); if (O && O->Value <= 0.0) return;
	struct FKind { uint8 Layers; float Long; bool bWool = false; }; static TMap<TWeakObjectPtr<UMaterialInterface>, FKind> Known; const FKind* K = Known.Find(M); if (!K)
	{
		const FString N = M->GetName().ToLower(); const auto Has = [&N](std::initializer_list<const TCHAR*> L) { for (const TCHAR* X : L) if (N.Contains(X)) return true; return false; }; FKind V{ 0, 0 }; if (!N.Contains(TEXT("mob_")) || Has({ TEXT("eyes"), TEXT("collar"), TEXT("armor"), TEXT("saddle"), TEXT("decor"), TEXT("harness") })) V = { 0, 0 };
		else if (Has({ TEXT("sheep_wool"), TEXT("sheep_fur") })) V = { 12, 6.0f, true }; else if (Has({ TEXT("polar_bear"), TEXT("polarbear"), TEXT("panda"), TEXT("llama"), TEXT("yak") })) V = { 11, 4.2f }; else if (Has({ TEXT("wolf"), TEXT("fox"), TEXT("goat"), TEXT("hoglin") })) V = { 10, 3.2f }; else if (Has({ TEXT("cat"), TEXT("ocelot"), TEXT("rabbit"), TEXT("bat"), TEXT("bee") }) && !Has({ TEXT("cattle"), TEXT("beehive") })) V = { 8, 2.0f }; else if (Has({ TEXT("cow"), TEXT("mooshroom"), TEXT("camel"), TEXT("donkey"), TEXT("mule") })) V = { 7, 1.3f };
		K = &Known.Add(M, V);
	}
	const double Away = FVector::Dist(At, Cam); GFur = K->Layers && Away > 500.0 ? FMath::Max(4, K->Layers * 2 / 3) : K->Layers; GFurStep = GFur ? K->Long / GFur : 0.0f; GFurWool = K->bWool ? 1u << 24 : 0u;
}
static void Part(FMCGpuModelFrame& F, TArray<FUintVector2>& Quads, const mcm::ModelPart& P, FMCPose Ps, uint32 Tint, uint32 Light, float Lift, const FVector& At)
{
	if (!P.visible) return;
	Ps.Translate(P.x / 16.0, P.y / 16.0, P.z / 16.0); if (P.zRot != 0) Ps.Rot(ZP, P.zRot); if (P.yRot != 0) Ps.Rot(YP, P.yRot); if (P.xRot != 0) Ps.Rot(XP, P.xRot);
	if (P.xScale != 1 || P.yScale != 1 || P.zScale != 1) Ps.Scale(P.xScale, P.yScale, P.zScale);
	if (const mcm::PartDef& Def = FMCSkin3D::Of(*P.Def); !P.skipDraw && Def.Faces.size())
	{
		const FFixedPart& S = Fixed(Def); const int32 Index = F.Parts.Num(); FMCGpuModelPart& O = F.Parts.AddDefaulted_GetRef(); const auto Row = [&Ps](int32 r, double Move) { return FVector4f((float)(Ps.M[r][0] * 6.25), (float)(Ps.M[r][1] * 6.25), (float)(Ps.M[r][2] * 6.25), (float)(Ps.M[r][3] * 100.0 + Move)); }; // 1/16 block to Unreal units
		O.X = Row(0, At.X); O.Y = Row(2, At.Y); O.Z = Row(1, At.Z); if (GHeads.Num() && GWho && P.Def->Name == "head") if (FHeadAt* Hd = GHeads.Find(GWho)) { Hd->X = FVector4(O.X); Hd->Y = FVector4(O.Y); Hd->Z = FVector4(O.Z); Hd->At = F.Origin; Hd->bSeen = true; } O.Tint = Tint; O.Light = Light | MCGpuModels::Fell(P.Def, Ps) << 16; O.Lift = Lift; if (MCLook_On()) { O.Pad = GHue | (Hollow(Def) ? 256u : 0u); GTrails[GLayer].Parts.Add(NextKey()); } for (int32 q = 0; q < S.Quads; ++q) Quads.Add(FUintVector2((uint32)(S.First + q * 4), (uint32)Index));
		if (GFur > 0) { const FMCGpuModelPart Skin = F.Parts[Index]; F.Parts[Index].Pad |= (uint32)(GFur << 4) << 16; /* the skin below the hairs lies in their shadow */ for (int32 k = 1; k <= GFur; ++k) { const int32 At2 = F.Parts.Add(Skin); F.Parts[At2].Lift = Lift + GFurStep * k; F.Parts[At2].Pad |= (uint32)(k | GFur << 4) << 16 | GFurWool; GTrails[GLayer].Parts.Add(NextKey()); for (int32 q = 0; q < S.Quads; ++q) Quads.Add(FUintVector2((uint32)(S.First + q * 4), (uint32)At2)); } } // layers of fur over the skin
	}
	for (mcm::ModelPart& C : P.Kids()) Part(F, Quads, C, Ps, Tint, Light, Lift, At);
}

void MCGpuModels::Model(const mcm::ModelPart& Root, const FMCPose& Pose, const FColor& Tint, uint8 Overlay, double Lift, const FVector2D& Light, UMaterialInterface* M, const FVector& At)
{
	if (!M) return; if (MCLook_On()) GHue = MCLook_HueAt(At); GHoles.Mask = MCLook_On() ? MCLook_Mask(M) : nullptr; { const APlayerController* Pc = GWorld ? GWorld->GetFirstPlayerController() : nullptr; if (Pc && Pc->PlayerCameraManager) FurOf(M, At, Pc->PlayerCameraManager->GetCameraLocation()); else GFur = 0; } M = MCLook_For(M, false); FMCGpuModelFrame& F = Frame(GLayer); Part(F, F.Quads.FindOrAdd(M), Root, Pose, PackColor(FColor(Tint.R, Tint.G, Tint.B, Overlay)), PackLight(Light), (float)(Lift * 100.0), At - F.Origin);
}

uint32 MCGpuModels::QuadKey(const FMCModelMesh& S, int32 A, int32 C) { const FIntVector K[2] = { FIntVector(FMath::RoundToInt32(S.P[A].X * 50), FMath::RoundToInt32(S.P[A].Y * 50), FMath::RoundToInt32(S.P[A].Z * 50)), FIntVector(FMath::RoundToInt32(S.P[C].X * 50), FMath::RoundToInt32(S.P[C].Y * 50), FMath::RoundToInt32(S.P[C].Z * 50)) }; return FCrc::MemCrc32(K, sizeof(K)); }

// A face whose picture has holes: for the rays only its solid pixels, in runs. false: it has none (or is too big), then the whole face counts
static bool CutOut(FMCGpuModelFrame& F, const FMCSkinMask& M, const FMCModelMesh& S, int32 A, int32 B, int32 C, int32 D, const FVector& Off, uint32 Hue, const FVector4f& Sheet)
{
	const FVector2D U = S.UV[A], Ub = S.UV[B] - U, Ud = S.UV[D] - U; const bool bTurn = FMath::Abs(Ub.X) < FMath::Abs(Ub.Y); const double Du = bTurn ? Ud.X : Ub.X, Dv = bTurn ? Ub.Y : Ud.Y; const double Fw = FMath::Abs(Du) * M.W, Fh = FMath::Abs(Dv) * M.H; if (Fw < 1.5 || Fh < 1.5 || Fw > 40 || Fh > 40) return false;
	const int32 X0 = FMath::FloorToInt32(FMath::Min(U.X, U.X + Du) * M.W + 0.3), Y0 = FMath::FloorToInt32(FMath::Min(U.Y, U.Y + Dv) * M.H + 0.3), Nx = FMath::RoundToInt32(Fw), Ny = FMath::RoundToInt32(Fh); bool bAny = false; for (int32 y = 0; y < Ny && !bAny; ++y) for (int32 x = 0; x < Nx; ++x) if (!M.Solid(X0 + x, Y0 + y)) { bAny = true; break; } if (!bAny) return false; if (F.Cut.Num() > 4 * 24000) return true;
	const FVector P0 = S.P[A] + Off, Ex = (bTurn ? S.P[D] : S.P[B]) - S.P[A], Ey = (bTurn ? S.P[B] : S.P[D]) - S.P[A]; const auto At = [&](double x, double y) { const double u = ((X0 + x) / M.W - U.X) / Du, v = ((Y0 + y) / M.H - U.Y) / Dv; return FVector3f(P0 + Ex * u + Ey * v); }; const uint32 Li = (S.L.IsValidIndex(A) ? PackLight(S.L[A]) : 0) | Hue << 16;
	for (int32 y = 0; y < Ny; ++y) for (int32 x = 0; x < Nx;)
	{
		if (!M.Solid(X0 + x, Y0 + y)) { ++x; continue; } int32 e = x + 1; while (e < Nx && M.Solid(X0 + e, Y0 + y)) ++e; const FColor T = Sheet.Z > 0 ? FColor::White : M.Mean; const uint32 Col = PackColor(FColor((uint8)(T.R * S.C[A].R / 255), (uint8)(T.G * S.C[A].G / 255), (uint8)(T.B * S.C[A].B / 255), 255));
		for (const FIntPoint& Q : { FIntPoint(x, y), FIntPoint(e, y), FIntPoint(e, y + 1), FIntPoint(x, y + 1) }) { FMCGpuModelVertex& O = F.Cut.AddDefaulted_GetRef(); O.P = At(Q.X, Q.Y); O.UV = Sheet.Z > 0 ? FVector2f(Sheet.X + (float)(X0 + Q.X) / M.W * Sheet.Z, Sheet.Y + (float)(Y0 + Q.Y) / M.H * Sheet.W) : FVector2f(-1, -1); O.Color = Col; O.Light = Li; } x = e;
	}
	return true;
}

static MCGpuModels::FKept* GKeep = nullptr;
void MCGpuModels::Mesh(const FMCModelMesh& S, UMaterialInterface* M, const FVector& At, int32 Layer, bool bRays, const TSet<uint32>* Foil)
{
	if (!M || !S.P.Num()) return; const FMCSkinMask* Mask = bRays && MCLook_On() ? MCLook_Mask(M) : nullptr; const FVector4f Sheet = Mask ? MCLook_Sheet(M) : FVector4f(0, 0, 0, 0); M = MCLook_For(M, false); const uint32 Hue = MCLook_On() ? MCLook_HueAt(At) : 0; if (!Layer) Layer = GLayer; FMCGpuModelFrame& F = Frame(Layer); TArray<FUintVector2>& Quads = F.Quads.FindOrAdd(M); const FVector Off = At - F.Origin; const int32 First = F.Fresh.Num(), FirstCut = F.Cut.Num(); const bool bFell = S.F.Num() == S.P.Num();
	const auto Quad = [&](int32 A, int32 B, int32 C, int32 D) { const uint32 Shine = Foil && Foil->Contains(MCGpuModels::QuadKey(S, A, C)) ? 1u << 24 : 0u; const bool bHoles = Mask && C != D && CutOut(F, *Mask, S, A, B, C, D, Off, Hue, Sheet); Quads.Add(FUintVector2((uint32)F.Fresh.Num() | 0x80000000u, 0)); for (const int32 i : { A, B, C, D }) { FMCGpuModelVertex& O = F.Fresh.AddDefaulted_GetRef(); O.P = FVector3f(S.P[i] + Off); O.UV = FVector2f(S.UV[i]); O.Color = PackColor(S.C[i]); O.N = bFell ? S.F[i] : 0; O.Light = (S.L.IsValidIndex(i) ? PackLight(S.L[i]) : 0) | Hue << 16 | (bRays && !bHoles ? 0u : !bRays ? 1u << 23 : 1u << 25) | Shine; } };
	const TArray<int32>& T = S.T; int32 t = 0;
	while (t + 2 < T.Num())
	{
		if (t + 5 < T.Num() && T[t + 3] == T[t] && T[t + 4] == T[t + 2]) { Quad(T[t], T[t + 1], T[t + 2], T[t + 5]); t += 6; }
		else if (t + 5 < T.Num() && T[t + 3] == T[t + 2] && T[t + 5] == T[t]) { Quad(T[t], T[t + 1], T[t + 2], T[t + 4]); t += 6; }
		else { Quad(T[t], T[t + 1], T[t + 2], T[t + 2]); t += 3; } // a single triangle: the second one is a line and draws nothing
	}
	if (GKeep)
	{
		const FVector3f Back(Off); const auto Take = [&Back](TArray<FMCGpuModelVertex>& To, const TArray<FMCGpuModelVertex>& From, int32 At0) { const int32 N0 = To.Num(); To.Append(From.GetData() + At0, From.Num() - At0); for (int32 i = N0; i < To.Num(); ++i) To[i].P -= Back; };
		if (Layer != GLayer || GEach) GKeep->bGood = false; else { MCGpuModels::FKept::FPart& Q = GKeep->Parts.AddDefaulted_GetRef(); Q.M = M; Take(Q.V, F.Fresh, First); Take(GKeep->Cut, F.Cut, FirstCut); }
	}
	if (GEach) { if (Layer != 1 && MCLook_On()) { int32 At2 = First; for (const TPair<uint64, int32>& O : *GEach) { if (At2 + O.Value > F.Fresh.Num()) break; GTrails[Layer].Runs.Add({ O.Key, At2, O.Value }); At2 += O.Value; } } GEach = nullptr; return; }
	if (Layer != 1 && MCLook_On()) if (const uint64 K = NextKey()) GTrails[Layer].Runs.Add({ K, First, F.Fresh.Num() - First });
}

void MCGpuModels::Keep(FKept* K) { GKeep = K; if (K) { K->Parts.Reset(); K->Cut.Reset(); K->bGood = true; } }

bool MCGpuModels::Play(const FKept& K, const FVector& At)
{
	if (!K.bGood) return false; for (const FKept::FPart& Q : K.Parts) if (!Q.M.IsValid()) return false; if (!K.Parts.Num()) return true;
	FMCGpuModelFrame& F = Frame(GLayer); const FVector3f Off(At - F.Origin); const auto Put = [&Off](TArray<FMCGpuModelVertex>& To, const TArray<FMCGpuModelVertex>& From) { const int32 N0 = To.AddUninitialized(From.Num()); FMCGpuModelVertex* V = To.GetData() + N0; FMemory::Memcpy(V, From.GetData(), From.Num() * sizeof(FMCGpuModelVertex)); for (int32 i = 0; i < From.Num(); ++i) V[i].P += Off; return N0; };
	for (const FKept::FPart& Q : K.Parts) { const uint32 N0 = (uint32)Put(F.Fresh, Q.V) | 0x80000000u; TArray<FUintVector2>& Quads = F.Quads.FindOrAdd(Q.M.Get()); const int32 At0 = Quads.AddUninitialized(Q.V.Num() / 4); for (int32 i = 0; i < Q.V.Num() / 4; ++i) Quads[At0 + i] = FUintVector2(N0 + i * 4, 0); }
	if (K.Cut.Num() && F.Cut.Num() <= 4 * 24000) Put(F.Cut, K.Cut);
	return true; // no trail: without one a thing counts as standing still, which it does
}

void MCGpuModels::Me(const FMCModelMesh& S, UMaterialInterface* M, const FVector& At)
{
	if (!M || !S.P.Num()) return; const FMCSkinMask* Mask = MCLook_Mask(M); MCLook_For(M, false); const FVector4f Sheet = MCLook_Sheet(M); FMCGpuModelFrame& F = Frame(0); const FVector Off = At - F.Origin; const TArray<int32>& T = S.T; const int32 Was = F.Cut.Num();
	for (int32 t = 0; t + 5 < T.Num(); t += 6) { const int32 A = T[t], B = T[t + 1], C = T[t + 2], D = T[t + 5] == A || T[t + 5] == C ? T[t + 4] : T[t + 5]; if (Mask && CutOut(F, *Mask, S, A, B, C, D, Off, 0, Sheet)) continue; for (const int32 i : { A, B, C, D }) { FMCGpuModelVertex& O = F.Me.AddDefaulted_GetRef(); O.P = FVector3f(S.P[i] + Off); O.UV = Sheet.Z > 0 ? FVector2f(Sheet.X + (float)S.UV[i].X * Sheet.Z, Sheet.Y + (float)S.UV[i].Y * Sheet.W) : FVector2f(-1, -1); const FColor Mn = Sheet.Z > 0 ? FColor::White : Mask ? Mask->Mean : FColor(150, 120, 100); O.Color = PackColor(FColor((uint8)(Mn.R * S.C[i].R / 255), (uint8)(Mn.G * S.C[i].G / 255), (uint8)(Mn.B * S.C[i].B / 255))); O.Light = S.L.IsValidIndex(i) ? PackLight(S.L[i]) : 0; } }
	F.Me.Append(F.Cut.GetData() + Was, F.Cut.Num() - Was); F.Cut.SetNum(Was);
}

// Where something of this picture was in the last one. Things come in the same order nearly always: the one behind the last that was found is looked at first, and only when it is another one all are searched. Tables of all of them, made anew in every picture, took a third of a millisecond with 200 creatures
template<typename TKey> struct TSame { const TArray<TKey>& Was; TMap<uint64, int32> All; int32 Next = 0; explicit TSame(const TArray<TKey>& W) : Was(W) {} static uint64 Of(uint64 K) { return K; } static uint64 Of(const FRun& R) { return R.Key; } int32 Find(uint64 K) { if (!Was.IsValidIndex(Next) || Of(Was[Next]) != K) { if (!All.Num()) { All.Reserve(Was.Num()); for (int32 i = 0; i < Was.Num(); ++i) if (Of(Was[i])) All.Add(Of(Was[i]), i); } const int32* At = All.Find(K); if (!At) return INDEX_NONE; Next = *At; } return Next++; } };

static void Trail(FMCGpuModelFrame& F, FTrail& T) // finds every part and every run of quads of the last frame again
{
	const FVector3f Moved(T.WasOrigin - F.Origin); const bool bSame = T.WasOrigin == F.Origin; const bool bParts = T.Parts.Num() == F.Parts.Num();
	if (bParts) { F.Before.SetNumUninitialized(F.Parts.Num()); TSame<uint64> Was(T.WasParts); for (int32 i = 0; i < F.Parts.Num(); ++i) F.Before[i] = bSame && T.Parts[i] ? Was.Find(T.Parts[i]) : INDEX_NONE; }
	const int32 N = F.Fresh.Num(); TArray<FVector3f> Now; Now.SetNumUninitialized(N); for (int32 i = 0; i < N; ++i) Now[i] = F.Fresh[i].P; F.FreshBefore = Now;
	TSame<FRun> Was(T.WasRuns); for (const FRun& R : T.Runs) { const int32 I = R.Key ? Was.Find(R.Key) : INDEX_NONE; if (I >= 0 && T.WasRuns[I].Num == R.Num) { const FVector3f* From = T.WasFresh.GetData() + T.WasRuns[I].First; FVector3f* To = F.FreshBefore.GetData() + R.First; if (bSame) FMemory::Memcpy(To, From, R.Num * sizeof(FVector3f)); else for (int32 i = 0; i < R.Num; ++i) To[i] = From[i] + Moved; } }
	Swap(T.WasParts, T.Parts); if (!bParts) T.WasParts.Reset(); Swap(T.WasRuns, T.Runs); T.WasFresh = MoveTemp(Now); T.WasOrigin = F.Origin; T.Parts.Reset(); T.Runs.Reset();
}

static void SubmitLayer(UWorld* W, int32 Layer)
{
	static bool bShown[GLayers] = {}; const bool bAny = bGOpen[Layer]; if (!bAny && !bShown[Layer]) return; FMCGpuModelFrame& F = Frame(Layer); bGOpen[Layer] = false; bShown[Layer] = bAny; TWeakObjectPtr<UMCModelGpuComponent>& C = GComps[Layer];
	if (!C.IsValid() || C->GetWorld() != W)
	{
		AActor* A = W->SpawnActor<AActor>(); if (!A) { F = FMCGpuModelFrame(); return; } auto* N = NewObject<UMCModelGpuComponent>(A); N->TranslucencySortPriority = Layer == 1 ? 1 : -3; // before the water of the chunks that are not close, which has -2
		 A->SetRootComponent(N); N->RegisterComponent(); C = N;
		if (!Layer) { GTrails[0] = FTrail(); GFixed.Reset(); GNewFixed.Reset(); GNumFixed = 0; F = FMCGpuModelFrame(); return; } // the boxes lay in the old component: this frame is given up, the next one brings them again
	}
	if (!Layer && GNewFixed.Num()) { C->AddFixed(GNewFixed); GNewFixed.Reset(); }
	const auto Swap = [](const FVector& V) { return FVector3f((float)V.X, (float)V.Z, (float)V.Y); }; F.Light0 = Swap(GMCModelLight[0]); F.Light1 = Swap(GMCModelLight[1]); if (C->GetOwner()->GetActorLocation() != F.Origin) C->GetOwner()->SetActorLocation(F.Origin);
	static TWeakObjectPtr<UMCModelGpuComponent> LitOne[GLayers]; static bool bShadows[GLayers] = {}; const bool bShadow = !Layer && GMCOptions.Get(TEXT("entityShadows")) > 0.5; if (Layer != 1 && (MCLook_On() != (LitOne[Layer] == C) || (MCLook_On() && bShadow != bShadows[Layer]))) { C->SetLit(MCLook_On(), bShadow); bShadows[Layer] = bShadow; LitOne[Layer] = MCLook_On() ? C : nullptr; }
	if (Layer != 1 && MCLook_On()) { FMCZone Z(TEXT("trail")); Trail(F, GTrails[Layer]); } // mobs and items cast shadows then, rain and smoke do not
	if (Layer != 1 && MCUltra_On()) for (const auto& Q : F.Quads) if (Q.Value.Num()) F.Sheet.Add(Q.Key, MCLook_Sheet(Q.Key));
	const int32 Room = F.Fresh.Num() + F.Fresh.Num() / 8; F.bMobs = !Layer; { FMCZone Z(TEXT("hand over")); C->Show(MoveTemp(F)); } F = FMCGpuModelFrame(); F.Fresh.Reserve(Room); // the next picture needs about as much: growing step by step took longer than filling it
	static double Next[GLayers] = {}; if (const double Now = FPlatformTime::Seconds(); Now >= Next[Layer]) { Next[Layer] = Now + 5.0; const FMCModelGpuStats S = C->Stats(); UE_LOG(LogMCUnreal, Log, TEXT("GPUMODELS %d: %d parts, %d quads in %d draws, %d fixed quads on the card"), Layer, S.Parts, S.Quads, S.Draws, S.Fixed); }
}
void MCGpuModels::Submit(UWorld* W) { if (On() && W) for (int32 i = 0; i < GLayers; ++i) SubmitLayer(W, i); GWho = 0; GLayer = 0; }
