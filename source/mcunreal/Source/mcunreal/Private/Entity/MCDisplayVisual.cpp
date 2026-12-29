#include "Entity/MCDisplayVisual.h"
#include "Entity/MCEntityKeys.generated.h"
#include "Entity/MCModelDraw.h"
#include "Entity/MCNameTagMesh.h"
#include "Gui/MCGuiDraw.h"
#include "World/MCBlockEmit.h"
#include "World/MCItemModels.h"
#include "World/MCPackItems.h"

using KShape = MCKey::Display; using KText = MCKey::Display_TextDisplay;
bool FMCDisplayVisual::Handles(const FString& Type) { return Type.EndsWith(TEXT("_display")); }
FMCDisplayVisual::FShape FMCDisplayVisual::Between(const FShape& A, const FShape& B, float T)
{
	if (T >= 1) return B; FShape S; S.Move = FMath::Lerp(A.Move, B.Move, (double)T); S.Size = FMath::Lerp(A.Size, B.Size, (double)T); S.First = FQuat::Slerp(A.First, B.First, T); S.Last = FQuat::Slerp(A.Last, B.Last, T); auto Mix = [T](int32 X, int32 Y) { return X + FMath::FloorToInt32(T * (Y - X)); };
	S.Solid = Mix(A.Solid, B.Solid); S.Paper = 0; for (int32 Bit = 0; Bit < 32; Bit += 8) S.Paper |= (Mix((uint32)A.Paper >> Bit & 255, (uint32)B.Paper >> Bit & 255) & 255) << Bit; return S;
}
void FMCDisplayVisual::Tick(const FMCEntityRecord& R)
{
	++Age; const uint64 New = bAny ? R.MetaNew : ~0ull; R.MetaNew = 0; auto Came = [New](int32 Key) { return (New >> Key & 1) != 0; }; auto Of = [&R](int32 Key) { return R.Metadata.Find(Key); }; auto Int = [&Of](int32 Key, int32 Else) { const FMCMetaValue* V = Of(Key); return V ? V->IntVal : Else; };
	const int32 StartKey = KShape::DATA_TRANSFORMATION_INTERPOLATION_START_DELTA_TICKS_ID, LastsKey = KShape::DATA_TRANSFORMATION_INTERPOLATION_DURATION_ID; if (Came(StartKey) && Of(StartKey)) Began = Age + Int(StartKey, 0); if (Came(LastsKey)) Lasts = Int(LastsKey, 0); // the start counts again each time it is sent, also with the same number
	bool bShape = false; for (const int32 Key : { (int32)KShape::DATA_TRANSLATION_ID, (int32)KShape::DATA_SCALE_ID, (int32)KShape::DATA_LEFT_ROTATION_ID, (int32)KShape::DATA_RIGHT_ROTATION_ID, (int32)KShape::DATA_BILLBOARD_RENDER_CONSTRAINTS_ID, (int32)KShape::DATA_BRIGHTNESS_OVERRIDE_ID, (int32)KShape::DATA_SHADOW_RADIUS_ID, (int32)KShape::DATA_SHADOW_STRENGTH_ID, 23, 24, 25, 26, 27 }) bShape |= Came(Key); if (!bShape) return;
	auto Vec = [&Of](int32 Key, const FVector& Else) { const FMCMetaValue* V = Of(Key); return V && V->Floats.Num() == 3 ? FVector(V->Floats[0], V->Floats[1], V->Floats[2]) : Else; }; auto Turn = [&Of](int32 Key) { const FMCMetaValue* V = Of(Key); return V && V->Floats.Num() == 4 ? FQuat(V->Floats[0], V->Floats[1], V->Floats[2], V->Floats[3]).GetNormalized() : FQuat::Identity; };
	const FShape Was = Between(From, To, Done); To.Move = Vec(KShape::DATA_TRANSLATION_ID, FVector::ZeroVector); To.Size = Vec(KShape::DATA_SCALE_ID, FVector::OneVector); To.First = Turn(KShape::DATA_LEFT_ROTATION_ID); To.Last = Turn(KShape::DATA_RIGHT_ROTATION_ID); To.Solid = -1; To.Paper = 0x40000000; if (R.TypeName.EndsWith(TEXT("text_display"))) { To.Solid = Int(KText::DATA_TEXT_OPACITY_ID, -1); To.Paper = Int(KText::DATA_BACKGROUND_COLOR_ID, 0x40000000); }
	From = Lasts && bAny ? Was : To; bAny = true; // goes on from where it was seen last
}
void FMCDisplayVisual::Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out)
{
	if (!bAny) return; if (Lasts > 0) Done = FMath::Clamp((float)(Age - Began + Ctx.Partial) / Lasts, 0.0f, 1.0f); const FShape S = Between(From, To, Lasts > 0 ? Done : 1);
	const FVector Look = Ctx.Camera.RotateVector(FVector(0, 0, -1)); const int32 Follows = Ctx.Int(KShape::DATA_BILLBOARD_RENDER_CONSTRAINTS_ID); FMCPose P; P.Deg(YP, Follows & 1 ? 180 - FMath::RadiansToDegrees(FMath::Atan2(-Look.X, Look.Z)) : -Ctx.YRot); P.Deg(XP, Follows & 2 ? -FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(-Look.Y, -1.0, 1.0))) : Ctx.XRot); // Follows: 1 turns to the viewer, 2 tilts to them, 3 both
	P.Translate(S.Move.X, S.Move.Y, S.Move.Z); P.Turn(S.First); P.Scale(S.Size.X, S.Size.Y, S.Size.Z); P.Turn(S.Last); const int32 Bright = Ctx.Int(KShape::DATA_BRIGHTNESS_OVERRIDE_ID, -1); const FVector2D Light = Bright == -1 ? Ctx.Light : FVector2D((Bright >> 4 & 15) * 16, (Bright >> 20 & 15) * 16);
	if (Ctx.Type == TEXT("block_display")) MCBlock_Emit((uint32)Ctx.Int(MCKey::Display_BlockDisplay::DATA_BLOCK_STATE_ID), P, Light, Out, 255); else if (Ctx.Type == TEXT("text_display")) Text(Ctx, P, S, Light, Out);
	else if (const FMCMetaValue* V = Ctx.R ? Ctx.R->Metadata.Find(MCKey::Display_ItemDisplay::DATA_ITEM_STACK_ID) : nullptr; V && V->ItemCount > 0) { P.Deg(YP, 180); const FMCItemTints Tint = MCPackItem_With(MCItemModels::TintsOf(V->Dye, V->bHasPotion, V->PotionColor, V->FireworkExplosion, V->bFoil, V->BannerPatterns, V->BaseColor), *V); MCItemModels::Emit(V->ItemId, (EMCItemContext)FMath::Clamp(Ctx.Int(MCKey::Display_ItemDisplay::DATA_ITEM_DISPLAY_ID), 0, 9), P, Light, Out, FVector::ZeroVector, 255, &Tint); }
}
void FMCDisplayVisual::Text(const FMCVisualCtx& Ctx, FMCPose P, const FShape& S, const FVector2D& Light, FMCItemMeshes& Out) const
{
	enum { Shaded = 1, Through = 2, UsualPaper = 4, Left = 8, Right = 16 }; const int32 Flags = Ctx.Int(KText::DATA_STYLE_FLAGS_ID); const FMCMetaValue* Said = Ctx.R ? Ctx.R->Metadata.Find(KText::DATA_TEXT_ID) : nullptr; TArray<FMCRichText> Lines; if (Said && Said->Rich) MCGui_Split(*Said->Rich, Ctx.Int(KText::DATA_LINE_WIDTH_ID, 200), Lines);
	constexpr int32 Step = 10; TArray<float> Wide; float Most = 0; for (const FMCRichText& L : Lines) { Wide.Add(MCWords_Width(L)); Most = FMath::Max(Most, Wide.Last()); } const int32 High = Lines.Num() * Step - 1; P.Deg(YP, 180); P.Scale(-0.025, -0.025, -0.025); P.Translate(1 - Most / 2, -High, 0);
	const FVector O = P.Point(0, 0, 0); if (((P.Point(1, 0, 0) - O) ^ (P.Point(0, 1, 0) - O) | (Ctx.CameraPos - Ctx.At - O)) >= 0) return; // not seen from behind
	FMCWordsLook Look; Look.bShade = (Flags & Shaded) != 0; Look.Ink = FColor(255, 255, 255, (uint8)S.Solid); const uint32 C = Flags & UsualPaper ? 0x3F000000u : (uint32)S.Paper; Look.Paper = FColor(C); Look.In = Flags & Through ? EMCWordsIn::Through : EMCWordsIn::Soft; MCWords_Paper(FBox2D(FVector2D(-1, -1), FVector2D(Most, High)), P, Look, Light, Out);
	Look.Paper.A = 0; if (Look.In == EMCWordsIn::Soft && Look.Ink.A == 255) Look.In = EMCWordsIn::Solid; for (int32 I = 0; I < Lines.Num(); ++I) MCWords_Draw(Lines[I], P, Flags & Left ? 0 : Flags & Right ? Most - Wide[I] : (Most - Wide[I]) / 2, (float)(I * Step), Look, Light, Out);
}
