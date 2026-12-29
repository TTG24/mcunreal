// Living entities drawn from the client's own models: LivingEntity's client-side body turning and walk animation at 20 Hz (Tick), and
// LivingEntityRenderer's pose stack with the translated model poses every frame (Render). Per-type rules live in MCEntityRender.cpp.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCSkins.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelRuntime.h"
#include "Entity/MCMobStateA.h"
#include "Entity/MCMobStateB.h"
#include "Entity/MCMobStateC.h"
#include "Entity/MCMobStateD.h"
#include "Entity/MCMobStateE.h"
#include "Entity/MCMobStateF.h"
#include "Entity/MCMobStateG.h"
#include "World/MCItemModels.h"

class UProceduralMeshComponent;
class UMaterialInterface;

class FMCLivingVisual
{
public:
	static TUniquePtr<FMCLivingVisual> Create(const FString& Type); // "minecraft:cow"; null when the type has no exported living model
	void Tick(const FMCEntityRecord& R);
	// Builds the mesh relative to the returned position (Minecraft axes). Light = block and sky level x 16 at the eyes.
	FVector Render(UProceduralMeshComponent* Mesh, float Partial, const FVector2D& Light);
	// The same body, layers and gear Render makes, into FMCItemMeshes (key "mob/" + texture, "|t" added when translucent,
	// full bright layers get light 240,240): P = Outer * the entity's own pose stack; no shadow, render offset or world position.
	bool EmitTo(const FMCPose& Outer, float Partial, const FVector2D& Light, FMCItemMeshes& Out, const float* PortraitRot = nullptr); // PortraitRot = bodyRot, yRot, xRot of EntityPortraitWidget (scale 1)
	FVector Place(float Pt) const { return PosO + (Pos - PosO) * Pt; } // Minecraft's axes, between two ticks
	FVector Where() const { return FVector(Pos.X, Pos.Z, Pos.Y) * 100.0; } // Unreal axes
	FVector LerpAt(float Partial) const { return PosO + (Pos - PosO) * Partial; } // getInterpolatedBoundingBox moves the box here (Entity.java:3572-3581), Minecraft axes
	bool ShulkerRenderPosition(FVector& Out) const; // Shulker.getRenderPosition(0.0F) (:542-555); false = null
	float ShadowRadius = 0.5f;

	struct FMesh { TArray<FVector> P, N; TArray<int32> T; TArray<FVector2D> UV; TArray<FColor> C; };

private:
	struct FLayerDraw { mcm::Model* Model; FString Texture; FColor Tint; bool bTranslucent, bFullBright; };
	void Extract(float Partial, mcm::RenderState& S);
	// Render and EmitTo share this: the burning block light into EL, the overlay byte, the tropical fish tint, the body and
	// layer draws through Draw, then the type's gear emitters into Gear.
	int32 Copies(const mcm::RenderState& S) const; void CopyPose(const mcm::RenderState& S, int32 I, float Pt, FMCPose& P) const; // the illusioner's mirror pictures
	void EmitParts(const mcm::RenderState& S, const FMCPose& P, FVector2D& EL, TFunctionRef<void(mcm::Model*, const FString&, const FColor&, bool, bool, uint8)> Draw, FMCItemMeshes& Gear);
	FString BaseTexture(const mcm::RenderState& S) const;
	void Layers(const mcm::RenderState& S, TArray<FLayerDraw>& Out);
	mcm::Model* BodyModel(const mcm::RenderState& S); // the body model the type's renderer picks from the state (pig/cow/chicken variant, salmon size, pufferfish puff, tropical fish base, zombie nautilus variant); the Look pair otherwise
	mcm::Model* Extra(const char* Class, const char* Layer);
	int32 Int(int32 Key, int32 Def = 0) const { const FMCMetaValue* V = Meta.Find(Key); return V ? V->IntVal : Def; }

	FString Type; const struct FMCEntityLook* Look = nullptr;
	std::unique_ptr<mcm::Model> Adult, Baby; TMap<FString, std::unique_ptr<mcm::Model>*> Extras; TArray<TUniquePtr<std::unique_ptr<mcm::Model>>> Owned;
	TMap<int32, FMCMetaValue> Meta;
	FMCEntityRecord Rec; // whole record copy for the gear emitters (MCGear_Humanoid / MCGear_Animal read Equip, Delta, Vehicle)
	FMCSkin PlayerSkin; bool bSlimSkin = false; // the record Uuid's default skin is one of the 9 slim ones (DefaultPlayerSkin.get); chosen on the first Tick
	bool bVisualSwim = false; int32 UseTicks = 0; bool bUsingSeen = false; // ticks since the using-item flag rose (LivingEntity.useItemRemaining counts down from getUseDuration, LivingEntity.java:3508/:3455)
	int32 Age = 0, HurtTime = 0, DeathTime = 0, HeadStable = 0, SwingTime = 0, SwingSeen = 0, SwingHand = 0, SwingType = 1, SwingDur = 6; float Attack = 0, AttackO = 0; bool bSwinging = false; bool bFirst = true, bMob = true, bOnGround = true;
	FVector Pos = FVector::ZeroVector, PosO = FVector::ZeroVector;
	float YRot = 0, XRot = 0, XRotO = 0, Head = 0, HeadO = 0, Body = 0, BodyO = 0, LastStableHead = 0;
	float WalkSpeed = 0, WalkSpeedO = 0, WalkPos = 0, Swim = 0, SwimO = 0;
	float A[4] = {}, AO[4] = {}; // common per-type counters with their previous values (creeper swelling, slime/magma squish; chicken flap moved to FMCMobStateA)
	TUniquePtr<FMCMobStateA> MobA; TUniquePtr<FMCMobStateB> MobB; TUniquePtr<FMCMobStateC> MobC; TUniquePtr<FMCMobStateD> MobD; TUniquePtr<FMCMobStateE> MobE; TUniquePtr<FMCMobStateF> MobF; TUniquePtr<FMCMobStateG> MobG; // per-mob client state: Create picks the one whose Handles(Type) is true (MCMobStateA..G.h)
	int32 Sections = 0;
};
