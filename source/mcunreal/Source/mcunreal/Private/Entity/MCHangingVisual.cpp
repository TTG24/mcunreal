#include "Entity/MCHangingVisual.h"
#include "Engine/World.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Net/MCRegistryData.h"
#include "World/MCEnvironment.h"
#include "World/MCItemModels.h"
#include "World/MCMapStore.h"
#include "World/MCModels.h"
#include "World/MCPackItems.h"
#include "World/MCWorldManager.h"

FString MCEntity_RegistryName(const TCHAR* Registry, int32 Id);

namespace
{
constexpr double OffWall = 0.46875; // from the middle of its block towards the wall
const FVector Ways[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } };
FVector RightOf(const FVector& Way) { return FVector(Way.Z, 0, -Way.X); } // for whoever looks at it
FString PaintingOf(const FMCEntityRecord& R) { const FMCMetaValue* V = R.Metadata.Find(MCKey::Painting::DATA_PAINTING_VARIANT_ID); FString N = MCEntity_RegistryName(TEXT("minecraft:painting_variant"), V ? V->IntVal : 0); N.RemoveFromStart(TEXT("minecraft:")); return N; }
int32 WayOf(const FMCEntityRecord& R) { const FMCMetaValue* V = R.Metadata.Find(MCKey::HangingEntity::DATA_DIRECTION); return V ? V->IntVal : R.ObjectData; }
FIntVector BlockOf(const FVector& P) { return FIntVector(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); }

FVector2D LightIn(const FIntVector& B, const FVector2D& Otherwise)
{
	const UWorld* W = GWorld.GetReference(); const UMCWorldManager* WM = W ? W->GetSubsystem<UMCWorldManager>() : nullptr; if (!WM) return Otherwise; const FMCRenderState& S = FMCModelStore::Get().State(WM->GetStateId(B.X, B.Y, B.Z)); if (S.Flags & FMCRenderState::Emissive) return FVector2D(240, 240);
	return FVector2D(FMath::Max<int32>(WM->GetBlockLight(B.X, B.Y, B.Z), S.LightEmission) * 16, FMCEnvironment::Get().HasSkyLight() ? WM->GetSkyLight(B.X, B.Y, B.Z) * 16 : 0);
}

// A painting is cut into one piece per block, so that each piece has the light of its own place.
void Painting(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const int32 Way = WayOf(*Ctx.R); const FString Name = PaintingOf(*Ctx.R); const FIntPoint Size = MCPainting_Size(Name); if (Way < 2 || Way > 5 || Size.X <= 0) return; const FVector Front = Ways[Way], Right = RightOf(Front), Up(0, 1, 0); constexpr double Deep = 0.03125, Rim = 0.0625;
	FString Asset = MCReg_Str(MCReg_Find(TEXT("painting_variant"), Name), TEXT("asset_id")), Space, Path; if (Asset.IsEmpty()) Asset = Name; if (!Asset.Split(TEXT(":"), &Space, &Path)) Path = Asset; FMCModelMesh& Picture = Out.FindOrAdd((Space.IsEmpty() || Space == TEXT("minecraft") ? FString() : Space + TEXT(":")) + TEXT("painting/") + Path);
	FMCModelMesh Wood; for (int32 X = 0; X < Size.X; ++X) for (int32 Y = 0; Y < Size.Y; ++Y)
	{
		const FVector Mid = Right * (X + 0.5 - Size.X / 2.0) + Up * (Y + 0.5 - Size.Y / 2.0); const FVector2D Light = LightIn(BlockOf(Ctx.At + Mid), Ctx.Light); auto At = [&](int32 R, int32 U, int32 F) { return Mid + Right * (R * 0.5) + Up * (U * 0.5) + Front * (F * Deep); };
		auto Side = [&](FMCModelMesh& M, const FVector& Normal, FVector2D Lo, FVector2D Hi, const FVector& A, const FVector& B, const FVector& C, const FVector& D) { const FVector P[4] = { A, B, C, D }; const FVector2D Uv[4] = { Lo, { Hi.X, Lo.Y }, Hi, { Lo.X, Hi.Y } }; MCVis_Quad(M, P, Uv, Normal, FColor::White, Light, true); }; // Lo belongs to A, Hi to C
		Side(Picture, Front, FVector2D((double)X / Size.X, 1 - (double)Y / Size.Y), FVector2D((X + 1.0) / Size.X, 1 - (Y + 1.0) / Size.Y), At(-1, -1, 1), At(1, -1, 1), At(1, 1, 1), At(-1, 1, 1)); Side(Wood, -Front, FVector2D(1, 0), FVector2D(0, 1), At(-1, 1, -1), At(1, 1, -1), At(1, -1, -1), At(-1, -1, -1));
		if (Y == Size.Y - 1) Side(Wood, Up, FVector2D(0, 0), FVector2D(1, Rim), At(-1, 1, 1), At(1, 1, 1), At(1, 1, -1), At(-1, 1, -1)); if (Y == 0) Side(Wood, -Up, FVector2D(0, 0), FVector2D(1, Rim), At(-1, -1, -1), At(1, -1, -1), At(1, -1, 1), At(-1, -1, 1));
		if (X == 0) Side(Wood, Right, FVector2D(0, 0), FVector2D(Rim, 1), At(-1, 1, 1), At(-1, 1, -1), At(-1, -1, -1), At(-1, -1, 1)); if (X == Size.X - 1) Side(Wood, -Right, FVector2D(0, 0), FVector2D(Rim, 1), At(1, 1, -1), At(1, 1, 1), At(1, -1, 1), At(1, -1, -1));
	}
	Out.Add(TEXT("painting/back"), MoveTemp(Wood));
}

