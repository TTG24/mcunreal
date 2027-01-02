// MCEntityRender.h: a creature as it is seen: how its body follows its movement from tick to tick, how it looks now, and the meshes of it.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCMobMemory.h"
#include "Entity/MCSkins.h"
#include "World/MCItemModels.h"

class UProceduralMeshComponent;
struct FMCPose;

class FMCLivingVisual
{
public:
	static TUniquePtr<FMCLivingVisual> Create(const FString& Type); // null: no creature
	void Tick(const FMCEntityRecord& R);
	FVector Render(UProceduralMeshComponent* Mesh, float Partial, const FVector2D& Light, FMCItemMeshes* Flames = nullptr);                                                              // gives where it stands now, in blocks
	bool EmitTo(const FMCPose& Outer, float Partial, const FVector2D& Light, FMCItemMeshes& Out, const float* PortraitRot = nullptr);                 // into meshes of others. PortraitRot: turns of body, head and view of a picture in the menus
	FVector Place(float Pt) const { return FMath::Lerp(PosO, Pos, (double)Pt); } bool ShulkerRenderPosition(FVector& Out) const { return State && State->Shift(Rec.Scale(), Out); }
	void Legs(float Pt, float& At, float& Speed, float& Yaw) const { At = Walked - Pace.Now * (1 - Pt); Speed = Pace.Now; Yaw = Body.Now; } // how far the swing of its legs has come
	float ShadowRadius = 0.5f;

private:
	struct FLayer { mcm::Model* Model; FString Texture; FColor Tint = FColor::White; bool bClear = false, bGlows = false; }; // a second skin over the body
	using FSink = TFunctionRef<void(mcm::Model&, const FString& Texture, const FColor& Tint, bool bClear, const FVector2D& Light, uint8 Overlay)>;
	int32 Int(int32 Key, int32 Otherwise = 0) const { return MCMob_Int(Rec, Key, Otherwise); } bool Is(uint32 T) const { return (Traits & T) != 0; } bool Angry(int32 Key) const;

	void TickSwing(const FMCEntityRecord& R); void TickTurn(const FVector& Moved, float Yaw); void TickWalk(const FMCEntityRecord& R, const FVector& Moved);
	void Show(float Pt, mcm::RenderState& S); void ShowArms(float Pt, mcm::RenderState& S) const; int32 ArmOf(const mcm::RenderState& S, int32 Hand) const; // MCMobArms.cpp
	FString Skin(const mcm::RenderState& S) const; FString UsualSkin(const mcm::RenderState& S) const; mcm::Model* Shape(bool bBaby); void Layers(const mcm::RenderState& S, TArray<FLayer>& Out);             // MCMobLook.cpp
	int32 Copies(const mcm::RenderState& S) const; void EachCopy(const mcm::RenderState& S, float Pt, TFunctionRef<void(const FMCPose&)> Do) const; void Emit(const mcm::RenderState& S, const FMCPose& P, FVector2D Light, FSink Draw, FMCItemMeshes& Gear);
	mcm::Model* Extra(const char* Kind, const FString& Layer); mcm::Model* Mine(const char* Kind, const char* Layer);                                       // another model, kept for next time

	FString Type; const struct FMCEntityLook* Look = nullptr; uint32 Traits = 0; TUniquePtr<FMCMobState> State; std::unique_ptr<mcm::Model> Adult, Baby; TMap<FString, TUniquePtr<std::unique_ptr<mcm::Model>>> Extras;
	FMCEntityRecord Rec; FMCSkin PlayerSkin; bool bSlim = false;                                                                                            // Rec: as the last tick found it
	FVector Pos = FVector::ZeroVector, PosO = FVector::ZeroVector; FMCSlide Head, Body, Tilt, Pace, Swim, Swing; float Walked = 0, Steady = 0; int32 Still = 0; // Steady, Still: where the head looks for how long already, the body follows it then
	int32 Age = 0, Hurt = 0, Dying = 0, Used = 0, SwingAt = 0, SwingSeen = 0, SwingHand = 0, SwingKind = 1, SwingFor = 6, Sections = 0; bool bSwings = false, bUses = false, bSwims = false;
};
