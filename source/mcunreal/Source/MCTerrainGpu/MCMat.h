// MCMat.h: materials without the Unreal Editor. The game puts its materials together in code, and only a build with the editor in it can do that. So the editor build, started with -mcbake, saves every one of them to
// Content/MCBaked (MCMat::Keep), and the build without the editor loads them from there (MCMat::Baked). A saved material cannot hold textures that are made while the game runs: every texture is a parameter with a name, a slot,
// and MCMat::Use fills the slots whose textures are the same everywhere (light, sky, values of the frame ...). The others (Atlas, Classes ...) are set by the code that knows them, as before.
#pragma once
#include "CoreMinimal.h"
class UMaterial; class UMaterialInstanceDynamic; class UMaterialInterface; class UTexture; class UTexture2D;

namespace MCMat
{
	struct MCTERRAINGPU_API FSlot { FSlot(const TCHAR* Name, UTexture* (*Get)()); }; // at file scope: static MCMat::FSlot A(TEXT("EnvTex"), []() -> UTexture* {
	MCTERRAINGPU_API bool Baking();                        // started with -mcbake
	MCTERRAINGPU_API UMaterial* Baked(const TCHAR* Name);  // the saved one, once for the whole program; null (and one line in the log) if it is missing
	MCTERRAINGPU_API UMaterialInstanceDynamic* Use(UMaterialInterface* Base, UObject* Outer = nullptr, FName Name = NAME_None); // an instance with its slots filled; null for null
	MCTERRAINGPU_API void Drop(UTexture2D* T); // after UpdateResource: the pixels are on their way to the card, our own copy goes. Not for textures that are read again (skins and mobs: MCLook.cpp, Mean and MCLook_Mask). Filling it anew and UpdateResource work as before
#if WITH_EDITOR
	MCTERRAINGPU_API void Keep(UMaterial* M, const TCHAR* Name); // while baking: saves a copy of a finished material
	MCTERRAINGPU_API int32 Kept(int32* Wrong = nullptr);         // how many were saved, and how many could not be
#endif
}
