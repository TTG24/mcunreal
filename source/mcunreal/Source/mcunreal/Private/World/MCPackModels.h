// Models as files describe them (boxes, or the picture of an item), made into flat pieces that can be drawn.
#pragma once
#include "CoreMinimal.h"
#include "World/MCItemModels.h"

static constexpr int32 MCPackMCtxCount = (int32)EMCItemContext::OnShelf + 1;
struct FMCPackModel
{
	struct FQuad { uint8 Dir = 0, Emission = 0; int8 Tint = -1, Cull = -1, ShadeDir = -1; bool bTranslucent = false, bShade = true, bForce = false; float P[12] = {}, U[4] = {}, V[4] = {}, Part[4] = { 0, 0, 1, 1 }; FString Texture; }; // Dir: 0 down, up, north, south, west, 5 east; Cull: hidden by a full block on this side; ShadeDir: shaded as if it looked there; P: four corners in blocks; Part: what it shows of the picture (left, top, right, bottom); Tint: which colour, -1 none
	TArray<FQuad> Quads; bool bAO = true, bBlockLight = true; float R[MCPackMCtxCount][3], T[MCPackMCtxCount][3], S[MCPackMCtxCount][3]; // bBlockLight: lit from the side in the inventory; R, T, S: turned, moved and scaled in the hand, on the head...
	FMCPackModel() { for (int32 C = 0; C < MCPackMCtxCount; ++C) for (int32 A = 0; A < 3; ++A) { R[C][A] = T[C][A] = 0; S[C][A] = 1; } }
};
const FMCPackModel* MCPackModel_Find(const FString& Id); // null: there is none, or it is broken
bool MCPackModel_BakeBlock(const FString& Id, int32 X, int32 Y, int32 Z, bool bUvLock, FMCPackModel& Out); // turned in quarters as a block state says
bool MCPackModel_UsesPack(const FString& Id);
TSet<FString> MCPackModels_Changed(); // all models that look different with the packs that are on
void MCPackModels_Clear();
