#include "Entity/MCVehicleVisual.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCVisualCtx.h"
#include "Player/MCPhysics.h"
#include "World/MCBlockEmit.h"
#include "World/MCBlockRegistry.h"

extern bool GMCMinecartImprovements; // carts of the experimental kind: they know themselves how they are turned

namespace
{
constexpr float Stroke = UE_PI / 8; // of an oar, in a tick
float FuseSwell(float Fuse) { return 0.3f * FMath::Pow(FMath::Clamp(1 - Fuse / 10, 0.0f, 1.0f), 4); }
bool FuseFlash(float Fuse) { return Fuse >= 0 && ((int32)(Fuse / 5) & 1) == 0; }
uint32 FindState(const TCHAR* Name, const TCHAR* Wants = TEXT("")) // Wants: "facing=north,lit=true"
{
	TArray<FString> List; FString(Wants).ParseIntoArray(List, TEXT(",")); const TArray<FMCBlockState>& All = GMCBlockRegistry.States; for (int32 I = 0; I < All.Num(); ++I) if (All[I].Name == Name && !List.ContainsByPredicate([&](const FString& W) { FString K, V; W.Split(TEXT("="), &K, &V); return All[I].Props.FindRef(K) != V; })) return I; return 0;
}

struct FRail { FVector From, To; }; // the line a cart runs on within one block
bool RailIn(const FMCPhysWorld& W, const FIntVector& B, FRail& Out)
{
	const FMCBlockState* S = W.GetState ? GMCBlockRegistry.GetState(W.GetState(B.X, B.Y, B.Z)) : nullptr; if (!S || !(S->Name == TEXT("rail") || S->Name.EndsWith(TEXT("_rail")))) return false; FString A, C; if (!S->Props.FindRef(TEXT("shape")).Split(TEXT("_"), &A, &C)) return false;
	auto Way = [](const FString& N) { return N == TEXT("north") ? FVector(0, 0, -0.5) : N == TEXT("south") ? FVector(0, 0, 0.5) : N == TEXT("west") ? FVector(-0.5, 0, 0) : FVector(0.5, 0, 0); }; const FVector Mid = FVector(B) + FVector(0.5, 0.0625, 0.5), Up(0, 1, 0);
	if (A == TEXT("ascending")) { const FVector High = Way(C); const bool bFirst = High.X + High.Z < 0; Out = { Mid + (bFirst ? High + Up : -High), Mid + (bFirst ? -High : High + Up) }; } else if (A == TEXT("east")) Out = { Mid + Way(C), Mid + Way(A) }; else Out = { Mid + Way(A), Mid + Way(C) }; return true;
}
bool OnRail(const FMCPhysWorld& W, const FVector& P, FVector& At, FRail& Rail) // the place on the rail that is nearest; it may lie one block lower
{
	const FIntVector B(FMath::FloorToInt32(P.X), FMath::FloorToInt32(P.Y), FMath::FloorToInt32(P.Z)); if (!RailIn(W, B - FIntVector(0, 1, 0), Rail) && !RailIn(W, B, Rail)) return false; const FVector Way = Rail.To - Rail.From, Flat(Way.X, 0, Way.Z); At = Rail.From + Way * (((P - Rail.From) | Flat) / Flat.SizeSquared()); return true;
}
bool AlongRail(const FMCPhysWorld& W, const FVector& P, double Far, FVector& At) // the same some way further on, also on the next rail
{
	FRail Rail, Next; if (!OnRail(W, P, At, Rail)) return false; const FVector Way = Rail.To - Rail.From; FVector To = P + FVector(Way.X, 0, Way.Z).GetSafeNormal() * Far; const bool bLeaves = FMath::FloorToInt32(To.X) != FMath::FloorToInt32(P.X) || FMath::FloorToInt32(To.Z) != FMath::FloorToInt32(P.Z), bDown = (Far > 0) == (Way.Y < 0);
	To.Y = FMath::FloorToDouble(FMath::Min(Rail.From.Y, Rail.To.Y)) + (Way.Y == 0 || (bDown && bLeaves) ? 0 : 1); return OnRail(W, To, At, Next);
}
}

