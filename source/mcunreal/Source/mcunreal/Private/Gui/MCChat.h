// How far the game is: in its menus, on the way into a world, or in it.
#pragma once
#include "CoreMinimal.h"

enum class EMCBootState : uint8 { Menu, ServerStarting, Joining, Playing }; extern EMCBootState GMCBootState; extern FString GMCBootStatus; // the second: a line below the buttons of the title that says what is going on; empty: none
extern bool GMCF3Open; // the screen of F3
