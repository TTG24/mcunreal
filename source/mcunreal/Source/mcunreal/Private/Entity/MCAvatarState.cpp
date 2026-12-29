// What the client remembers from tick to tick about players and mannequins: the cape that trails behind, the wings on the back, which parts of the skin show.
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCMobMemory.h"
#include "Gui/MCGameScreens.h"
#include "Gui/MCHud.h"
#include "Net/MCConnection.h"

namespace
{
struct FTrail { FVector Now = FVector::ZeroVector, Was = FVector::ZeroVector; void To(const FVector& V) { Was = Now; Now = V; } FVector At(float T) const { return FMath::Lerp(Was, Now, (double)T); } };
struct FAvatarState : FMCMobState
{
	enum { Glides = 1, Lies = 3, Crouches = 5, Dies = 7 }; enum EParts { Cape = 1, Jacket = 2, LeftSleeve = 4, RightSleeve = 8, LeftLeg = 16, RightLeg = 32, Hat = 64 };
	FTrail Me, Cloak, Going; FMCSlide Walked, Bob, Wings[3]; int32 Eid = 0, Parts = 0, Arrows = 0, Stings = 0, Flown = 0; float Yaw = 0, Pitch = 0; FGuid Id; // Cloak: a point that follows the player, the cape hangs towards it

	void Tick(const FMCEntityRecord& R, const FString& Type, bool bOnGround, const FVector& Moved, float) override
	{
		auto Int = [&R](int32 Key) { return MCMob_Int(R, Key); }; const int32 Pose = Int(MCKey::Entity::DATA_POSE); const bool bFlies = (Int(MCKey::Entity::DATA_SHARED_FLAGS_ID) & 128) != 0; Eid = R.Eid; Id = R.Uuid; Yaw = R.Yaw; Pitch = R.Pitch; Going.To(R.Delta); Flown = bFlies ? Flown + 1 : 0;
		Parts = Int(MCKey::Avatar::DATA_PLAYER_MODE_CUSTOMISATION); Arrows = Int(MCKey::LivingEntity::DATA_ARROW_COUNT_ID); Stings = Int(MCKey::LivingEntity::DATA_STINGER_COUNT_ID);
		Me.Now = R.GetRenderPos(); Me.Was = Me.Now - Moved; Cloak.Was = Cloak.Now; for (int32 I = 0; I < 3; ++I) { const double Behind = Me.Was[I] - Cloak.Now[I]; if (FMath::Abs(Behind) > 10) Cloak.Was[I] = Cloak.Now[I] = Me.Was[I]; else Cloak.Now[I] += Behind / 4; }
		const bool bOwn = GMCGameScreens.Conn && GMCGameScreens.Conn->GetProfileId() == Id; Walked.To(Walked.Now + (bOwn ? (float)FVector2D(Moved.X, Moved.Z).Size() * 0.6f : 0)); if (Type == TEXT("player")) { const float Speed = bOnGround && Pose != Lies && Pose != Dies ? FMath::Min(0.1f, (float)FVector2D(R.Delta.X, R.Delta.Z).Size()) : 0; Bob.To(FMath::Lerp(Bob.Now, Speed, 0.4f)); if (R.Vehicle) { Bob.Was = Bob.Now; Bob.Now = 0; } }
		FVector Fold(15, 0, -15); if (bFlies) { const double Speed = R.Delta.Size(), Dive = R.Delta.Y < 0 && Speed >= 1e-5 ? 1 - FMath::Pow(-R.Delta.Y / Speed, 1.5) : 1; Fold = FMath::Lerp(Fold, FVector(20, 0, -90), Dive); } else if (Pose == Crouches) Fold = FVector(40, 5, -45); // the wings close in a dive
		for (int32 I = 0; I < 3; ++I) Wings[I].To(FMath::Lerp(Wings[I].Now, (float)FMath::DegreesToRadians(Fold[I]), 0.3f));
	}
	void Extract(const FString& Type, float Pt, float, mcm::RenderState& S) const override
	{
		auto Wears = [this](int32 Part) { return (Parts & Part) != 0; }; S.showHat = Wears(Hat); S.showJacket = Wears(Jacket); S.showLeftPants = Wears(LeftLeg); S.showRightPants = Wears(RightLeg); S.showLeftSleeve = Wears(LeftSleeve); S.showRightSleeve = Wears(RightSleeve); S.showCape = Wears(Cape);
		S.id = Eid; S.arrowCount = Arrows; S.stingerCount = Stings; S.fallFlyingTimeInTicks = Flown + Pt; const FMCTabList::FEntry* Tab = Type == TEXT("player") ? GMCHud.Tab.Known(Id) : nullptr; S.isSpectator = Tab && Tab->GameMode == 3; S.showExtraEars = Tab && Tab->Name == TEXT("deadmau5"); S.elytraRotX = Wings[0].At(Pt); S.elytraRotY = Wings[1].At(Pt); S.elytraRotZ = Wings[2].At(Pt);
		const FVector Off = Cloak.At(Pt) - Me.At(Pt); const double Turn = FMath::DegreesToRadians((double)S.bodyRot), Fx = FMath::Sin(Turn), Fz = -FMath::Cos(Turn); const float Air = Flown ? FMath::Clamp(FMath::Square(S.fallFlyingTimeInTicks) / 100, 0.0f, 1.0f) : 0; // behind the player: how far back, to the side and up the point is
		S.capeFlap = FMath::Clamp((float)Off.Y * 10, -6.0f, 32.0f) + FMath::Sin(Walked.At(Pt) * 6) * 32 * Bob.At(Pt); S.capeLean = FMath::Clamp((float)(Off.X * Fx + Off.Z * Fz) * 100 * (1 - Air), 0.0f, 150.0f); S.capeLean2 = FMath::Clamp((float)(Off.X * Fz - Off.Z * Fx) * 100, -20.0f, 20.0f);
		const FVector Way = Going.At(Pt); const double A = FMath::DegreesToRadians((double)Yaw), B = FMath::Cos(FMath::DegreesToRadians((double)Pitch)); const FVector2D To(Way.X, Way.Z), Eyes(-FMath::Sin(A) * B, FMath::Cos(A) * B); S.shouldApplyFlyingYRot = To.SizeSquared() > 1e-5 && Eyes.SizeSquared() > 1e-5; // in flight the body turns to where it goes
		S.flyingYRot = S.shouldApplyFlyingYRot ? (float)(FMath::Sign(FVector2D::CrossProduct(To, Eyes)) * FMath::Acos(FMath::Min(1.0, FMath::Abs(FVector2D::DotProduct(To, Eyes)) / (To.Size() * Eyes.Size())))) : 0;
	}
};
}
TUniquePtr<FMCMobState> MCAvatarState_Make(const FString&) { return MakeUnique<FAvatarState>(); }