FMCVehicleVisual::ESort FMCVehicleVisual::SortOf(const FString& T) { return T == TEXT("tnt") ? ESort::Tnt : T == TEXT("falling_block") ? ESort::Falling : T.EndsWith(TEXT("minecart")) ? ESort::Cart : T.EndsWith(TEXT("boat")) || T.EndsWith(TEXT("raft")) ? ESort::Boat : ESort::Unknown; }
bool FMCVehicleVisual::Handles(const FString& Type) { FString T = Type; T.RemoveFromStart(TEXT("minecraft:")); return SortOf(T) != ESort::Unknown; }
void FMCVehicleVisual::Tick(const FMCEntityRecord& R, const FMCPhysWorld*)
{
	if (Sort == ESort::Unknown) { FString T = R.TypeName; T.RemoveFromStart(TEXT("minecraft:")); Sort = SortOf(T); } auto Int = [&](int32 Key, int32 Otherwise = 0) { const FMCMetaValue* V = R.Metadata.Find(Key); return V ? V->IntVal : Otherwise; }; ++Age;
	if (Sort == ESort::Tnt) { Fuse.Hear(Int(MCKey::PrimedTnt::DATA_FUSE_ID, 80)); --Fuse.Now; } if (Sort == ESort::Tnt || Sort == ESort::Falling) return;
	const FMCMetaValue* D = R.Metadata.Find(MCKey::VehicleEntity::DATA_ID_DAMAGE); Hurt.Hear(Int(MCKey::VehicleEntity::DATA_ID_HURT)); HurtSide.Hear(Int(MCKey::VehicleEntity::DATA_ID_HURTDIR, 1)); Damage.Hear(D && D->Floats.Num() ? D->Floats[0] : 0); Hurt.Now = FMath::Max(Hurt.Now - 1, 0); Damage.Now = FMath::Max(Damage.Now - 1, 0.0f);
	if (Sort == ESort::Cart) { if (R.TypeName.EndsWith(TEXT("tnt_minecart"))) { if (R.Events.Contains((uint8)70)) CartFuse = 80; if (CartFuse > 0) --CartFuse; } return; } // 70: it was lit
	bRows[0] = Int(MCKey::AbstractBoat::DATA_ID_PADDLE_LEFT) != 0; bRows[1] = Int(MCKey::AbstractBoat::DATA_ID_PADDLE_RIGHT) != 0; for (int32 I = 0; I < 2; ++I) Oar[I] = bRows[I] && R.Passengers.Num() ? Oar[I] + Stroke : 0;
	Swell = FMath::Clamp(Swell + (Int(MCKey::AbstractBoat::DATA_ID_BUBBLE_TIME) > 0 ? 0.05f : -0.1f), 0.0f, 1.0f); RocksWas = Rocks; Rocks = 10 * Swell * FMath::Sin(Age * 0.5f); // rocked by bubbles from below
}
bool FMCVehicleVisual::IsUnderWater(const FMCVisualCtx& Ctx) const // water stands over its edge
{
	if (!Ctx.World) return false; const FVector& P = Ctx.R->Pos; constexpr double Half = 0.6875; const double Edge = P.Y + 0.5625 + 0.001; const int32 Y = FMath::FloorToInt32(Edge); const FMCPhysicsData& D = FMCPhysicsData::Get(); auto At = [&](int32 X, int32 H, int32 Z) -> const FMCPhysState& { return D.State(Ctx.World->GetState(X, H, Z)); };
	for (int32 X = FMath::FloorToInt32(P.X - Half); X < FMath::CeilToInt32(P.X + Half); ++X) for (int32 Z = FMath::FloorToInt32(P.Z - Half); Z < FMath::CeilToInt32(P.Z + Half); ++Z) if (const FMCPhysState& S = At(X, Y, Z); S.Fluid == 1 && Edge < Y + (At(X, Y + 1, Z).Fluid == 1 ? 1.0 : S.Amount / 9.0)) return true; return false;
}
void FMCVehicleVisual::Wobble(FMCPose& P, float Partial) const { if (const float T = Hurt.Now - Partial; T > 0) P.Deg(XP, FMath::Sin(T) * T * FMath::Max(Damage.Now - Partial, 0.0f) / 10 * HurtSide.Now); } // somebody hits it
FMCPose FMCVehicleVisual::BoatPose(const FMCVisualCtx& Ctx, bool bUnderWater) const
{
	FMCPose P; P.Translate(0, 0.375, 0); P.Deg(YP, 180 - Ctx.YRot); Wobble(P, Ctx.Partial); if (const float A = FMath::Lerp(RocksWas, Rocks, Ctx.Partial); A != 0 && !bUnderWater) P.RotAxis(FVector(1, 0, 1), FMath::DegreesToRadians(A)); P.Scale(-1, -1, 1); P.Deg(YP, 90); return P;
}
void FMCVehicleVisual::EmitWaterMask(const FMCVisualCtx& Ctx, FMCModelMesh& Out) { if (WaterPatch && !IsUnderWater(Ctx)) MCModel_Emit(*WaterPatch->root, BoatPose(Ctx, false), FColor::White, 255, 0, Out); for (FVector2D& U : Out.UV) U = FVector2D(10.5 / 128, 1 - 10.5 / 64); } // any solid spot of its picture will do
void FMCVehicleVisual::Cart(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const uint32 Seed = GetTypeHash(Ctx.R->Eid) * 2654435761u; auto Nudge = [Seed](int32 Bit) { return ((Seed >> Bit & 7) - 3.5) / 8 * 0.004; }; FMCPose P; P.Translate(Nudge(16), Nudge(20), Nudge(24)); // carts in one place do not flicker through each other
	if (GMCMinecartImprovements) { P.Deg(YP, Ctx.YRot); P.Deg(ZP, -Ctx.XRot); P.Translate(0, 0.375, 0); }
	else
	{
		float Yaw = Ctx.YRot, Pitch = Ctx.XRot; FVector On; FRail Rail; if (Ctx.World && OnRail(*Ctx.World, Ctx.At, On, Rail)) // lies on the rails with both ends
		{
			FVector A = On, B = On; AlongRail(*Ctx.World, Ctx.At, 0.3, A); AlongRail(*Ctx.World, Ctx.At, -0.3, B); P.Translate(On.X - Ctx.At.X, (A.Y + B.Y) / 2 - Ctx.At.Y, On.Z - Ctx.At.Z); if (const FVector Way = (B - A).GetSafeNormal(); !Way.IsZero()) { Yaw = (float)FMath::RadiansToDegrees(FMath::Atan2(Way.Z, Way.X)); Pitch = (float)FMath::Atan(Way.Y) * 73; }
		}
		P.Translate(0, 0.375, 0); P.Deg(YP, 180 - Yaw); P.Deg(ZP, -Pitch);
	}
	Wobble(P, Ctx.Partial); { FMCPose Q = P; Q.Scale(-1, -1, 1); MCVis_Part(*Model->root, Q, TEXT("mob/") + Texture, false, Ctx.Light, Out); }
	const FString& T = Ctx.Type; const bool bTnt = T == TEXT("tnt_minecart"); const int32 Burns = Ctx.Int(MCKey::MinecartFurnace::DATA_ID_FUEL); if (!bCargo || Burns != Fuel) // what it carries
	{
		bCargo = true; Fuel = Burns; Cargo = T == TEXT("command_block_minecart") ? FindState(TEXT("command_block"), TEXT("facing=north,conditional=false")) : T == TEXT("furnace_minecart") ? FindState(TEXT("furnace"), Burns ? TEXT("facing=north,lit=true") : TEXT("facing=north,lit=false")) : T == TEXT("hopper_minecart") ? FindState(TEXT("hopper")) : T == TEXT("spawner_minecart") ? FindState(TEXT("spawner")) : bTnt ? FindState(TEXT("tnt")) : 0;
	}
	const int32 Own = Ctx.Int(MCKey::AbstractMinecart::DATA_ID_CUSTOM_DISPLAY_BLOCK); const bool bChest = !Own && T == TEXT("chest_minecart"); const uint32 Shown = Own ? (uint32)Own : Cargo; const FMCBlockState* B = GMCBlockRegistry.GetState(Shown); if (!bChest && (!Shown || !B || (B->Flags & GMCBlockModels::MCOF_INVISIBLE))) return;
	const int32 High = Ctx.Int(MCKey::AbstractMinecart::DATA_ID_DISPLAY_OFFSET, T == TEXT("chest_minecart") ? 8 : T == TEXT("hopper_minecart") ? 1 : 6); P.Scale(0.75, 0.75, 0.75); P.Translate(-0.5, (High - 8) / 16.0, 0.5); P.Deg(YP, 90); const float Left = bTnt && CartFuse >= 0 ? CartFuse - Ctx.Partial + 1 : -1;
	if (Left >= 0 && Left < 10) { const float K = FuseSwell(Left); P.Translate(-K / 2, 0, -K / 2); P.Scale(1 + K, 1 + K, 1 + K); } if (!bChest) { MCBlock_Emit(Shown, P, Ctx.Light, Out, bTnt && FuseFlash(Left) ? 15 : 255); return; } P.Translate(0.5, 0.5, 0.5); P.Deg(YP, 180); MCItemModels::Emit(MCItemModels::IdOf(TEXT("chest")), EMCItemContext::None, P, Ctx.Light, Out);
}
void FMCVehicleVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	const FString& T = Ctx.Type; if (Sort == ESort::Unknown) Sort = SortOf(T);
	if (Sort == ESort::Tnt)
	{
		static const uint32 Tnt = FindState(TEXT("tnt")); const float Left = Fuse.Now - Ctx.Partial + 1, K = 1 + FuseSwell(Left); FMCPose P; P.Translate(0, 0.5, 0); P.Scale(K, K, K); P.Translate(-0.5, -0.5, -0.5); const FMCMetaValue* B = Ctx.R->Metadata.Find(MCKey::PrimedTnt::DATA_BLOCK_STATE_ID); MCBlock_Emit(B ? (uint32)B->IntVal : Tnt, P, Ctx.Light, Out, FuseFlash(Left) ? 15 : 255); return;
	}
	if (Sort == ESort::Falling)
	{
		const uint32 State = Ctx.R->ObjectData; const FVector& At = Ctx.R->Pos; if (Ctx.World && Ctx.World->GetState(FMath::FloorToInt32(At.X), FMath::FloorToInt32(At.Y), FMath::FloorToInt32(At.Z)) == State) return; // not yet gone from where it stood, or landed already
		const FMCBlockState* B = GMCBlockRegistry.GetState(State); if (!B || (B->Flags & GMCBlockModels::MCOF_INVISIBLE)) return; FMCPose P; P.Translate(-0.5, 0, -0.5); MCBlock_Emit(State, P, Ctx.Light, Out, 255, true); return;
	}
	if (!Model)
	{
		if (Sort == ESort::Cart) { Texture = TEXT("minecart/minecart"); Model = mcm::MakeModel("MinecartModel", TCHAR_TO_UTF8(*(T + TEXT("#main")))); }
		else { const bool bRaft = T.EndsWith(TEXT("raft")); FString Wood = T; const bool bChest = Wood.RemoveFromEnd(bRaft ? TEXT("_chest_raft") : TEXT("_chest_boat")); if (!bChest) Wood.RemoveFromEnd(bRaft ? TEXT("_raft") : TEXT("_boat")); Texture = (bChest ? TEXT("chest_boat/") : TEXT("boat/")) + Wood; Model = mcm::MakeModel(bRaft ? "RaftModel" : "BoatModel", TCHAR_TO_UTF8(*(Texture + TEXT("#main")))); if (!bRaft) WaterPatch = mcm::MakeModel("BoatModel", "boat#water_patch"); }
		if (!Model) return;
	}
	if (Sort == ESort::Cart) { Cart(Ctx, Out); return; }
	auto Row = [&](int32 I) { return bRows[I] ? Oar[I] - Stroke * (1 - Ctx.Partial) : 0.0f; }; mcm::RenderState S; S.rowingTimeLeft = Row(0); S.rowingTimeRight = Row(1); Model->Animate(S); MCVis_Part(*Model->root, BoatPose(Ctx, IsUnderWater(Ctx)), TEXT("mob/") + Texture, false, Ctx.Light, Out);
}
