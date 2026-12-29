// The arrival in a world (ULTRA): one falls into it, or comes out of the portal's swirl, while the land builds itself from blocks. Only a picture: the player stands where the server says all the time.
#pragma once
#include "CoreMinimal.h"

void MCEnter_Loading(int32 Reason, bool bDied, const FString& From, const FString& To); // the loading screen opens (EMCLoadingReason)
void MCEnter_Arrive(const class UMCConnection& C, const FVector& Feet, double EyeY);     // it closes; places in Java's axes
void MCEnter_Tick(float Dt, bool bHurry);                                               // every picture; bHurry: a key was pressed
void MCEnter_Camera(FVector& Cam, double& Yaw, double& Pitch, const FVector& Feet);     // moves the camera of this picture
float MCEnter_Fov();                                                                    // degrees more
float MCEnter_Height();                                                                 // blocks the camera is above the eyes
bool MCEnter_Hides();                                                                   // no hand yet
bool MCEnter_Empty();                                                                   // the land still builds itself: no mobs yet, they were specks before anything else was there
bool MCEnter_Waits();                                                                   // for the land; and the fall itself (an own world stands still then)
bool MCEnter_Falls();
bool MCEnter_Locks();                                                                   // no walking, no looking round, no clicks: until one has landed
float MCEnter_Hud();                                                                    // how much of the HUD is there, 0..1
float MCEnter_Back();                                                                   // how much of the menu's picture still lies over the way in, 1..0
float MCEnter_Text();                                                                   // the same for the loading text
float MCEnter_Pause();                                                                  // and for the pause menu on the way out
float MCEnter_Out();                                                                    // how much of the leave screen lies over the way out, 0..1; keeps the way moving
bool MCEnter_Leave(const class UMCConnection& C, const FString& Dim);                   // the quit button: true: the way out plays first, ask MCEnter_Left every picture
bool MCEnter_Leaving();
bool MCEnter_Left();                                                                    // once true, when it is through
void MCEnter_Fade(struct FMCGuiList& L, int32 From, float A);                           // everything drawn since From gets this thin
