#include "Entity/MCEntityHitboxes.h"
#include "Entity/MCBabyDims.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCEntityPick.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCEyeHeight.h"
#include "Entity/MCRiders.h"
#include "Net/MCConnection.h"
#include "Player/MCPhysics.h"
#include "Render/MCGizmo.h"
#include "Sound/MCSoundLoops.h"

extern int32 GMCameraType;
bool GMCRenderHitboxes = false;

namespace
{
constexpr uint32 White = 0xFFFFFFFF, Yellow = 0xFFFFFF00, Red = 0xFFFF0000, Blue = 0xFF0000FF, Green = 0xFF3FFF00;
FString Short(const FString& Name) { FString S = Name; S.RemoveFromStart(TEXT("minecraft:")); return S; }
FBox3d Standing(const FVector& Feet, const FVector2f& Size) { const FVector Half(Size.X / 2, 0, Size.X / 2); return FBox3d(Feet - Half, Feet + Half + FVector(0, Size.Y, 0)); }
void Body(FMCGizmoDraw& G, const FVector& Feet, const FBox3d& Box, float Eye, bool bAlive, float Yaw, float Pitch)
{
	G.Stroke(Box.Min, Box.Max, White); G.Dot(Feet, 2, White); if (bAlive) G.Stroke(FVector(Box.Min.X, Box.Min.Y + Eye - 0.01, Box.Min.Z), FVector(Box.Max.X, Box.Min.Y + Eye + 0.01, Box.Max.Z), Red);
	const FVector From = Feet + FVector(0, Eye, 0), Way = FRotator(-Pitch, Yaw, 0).Vector(); G.Arrow(From, From + FVector(-Way.Y, Way.Z, Way.X) * 2, Blue);
}
}

void MCEntityHitboxes_Draw(UWorld* W, float Partial)
{
	static bool bShown = false; const UMCConnection* C = MCSound_Connection(); if (!GMCRenderHitboxes && !bShown) return; FMCGizmoDraw G; if (!W || !G.Begin(W)) return; bShown = GMCRenderHitboxes && C; if (!bShown) { G.End(W, EMCGizmo::Hitboxes); return; }
	for (const auto& Pair : C->EntityStore.Entities)
	{
		const FMCEntityRecord& E = Pair.Value; if (const FMCMetaValue* F = E.Metadata.Find(MCKey::Entity::DATA_SHARED_FLAGS_ID); F && (F->IntVal & 32)) continue; // invisible ones stay secret
		const float T = E.bHasOld && !C->EntityStore.IsEntityFrozen(E) ? Partial : 1; const bool bAlive = E.IsLiving(); const FVector Now = E.GetRenderPos(), Feet = E.bHasOld ? FMath::Lerp(E.PosO, Now, (double)T) : Now, Behind = Feet - Now;
		FVector Lo, Hi; const FBox3d Box = MCEntity_WorldBox(E, Lo, Hi) ? FBox3d(Lo + Behind, Hi + Behind) : Standing(Feet, MCEntity_Box(E)); const float YawTo = bAlive ? E.HeadYaw : E.GetRenderYaw(), YawWas = bAlive ? E.HeadYawO : E.YawO, Pitch = E.GetRenderPitch();
		Body(G, Feet, Box, MCEntity_EyeHeight(E), bAlive, E.bHasOld ? YawWas + T * FMath::FindDeltaAngleDegrees(YawWas, YawTo) : YawTo, E.bHasOld ? FMath::Lerp(E.PitchO, Pitch, T) : Pitch);
		if (const FMCEntityRecord* Under = E.Vehicle ? C->EntityStore.Find(E.Vehicle) : nullptr) if (const int32 Seat = Under->Passengers.Find(E.Eid); Seat >= 0) { const FBox3d Plate = Standing(MCRiders_Position(*Under, Short(Under->TypeName), E, Short(E.TypeName), Seat) + Behind, FVector2f(FMath::Min(MCEntity_Box(*Under).X, MCEntity_Box(E).X), 0.0625f)); G.Stroke(Plate.Min, Plate.Max, Yellow); }
		if (FVector2f Sizes[MCEntityPick::DragonParts]; const FVector* Part = MCEntityPick::DragonAt(E.Eid, Sizes)) for (int32 I = 0; I < MCEntityPick::DragonParts; ++I) { MCEntityPick::PartBox(Part[I] + Behind, Sizes[I], Lo, Hi); G.Stroke(Lo, Hi, Green); }
	}
	if (GMCameraType != 0 && !GMCPlayer.bSpectator) { const FVector Feet = FMath::Lerp(GMCPlayer.PrevPos, GMCPlayer.Pos, (double)Partial); Body(G, Feet, GMCPlayer.Bounds().ShiftBy(Feet - GMCPlayer.Pos), GMCPlayer.EyeHeight(), true, GMCPlayer.YRot, GMCPlayer.XRot); }
	G.End(W, EMCGizmo::Hitboxes);
}
