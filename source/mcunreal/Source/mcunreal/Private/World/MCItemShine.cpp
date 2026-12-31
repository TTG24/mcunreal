// MCItemShine.cpp: the shine that runs over enchanted things. Which pixels shine, and where in the picture of the shine each of them lies, stands still; only the offset moves. So that is kept, and a new picture is one
// shift and one read of four pixels for each, on all cores at once. Working all of it out anew took 13 of 16 ms with 300 enchanted things in frames (2026-12-28).
#include "Async/ParallelFor.h"
#include "Entity/MCEntityActor.h"
#include "Net/MCConnection.h"
#include "Player/MCOptions.h"
#include "ProceduralMeshComponent.h"
#include "Render/MCGlint.h"
#include "Render/MCTextureUtil.h"
#include "Sound/MCSoundLoops.h"
#include "World/MCItemForms.h"

namespace MCItemForms
{
namespace
{
constexpr int32 FineBits = 12, Fine = 1 << FineBits, Hole = 26; // places in the picture of the shine as whole numbers; what is less solid than a tenth is a hole
struct FShine { int32 W = 0, H = 0; TArray<int32> At; TArray<FIntPoint> Uv; const FMCFlatPicture* Of = nullptr; uint64 Asked = 0; double Next = 0, Until = 0; TArray<FColor> Px; }; TMap<FString, TUniquePtr<FShine>> All; TArray<TPair<FString, FShine*>> Seen; // Until: then its holes have to be looked at again

const FMCFlatPicture& Pattern(bool bArmor) { return Picture(bArmor ? TEXT("gui/enchanted_glint_armor") : TEXT("gui/enchanted_glint_item")); }
FMCGlintState Offset() { FMCGlintState O; MCGlint_Offsets((int64)(FPlatformTime::Seconds() * 1000), O); return O; }
const TArray<uint8>& Bright() // the option Glint Strength and the square of it all, for sixteenths of a step
{
	static TArray<uint8> T; static double Was = -1; if (const double Now = GMCOptions.Get(TEXT("glintStrength")); Now != Was) { Was = Now; T.SetNum(4096); for (int32 I = 0; I < 4096; ++I) T[I] = (uint8)FMath::Min(FMath::RoundToInt32(FMath::Square(I / 16.0 / 255 * Now) * 255), 255); } return T;
}
void Paint(FShine& S, const FMCGlintState& O, const TArray<uint8>& B)
{
	const int32 W = S.Of->W, H = S.Of->H, Wide = W << FineBits, High = H << FineBits, Dx = FMath::RoundToInt32(O.O0 * Wide), Dy = FMath::RoundToInt32(O.O1 * High); const uint32* const From = (const uint32*)S.Of->P.GetData();
	for (int32 I = 0; I < S.At.Num(); ++I)
	{
		int32 X = S.Uv[I].X - Dx, Y = S.Uv[I].Y + Dy; if (X < 0) X += Wide; if (Y >= High) Y -= High; const int32 X0 = X >> FineBits, X1 = X0 + 1 < W ? X0 + 1 : 0; const uint32 *R0 = From + (Y >> FineBits) * W, *R1 = (Y >> FineBits) + 1 < H ? R0 + W : From, Fx = X & (Fine - 1), Fy = Y & (Fine - 1), Gx = Fine - Fx, Gy = Fine - Fy, P[4] = { R0[X0], R0[X1], R1[X0], R1[X1] };
		const auto Mix = [&](int32 Shift) { const auto C = [&](int32 K) { return P[K] >> Shift & 255; }; return B[((C(0) * Gx + C(1) * Fx) * Gy + (C(2) * Gx + C(3) * Fx) * Fy) >> 20]; }; S.Px[S.At[I]] = FColor(Mix(16), Mix(8), Mix(0), 255);
	}
}
struct FMaker // a new pattern: Add says that a pixel shines, and where in the unturned picture of the shine it lies
{
	const FString& Name; FShine& S; const double C = FMath::Cos(UE_DOUBLE_PI / 18), Sn = FMath::Sin(UE_DOUBLE_PI / 18); const float Scale;
	FMaker(const FString& InName, FIntPoint Size, bool bArmor, float InScale, bool bMoves) : Name(InName), S(*[&] { TUniquePtr<FShine>& P = All.FindOrAdd(InName); if (!P) P = MakeUnique<FShine>(); return P.Get(); }()), Scale(InScale) { S.W = Size.X; S.H = Size.Y; S.Of = &Pattern(bArmor); S.At.Reset(); S.Uv.Reset(); S.Px.Init(FColor(0, 0, 0, 255), S.W * S.H); S.Until = bMoves ? FPlatformTime::Seconds() + 0.05 : 1e30; }
	void Add(int32 X, int32 Y, const FVector2D& P) { const auto Whole = [](double V, int32 N) { const int64 M = (int64)N << FineBits, R = (int64)FMath::RoundToDouble((V * N - 0.5) * Fine) % M; return (int32)(R < 0 ? R + M : R); }; S.At.Add(Y * S.W + X); S.Uv.Add({ Whole((P.X * C - P.Y * Sn) * Scale, S.Of->W), Whole((P.X * Sn + P.Y * C) * Scale, S.Of->H) }); } // turned by ten degrees
	void Done() { if (S.At.Num()) Paint(S, Offset(), Bright()); MCWorldTexture_Set(Name, S.W, S.H, S.Px); }
};
bool Solid(const FMCFlatPicture& P, double U, double V) { return P.At(FMath::Clamp((int32)(U * P.W), 0, P.W - 1), FMath::Clamp((int32)(V * P.H), 0, P.H - 1))[3] >= Hole; }
FString Under(const FString& Texture) { return TEXT("glint/") + Texture.Replace(TEXT("/"), TEXT("_")); }
bool OnTexture(const FString& Name, const FString& Texture, float Scale, bool bArmor) // over a whole picture of a model: twice its size, at most 128 wide
{
	if (ShineOn(Name)) return true; const FMCFlatPicture& P = Picture(Texture); if (!P) return false; const float K = FMath::Min(2.0f, 128.0f / P.W); ShineOver(Name, P, FBox2f({ 0, 0 }, { 1, 1 }), FIntPoint(FMath::Max((int32)(P.W * K), 1), FMath::Max((int32)(P.H * K), 1)), Scale, bArmor); return true;
}
}

bool ShineOn(const FString& Name) { TUniquePtr<FShine>* P = All.Find(Name); if (!P) return false; FShine& S = **P; if (S.Asked == GFrameCounter) return true; if (FPlatformTime::Seconds() > S.Until) return false; S.Asked = GFrameCounter; Seen.Emplace(Name, &S); return true; }
void ShineForget() { Seen.Reset(); All.Reset(); } void ShineRefresh() { for (auto& S : All) S.Value->Until = 0; }

void ShineOver(const FString& Name, const FMCFlatPicture& Pic, const FBox2f& Part, FIntPoint Size, float Scale, bool bArmor, bool bMoves)
{
	FMaker M(Name, Size, bArmor, Scale, bMoves); const FVector2f Of = Part.GetSize(); if (Pic && *M.S.Of) for (int32 Y = 0; Y < Size.Y; ++Y) for (int32 X = 0; X < Size.X; ++X) if (const FVector2D P(Part.Min.X + (X + 0.5) / Size.X * Of.X, Part.Min.Y + (Y + 0.5) / Size.Y * Of.Y); Solid(Pic, P.X, P.Y)) M.Add(X, Y, P); M.Done();
}

void ShineUnfolded(const FString& Item, TConstArrayView<FUnfold> Faces, EMCItemContext Ctx, const FMCPose& Pose, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay) // every face gets a piece of one picture; which way it looks decides where on the paper it lies
{
	constexpr int32 Wide = 256; struct FPiece { FVector N; int32 Way, X, Y, W, H; }; TArray<FPiece, TInlineAllocator<64>> Pieces; int32 X = 0, Y = 0, Row = 0; uint32 Look = 0; const double Near = Ctx == EMCItemContext::FirstPersonLeft || Ctx == EMCItemContext::FirstPersonRight ? 0.75 : 1; // in the hand of the player the paper is smaller
	for (const FUnfold& F : Faces)
	{
		FPiece& P = Pieces.AddDefaulted_GetRef(); P.N = Pose.Normal(Outward(F.Dir).X, Outward(F.Dir).Y, Outward(F.Dir).Z); P.Way = 0; for (int32 D = 1; D < 6; ++D) if ((P.N | Outward(D)) > (P.N | Outward(P.Way)) + 1e-6) P.Way = D; Look = HashCombineFast(Look, P.Way);
		const auto Pixels = [&F](int32 A, int32 B) { return FMath::Clamp(FMath::CeilToInt32(4 * FMath::Max(FMath::Abs(F.U[B] - F.U[A]) * F.Pic->W, FMath::Abs(F.V[B] - F.V[A]) * F.Pic->H)), 2, 64); }; P.W = Pixels(0, 1); P.H = Pixels(1, 2); if (X + P.W > Wide) { X = 0; Y += Row; Row = 0; } P.X = X; P.Y = Y; X += P.W; Row = FMath::Max(Row, P.H);
	}
	const int32 High = Y + Row; if (!High) return; const FString Name = FString::Printf(TEXT("glint/%s_%x_%d"), *Item, Look, High);
	if (!ShineOn(Name))
	{
		FMaker M(Name, FIntPoint(Wide, High), false, MCGlintScale::Item, false); if (*M.S.Of) for (int32 I = 0; I < Pieces.Num(); ++I) if (const FUnfold& F = Faces[I]; *F.Pic)
		{
			const FPiece& P = Pieces[I]; FVector2D Paper[4]; for (int32 K = 0; K < 4; ++K) Paper[K] = Unfolded(P.Way, F.P + K * 3) / (128 * Near);
			for (int32 B = 0; B < P.H; ++B) for (int32 A = 0; A < P.W; ++A) { const double S = (A + 0.5) / P.W, T = (B + 0.5) / P.H, Of[4] = { (1 - S) * (1 - T), S * (1 - T), S * T, (1 - S) * T }; FVector2D On(0, 0); double U = 0, V = 0; for (int32 K = 0; K < 4; ++K) { On += Paper[K] * Of[K]; U += F.U[K] * Of[K]; V += F.V[K] * Of[K]; } if (Solid(*F.Pic, U, V)) M.Add(P.X + A, P.Y + B, On); }
		}
		M.Done();
	}
	FMCModelMesh& M = Out.FindOrAdd(Name + TEXT("|g")); for (int32 I = 0; I < Pieces.Num(); ++I) { const FPiece& P = Pieces[I]; AddFace(M, Pose, Faces[I].P, P.N, FColor(255, 255, 255, Overlay), FVector2D(240, 240), Origin); for (const FIntPoint C : { FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(1, 1), FIntPoint(0, 1) }) M.UV.Add(FVector2D((P.X + C.X * P.W) / (double)Wide, 1 - (P.Y + C.Y * P.H) / (double)High)); }
}
}

