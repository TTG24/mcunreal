// MCCape.cpp, see MCCape.h. A net of points (17 x 5 close by in ULTRA, 9 x 3 otherwise), tied to each other, hangs from the shoulders in the world itself: whatever the player does moves only the shoulders, and the rest follows by its own weight. The box of the cape is then bent along it, in pieces finer than the net, on a smooth curve through its points.
#include "Entity/MCCape.h"
#include "Entity/MCGpuModels.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Entity/MCModelRuntime.h"
#include "Gui/MCProfiler.h"
#include "HAL/IConsoleManager.h"
#include "MCUltra.h"
#include "Misc/App.h"
#include "Render/MCLook.h"
#include "Player/MCPhysics.h"
#include "World/MCWorldManager.h"

static TAutoConsoleVariable<int32> CVarCape(TEXT("mc.cape"), 1, TEXT("1: capes are cloth with weight in FABULOUS and ULTRA; 0: stiff as in Minecraft everywhere"));

namespace
{
constexpr int32 MaxR = 16, MaxC = 4, DrawR = 32, DrawC = 8; const UWorld* GWhere = nullptr; FVector GAt;
struct FFine { int32 R, C, Turns, DrawR, DrawC; }; // the net: rows, columns, how often its threads are pulled straight; the pieces that are drawn
const FFine Coarse = { 8, 2, 7, 8, 2 }, Middle = { 8, 2, 8, 16, 4 }, Fine = { MaxR, MaxC, 13, DrawR, DrawC };

using V3 = FVector3f;
struct FCape
{
	V3 P[MaxR + 1][MaxC + 1], V[MaxR + 1][MaxC + 1]; uint64 Frame = 0; double Seen = 0; float Fell[9][5] = {}; bool bFell = false; /* how squarely snow and rain came down on its outer side in the last seconds, from the shoulders to the hem */ float Wave = 0; bool bWet = false; const FFine* Q = &Middle; FVector Base = FVector::ZeroVector; // all points are counted from Base, so that small numbers will do

	struct FFrame { V3 Top[2], Down, Back, Rest; float Long = 0, Wide = 0; }; // Top: the shoulders; Down, Back: of the body; Rest: how the cloth lies when nothing moves
	void Lay(const FFrame& F) { for (int32 R = 0; R <= Q->R; ++R) for (int32 C = 0; C <= Q->C; ++C) { P[R][C] = FMath::Lerp(F.Top[0], F.Top[1], (float)C / Q->C) + F.Rest * (F.Long * R / Q->R); V[R][C] = V3::ZeroVector; } }
	void Become(const FFine* To) // nearer or farther: the same cloth in another net
	{
		if (To->R != Q->R || To->C != Q->C)
		{
			V3 A[MaxR + 1][MaxC + 1], B[MaxR + 1][MaxC + 1]; for (int32 R = 0; R <= To->R; ++R) for (int32 C = 0; C <= To->C; ++C)
			{
				const float Y = (float)R * Q->R / To->R, X = (float)C * Q->C / To->C; const int32 R0 = FMath::Min((int32)Y, Q->R - 1), C0 = FMath::Min((int32)X, Q->C - 1); const auto Mix = [&](const V3 (&M)[MaxR + 1][MaxC + 1]) { return FMath::Lerp(FMath::Lerp(M[R0][C0], M[R0][C0 + 1], X - C0), FMath::Lerp(M[R0 + 1][C0], M[R0 + 1][C0 + 1], X - C0), Y - R0); }; A[R][C] = Mix(P); B[R][C] = Mix(V);
			}
			FMemory::Memcpy(P, A, sizeof(P)); FMemory::Memcpy(V, B, sizeof(V));
		}
		Q = To;
	}