// A box of a frame, in sixteenths of a block. Its pictures lie on it as they would on a whole block.
void FrameBox(FMCModelMesh& M, const FMCPose& P, const FVector& Lo, const FVector& Hi, uint32 Sides, const FVector2D& Light)
{
	static const FVector Turned[6][3] = { { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } }, { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } }, { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } }, { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } }, { { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } } }; // out, right, up
	const FVector Mid = (Lo + Hi) / 2, Half = (Hi - Lo) / 2; for (int32 S = 0; S < 6; ++S) if (Sides >> S & 1)
	{
		const FVector& N = Turned[S][0]; FVector Q[4]; FVector2D Uv[4]; static const FVector2D Corner[4] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
		for (int32 I = 0; I < 4; ++I) { const FVector V = Mid + (N + Turned[S][1] * Corner[I].X + Turned[S][2] * Corner[I].Y) * Half; Q[I] = P.Point(V.X / 16, V.Y / 16, V.Z / 16); Uv[I] = FVector2D(S == 2 ? 16 - V.X : S == 4 ? V.Z : S == 5 ? 16 - V.Z : V.X, S == 0 ? 16 - V.Z : S == 1 ? V.Z : 16 - V.Y) / 16; }
		MCVis_Quad(M, Q, Uv, P.Normal(N.X, N.Y, N.Z), FColor::White, Light, true);
	}
}
void ItemFrame(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const int32 Way = Ctx.Int(MCKey::HangingEntity::DATA_DIRECTION, 3); if (Way < 0 || Way > 5) return; const bool bGlows = Ctx.Type == TEXT("glow_item_frame"), bUnseen = (Ctx.Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 32) != 0; const FMCMetaValue* Has = Ctx.R->Metadata.Find(MCKey::ItemFrame::DATA_ITEM); const FMCEquipItem* In = Has ? Has->Stack() : nullptr; const FMCMap* Map = In && In->MapId >= 0 ? MCMap_Find(In->MapId) : nullptr;
	static const float Turned[6][2] = { { 90, 180 }, { -90, 180 }, { 0, 0 }, { 0, 180 }, { 0, 90 }, { 0, -90 } }; FMCPose P; const FVector Back = Ways[Way] * OffWall; P.Translate(Back.X, Back.Y, Back.Z); P.Deg(XP, Turned[Way][0]); P.Deg(YP, Turned[Way][1]);
	if (!bUnseen) // four bars around a leather; with a map they are as wide as the block
	{
		const FVector2D Light(bGlows ? FMath::Max(80.0, Ctx.Light.X) : Ctx.Light.X, Ctx.Light.Y); const double A = Map ? 0 : 2, B = 16 - A, Z = Map ? 15.001 : 15; FMCPose F = P; F.Translate(-0.5, -0.5, -0.5); FMCModelMesh& Wood = Out.FindOrAdd(TEXT("block/birch_planks")); constexpr uint32 All = 63, Upright = 60, Flat = 12;
		FrameBox(Wood, F, FVector(A, A, Z), FVector(B, A + 1, 16), All, Light); FrameBox(Wood, F, FVector(A, B - 1, Z), FVector(B, B, 16), All, Light); FrameBox(Wood, F, FVector(A, A + 1, Z), FVector(A + 1, B - 1, 16), Upright, Light); FrameBox(Wood, F, FVector(B - 1, A + 1, Z), FVector(B, B - 1, 16), Upright, Light);
		FrameBox(Out.FindOrAdd(bGlows ? TEXT("block/glow_item_frame") : TEXT("block/item_frame")), F, FVector(A + 1, A + 1, Map ? Z : 15.5), FVector(B - 1, B - 1, 16), Flat, Light);
	}
	if (!In || In->ItemId < 0) return; const int32 Eighths = Ctx.Int(MCKey::ItemFrame::DATA_ROTATION); P.Translate(0, 0, bUnseen ? 0.5 : 0.4375);
	if (Map) { P.Deg(ZP, 180 + 90 * (Eighths % 4)); P.Scale(1 / 128.0, 1 / 128.0, 1 / 128.0); P.Translate(-64, -64, -1); MCMap_Content(*Map, P, bGlows ? FVector2D(208, 240) : Ctx.Light, true, Out); return; } // maps turn by quarters
	P.Deg(ZP, 45 * Eighths); P.Scale(0.5, 0.5, 0.5); const FMCItemTints Tint = MCPackItem_Tints(*In); MCItemModels::Emit(In->ItemId, EMCItemContext::Fixed, P, MCVis_Light(Ctx.Light, bGlows), Out, FVector::ZeroVector, 255, &Tint);
}
}

