// MCPortrait.cpp — Q185: FMCPortrait::Update, ported from the survival inventory portrait (the Q112 block of
// MCScreenWidget.cpp). rotationScale 0.025F for every entity call (EntityPortraitWidget.java:82); the lights are
// ENTITY_IN_UI (Lighting.java:21-22,42) around the emit.
#include "Gui/MCPortrait.h"
#include "Engine/Texture2D.h"     // complete UTexture2D: RemoveFromRoot/AddToRoot/UpdateTextureRegions
#include "RHITypes.h"             // complete FUpdateTextureRegion2D (RHITypes.h:127)
#include "Render/MCTextureUtil.h" // MCCreateTextureFromBGRA
#include "Gui/MCGuiEntity.h"      // MCGuiEntity_UiLight / Raster / FollowMouse; GMCModelLight via Entity/MCModelDraw.h

UTexture2D* FMCPortrait::Update(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float OffsetY,
	const FVector2D& Mouse, double Scale, float BoxH, float EyeH, uint32 Tick, int32 Pose,
	TFunctionRef<bool(const FMCPose&, const float*, FMCItemMeshes&)> Emit)
{
	const int32 PW = (X1 - X0) * (int32)Scale, PH = (Y1 - Y0) * (int32)Scale; // the picture is (X1 - X0) * GuiScale wide (MCGuiEntity.h:14-15)
	if (!Tex || Tick != LastTick || Mouse != LastMouse || PW != W || PH != H) // createRenderState(entity, 1.0F): it changes once per tick and with the mouse
	{
		LastTick = Tick; LastMouse = Mouse;
		float Rot[3];
		const FMCPose P = MCGuiEntity_FollowMouse(X0, Y0, X1, Y1, Size, OffsetY, (float)Mouse.X, (float)Mouse.Y, 0.025F, BoxH, EyeH, Scale, Rot[0], Rot[1], Rot[2]);
		if (Pose == 1) Rot[2] = 0.0F; // FALL_FLYING (EntityPortraitWidget.java:67-71)
		FMCItemMeshes M; const FVector SaveLight[2] = { GMCModelLight[0], GMCModelLight[1] };
		FVector UIL[2]; MCGuiEntity_UiLight(UIL); GMCModelLight[0] = UIL[0]; GMCModelLight[1] = UIL[1];
		const bool bBody = Emit(P, Rot, M);
		GMCModelLight[0] = SaveLight[0]; GMCModelLight[1] = SaveLight[1];
		TArray<FColor> Px;
		if (bBody && MCGuiEntity_Raster(M, PW, PH, Px) && Px.Num() == PW * PH)
		{
			if (!Tex || PW != W || PH != H)
			{
				if (Tex) Tex->RemoveFromRoot();
				Tex = MCCreateTextureFromBGRA(*TexName, EMCVecTexPath::A_ManualMipFill, (const uint8*)Px.GetData(), PW, PH, false);
				if (Tex) Tex->AddToRoot(); // a plain pointer does not keep it from the garbage collector
				W = PW; H = PH;
			}
			else
			{
				uint8* Upd = new uint8[Px.Num() * 4]; FMemory::Memcpy(Upd, Px.GetData(), Px.Num() * 4);
				Tex->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, PW, PH), PW * 4, 4, Upd, [](uint8* Q, const FUpdateTextureRegion2D* R) { delete[] Q; delete R; });
			}
		}
	}
	return Tex;
}

UTexture2D* FMCPortrait::UpdateFixedPose(int32 X0, int32 Y0, int32 X1, int32 Y1, float Size, float TranslateY, float ZRad, float XRad,
	double Scale, uint32 Tick, const float* RotIn, TFunctionRef<bool(const FMCPose&, const float*, FMCItemMeshes&)> Emit)
{
	const int32 PW = (X1 - X0) * (int32)Scale, PH = (Y1 - Y0) * (int32)Scale; // the picture is (X1 - X0) * GuiScale wide (MCGuiEntity.h:14-15)
	if (!Tex || Tick != LastTick || PW != W || PH != H) // same re-rasterize gate as Update (MCPortrait.cpp:15), no mouse on this path
	{
		LastTick = Tick;
		const double S = Size * Scale; // PictureInPictureRenderer.prepare :48: guiScale * SM:140
		FMCPose P; P.Translate((X1 - X0) * Scale * 0.5, (Y1 - Y0) * Scale * 0.5, 0); P.Scale(S, S, -S); // prepare :37-38,47-49; getTranslateY = height/2 (GuiEntityRenderer.java:41-43)
		P.Translate(0, TranslateY, 0); P.Rot(ZP, ZRad); P.Rot(XP, XRad); // GuiEntityRenderer.java:29-30; SM:53 q = qz*qx, X first (cf. MCSmallScreens.h:30-33)
		float Rot[3] = { RotIn[0], RotIn[1], RotIn[2] }; // the render state rotation (SM:71-72) goes into EmitTo's PortraitRot
		FMCItemMeshes M; const FVector SaveLight[2] = { GMCModelLight[0], GMCModelLight[1] };
		FVector UIL[2]; MCGuiEntity_UiLight(UIL); GMCModelLight[0] = UIL[0]; GMCModelLight[1] = UIL[1];
		const bool bBody = Emit(P, Rot, M);
		GMCModelLight[0] = SaveLight[0]; GMCModelLight[1] = SaveLight[1];
		TArray<FColor> Px;
		if (bBody && MCGuiEntity_Raster(M, PW, PH, Px) && Px.Num() == PW * PH)
		{
			if (!Tex || PW != W || PH != H)
			{
				if (Tex) Tex->RemoveFromRoot();
				Tex = MCCreateTextureFromBGRA(*TexName, EMCVecTexPath::A_ManualMipFill, (const uint8*)Px.GetData(), PW, PH, false);
				if (Tex) Tex->AddToRoot(); // a plain pointer does not keep it from the garbage collector
				W = PW; H = PH;
			}
			else
			{
				uint8* Upd = new uint8[Px.Num() * 4]; FMemory::Memcpy(Upd, Px.GetData(), Px.Num() * 4);
				Tex->UpdateTextureRegions(0, 1, new FUpdateTextureRegion2D(0, 0, 0, 0, PW, PH), PW * 4, 4, Upd, [](uint8* Q, const FUpdateTextureRegion2D* R) { delete[] Q; delete R; });
			}
		}
	}
	return Tex;
}