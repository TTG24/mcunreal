#include "Entity/MCCushionVisual.h"
#include "Entity/MCEntityKeys.generated.h"

void FMCCushionVisual::Emit(const FMCVisualCtx& C, FMCItemMeshes& Out)
{
	static const TCHAR* const Colors[] = { TEXT("white"), TEXT("orange"), TEXT("magenta"), TEXT("light_blue"), TEXT("yellow"), TEXT("lime"), TEXT("pink"), TEXT("gray"), TEXT("light_gray"), TEXT("cyan"), TEXT("purple"), TEXT("blue"), TEXT("brown"), TEXT("green"), TEXT("red"), TEXT("black") }; if (!Model) Model = mcm::MakeModel("CushionModel", "cushion#main"); if (!Model) return;
	const int32 Side = FMath::FloorToInt32((C.R ? C.R->Yaw : 0) / 90 + 0.5) & 3, Dye = C.Int(MCKey::Cushion::DATA_COLOR); FMCPose P; P.Deg(YP, 180 - Side * 90); P.Deg(XP, 180); P.Translate(0, -0.25, 0); Model->Animate(mcm::RenderState()); MCVis_Part(*Model->root, P, FString::Printf(TEXT("mob/cushion/%s_cushion"), Colors[Dye >= 0 && Dye < 16 ? Dye : 0]), false, C.Light, Out);
}