FIntPoint MCPainting_Size(const FString& Name)
{
	if (const FNbtTag* D = MCReg_Find(TEXT("painting_variant"), Name)) return FIntPoint(FMath::Clamp((int32)MCReg_Num(D, TEXT("width"), 1), 1, 16), FMath::Clamp((int32)MCReg_Num(D, TEXT("height"), 1), 1, 16)); // the server says which ones there are
	struct FRow { FIntPoint Size; const TCHAR* Names; }; static const FRow Rows[] = { { FIntPoint(1, 1), TEXT("kebab aztec alban aztec2 bomb plant wasteland meditative") }, { FIntPoint(2, 1), TEXT("pool courbet sea sunset creebet") }, { FIntPoint(1, 2), TEXT("wanderer graham prairie_ride") }, { FIntPoint(2, 2), TEXT("match bust stage void skull_and_roses wither earth wind water fire baroque humble") },
		{ FIntPoint(3, 3), TEXT("bouquet cavebird cotan endboss fern owlemons sunflowers tides dennis") }, { FIntPoint(3, 4), TEXT("backyard pond") }, { FIntPoint(4, 2), TEXT("fighters changing finding lowmist passage") }, { FIntPoint(4, 3), TEXT("skeleton donkey_kong") }, { FIntPoint(4, 4), TEXT("pointer pigscene burning_skull unpacked orb") } };
	static const TMap<FString, FIntPoint> Usual = [] { TMap<FString, FIntPoint> M; for (const FRow& R : Rows) { TArray<FString> L; FString(R.Names).ParseIntoArray(L, TEXT(" ")); for (const FString& N : L) M.Add(N, R.Size); } return M; }(); // for a server that says nothing
	const FIntPoint* Z = Usual.Find(Name); return Z ? *Z : FIntPoint::ZeroValue;
}
bool FMCHangingVisual::Handles(const FString& Type) { return Type == TEXT("painting") || Type == TEXT("item_frame") || Type == TEXT("glow_item_frame"); }
FVector FMCHangingVisual::Position(const FMCEntityRecord& R) const
{
	const int32 Way = WayOf(R); if (Way < 0 || Way > 5) return R.Pos; const FVector At = FVector(BlockOf(R.Pos)) + FVector(0.5) - Ways[Way] * OffWall; if (!R.TypeName.EndsWith(TEXT("painting"))) return At; const FIntPoint S = MCPainting_Size(PaintingOf(R)); return At + RightOf(Ways[Way]) * (S.X % 2 || !S.X ? 0 : 0.5) + FVector(0, S.Y % 2 || !S.Y ? 0 : 0.5, 0); // even sizes hang half a block off
}
void FMCHangingVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out) { if (!Ctx.R) return; if (Ctx.Type == TEXT("painting")) Painting(Ctx, Out); else ItemFrame(Ctx, Out); }
