#include "World/MCItemForms.h"
#include "Generated/MCItemIcons.generated.h"
#include "Net/MCMods.h"
#include "MCUnreal.h"
#include "Math/Float16.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace MCItemForms
{
struct FBytes { TArray<uint8> B; int32 At = 0; template<typename T> T Get() { T V{}; if (At + (int32)sizeof(T) <= B.Num()) FMemory::Memcpy(&V, &B[At], sizeof(T)); At += sizeof(T); return V; } template<typename T> void Into(T& V) { V = Get<T>(); } template<int32 N> void Into(float (&V)[N]) { for (float& F : V) F = Get<float>(); } FString Name() { const int32 N = Get<uint8>(); const FString S = At + N <= B.Num() ? FString(FUTF8ToTCHAR((const ANSICHAR*)&B[At], N)) : FString(); At += N; return S; } };

// Where on the sheet, upwards as the card counts. The card keeps such numbers with 11 bits, a quarter of a pixel here: rounded over the edge, the picture beside it showed as a thin line along flowers in the hand.
static float OnSheet(float At, int32 First, int32 Size, int32 All) { constexpr float Hair = 1e-5f; const float Lo = (float)First / All + Hair, Hi = (float)(First + Size) / All - Hair; FFloat16 H(FMath::Clamp((First + At * Size) / All, Lo, Hi)); while (H.GetFloat() < Lo) ++H.Encoded; while (H.GetFloat() > Hi) --H.Encoded; return H.GetFloat(); }

static void Part(TArray<FFace>& Faces) // several layers on one side (the edge of grass, what is in a bottle, dyed leather) must not lie at the same depth: each later one 1/500 of a block further out
{
	constexpr float Step = 0.002f, E = 1e-4f; struct FFlat { bool bIs; float At; FBox2f Over; }; TArray<FFlat> Flat; for (const FFace& F : Faces) { const int32 A = F.Dir < 2 ? 1 : F.Dir < 4 ? 2 : 0; FBox3f B(ForceInit); for (int32 K = 0; K < 4; ++K) B += FVector3f(F.P[K * 3], F.P[K * 3 + 1], F.P[K * 3 + 2]); Flat.Add({ B.Max[A] - B.Min[A] <= E, B.Min[A], FBox2f({ B.Min[(A + 1) % 3], B.Min[(A + 2) % 3] }, { B.Max[(A + 1) % 3], B.Max[(A + 2) % 3] }) }); }
	for (int32 I = 1; I < Faces.Num(); ++I)
	{
		if (!Flat[I].bIs) continue; const float Out = Faces[I].Dir & 1 ? Step : -Step; int32 Below = 0; for (int32 J = 0; J < I; ++J) { const FBox2f Both = Flat[I].Over.Overlap(Flat[J].Over); if (Flat[J].bIs && Faces[J].Dir == Faces[I].Dir && FMath::Abs(Flat[J].At - Flat[I].At - Out * Below) < E && Both.bIsValid && Both.GetSize().GetMin() > E) ++Below; }
		if (!Below) continue; Flat[I].At += Out * Below; for (int32 K = 0; K < 4; ++K) Faces[I].P[K * 3 + (Faces[I].Dir < 2 ? 1 : Faces[I].Dir < 4 ? 2 : 0)] += Out * Below;
	}
}

static ETint TintOf(const FString& Name)
{
	FString Item, Case; const bool bCase = Name.Split(TEXT("@="), &Item, &Case); if (!bCase) Item = Name; if (Item == TEXT("wolf_armor")) return bCase ? ETint::DyeOver : ETint::Fixed;
	static const TMap<FString, ETint> By = { { TEXT("potion"), ETint::Potion }, { TEXT("splash_potion"), ETint::Potion }, { TEXT("lingering_potion"), ETint::Potion }, { TEXT("tipped_arrow"), ETint::Potion }, { TEXT("leather_helmet"), ETint::Dye }, { TEXT("leather_chestplate"), ETint::Dye }, { TEXT("leather_leggings"), ETint::Dye }, { TEXT("leather_boots"), ETint::Dye },
		{ TEXT("leather_horse_armor"), ETint::Dye }, { TEXT("firework_star"), ETint::Firework }, { TEXT("grass_block"), ETint::Grass }, { TEXT("fern"), ETint::Grass }, { TEXT("short_grass"), ETint::Grass }, { TEXT("bush"), ETint::Grass } }; const ETint* T = By.Find(Item); return T ? *T : ETint::Fixed;
}

static FData Load()
{
	FData D; FBytes M, S; const FString Dir = FPaths::ProjectContentDir() / TEXT("MCUnreal/Data/"); if (!FFileHelper::LoadFileToArray(M.B, *(Dir + TEXT("mcitemmodels.bin"))) || !FFileHelper::LoadFileToArray(S.B, *(Dir + TEXT("mcitemsprites.bin"))) || M.B.Num() < 8 || S.B.Num() < 12 || FMemory::Memcmp(M.B.GetData(), "MCI1", 4)) { UE_LOG(LogMCUnreal, Error, TEXT("ITEMS: cannot load the item models (run Tools/java/run_dump_items.sh, then Tools/build_item_sprites.py)")); return D; }
	const int32 W = S.Get<int32>(), H = S.Get<int32>(), Num = S.Get<int32>(); struct FSpot { uint16 X, Y, W, H; }; TArray<FSpot> Spots; for (int32 I = 0; I < Num; ++I) { FSpot P; for (uint16* V : { &P.X, &P.Y, &P.W, &P.H }) *V = S.Get<uint16>(); Spots.Add(P); }
	M.At = 4; const int32 Names = M.Get<int32>(); check(Names == Num); for (int32 I = 0; I < Names; ++I) M.Name(); D.Faces.SetNum(M.Get<int32>());
	for (TArray<FFace>& L : D.Faces)
	{
		L.SetNum(M.Get<uint16>()); for (FFace& F : L) { M.Into(F.Dir); M.Into(F.Tint); M.Into(F.Emission); M.Into(F.bTranslucent); M.Into(F.Shade); const FSpot& P = Spots[M.Get<uint16>()]; M.Into(F.P); for (int32 K = 0; K < 4; ++K) { const float U = M.Get<float>(), V = M.Get<float>(); F.U[K] = OnSheet(U, P.X, P.W, W); F.V[K] = 1 - OnSheet(1 - V, H - P.Y - P.H, P.H, H); } } Part(L);
	}
	D.Items.SetNum(M.Get<int32>()); for (int32 I = 0; I < D.Items.Num(); ++I)
	{
		FItem& T = D.Items[I]; T.Name = M.Name(); T.Tint = TintOf(T.Name); T.bUnfolds = T.Name.EndsWith(TEXT("compass")) || T.Name == TEXT("clock"); D.Ids.Add(T.Name, I); T.Held.SetNum(M.Get<uint8>());
		for (FHeld& C : T.Held) { C.bBlockLight = M.Get<uint8>() != 0; C.Layers.SetNum(M.Get<uint8>()); for (FLayer& L : C.Layers) { L.Faces = M.Get<int32>(); L.Special = M.Name(); L.Foil = M.Get<uint8>(); L.bTransform = M.Get<uint8>() != 0; M.Into(L.R); M.Into(L.T); M.Into(L.S); M.Into(L.L); L.Tints.SetNum(M.Get<uint8>()); for (uint32& C1 : L.Tints) M.Into(C1); } }
	}
	if (const int32 Own = MCItemIcons::GItemCount, More = MCItem_Count() - Own; More > 0 && D.Items.Num() >= Own) { D.Items.InsertDefaulted(Own, More); for (const auto& I : MCMods_Items()) if (D.Items.IsValidIndex(I.Key)) D.Items[I.Key].Name = I.Value.Name; D.Ids.Reset(); for (int32 I = 0; I < D.Items.Num(); ++I) D.Ids.Add(D.Items[I].Name, I); } // those of mods come right after the game's own; how they look their jars say (MCPackItems.cpp)
	for (const FItem& T : D.Items) { FString Item, Case; if (T.Name.Split(TEXT("@="), &Item, &Case)) if (const int32* I = D.Ids.Find(Item)) D.Cases.Add(*I); } UE_LOG(LogMCUnreal, Log, TEXT("ITEMS: %d items, %d quad lists"), D.Items.Num(), D.Faces.Num()); return D;
}
const FData& Get() { static const FData D = Load(); return D; }
const FHeld* Find(int32 Id, EMCItemContext C) { const FData& D = Get(); return D.Items.IsValidIndex(Id) && D.Items[Id].Held.IsValidIndex((int32)C) ? &D.Items[Id].Held[(int32)C] : nullptr; }

void Place(const FLayer& L, EMCItemContext C, FMCPose& P) // in the left hand everything is mirrored
{
	if (L.bTransform) { const double Side = C == EMCItemContext::ThirdPersonLeft || C == EMCItemContext::FirstPersonLeft ? -1 : 1; P.Translate(Side * L.T[0], L.T[1], L.T[2]); P.Deg(XP, L.R[0]); P.Deg(YP, Side * L.R[1]); P.Deg(ZP, Side * L.R[2]); P.Scale(L.S[0], L.S[1], L.S[2]); }
	P.Translate(-0.5, -0.5, -0.5); FMCPose Was = P; for (int32 R = 0; R < 3; ++R) for (int32 K = 0; K < 4; ++K) { P.M[R][K] = 0; for (int32 I = 0; I < 4; ++I) P.M[R][K] += Was.M[R][I] * L.L[K * 4 + I]; }
}

int32 AddFace(FMCModelMesh& M, const FMCPose& Pose, const float* P, const FVector& N, const FColor& Color, const FVector2D& Light, const FVector& Origin)
{
	const int32 V = M.P.Num(); const FVector Out(N.X, N.Z, N.Y); for (int32 K = 0; K < 4; ++K) { const FVector At = Pose.Point(P[K * 3], P[K * 3 + 1], P[K * 3 + 2]); M.P.Add(FVector(At.X, At.Z, At.Y) * 100 + Origin); M.N.Add(Out); M.C.Add(Color); M.L.Add(Light); } M.T.Append({ V, V + 1, V + 2, V, V + 2, V + 3 }); return V;
}
FVector2D Unfolded(int32 Dir, const float* P) { switch (Dir) { case 0: return { P[0], -P[2] }; case 1: return { P[0], P[2] }; case 2: return { -P[0], -P[1] }; case 3: return { P[0], -P[1] }; case 4: return { -P[2], -P[1] }; default: return { P[2], -P[1] }; } }
}
