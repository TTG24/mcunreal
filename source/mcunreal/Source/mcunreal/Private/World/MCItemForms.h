// MCItemForms.h: what MCItemModels keeps about items: the faces of their models, where their pictures lie, and the shine on them. Only for the files that draw items.
#pragma once

#include "CoreMinimal.h"
#include "World/MCItemModels.h"

struct FMCFlatPicture { int32 W = 0, H = 0; TArray<uint8> P; const uint8* At(int32 X, int32 Y) const { return P.GetData() + ((int64)Y * W + X) * 4; } explicit operator bool() const { return W > 0 && H > 0; } }; // blue green red alpha, from the top

namespace MCItemForms
{
struct FFace { uint8 Dir; int8 Tint; uint8 Emission, bTranslucent, Shade; float P[12], U[4], V[4]; };                     // corners in blocks, places on the sheet of item pictures
struct FLayer { int32 Faces = -1; FString Special; uint8 Foil = 0; bool bTransform = false; float R[3], T[3], S[3], L[16]; TArray<uint32> Tints; }; // Special: drawn by code (a chest, a shield); R T S: turned, moved, sized for the way it is held; L: its own place before that
struct FHeld { bool bBlockLight = false; TArray<FLayer, TInlineAllocator<1>> Layers; };
enum class ETint : uint8 { Fixed, Dye, DyeOver, Potion, Firework, Grass };                                            // what gives an item its colour
struct FItem { FString Name; TArray<FHeld> Held; ETint Tint = ETint::Fixed; bool bUnfolds = false; };                  // Held: by EMCItemContext; bUnfolds: compass and clock, whose shine does not turn with them
struct FData { TArray<TArray<FFace>> Faces; TArray<FItem> Items; TMap<FString, int32> Ids; TSet<int32> Cases; };         // Cases: the items that have others by the name "name@=value"
const FData& Get(); const FHeld* Find(int32 Id, EMCItemContext C);
inline FVector Outward(int32 Dir) { static const FVector N[6] = { { 0, -1, 0 }, { 0, 1, 0 }, { 0, 0, -1 }, { 0, 0, 1 }, { -1, 0, 0 }, { 1, 0, 0 } }; return N[FMath::Min(Dir, 5)]; }
void Place(const FLayer& L, EMCItemContext C, FMCPose& P);

// ---- pictures (MCItemPictures.cpp) ----
const FMCFlatPicture& Picture(const FString& Texture); FMCFlatPicture& PackPicture(const FString& Key); const FMCFlatPicture& Sheet(); bool Moves(const FString& Texture, FIntPoint At); // Picture: below textures/, a pack's or the game's; Moves: an animated one lies there
FString PackKey(const FString& Texture);                                                                                // "pk/<namespace>/<path>"

// ---- the shine (MCItemShine.cpp) ----
bool ShineOn(const FString& Name);                                                                                      // it is seen in this picture of the world. False: it is not known, or no longer, and has to be made
void ShineOver(const FString& Name, const FMCFlatPicture& Pic, const FBox2f& Part, FIntPoint Size, float Scale, bool bArmor, bool bMoves = false); // where the picture has no holes
struct FUnfold { const float *P, *U, *V; int32 Dir; const FMCFlatPicture* Pic; };                                            // a face for the shine that does not turn with the thing
void ShineUnfolded(const FString& Item, TConstArrayView<FUnfold> Faces, EMCItemContext Ctx, const FMCPose& Pose, FMCItemMeshes& Out, const FVector& Origin, uint8 Overlay); void ShineForget(); void ShineRefresh();
FVector2D Unfolded(int32 Dir, const float* P);                                                                          // a point of a side as on a sheet of paper laid round the block
int32 AddFace(FMCModelMesh& M, const FMCPose& Pose, const float* P, const FVector& Normal, const FColor& Color, const FVector2D& Light, const FVector& Origin); // gives the number of its first corner; the places in the picture are still missing
}
