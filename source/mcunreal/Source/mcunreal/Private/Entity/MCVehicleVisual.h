// Boats, rafts, minecarts, lit TNT and falling blocks.
#pragma once
#include "CoreMinimal.h"
#include "Entity/MCEntityStore.h"
#include "Entity/MCModelRuntime.h"
#include "World/MCItemModels.h"

struct FMCPhysWorld;
struct FMCVisualCtx;
struct FMCModelMesh;
struct FMCPose;

struct FMCVehicleVisual
{
	static bool Handles(const FString& Type);
	void Tick(const FMCEntityRecord& R, const FMCPhysWorld* World); // 20 times a second
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
	void EmitWaterMask(const FMCVisualCtx& Ctx, FMCModelMesh& Out); // the inside of a boat, where no water is drawn

	FString Texture; std::unique_ptr<mcm::Model> Model, WaterPatch; // WaterPatch: boats only
private:
	enum class ESort : uint8 { Unknown, Boat, Cart, Tnt, Falling }; ESort Sort = ESort::Unknown; static ESort SortOf(const FString& Type);
	bool IsUnderWater(const FMCVisualCtx& Ctx) const; void Wobble(FMCPose& P, float Partial) const; FMCPose BoatPose(const FMCVisualCtx& Ctx, bool bUnderWater) const;
	void Cart(const FMCVisualCtx& Ctx, FMCItemMeshes& Out);
	template <typename V> struct TTold { V Now, Told; void Hear(V New) { if (New != Told) Now = Told = New; } }; // counted on here, until the server says something new
	TTold<int32> Hurt{ 0, 0 }, HurtSide{ 1, 1 }, Fuse{ 80, 80 }; TTold<float> Damage{ 0, 0 };
	float Oar[2] = {}, Swell = 0, Rocks = 0, RocksWas = 0; bool bRows[2] = {}; int32 Age = 0, CartFuse = -1, Fuel = -1; uint32 Cargo = 0; bool bCargo = false;
};
