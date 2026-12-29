#include "Gui/MCGuiEntity.h"
#include "Entity/MCSkins.h"
#include "MCUnreal.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Render/MCTextureUtil.h"
#include "Net/MCServerPacks.h"

bool MCPackItem_Picture(const FString& Name, int32& W, int32& H, TArray<uint8>& BGRA); // World/MCPackItems.cpp

namespace
{
	struct FImg { int32 W = 0, H = 0; TArray<uint8> P; };
	TMap<FString, TUniquePtr<FImg>> GGuiEntityImages;
	const FImg& Image(const FString& Name) // loader and cache as MCItemIcon.cpp:11-18
	{
		TMap<FString, TUniquePtr<FImg>>& Cache = GGuiEntityImages; if (const TUniquePtr<FImg>* I = Cache.Find(Name)) return **I;
		TUniquePtr<FImg> I = MakeUnique<FImg>(); TArray<uint8> Png;
		if (MCSkin_Picture(Name, I->W, I->H, I->P)) return *Cache.Add(Name, MoveTemp(I));
		if (Name.StartsWith(TEXT("pk/"))) { FString N = Name.Mid(3); const int32 S = N.Find(TEXT("/")); if (S >= 0) N[S] = TEXT(':'); MCPackItem_Picture(N, I->W, I->H, I->P); return *Cache.Add(Name, MoveTemp(I)); }
		if (const FMCGPackTexture* O = MCPackWorldTexture(Name)) { I->W = O->W; I->H = O->H; I->P = O->BGRA; }
		else if (!FFileHelper::LoadFileToArray(Png, *(FPaths::ProjectContentDir() / TEXT("MCUnreal/Textures") / Name + TEXT(".png"))) || !MCDecodePngToBGRA(Png, I->W, I->H, I->P)) { UE_LOG(LogMCUnreal, Warning, TEXT("GUIENTITY: no texture %s"), *Name); I->W = I->H = 0; }
		return *Cache.Add(Name, MoveTemp(I));
	}
}

void MCGuiEntity_ReloadPacks() { GGuiEntityImages.Empty(); }

void MCGuiEntity_UiLight(FVector Out[2])
{
	// INVENTORY_DIFFUSE_LIGHT_0/1, Lighting.java:21-22; ENTITY_IN_UI stores them unposed, Lighting.java:42
	Out[0] = FVector(0.2, -1.0, 1.0).GetSafeNormal(); Out[1] = FVector(-0.2, -1.0, 0.0).GetSafeNormal();
}

