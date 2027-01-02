// MCLit.h: the realistic look of the "Fabulous" preset: lit materials for the block atlas, sun and moon with shadows, sky, fog, exposure, for the Overworld, the Nether and the End. An actor that is only there while the look is on;
// without it nothing here costs anything. The game fills FMCLitState once a frame. Shaders: Shaders/MCTerrain/MCLit.ush and MCLitSky.ush.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MCLit.generated.h"

class UMaterialInstanceDynamic;

struct FMCLitState
{
	FVector Eye = FVector::ZeroVector;   // the camera, Unreal units
	float SunAngle = 0.0f;               // turns since sunrise: 0 rises in the east (+X), 0.25 noon, 0.5 sets, 0.75 midnight (the game: sun_angle)
	float Rain = 0.0f, Thunder = 0.0f, Flash = 0.0f; // levels 0..1; Flash: a lightning bolt right now
	int32 MoonPhase = 0;                 // 0 full moon .. 4 new moon .. 7, as in Java
	int32 Dimension = 0;                 // 0 with a sky, 1 Nether, 2 End
	float EyeSky = 1.0f, EyeBlock = 0.0f; // Java's light at the eye, 0..1: how far the eye opens
	float DrawDistance = 512.0f;         // blocks
	int32 Medium = 0;                    // the camera is in 0 air, 1 water, 2 lava, 3 powder snow
	bool bBlind = false;                 // blindness or darkness: the fog below counts in the air as well
	FLinearColor FogColor = FLinearColor::Black; float FogEnd = 0.0f; // Java's fog then: colour as on the screen, blocks
	float EdgeStart = 0.0f, EdgeEnd = 0.0f; // blocks between which the end of the world gives way to the sky; 0 = never
	float NightVision = 0.0f, Brightness = 0.5f; // 0..1; the option Brightness
	float Dark = 0.0f;                   // the pulse of the darkness effect, 0..0.45
	// the air of the biomes round the camera (Render/MCLook.cpp). Overworld: factors on sky, haze and the little light everywhere; Nether and End: Haze is the colour itself
	FLinearColor SkyTint = FLinearColor::White, Haze = FLinearColor::White, Ambient = FLinearColor::White; float Dense = 1.0f;
	bool bHang = true, bSand = true, bPiles = true, bMoonNights = true, bSnowFalls = false, bDry = false, bSpectator = false, bOres = false, bSkinDetail = false, bSkinWeather = true; /* a desert; flies through blocks; options: ores glow, fine structure on mobs and players, weather on them */ float Focus = 0.0f; // snow, not rain, falls where the camera is; blocks to what a spyglass looks at, 0 = none
	float Cold = 0.0f; // share of cold biomes round the camera: northern lights
	bool bRainHere = false; // rain, not snow, falls where the camera is
	float CloudHeight = 190.0f, CloudThick = 6.0f, CloudFar = 2048.0f, Filter = 0.0f; bool bVignette = true; FVector4f PileTiles[3] = { FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }; /* snow, sand, red sand in the atlas */ struct FStep { FVector At; double Born; float Much; }; TArray<FStep> Steps; /* who stepped on wet ground: rings in puddles */ // options: clouds fast or fancy, their distance; texture filtering as MCTexFilterValue
};

// One texel per 16 x 16 pixels of the atlas: what the sprite there is made of. Java's textures say nothing about that: MCLit_Sprite has it by the name of the texture.
enum class EMCLitKind : uint8 { Plain = 0, Leaves = 1, Plant = 2, Ice = 3, Lava = 4, Glow = 5, Flat = 6, Soft = 7 }; // Leaves and Plant sway and let light through; Glow: the whole sprite glows, not only its bright pixels; Flat: no relief
struct FMCLitSprite
{
	float Glow = 0.0f, Rough = 0.88f; EMCLitKind Kind = EMCLitKind::Plain; bool bBig = false; float Specular = 0.25f, Metal = 0.0f, Relief = 1.0f; // Metal in 15 steps; Relief: height of the generated relief, 0..1; bBig: not 16 x 16 pixels, or with holes in it: no parallax, its ray would come out at a hole and one could see through the block
	FColor Pack() const { const auto B = [](float F) { return (uint8)FMath::RoundToInt32(FMath::Clamp(F, 0.0f, 1.0f) * 255); }; return FColor(B(Glow), B(Rough), (uint8)((uint8)Kind | (bBig ? 8 : 0) | (uint8)FMath::RoundToInt32(FMath::Clamp(Metal, 0.0f, 1.0f) * 15) << 4), B(Specular)); }
};
struct FMCLitPic { int32 W = 0, H = 0; const uint8* BGRA = nullptr; }; // first row on top
struct FMCLitRect { FString Name; int32 X, Y, W, H; FMCLitPic Normal, Spec; /* "_n" and "_s" of a resource pack in the LabPBR format, if it has them */ }; // a sprite in the atlas, first row on top
MCTERRAINGPU_API FMCLitSprite MCLit_Sprite(const FString& TextureName); // "gold_block", without "block/"
MCTERRAINGPU_API UTexture2D* MCLit_MakeClasses(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Pixels, int32 AtlasW, int32 AtlasH);
// The relief of all sprites, once when the atlas is built (any resource pack): slope in RG, height in B, darkness of cracks in A; same layout, padding and levels as the atlas. Pixels: the atlas, first row on top; both textures keep their rows turned round like the game's atlas.
// Smoothness, reflection, metal and glow of every pixel, for packs that bring "_s" pictures: r roughness, g specular, b glow, a 0 nothing said, half: said, 1: metal. One black pixel when no pack does. The one made last is MCLit_Made()
MCTERRAINGPU_API void MCLit_MakeMade(const TArray<FMCLitRect>& Sprites, int32 AtlasW, int32 AtlasH, int32 Padding, int32 Levels); MCTERRAINGPU_API UTexture2D* MCLit_Made();
MCTERRAINGPU_API UTexture2D* MCLit_MakeRelief(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Pixels, int32 AtlasW, int32 AtlasH, int32 Padding, int32 Levels);

