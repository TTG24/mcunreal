// FMCDisplayVisual: the client state Display.java keeps between ticks (interpolation tick/duration, lastProgress, renderState)
// plus the per-frame emit of the three display renderers (c264 DisplayRenderer.java). The server only sends synched values that
// differ from the define() defaults, so the 20 Hz Tick edge-detects the metadata against the previous tick to stand in for
// onSyncedDataUpdated (Display.java:116-137); keys 17 (view range), 20/21 (width/height culling box, Display.java:464-473) and
// 10 (pos-rot interpolation, handled by the record's SteppedInterpolationHandler) are actor-side and not stored here.
#pragma once

#include "CoreMinimal.h"
#include "Entity/MCVisualCtx.h"

struct FMCDisplayVisual
{
	// --- Display.java interpolation state ---
	int32 TickCount = 0;                       // stands in for the entity tickCount (:163); ++ every Tick (20 Hz)
	int64 InterpolationStartClientTick = -2147483648LL; // Display.java:99; set from key 8 on the update edge (:160-164)
	int32 InterpolationDuration = 0;           // Display.java:100; set from key 9 on the update edge (:166-169)
	float LastProgress = 0.0F;                 // Display.java:101; stored by calculateInterpolationProgress (:447)
	bool bHasRenderState = false;              // renderState == null until the first update edge (Display.java:107); submit gate DisplayRenderer.java:86
	bool bUpdateStartTick = false;             // Display.java:105, set by key 8 (:122-124)
	bool bUpdateInterpolationDuration = false; // Display.java:106, set by key 9 (:130-132)
	bool bUpdateRenderState = false;           // Display.java:104, set by RENDER_STATE_IDS (:134-136) and the subclass keys (:562-564, :667-669, :808-810)

	// --- RenderState interpolator pairs (Display.java:486-509): Prev = the previous state resolved at lastProgress,
	// Cur = fresh from the current synched data. get(progress): transformation slerps (:1030-1034), shadows Mth.lerp (:736-741).
	FVector TransPrev = FVector::ZeroVector, TransCur = FVector::ZeroVector;       // translation, key 11 VECTOR3, default (0,0,0) (:56)
	FVector4 LeftPrev = FVector4(0, 0, 0, 1), LeftCur = FVector4(0, 0, 0, 1);      // left rotation, key 13 QUATERNION, identity (:58)
	FVector ScalePrev = FVector::OneVector, ScaleCur = FVector::OneVector;         // scale, key 12 VECTOR3, default (1,1,1) (:57)
	FVector4 RightPrev = FVector4(0, 0, 0, 1), RightCur = FVector4(0, 0, 0, 1);    // right rotation, key 14 QUATERNION, identity (:59)
	float ShadowRadiusPrev = 0.0F, ShadowRadiusCur = 0.0F;     // key 18, default 0 (Display.java:81), LinearFloatInterpolator (:505)
	float ShadowStrengthPrev = 1.0F, ShadowStrengthCur = 1.0F; // key 19, default 1 (Display.java:82), (:506)
	float ShadowRadius = 0.0F, ShadowStrength = 1.0F;          // evaluated per frame for the actor Shadow() (DisplayRenderer.java:74-82)

	// --- TextDisplay TextRenderState (Display.java:1026; fresh/interpolated at :955-975) ---
	bool bHasTextState = false;               // textRenderState == null until the first update edge (:942-946)
	int32 TextOpacityPrev = -1, TextOpacityCur = -1;             // key 26 BYTE, default -1 (:801); LinearIntInterpolator (:971)
	int32 BackgroundPrev = 1073741824, BackgroundCur = 1073741824; // key 25 INT, default 1073741824 (:800); ColorInterpolator = ARGB.srgbLerp (:972, :606-611)

	// Previous tick's metadata, the edge-detection snapshot for onSyncedDataUpdated (Display.java:116-137)
	TMap<int32, FMCMetaValue> PrevMeta;

	static bool Handles(const FString& Type);
	void Tick(const FMCEntityRecord& R); // 20 Hz: Display.tick (:152-183) after the onSyncedDataUpdated edges
	void Emit(const FMCVisualCtx& Ctx, FMCItemMeshes& Out); // extractRenderState (:130-139) + submit (:84-96) + submitInner per subclass
};