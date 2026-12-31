#include "Player/MCEntityPlace.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCHangingVisual.h"
#include "Net/MCConnection.h"
#include "Net/MCTagStore.h"
#include "Player/MCActions.h"
#include "Player/MCBlockInteractor.h"
#include "Player/MCBlockRules.h"
#include "World/MCBlock.h"

using namespace MCBlk;
extern bool GMCMinecartImprovements; // Entity/MCEntityStore.cpp

namespace
{
constexpr double E = 1e-7;
bool Meets(const FBox3d& A, const FBox3d& B) { for (int32 I = 0; I < 3; ++I) if (A.Min[I] >= B.Max[I] || A.Max[I] <= B.Min[I]) return false; return true; }
FBox3d Around(const FVector& Feet, double Wide, double High) { return FBox3d(Feet - FVector(Wide / 2, 0, Wide / 2), Feet + FVector(Wide / 2, High, Wide / 2)); }
FBox3d BodyOf(const FMCEntityRecord& R) { FVector Lo, Hi; if (MCEntity_WorldBox(R, Lo, Hi)) return FBox3d(Lo, Hi); const FVector2f S = MCEntity_Box(R); return Around(R.GetRenderPos(), S.X, S.Y); }

template<typename F> bool EveryBlock(const FBox3d& B, F Do) { for (int32 Y = FMath::FloorToInt32(B.Min.Y + E); Y <= FMath::FloorToInt32(B.Max.Y - E); ++Y) for (int32 Z = FMath::FloorToInt32(B.Min.Z + E); Z <= FMath::FloorToInt32(B.Max.Z - E); ++Z) for (int32 X = FMath::FloorToInt32(B.Min.X + E); X <= FMath::FloorToInt32(B.Max.X - E); ++X) if (!Do(FIntVector(X, Y, Z))) return false; return true; }

struct FRoom // a place that something wants to have
{
	const UMCConnection& C; const FBox3d Box;
	bool InWorld() const { for (const FVector& P : { Box.Min, Box.Max }) if (!MCAct_WithinBorder(FMath::FloorToInt32(P.X), 0, FMath::FloorToInt32(P.Z))) return false; return true; }
	bool NoBlocks() const { const FBox3d Reach(Box.Min - FVector(0, 1, 0), Box.Max), In = Box.ExpandBy(-E); return EveryBlock(Reach, [&](const FIntVector& P) { const uint32 S = C.GetBlockStateAt(P.X, P.Y, P.Z); return !S || !MCAct_CollidesWithState(S, P, In); }); } // fences and walls reach up from one below
	bool Nobody(TFunctionRef<bool(const FMCEntityRecord&, const FString& Type)> Counts) const
	{
		for (const auto& P : C.EntityStore.Entities) if (FVector::DistSquared(P.Value.GetRenderPos(), Box.GetCenter()) < 4096) { FString T = P.Value.TypeName; T.RemoveFromStart(TEXT("minecraft:")); if (Counts(P.Value, T) && Meets(BodyOf(P.Value), Box)) return false; } return true;
	}
};

bool Hangs(const UMCConnection& C, const FString& Type, const FIntVector& P, int32 Way, int32 Picture = -1)
{
	const bool bPainting = Picture >= 0; FMCEntityRecord R; R.TypeName = Type; R.Pos = FVector(P); R.ObjectData = Way; if (bPainting) { FMCMetaValue V; V.IntVal = Picture; R.Metadata.Add(MCKey::Painting::DATA_PAINTING_VARIANT_ID, V); }
	FVector Lo, Hi; if (!MCEntity_WorldBox(R, Lo, Hi)) return false; const FRoom Room{ C, FBox3d(Lo, Hi) }; if (!Room.InWorld() || !Room.NoBlocks()) return false; const auto Of = [&C](const FIntVector& Q) { return FB{ C.GetBlockStateAt(Q.X, Q.Y, Q.Z) }; };
	if (!bPainting) { const FB B = Of(P - Step[Way]); if (!B.Solid() && !(Way > Up && B.Is(EF::Diode))) return false; } else if (!EveryBlock(Room.Box.ShiftBy(FVector(Step[Way]) * -0.5), [&Of](const FIntVector& Q) { const FB B = Of(Q); return B.Solid() || B.Is(EF::Diode); })) return false; // a painting needs the whole wall behind it
	return Room.Nobody([&](const FMCEntityRecord& O, const FString& T) { const bool bPicture = T == TEXT("painting"); if (!bPicture && !T.EndsWith(TEXT("item_frame"))) return false; const FMCMetaValue* D = O.Metadata.Find(MCKey::HangingEntity::DATA_DIRECTION); return (bPainting && bPicture) || (D ? D->IntVal : O.ObjectData) == Way; }); // frames that look elsewhere may share the place
}
}

EMCEntityPlace MCEntityPlace_UseOn(const UMCConnection& C, const FString& Item, const FMCBlockHit& H)
{
	using R = EMCEntityPlace; const FIntVector P(H.PosX, H.PosY, H.PosZ); const int32 Face = FMath::Clamp((int32)H.Face, 0, 5); const FIntVector Beside = P + Step[Face]; const FB B{ C.GetBlockStateAt(P.X, P.Y, P.Z) }; const auto Placed = [](bool b) { return b ? R::SuccessShrink : R::Stop; };
	if (Item == TEXT("debug_stick")) return R::Success; if (Item == TEXT("firework_rocket")) return GMCPlayer.bFallFlying ? R::Pass : R::Success;
	if (Item.EndsWith(TEXT("item_frame"))) return Placed(MCBlockRules::World(C, nullptr).Inside(Beside.Y) && Hangs(C, Item, Beside, Face)); // on floors and ceilings too
	if (Item == TEXT("painting")) { const TArray<int32>* All = Face > Up ? GMCTags.Find(TEXT("minecraft:painting_variant"), TEXT("minecraft:placeable")) : nullptr; return Placed(All && All->ContainsByPredicate([&](int32 V) { return Hangs(C, Item, Beside, Face, V); })); } // any that fits; which one the server chooses
	if (Item == TEXT("armor_stand")) { if (Face == Down) return R::Stop; const FRoom Room{ C, Around(FVector(B.GivesWay() ? P : Beside) + FVector(0.5, 0, 0.5), 0.5, 1.975) }; return Placed(Room.InWorld() && Room.NoBlocks() && (GMCPlayer.bSpectator || !Meets(GMCPlayer.Bounds(), Room.Box)) && Room.Nobody([](const FMCEntityRecord&, const FString&) { return true; })); }
	if (!Item.EndsWith(TEXT("minecart"))) return R::Pass; if (!B.Tag(TEXT("rails"))) return R::Stop; const double Slope = B.Get(TEXT("shape")).StartsWith(TEXT("ascending")) ? 0.5 : 0; return Placed(!GMCMinecartImprovements || FRoom{ C, Around(FVector(P) + FVector(0.5, 0.0625 + Slope, 0.5), 0.98, 0.7) }.Nobody([](const FMCEntityRecord&, const FString& T) { return T.EndsWith(TEXT("minecart")); }));
}