enum class EMCLitMaterial : uint8 { Solid, Water, Glass, Model, Mesh, Sky, Num }; // Mesh: for ProceduralMesh; Model and Mesh: mobs, items, special blocks, see Skin()

MCTERRAINGPU_API void MCLit_Quality(int32 Step); // 1 fast, 2 balanced, 3 everything: sets the mc.lit.* and engine settings of the look (command mc.lit.quality)

UCLASS()
class MCTERRAINGPU_API AMCLitLook : public AActor
{
	GENERATED_BODY()
public:
	AMCLitLook();
	void Start(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief); // once
	void Atlas(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief); // another resource pack: makes the materials anew, whoever holds Material() has to ask again. Textures given to the old ones in play were not taken over: the relief stayed empty
	static UMaterialInterface* Skin(UTexture2D* T, bool bMesh, float Cutout, bool bLiving = false); // a lit material for any texture; bMesh: for a ProceduralMesh instead of UMCModelGpuComponent. The caller keeps it
	FLinearColor UnlitLight(float Block, float Sky) const; // light 0..1 as in Java -> how bright an unlit white surface has to be to fit in
	UMaterialInterface* Pile(); UMaterialInterface* Leaves(); // what gathers on the ground in ULTRA (Render/MCPiles.cpp), the leaves that lie loose there (Render/MCLeaves.cpp)
	UMaterialInterface* Material(EMCLitMaterial Kind); // while ULTRA is on another one for Solid: ask again when mc.ultra changes
	void SetUltra(UTexture2D* Classes); // the table of MCUltra_Tables; after Start and after every Atlas. Without it there is no ULTRA
	static bool UltraWater(); // ULTRA draws the water itself: hide the component with the water
	void Frame(const FMCLitState& S);                   // every frame
	virtual void EndPlay(const EEndPlayReason::Type Why) override; // the look is over: nothing of it may cost anything any more
	FVector LightDirection() const { return LightDir; } // the way the light goes that casts the shadows now: for UMCTerrainGpuComponent::SetLit

private:
	UPROPERTY() TObjectPtr<UTexture2D> AtlasNow; UPROPERTY() TObjectPtr<UTexture2D> ReliefNow; UPROPERTY() TObjectPtr<UTexture2D> UltraClasses; UPROPERTY() TObjectPtr<UMaterialInterface> UltraMat; UPROPERTY() TObjectPtr<UMaterialInterface> PileMat;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Mats;
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Sun;
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> Moon;
	UPROPERTY() TObjectPtr<class USkyLightComponent> SkyLight;
	UPROPERTY() TObjectPtr<class USkyAtmosphereComponent> Air;
	UPROPERTY() TObjectPtr<class UExponentialHeightFogComponent> Fog;
	UPROPERTY() TObjectPtr<class UVolumetricCloudComponent> Clouds3;
	UPROPERTY() TObjectPtr<class UPostProcessComponent> Post;
	UPROPERTY() TObjectPtr<class UStaticMeshComponent> Dome;
	void Picture(struct FPostProcessSettings& P, bool bUltra); void Colours(struct FPostProcessSettings& P, int32 Which); bool bPicture = false; UPROPERTY() TObjectPtr<UMaterialInterface> Lens; float Drops = 0.0f, Film = 0.0f, North = 0.0f, Snowed = 0.0f, Bow = 0.0f, Damp = 0.0f, Focused = 0.0f; bool bWasIn = false; float Mood = 0.0f; // stops the colour profile adds
	FVector LightDir = FVector(0, 0, -1); float Exposure = 0.0f, Cave = 0.0f; int32 LastDimension = -1, VirtualBefore = -1; double Last = 0.0; FLinearColor Around = FLinearColor::Black, Air_ = FLinearColor::Black, SunNow = FLinearColor::Black;
};