	static FORCEINLINE void Tie(V3& A, V3& B, float L2, float Ka, float Kb) // brings two points to their distance, L2 its square. Without a root: near the right length this is the same, and it is done ten thousand times
	{
		const V3 D = B - A; const float Q2 = D.X * D.X + D.Y * D.Y + D.Z * D.Z, K = (Q2 - L2) / (Q2 + L2); A += D * (K * Ka); B -= D * (K * Kb);
	}
	static FORCEINLINE void Apart(V3& A, V3& B, float L2, float Ka, float Kb) { const V3 D = B - A; const float Q2 = D.X * D.X + D.Y * D.Y + D.Z * D.Z; if (Q2 >= L2) return; const float K = (Q2 - L2) / (Q2 + L2); A += D * (K * Ka); B -= D * (K * Kb); } // only when they are too close
	void Step(const FFrame& F, const V3 (&Top)[2], float H)
	{
		const int32 Nr = Q->R, Nc = Q->C; const float Row = F.Long / Nr, Col = F.Wide / Nc; V3 N[MaxR + 1][MaxC + 1]; for (int32 C = 0; C <= Nc; ++C) N[0][C] = FMath::Lerp(Top[0], Top[1], (float)C / Nc);
		const float Fast = V[Nr / 2][Nc / 2].Size(); Wave += H * (bWet ? 2.2f + Fast * 0.7f : 3 + Fast * 2); const float Flap = bWet ? 0.5f + FMath::Min(Fast, 6.0f) * 0.5f : 0.15f + FMath::Min(Fast, 14.0f) * 1.1f;
		float Fold[MaxC + 1]; for (int32 C = 0; C <= Nc; ++C) Fold[C] = 0.45f * FMath::Sin(Wave * 1.37f + 5.0f * C / Nc);
		for (int32 R = 1; R <= Nr; ++R)
		{
			const float T = (float)R / Nr, Pull = (bWet ? 2.6f : 15.0f) * (0.85f + 0.3f * T), Keep = 1 / (1 + (bWet ? 5.0f : 3.1f - 0.5f * T) * H), S0 = FMath::Sin(Wave - T * 6.4f), S1 = FMath::Sin(Wave - T * 6.4f + 0.6f); // the hem is the heavy part; water carries and holds back
			for (int32 C = 0; C <= Nc; ++C) { V3& W = V[R][C]; W = (W + (V3(0, -Pull, 0) + F.Back * (Flap * T * (FMath::Lerp(S0, S1, (float)C / Nc) + Fold[C]))) * H) * Keep; N[R][C] = P[R][C] + W * H; }
		}
		const float Row2 = Row * Row, Col2 = Col * Col, Cross2 = Row2 + Col2, Hip = F.Long * 0.75f, Head = -0.12f * F.Long; /* the back is twelve pixels long. Below it, whoever bends forward has nothing behind the legs, and the cloth hangs straight down */ const float Bent = F.Back.Y > 0.05f && F.Down.Y < -0.7f ? F.Back.Y / -F.Down.Y : 0;
		for (int32 I = 0; I < Q->Turns; ++I) for (int32 R = 1; R <= Nr; ++R)
		{
			const float Ka = R > 1 ? 1.0f : 0.0f, Kb = 2 - Ka, Kc = R > 2 ? 1.0f : 0.0f; V3 *Up = N[R - 1], *Me = N[R]; // what hangs on the shoulders gives way alone
			for (int32 C = 0; C <= Nc; ++C) { Tie(Up[C], Me[C], Row2, Ka * 0.5f, Kb * 0.5f); if (R > 1) Apart(N[R - 2][C], Me[C], Row2 * 3.84f, Kc * 0.5f, (2 - Kc) * 0.5f); if (Nr > 8 && R > 3) { const float Kd = R > 4 ? 1.0f : 0.0f; Apart(N[R - 4][C], Me[C], Row2 * 14.6f, Kd * 0.5f, (2 - Kd) * 0.5f); } if (R > 2) Apart(N[0][C], Me[C], Row2 * R * R * 0.50f, 0, 1); } // stiff enough not to roll up like a carpet at a sudden start
			for (int32 C = 0; C < Nc; ++C) { Tie(Me[C], Me[C + 1], Col2, 0.5f, 0.5f); Tie(Up[C], Me[C + 1], Cross2, Ka * 0.5f, Kb * 0.5f); Tie(Up[C + 1], Me[C], Cross2, Ka * 0.5f, Kb * 0.5f); } if (Nc > 2) for (int32 C = 2; C <= Nc; ++C) Apart(Me[C - 2], Me[C], Col2 * 3.76f, 0.5f, 0.5f); // it may curve, but it is no paper that folds
			for (int32 C = 0; C <= Nc; ++C) { const V3 A = Me[C] - N[0][C]; const float D = A | F.Down, B = A | F.Back, Least = FMath::Clamp(D, 0.0f, Hip) * 0.07f + FMath::Max(D - Hip, 0.0f) * (0.07f - Bent); if (B < Least) Me[C] += F.Back * (Least - B); if (D < Head) Me[C] += F.Down * (Head - D); } // never into the back, never over the head
		}
		const float Calm = FMath::Min(1.0f, H * 6), Inv = 1 / H; for (int32 R = 0; R <= Nr; ++R)
		{
			V3 Mid = V3::ZeroVector; for (int32 C = 0; C <= Nc; ++C) { V[R][C] = R ? ((N[R][C] - P[R][C]) * Inv).GetClampedToMaxSize(40) : V3::ZeroVector; P[R][C] = N[R][C]; Mid += V[R][C]; } Mid /= (float)(Nc + 1); for (int32 C = 0; C <= Nc; ++C) V[R][C] = FMath::Lerp(V[R][C], Mid, Calm); // twisting dies away
		}
	}
	void Move(FFrame& F, const FVector& Left, const FVector& Right, double Now, const FFine* To)
	{
		if (Frame == GFrameCounter) return; Become(To); if (!Frame || FVector::DistSquared(Left, Base) > 64 * 64) { const V3 By(Base - Left); Base = Left; for (auto& Line : P) for (V3& X : Line) X += By; } F.Top[0] = V3(Left - Base); F.Top[1] = V3(Right - Base);
		const double Dt = Now - Seen; const bool bAnew = !Frame || Dt > 0.5 || Dt < 0 || V3::DistSquared(P[0][0], F.Top[0]) > 9; Frame = GFrameCounter; Seen = Now; if (bAnew) { Lay(F); return; } if (Dt <= 0) return;
		const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Dt * 66), 1, 7); const V3 Was[2] = { P[0][0], P[0][Q->C] }; for (int32 I = 1; I <= Steps; ++I) { const float K = (float)I / Steps; const V3 Top[2] = { FMath::Lerp(Was[0], F.Top[0], K), FMath::Lerp(Was[1], F.Top[1], K) }; Step(F, Top, (float)FMath::Min(Dt, 0.12) / Steps); }
	}
};
TMap<int32, FCape> GCapes;

