// Drawing exported entity models: PoseStack, ModelPart.render with entity lighting, textures/entity/** as world materials.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCModelRuntime.h"

class UMaterialInterface;
struct FMCModelMesh { TArray<FVector> P, N; TArray<int32> T; TArray<FVector2D> UV, L; TArray<FColor> C; }; // L (light x 16) only where a mesh mixes lights

// PoseStack: 3 x 4, column vectors, every call multiplies on the right.
struct FMCPose
{
	double M[3][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } };
	void Translate(double X, double Y, double Z) { for (auto& R : M) R[3] += R[0] * X + R[1] * Y + R[2] * Z; }
	void Scale(double X, double Y, double Z) { for (auto& R : M) { R[0] *= X; R[1] *= Y; R[2] *= Z; } }
	void Rot(int32 Axis, double Rad) { const double C = FMath::Cos(Rad), S = FMath::Sin(Rad); const int32 a = (Axis + 1) % 3, b = (Axis + 2) % 3; for (auto& R : M) { const double x = R[a], y = R[b]; R[a] = x * C + y * S; R[b] = y * C - x * S; } }
	void Deg(int32 Axis, double D) { Rot(Axis, FMath::DegreesToRadians(D)); }
	void RotAxis(FVector A, double Rad) { A.Normalize(); const double C = FMath::Cos(Rad), S = FMath::Sin(Rad), T = 1 - C; const double Q[3][3] = { { T * A.X * A.X + C, T * A.X * A.Y - S * A.Z, T * A.X * A.Z + S * A.Y }, { T * A.X * A.Y + S * A.Z, T * A.Y * A.Y + C, T * A.Y * A.Z - S * A.X }, { T * A.X * A.Z - S * A.Y, T * A.Y * A.Z + S * A.X, T * A.Z * A.Z + C } }; for (auto& R : M) { const double x = R[0], y = R[1], z = R[2]; for (int32 i = 0; i < 3; ++i) R[i] = x * Q[0][i] + y * Q[1][i] + z * Q[2][i]; } }
	FVector Point(double X, double Y, double Z) const { return FVector(M[0][0] * X + M[0][1] * Y + M[0][2] * Z + M[0][3], M[1][0] * X + M[1][1] * Y + M[1][2] * Z + M[1][3], M[2][0] * X + M[2][1] * Y + M[2][2] * Z + M[2][3]); }
	FVector Normal(double X, double Y, double Z) const // inverse transpose
	{
		const FVector A(M[0][0], M[1][0], M[2][0]), B(M[0][1], M[1][1], M[2][1]), C(M[0][2], M[1][2], M[2][2]);
		return ((FVector::CrossProduct(B, C) * X + FVector::CrossProduct(C, A) * Y + FVector::CrossProduct(A, B) * Z) * (FVector::DotProduct(A, FVector::CrossProduct(B, C)) < 0 ? -1.0 : 1.0)).GetSafeNormal();
	}
};
enum { XP, YP, ZP };

bool MCModels_Load();                                   // Data/mcentities.bin, once
bool MCMob_TextureExists(const FString& Name);          // "cow/cow_cold" = textures/entity/cow/cow_cold.png
UMaterialInterface* MCMob_Material(const FString& Name, bool bTranslucent);
class UTexture2D* MCWorldTexture(const FString& File);
bool MCWorldTexture_Pixels(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // the picture a texture key stands for, top row first; false when there is none
void MCWorldTexture_Set(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px); // a picture made at run time (maps): Name then works as a texture key; call again to change it
void MCWorldTexture_Patch(const FString& Name, int32 X, int32 Y, int32 W, int32 H, const uint8* BgraTopFirst); // Q485c: copy a top-down rect into a texture already made by MCWorldTexture_Set (Y from the picture top); no-op when the name has no texture yet
UMaterialInterface* MCWorldTextureMaterial(const FString& File, bool bTranslucent, bool bFade = false, bool bThrough = false, bool bGlow = false); // bThrough: drawn through walls, both sides. bFade: vertex alpha is opacity, one-sided, uv2 is added to uv and wraps
// // any png below Content/MCUnreal/Textures
// Overlay = vertex alpha: 255 none, 179 hurt. Lift moves faces outwards (blocks) for layers on the same faces. Origin in Unreal units.
void MCModel_Emit(const mcm::ModelPart& P, FMCPose Ps, const FColor& Tint, uint8 Overlay, double Lift, FMCModelMesh& O, const FVector& Origin = FVector::ZeroVector);
void MCModel_CrackUV(FMCModelMesh& O, int32 First, int32 Stage); // SheetedDecalTextureGenerator: block-space crack picture on the quads from vertex First on; positions in block space x 100
extern FVector GMCModelLight[2]; // directions of the two diffuse lights (Lighting.java LEVEL); item icons swap them while they draw. Game thread.
extern const FColor GMCDye[16];                         // DyeColor.textureDiffuseColor