using namespace MCItemForms;

bool MCItemModels::AskGlint(const FString& Key) { return ShineOn(Key.EndsWith(TEXT("|g")) ? Key.LeftChop(2) : Key); }
void MCItemModels::TickGlint() // 60 times a second at most: it moves by a third of a pixel meanwhile
{
	if (!Seen.Num()) return; const double Now = FPlatformTime::Seconds(); const TArray<uint8>& B = Bright(); const FMCGlintState O = Offset(); TArray<TPair<FString, FShine*>, TInlineAllocator<32>> Due; for (auto& S : Seen) if (Now >= S.Value->Next && S.Value->At.Num()) { S.Value->Next = Now + 0.0155; Due.Add(MoveTemp(S)); } Seen.Reset();
	ParallelFor(Due.Num(), [&](int32 I) { Paint(*Due[I].Value, O, B); }, Due.Num() < 3 ? EParallelForFlags::ForceSingleThread : EParallelForFlags::None); for (const auto& S : Due) MCWorldTexture_Set(S.Key, S.Value->W, S.Value->H, S.Value->Px);
}
void MCItemModels::GlintModel(const mcm::ModelPart& Root, const FMCPose& P, const FString& Texture, uint8 Overlay, double Lift, FMCItemMeshes& Out, float Scale, bool bArmorGlint, const FVector& Origin)
{
	const FString Name = Under(Texture); OnTexture(Name, Texture, Scale, bArmorGlint); FMCModelMesh& M = Out.FindOrAdd(Name + TEXT("|g")); MCModel_Emit(Root, P, FColor::White, Overlay, Lift, M, Origin); while (M.L.Num() < M.P.Num()) M.L.Add(FVector2D(240, 240));
}
void MCItemShine_Animals(UProceduralMeshComponent* Mesh, const FMCItemMeshes& Worn, FMCItemMeshes& Out) // enchanted armour and saddles of animals: the same triangles once more
{
	const AMCEntityActor* Actor = Mesh ? Cast<AMCEntityActor>(Mesh->GetOwner()) : nullptr; const UMCConnection* C = Actor ? MCSound_Connection() : nullptr; const FMCEntityRecord* R = C ? C->EntityStore.Find(Actor->Eid) : nullptr; if (!R) return; enum { Body = 6, Saddle = 7 };
	for (const auto& W : Worn)
	{
		const FString& Key = W.Key; if (!Key.StartsWith(TEXT("mob/equipment/")) || Key.Contains(TEXT("humanoid")) || Key.Contains(TEXT("wings")) || Key.EndsWith(TEXT("_overlay"))) continue; const FMCEquipItem& E = R->Equip[Key.Contains(TEXT("_saddle")) ? Saddle : Body]; if (E.IsEmpty() || !E.bFoil) continue;
		const FString Name = Under(Key); OnTexture(Name, Key, MCGlintScale::Armor, true); const FMCModelMesh& M = W.Value; FMCModelMesh& G = Out.FindOrAdd(Name + TEXT("|g")); const int32 From = G.P.Num(); G.P.Append(M.P); G.N.Append(M.N); G.UV.Append(M.UV); for (const int32 I : M.T) G.T.Add(I + From); for (const FColor& Col : M.C) { G.C.Add(FColor(255, 255, 255, Col.A)); G.L.Add(FVector2D(240, 240)); }
	}
}