V3 Curve(const V3& A, const V3& B, const V3& C, const V3& D, float T) { return B + ((C - A) + ((A * 2 - B * 5 + C * 4 - D) + ((B - C) * 3 + D - A) * T) * T) * (T * 0.5f); } // through B and C, smoothly
}

FMCCapeScope::FMCCapeScope(const UWorld* World, const FVector& At) { GWhere = World; GAt = At; }
FMCCapeScope::~FMCCapeScope() { GWhere = nullptr; }

bool MCCape_Draw(const FMCGearCtx& C, int32 Eid, const FMCPose& Pose, mcm::Model& M, const FString& Picture, FMCItemMeshes& Out)
{
	if (!GWhere || !IsInGameThread() || !MCLook_On() || !CVarCape.GetValueOnGameThread()) return false; const mcm::ModelPart* Part = M.root->Below("cape"); if (!Part || !Part->Def || Part->Def->Faces.empty()) return false; FMCZone Zone(TEXT("cape"));
	mcm::RenderState Rest = C.S; Rest.capeFlap = Rest.capeLean = Rest.capeLean2 = 0; M.Animate(Rest); FMCPose Body = Pose, Cape = Pose; Body.Into(M, "body"); Cape.Into(M, "body/cape");
	FVector Lo(1e9), Hi(-1e9); for (const mcm::Polygon& G : Part->Def->Faces) for (const mcm::Vertex& V : G.V) { const FVector X(V.x, V.y, V.z); Lo = Lo.ComponentMin(X); Hi = Hi.ComponentMax(X); } const double MidZ = (Lo.Z + Hi.Z) / 2; const auto At = [&Cape](double X, double Y, double Z) { return Cape.Point(X / 16, Y / 16, Z / 16); };
	const FVector Left = At(Lo.X, Lo.Y, MidZ), Right = At(Hi.X, Lo.Y, MidZ), Below = At(Lo.X, Hi.Y, MidZ), Outer = At(Lo.X, Lo.Y, MidZ + 1); FCape::FFrame F; F.Wide = (float)(Right - Left).Size(); F.Long = (float)(Below - Left).Size(); F.Rest = V3((Below - Left).GetSafeNormal());
	const FVector Zero = Body.Point(0, 0, 0); F.Down = V3((Body.Point(0, 1, 0) - Zero).GetSafeNormal()); F.Back = V3((Body.Point(0, 0, 1) - Zero).GetSafeNormal()); if (F.Long < 1e-3 || F.Wide < 1e-3) return false;

	const double Now = FApp::GetCurrentTime(); if (GCapes.Num() > 64) for (auto It = GCapes.CreateIterator(); It; ++It) if (Now - It.Value().Seen > 5) It.RemoveCurrent();
	FCape& K = GCapes.FindOrAdd(Eid); if (const UMCWorldManager* W = GWhere->GetSubsystem<UMCWorldManager>()) { const FVector Mid = GAt + Left + (Below - Left) * 0.4; K.bWet = FMCPhysicsData::Get().State(W->GetStateId(FMath::FloorToInt32(Mid.X), FMath::FloorToInt32(Mid.Y), FMath::FloorToInt32(Mid.Z))).Fluid == 1; }
	double Far = 0; if (const APlayerController* Eyes = GWhere->GetFirstPlayerController(); Eyes && Eyes->PlayerCameraManager) Far = FVector::Dist(FVector(GAt.X, GAt.Z, GAt.Y) * 100, Eyes->PlayerCameraManager->GetCameraLocation()) / 100; static float Reach = 10; static int32 Finest = 0; static uint64 Counted = 0; if (Counted != GFrameCounter) { Counted = GFrameCounter; Reach = Finest > 4 ? FMath::Max(Reach * 0.93f, 3.0f) : Finest < 4 ? FMath::Min(Reach * 1.02f, 10.0f) : Reach; Finest = 0; } // the finest net only for the four or so that are nearest
	const double Near = MCUltra_On() ? Reach * (K.Q == &Fine ? 1.1 : 1.0) : 0, Medium = K.Q == &Coarse ? 24 : 26; Finest += Far < Near; K.Move(F, GAt + Left, GAt + Right, Now, Far < Near ? &Fine : Far < Medium ? &Middle : &Coarse);

	// the cloth as it is drawn: a smooth surface through the net
	const int32 Nr = K.Q->R, Nc = K.Q->C, Dr = K.Q->DrawR, Dc = K.Q->DrawC; static V3 S[DrawR + 1][DrawC + 1], Nm[DrawR + 1][DrawC + 1]; V3 Lines[DrawR + 1][MaxC + 1]; const V3 Shift(K.Base - GAt);
	for (int32 C0 = 0; C0 <= Nc; ++C0) for (int32 R = 0; R <= Dr; ++R) { const float Y = (float)R * Nr / Dr; const int32 I = FMath::Min((int32)Y, Nr - 1); Lines[R][C0] = Curve(K.P[FMath::Max(I - 1, 0)][C0], K.P[I][C0], K.P[I + 1][C0], K.P[FMath::Min(I + 2, Nr)][C0], Y - I) + Shift; }
	for (int32 R = 0; R <= Dr; ++R) for (int32 C0 = 0; C0 <= Dc; ++C0) { const float X = (float)C0 * Nc / Dc; const int32 I = FMath::Min((int32)X, Nc - 1); S[R][C0] = Curve(Lines[R][FMath::Max(I - 1, 0)], Lines[R][I], Lines[R][I + 1], Lines[R][FMath::Min(I + 2, Nc)], X - I); }
	const double Thick = (Outer - Left).Size(); const float Side = (FVector::CrossProduct(Right - Left, Below - Left) | (Outer - Left)) < 0 ? -1.0f : 1.0f;
	for (int32 R = 0; R <= Dr; ++R) for (int32 C0 = 0; C0 <= Dc; ++C0) Nm[R][C0] = V3::CrossProduct(S[R][FMath::Min(C0 + 1, Dc)] - S[R][FMath::Max(C0 - 1, 0)], S[FMath::Min(R + 1, Dr)][C0] - S[FMath::Max(R - 1, 0)][C0]).GetSafeNormal() * Side;

	FVector3f From; float FellDt = 0; const bool bFalls = MCGpuModels::Falling(From, FellDt); if (bFalls) { const float Blend = K.bFell ? 1 - FMath::Exp(-FellDt / 7.0f) : 1.0f; for (int32 R = 0; R < 9; ++R) for (int32 C0 = 0; C0 < 5; ++C0) K.Fell[R][C0] += ((Nm[R * Dr / 8][C0 * Dc / 4] | From) - K.Fell[R][C0]) * Blend; } K.bFell = bFalls;
	const auto FellAt = [&](float Y, float X) { const int32 R = FMath::Min((int32)Y, 7), C0 = FMath::Min((int32)X, 3); return FMath::Lerp(FMath::Lerp(K.Fell[R][C0], K.Fell[R][C0 + 1], X - C0), FMath::Lerp(K.Fell[R + 1][C0], K.Fell[R + 1][C0 + 1], X - C0), Y - R); };
	FMCModelMesh& O = Out.FindOrAdd(Picture); const int32 Faces = 2 * (Dr * Dc + Dr + Dc); O.P.Reserve(O.P.Num() + Faces * 4); O.N.Reserve(O.N.Num() + Faces * 4); O.UV.Reserve(O.UV.Num() + Faces * 4); O.C.Reserve(O.C.Num() + Faces * 4); O.L.Reserve(O.L.Num() + Faces * 4); O.T.Reserve(O.T.Num() + Faces * 6);
	struct FCorner { FVector P, N; FVector2D Uv; FColor C; uint8 F; }; static FCorner Grid[2][DrawR + 1][DrawC + 1]; // the corners of one face of the box; those of the thin ones differ on their two long sides
	for (const mcm::Polygon& G : Part->Def->Faces) // six faces: the two large ones in Dr x Dc pieces, the thin ones in one line of them
	{
		const auto Spans = [&G](float mcm::Vertex::*A) { for (const mcm::Vertex& V : G.V) if (FMath::Abs(V.*A - G.V[0].*A) > 0.01f) return true; return false; }; const bool Sx = Spans(&mcm::Vertex::x), Sy = Spans(&mcm::Vertex::y), Sz = Spans(&mcm::Vertex::z); const int32 Ny = Sy ? Dr : 1, Nx = Sx ? Dc : 1; const V3 Gn(G.Normal[0], G.Normal[1], G.Normal[2]);
		const auto IsRight = [&](const mcm::Vertex& V) { return V.x > (Lo.X + Hi.X) / 2; }; const auto IsLow = [&](const mcm::Vertex& V) { return V.y > (Lo.Y + Hi.Y) / 2; }; const auto IsOut = [&](const mcm::Vertex& V) { return V.z > MidZ; }; const int32 R0 = Sy ? 0 : IsLow(G.V[0]) ? Dr : 0, C0 = Sx ? 0 : IsRight(G.V[0]) ? Dc : 0;
		for (int32 Z = 0; Z < 2; ++Z)
		{
			if (!Sz && Z != (int32)IsOut(G.V[0])) continue; const double Off = ((Z ? Hi.Z : Lo.Z) - MidZ) * Thick;
			for (int32 R = R0; R <= (Sy ? Dr : R0); ++R) { const V3 Ax = (S[R][Dc] - S[R][0]).GetSafeNormal(); for (int32 X = C0; X <= (Sx ? Dc : C0); ++X)
			{
				const double Ty = (double)R / Dr, Tx = (double)X / Dc; FVector2D Uv(0, 0); for (const mcm::Vertex& J : G.V) if (!Sz || IsOut(J) == (Z == 1)) { const double Share = (Sx ? (IsRight(J) ? Tx : 1 - Tx) : 1) * (Sy ? (IsLow(J) ? Ty : 1 - Ty) : 1); Uv.X += J.u * Share; Uv.Y += J.v * Share; }
				const V3 &Nn = Nm[R][X], At1 = S[R][X] + Nn * (float)Off, N = (Nn * Gn.Z + Ax * Gn.X + V3::CrossProduct(Nn, Ax) * (Side * Gn.Y)).GetSafeNormal(); const FVector Nd(N); const double Li = FMath::Min(1.0, (FMath::Max(0.0, GMCModelLight[0] | Nd) + FMath::Max(0.0, GMCModelLight[1] | Nd)) * 0.6 + 0.4); const uint8 Lc = (uint8)(255 * Li + 0.5);
				Grid[Z][R][X] = { FVector(At1.X, At1.Z, At1.Y) * 100.0, FVector(N.X, N.Z, N.Y), FVector2D(Uv.X, 1.0 - Uv.Y), FColor(Lc, Lc, Lc, 255), (uint8)FMath::Clamp(FMath::RoundToInt32((Sx && Sy ? FellAt((float)R * 8 / Dr, (float)X * 4 / Dc) * Gn.Z : (N | From)) * 127.0f) + 128, 1, 255) };
			} }
		}
		const FCorner* Of[4]; for (int32 I = 0; I < 4; ++I) { const mcm::Vertex& V = G.V[I]; Of[I] = &Grid[IsOut(V)][Sy ? IsLow(V) : R0][Sx ? IsRight(V) : C0]; }
		for (int32 R = 0; R < Ny; ++R) for (int32 X = 0; X < Nx; ++X)
		{
			const int32 First = O.P.Num(); const bool bF = bFalls && O.F.Num() == First; for (int32 I = 0; I < 4; ++I) { const FCorner& Q = Of[I][R * (DrawC + 1) + X]; if (bF) O.F.Add(Q.F); O.P.Add(Q.P); O.N.Add(Q.N); O.UV.Add(Q.Uv); O.C.Add(Q.C); O.L.Add(C.Light); } O.T.Append({ First, First + 1, First + 2, First, First + 2, First + 3 });
		}
	}
	return true;
}
