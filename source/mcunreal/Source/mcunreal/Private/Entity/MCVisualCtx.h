// What every entity emitter gets each frame: the interpolated entity, camera and light. Emitters write vertices relative to the entity's
// position (Ctx.At) into FMCItemMeshes, so the actor only has to stand there.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelRuntime.h"
#include "World/MCItemModels.h"

struct FMCPhysWorld;

struct FMCVisualCtx
{
	const FMCEntityRecord* R = nullptr;     // synched data (R->Metadata, keys in Entity/MCEntityKeys.generated.h), ObjectData, Equip ...
	FString Type;                           // "oak_boat", without "minecraft:"
	FVector At = FVector::ZeroVector;       // interpolated position: Minecraft axes, blocks
	float YRot = 0, XRot = 0;               // interpolated entity rotation, degrees
	float Age = 0, Partial = 0;             // tickCount + partialTicks; partialTicks
	FQuat Camera = FQuat::Identity;         // camera.orientation() in Minecraft axes
	FVector CameraPos = FVector::ZeroVector;// Minecraft axes, blocks
	FVector2D Light = FVector2D(240, 240);  // block level x 16, sky level x 16 at the entity's light probe
	const FMCPhysWorld* World = nullptr;    // GetState(x, y, z) and IsChunkLoaded
	int32 Int(int32 Key, int32 Def = 0) const { const FMCMetaValue* V = R ? R->Metadata.Find(Key) : nullptr; return V ? V->IntVal : Def; }
	float Flt(int32 Key, float Def = 0) const { const FMCMetaValue* V = R ? R->Metadata.Find(Key) : nullptr; return V && V->Floats.Num() ? V->Floats[0] : Def; }
};

inline FVector2D MCVis_Light(const FVector2D& L, bool bFullBright) { return bFullBright ? FVector2D(240, 240) : L; }

// The whole model part tree with one texture ("mob/boat/oak" = Textures/mob/boat/oak.png) and one light. Overlay: 255 none, 179 hurt red. Lift: blocks outwards.
inline void MCVis_Part(const mcm::ModelPart& Part, const FMCPose& P, const FString& Texture, bool bTranslucent, const FVector2D& Light, FMCItemMeshes& Out, const FColor& Tint = FColor::White, uint8 Overlay = 255, double Lift = 0)
{
	FMCModelMesh& M = Out.FindOrAdd(bTranslucent ? Texture + TEXT("|t") : Texture); MCModel_Emit(Part, P, Tint, Overlay, Lift, M); while (M.L.Num() < M.P.Num()) M.L.Add(Light);
}

// One quad, both sides visible. Pos: posed corners in Minecraft axes relative to the entity; U, V as in the Java (v down). Shaded = the two diffuse lights applied to normal N.
inline void MCVis_Quad(FMCModelMesh& M, const FVector (&Pos)[4], const FVector2D (&UV)[4], const FVector& N, const FColor& C, const FVector2D& Light, bool bShaded)
{
	const double Li = bShaded ? FMath::Min(1.0, (FMath::Max(0.0, GMCModelLight[0] | N) + FMath::Max(0.0, GMCModelLight[1] | N)) * 0.6 + 0.4) : 1.0; const int32 B = M.P.Num();
	for (int32 i = 0; i < 4; ++i) { M.P.Add(FVector(Pos[i].X, Pos[i].Z, Pos[i].Y) * 100.0); M.N.Add(FVector(N.X, N.Z, N.Y)); M.UV.Add(FVector2D(UV[i].X, 1.0 - UV[i].Y)); M.C.Add(FColor((uint8)(C.R * Li + 0.5), (uint8)(C.G * Li + 0.5), (uint8)(C.B * Li + 0.5), C.A)); M.L.Add(Light); }
	M.T.Append({ B, B + 1, B + 2, B, B + 2, B + 3 });
}
