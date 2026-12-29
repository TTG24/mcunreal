// MCPlaces.h: where things lie that are not part of the game. The launcher says it on the command line; without it the places on the maker's computer count, which a build for everyone (MC_PUBLIC, MCUnreal.Build.cs) does not know.
#pragma once
#include "CoreMinimal.h"

const TCHAR* MCJava();     // java.exe that runs the server of the own worlds: -mcjava=
void MCPlaces_Start();     // once, before anything asks: -mcdata= (the folder with server-26.4.1.jar), and what a build for everyone must not have
