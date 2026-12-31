#include "Gui/MCPortrait.h"
#include "Gui/MCGuiDraw.h"
#include "Gui/MCGuiEntity.h"
#include "UObject/StrongObjectPtr.h"

void FMCPortrait::Show(FMCGuiList& L, const FIntRect& At, int32 Scale, uint32 Stamp, const FMCPose& Pose, const FVector3f& Turn, FEmit Emit)
{
	const FIntPoint Size = At.Size() * Scale; Stamp = HashCombineFast(Stamp, GetTypeHash(Size));
	if (!bDrawn || Stamp != Had)
	{
		Had = Stamp; FMCItemMeshes Meshes; TArray<FColor> Pixels; bool bBody = false;
		{
			FVector Lamps[2]; MCGuiEntity_UiLight(Lamps); TGuardValue<FVector> One(GMCModelLight[0], Lamps[0]), Two(GMCModelLight[1], Lamps[1]); bBody = Emit(Pose, &Turn.X, Meshes); // lit from the front, wherever the sun is
		}
		if (bBody && MCGuiEntity_Raster(Meshes, Size.X, Size.Y, Pixels) && Pixels.Num() == Size.X * Size.Y) { MCGui_SetPicture(Name, Size.X, Size.Y, Pixels); bDrawn = true; }
	}
	if (bDrawn) L.Texture(Name, At.Min.X, At.Min.Y, 0, 0, At.Width(), At.Height(), At.Width(), At.Height());
}
void FMCPortrait::Watch(FMCGuiList& L, const FIntRect& At, int32 Scale, float Size, float Lift, const FVector2D& Mouse, float High, float Eyes, uint32 Stamp, bool bHeadLevel, FEmit Emit, float Follow)
{
	FVector3f Turn; const FMCPose Pose = MCGuiEntity_FollowMouse(At.Min.X, At.Min.Y, At.Max.X, At.Max.Y, Size, Lift, Mouse.X, Mouse.Y, Follow, High, Eyes, Scale, Turn.X, Turn.Y, Turn.Z); if (bHeadLevel) Turn.Z = 0;
	Show(L, At, Scale, HashCombineFast(HashCombineFast(Stamp, GetTypeHash(Mouse - FVector2D(At.Min))), GetTypeHash(High)), Pose, Turn, Emit);
}
void FMCPortrait::Stand(FMCGuiList& L, const FIntRect& At, int32 Scale, float Size, float Lift, float Roll, float Pitch, uint32 Stamp, const FVector3f& Turn, FEmit Emit)
{
	const FVector2D Half = FVector2D(At.Size()) * Scale / 2; const double Big = Size * Scale; FMCPose Pose; Pose.Translate(Half.X, Half.Y, 0); Pose.Scale(Big, Big, -Big); Pose.Translate(0, Lift, 0); if (Roll) Pose.Deg(ZP, Roll); if (Pitch) Pose.Deg(XP, Pitch);
	Show(L, At, Scale, Stamp, Pose, Turn, Emit);
}
