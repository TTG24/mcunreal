// Q280: port of TextureTransform.java:31-38 setupGlintTexturing.
#include "Render/MCGlint.h"
#include "Player/MCOptions.h" // GMCOptions.Get("glintSpeed") (MCOptions.cpp:50)

void MCGlint_Offsets(int64 NowMs, FMCGlintState& Out)
{
	// TextureTransform.java TextureTransform.java:33
	const int64 GlintMillis = (int64)((double)NowMs * GMCOptions.Get(TEXT("glintSpeed")) * (double)MCGlintScale::Item);
	Out.O0 = (float)(GlintMillis % 110000) / 110000.0F; // :35 layerOffset0 = (float)(millis % 110000L)/110000.0F
	Out.O1 = (float)(GlintMillis % 30000) / 30000.0F;   // :36 layerOffset1 = (float)(millis % 30000L)/30000.0F
}