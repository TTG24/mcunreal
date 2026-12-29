#include "World/MCMapStore.h"
#include "Entity/MCNameTagMesh.h"
#include "Entity/MCVisualCtx.h"
#include "Gui/MCHud.h"

namespace
{
TMap<int32, FMCMap> Maps; constexpr int32 Side = 128;
const TArray<FString>& Marks() // as the server numbers them; a minus: only on held maps
{
	static const TArray<FString> All = [] { TArray<FString> L; FString(TEXT("-player frame -red_marker -blue_marker target_x target_point -player_off_map -player_off_limits woodland_mansion ocean_monument white_banner orange_banner magenta_banner light_blue_banner yellow_banner lime_banner pink_banner gray_banner light_gray_banner cyan_banner purple_banner blue_banner brown_banner green_banner red_banner black_banner "
		"red_x desert_village plains_village savanna_village snowy_village taiga_village jungle_temple swamp_hut trial_chambers abandoned_camp ancient_city desert_pyramid mineshaft warm_ocean_ruins")).ParseIntoArray(L, TEXT(" ")); return L; }(); return All;
}
const TArray<FColor>& Inks() // every ground has a colour, in four shades
{
	static const TArray<FColor> All = []
	{
		constexpr uint32 Base[] = { 0, 0x7FB238, 0xF7E9A3, 0xC7C7C7, 0xFF0000, 0xA0A0FF, 0xA7A7A7, 0x007C00, 0xFFFFFF, 0xA4A8B8, 0x976D4D, 0x707070, 0x4040FF, 0x8F7748, 0xFFFCF5, 0xD87F33, 0xB24CD8, 0x6699D8, 0xE5E533, 0x7FCC19, 0xF27FA5, 0x4C4C4C, 0x999999, 0x4C7F99, 0x7F3FB2, 0x334CB2, 0x664C33, 0x667F33, 0x993333, 0x191919, 0xFAEE4D,
			0x5CDBD5, 0x4A80FF, 0x00D93A, 0x815631, 0x700200, 0xD1B1A1, 0x9F5224, 0x95576C, 0x706C8A, 0xBA8524, 0x677535, 0xA04D4E, 0x392923, 0x876B62, 0x575C5C, 0x7A4958, 0x4C3E5C, 0x4C3223, 0x4C522A, 0x8E3C2E, 0x251610, 0xBD3031, 0x943F61, 0x5C191D, 0x167E86, 0x3A8E8C, 0x562C3E, 0x14B485, 0x646464, 0xD8AF93, 0x7FA796 };
		static constexpr int32 Shade[] = { 180, 220, 255, 135 }; TArray<FColor> L; L.SetNumZeroed(256); for (int32 I = 4; I < (int32)UE_ARRAY_COUNT(Base) * 4; ++I) { const uint32 C = Base[I >> 2]; auto Dim = [&](int32 Shift) { return (uint8)((C >> Shift & 255) * Shade[I & 3] / 255); }; L[I] = FColor(Dim(16), Dim(8), Dim(0)); } return L;
	}();
	return All;
}
}

const FMCMap* MCMap_Find(int32 Id) { return Maps.Find(Id); }
void MCMap_Read(FMCReader& R)
{
	const int32 Id = R.ReadVarInt(); FMCMap& M = Maps.FindOrAdd(Id); M.Id = Id; ++M.Revision; M.Scale = (uint8)R.ReadByte(); M.bLocked = R.ReadBool();
	if (R.ReadBool()) { const int32 N = FMath::Clamp(R.ReadVarInt(), 0, R.Remaining() / 5); M.Decorations.Reset(N); for (int32 I = 0; I < N; ++I) { FMCMapDecoration& D = M.Decorations.AddDefaulted_GetRef(); const int32 Kind = R.ReadVarInt(); if (Marks().IsValidIndex(Kind)) { D.Sprite = Marks()[Kind]; D.bRenderOnFrame = !D.Sprite.RemoveFromStart(TEXT("-")); } D.X = R.ReadByte(); D.Y = R.ReadByte(); D.Rot = R.ReadByte() & 15; D.bHasName = R.ReadBool() && FMCNbt_ReadTag(R, D.Name, true); } }
	const int32 Wide = R.ReadUByte(); if (!Wide) return; const int32 High = R.ReadUByte(), X = R.ReadUByte(), Y = R.ReadUByte(); const TArray<uint8> New = R.ReadBytes(R.ReadVarInt()); for (int32 I = 0; I < FMath::Min(New.Num(), Wide * High); ++I) { const int32 Px = X + I % Wide, Py = Y + I / Wide; if (Px < Side && Py < Side) M.Colors[Py * Side + Px] = New[I]; } // only the part that has changed
}
void MCMap_Pixels(const FMCMap& M, TArray<FColor>& Out) { Out.SetNumUninitialized(Side * Side); for (int32 I = 0; I < Out.Num(); ++I) Out[I] = Inks()[M.Colors[I]]; }
void MCMap_Content(const FMCMap& Map, const FMCPose& P, const FVector2D& Light, bool bInFrame, FMCItemMeshes& Out)
{
	auto Picture = [&](const FString& Name, const FMCPose& Q, const FBox2D& At, double Z, bool bUpright) { const FVector C[4] = { Q.Point(At.Min.X, At.Max.Y, Z), Q.Point(At.Max.X, At.Max.Y, Z), Q.Point(At.Max.X, At.Min.Y, Z), Q.Point(At.Min.X, At.Min.Y, Z) }; const double Lo = bUpright ? 0 : 1; const FVector2D Uv[4] = { { 0, Lo }, { 1, Lo }, { 1, 1 - Lo }, { 0, 1 - Lo } }; MCVis_Quad(Out.FindOrAdd(Name), C, Uv, Q.Normal(0, 0, 1), FColor::White, Light, false); };
	static TMap<int32, int32> Shown; const FString Key = FString::Printf(TEXT("map/dynamic_%d"), Map.Id); if (int32& Rev = Shown.FindOrAdd(Map.Id, -1); Rev != Map.Revision) { Rev = Map.Revision; TArray<FColor> Px; MCMap_Pixels(Map, Px); MCWorldTexture_Set(Key, Side, Side, Px); } Picture(Key, P, FBox2D(FVector2D(0), FVector2D(Side)), -0.01, false);
	int32 N = 0; for (const FMCMapDecoration& D : Map.Decorations) if (!bInFrame || D.bRenderOnFrame)
	{
		FMCPose Q = P; Q.Translate(D.X / 2.0 + Side / 2, D.Y / 2.0 + Side / 2, -0.02); FMCPose T = Q; Q.Deg(ZP, D.Rot * 22.5); Q.Scale(4, 4, 3); Q.Translate(-0.125, 0.125, 0); Picture(TEXT("map/decorations/") + D.Sprite, Q, FBox2D(FVector2D(-1), FVector2D(1)), N++ * -0.001, true); if (!D.bHasName) continue; // one above the other
		const FMCRichText Name = MCHud_Text(D.Name); const float W = MCWords_Width(Name), S = FMath::Min(25 / FMath::Max(W, 1.0f), 2 / 3.0f); T.Translate(-W * S / 2, 4, -0.005); T.Scale(S, S, -1); T.Translate(0, 0, 0.1); MCWords_Draw(Name, T, 0, 0, FMCWordsLook(), Light, Out); // below the mark, no wider than it may be
	}
}