bool MCGuiEntity_Raster(const FMCItemMeshes& Meshes, int32 W, int32 H, TArray<FColor>& Out)
{
	Out.Init(FColor(0, 0, 0, 0), W * H); TArray<float> Depth; Depth.Init(-MAX_flt, W * H); TArray<FVector4f> Acc; Acc.Init(FVector4f(0, 0, 0, 0), W * H); // premultiplied, as MCItemIcon.cpp:36
	// Section modes: 0 opaque, 1 "|t" translucent (texture alpha, cutout), 2 "|a" vertex alpha as opacity, 3 "|s" both sides and through walls, 4 "|g" added light (FMCItemModels.h:12)
	struct FTri { const FMCModelMesh* M; const FImg* I; int32 V[3]; int32 Mode; double Z; };
	TArray<FTri> Tris;
	for (const auto& KV : Meshes)
	{
		FString Name = KV.Key; int32 Mode = 0;
		if (Name.RemoveFromEnd(TEXT("|t"))) Mode = 1; else if (Name.RemoveFromEnd(TEXT("|a"))) Mode = 2; else if (Name.RemoveFromEnd(TEXT("|s"))) Mode = 3; else if (Name.RemoveFromEnd(TEXT("|g"))) Mode = 4;
		const FImg& I = Image(Name); if (!I.W) continue; const FMCModelMesh& Q = KV.Value;
		for (int32 t = 0; t + 2 < Q.T.Num(); t += 3)
		{
			FTri F{ &Q, &I, { Q.T[t], Q.T[t + 1], Q.T[t + 2] }, Mode, 0 };
			F.Z = Q.P[F.V[0]].Y + Q.P[F.V[1]].Y + Q.P[F.V[2]].Y; Tris.Add(F);
		}
	}
	Tris.StableSort([](const FTri& A, const FTri& B) { return (A.Mode == 0) != (B.Mode == 0) ? A.Mode == 0 : A.Mode != 0 && A.Z < B.Z; }); // solid first, then translucent from far to near, MCItemIcon.cpp:51
	for (const FTri& T : Tris)
	{
		double X[3], Y[3], Z[3]; FVector2D UV[3]; FVector4 C[3];
		for (int32 i = 0; i < 3; ++i)
		{
			const int32 v = T.V[i]; const FVector& Pw = T.M->P[v];
			X[i] = Pw.X / 100; Y[i] = Pw.Z / 100; Z[i] = Pw.Y / 100; // screen axes as MCItemIcon.cpp:55
			UV[i] = FVector2D(T.M->UV[v].X, 1.0 - T.M->UV[v].Y); const FColor& K = T.M->C[v]; C[i] = FVector4(K.R / 255.0, K.G / 255.0, K.B / 255.0, K.A / 255.0); // vertex alpha kept for |a and |s
		}
		double Area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]); if (FMath::Abs(Area) < 1e-9) continue;
		const double Sg = Area < 0 ? -1 : 1; Area = FMath::Abs(Area);
		const int32 X0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(X[0], X[1], X[2]))), X1 = FMath::Min(W - 1, FMath::CeilToInt32(FMath::Max3(X[0], X[1], X[2]))), Y0 = FMath::Max(0, FMath::FloorToInt32(FMath::Min3(Y[0], Y[1], Y[2]))), Y1 = FMath::Min(H - 1, FMath::CeilToInt32(FMath::Max3(Y[0], Y[1], Y[2])));
		bool TL[3]; for (int32 e = 0; e < 3; ++e) { const int32 a = (e + 1) % 3, b = (e + 2) % 3; const double DX = (X[b] - X[a]) * Sg, DY = (Y[b] - Y[a]) * Sg; TL[e] = DY < 0 || (DY == 0 && DX > 0); } // top-left rule, MCItemIcon.cpp:59
		for (int32 y = Y0; y <= Y1; ++y) for (int32 x = X0; x <= X1; ++x)
		{
			const double PX = x + 0.5, PY = y + 0.5; double B[3]; bool bIn = true;
			for (int32 e = 0; e < 3 && bIn; ++e) { const int32 a = (e + 1) % 3, b = (e + 2) % 3; B[e] = ((X[b] - X[a]) * (PY - Y[a]) - (Y[b] - Y[a]) * (PX - X[a])) * Sg; bIn = B[e] > 1e-9 || (B[e] > -1e-9 && TL[e]); }
			if (!bIn) continue; for (double& b : B) b /= Area;
			const float D = (float)(B[0] * Z[0] + B[1] * Z[1] + B[2] * Z[2]); const int32 O = y * W + x;
			if (T.Mode != 3 && D < Depth[O]) continue; // |s draws through walls, no depth test
			const FVector2D T2 = UV[0] * B[0] + UV[1] * B[1] + UV[2] * B[2]; const int32 U = FMath::Clamp(FMath::FloorToInt32((T2.X - FMath::FloorToDouble(T2.X)) * T.I->W), 0, T.I->W - 1), V = FMath::Clamp(FMath::FloorToInt32((T2.Y - FMath::FloorToDouble(T2.Y)) * T.I->H), 0, T.I->H - 1); // nearest texel
			const uint8* S = &T.I->P[(V * T.I->W + U) * 4]; const FVector4 K = C[0] * B[0] + C[1] * B[1] + C[2] * B[2]; FVector4f& Bl = Acc[O];
			if (T.Mode == 4) { const float A = S[3] / 255.0f; Bl.X += (float)(A * S[2] / 255.0 * K.X); Bl.Y += (float)(A * S[1] / 255.0 * K.Y); Bl.Z += (float)(A * S[0] / 255.0 * K.Z); Bl.W = FMath::Min(1.0f, Bl.W + A); continue; } // |g added to the picture
			if (S[3] < 26) continue; float A = T.Mode ? S[3] / 255.0f : 1.0f; // ALPHA_CUTOUT 0.1, MCItemIcon.cpp:67
			if (T.Mode == 2 || T.Mode == 3) A *= K.W; // vertex alpha is the opacity
			if (T.Mode != 3) Depth[O] = D;
			Bl = FVector4f((float)(S[2] / 255.0 * K.X) * A + Bl.X * (1 - A), (float)(S[1] / 255.0 * K.Y) * A + Bl.Y * (1 - A), (float)(S[0] / 255.0 * K.Z) * A + Bl.Z * (1 - A), A + Bl.W * (1 - A));
		}
	}
	for (int32 i = 0; i < Out.Num(); ++i) { const FVector4f& A = Acc[i]; if (A.W <= 0) continue; auto Q = [&](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt32(V / A.W * 255), 0, 255); }; Out[i] = FColor(Q(A.X), Q(A.Y), Q(A.Z), (uint8)FMath::RoundToInt32(A.W * 255)); } // MCItemIcon.cpp:72
	return true;
}

FMCPose MCGuiEntity_FollowMouse(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float OffsetY, float MouseX, float MouseY, float RotationScale, float EntityHeight, float EyeHeight, double GuiScale, float& BodyRot, float& YRot, float& XRot)
{
	const float TranslateY = EntityHeight / 2.0F + OffsetY; // :56
	const float CenterX = (X0 + X1) / 2.0F, CenterY = (Y0 + Y1) / 2.0F + (TranslateY - EyeHeight) * Size; // :57-58
	const float XAngle = FMath::Atan((CenterX - MouseX) * RotationScale), YAngle = FMath::Atan((CenterY - MouseY) * RotationScale); // :59-60
	BodyRot = 180.0F + XAngle * 20.0F; YRot = XAngle * 20.0F; XRot = -YAngle * 20.0F; // :65-68
	const double S = Size * GuiScale; FMCPose P; P.Translate((X1 - X0) * GuiScale * 0.5, (Y1 - Y0) * GuiScale * 0.5, 0); P.Scale(S, S, -S); // PictureInPictureRenderer.prepare; getTranslateY = height / 2
	P.Translate(0, TranslateY, 0); P.Rot(ZP, UE_DOUBLE_PI); P.Rot(XP, FMath::DegreesToRadians(YAngle * 20.0F)); // :61-63
	return P;
}
