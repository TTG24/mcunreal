// The keys and the names they have in options.txt, "key.keyboard.w".
#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"

FString MCKey_Name(const FKey& Key);       // empty: it has none
FKey MCKey_Named(const FString& Name);     // Invalid: no key of this keyboard or mouse
bool MCKey_Valid(const FString& Name);     // may stand in options.txt
FString MCKey_Say(const FString& Name);    // as the pages write it
FKey MCBoundKey(const TCHAR* Action);      // the key that is set for "key.forward"
bool MCKey_Is(const FKey& Key, const TCHAR* Action);
