// MCUltra.h: ULTRA FABULOUS: ray traced light on top of the realistic look (MCLit.h). Its own acceleration structures of the terrain, traced with inline ray tracing (DXR 1.1) in compute passes of its own; the engine's
// ray tracing stays off, so nothing here costs or changes anything while mc.ultra is 0. Shaders: Shaders/MCTerrain/MCUltra.ush (materials) and MCUltraRT.usf (rays).
#pragma once
#include "CoreMinimal.h"
#include "MCLit.h"
#include "RHIFwd.h"

class UTexture2D;

// ---- for the game ----
MCTERRAINGPU_API bool MCUltra_Supported();   // the card, the driver and DirectX 12 can do it. Writes one line in the log when they cannot
MCTERRAINGPU_API void MCUltra_Quality(int32 Step); // 1 fast, 2 balanced, 3 everything (command mc.ultra.quality)
MCTERRAINGPU_API bool MCUltra_On();          // mc.ultra is not 0 and it is supported: the look then draws with rays

// Once when the atlas is built, next to MCLit_MakeClasses with the same arguments: which tiles have holes, which shine, how plants sway. Returns the material table of ULTRA (the one of MCLit with more plants in it).
MCTERRAINGPU_API UTexture2D* MCUltra_Tables(const TArray<FMCLitRect>& Sprites, const TArray<FColor>& Pixels, int32 AtlasW, int32 AtlasH);
MCTERRAINGPU_API void MCUltra_Textures(UTexture2D* Atlas, UTexture2D* Classes, UTexture2D* Relief); // game thread, whenever they change
// Where rain falls as rain: a map of 128 x 128 cells of 4 x 4 blocks used round and round; cell (x >> 2 & 127, z >> 2 & 127). 255 rain, 0 none (desert) or snow. Without a call it rains everywhere.
MCTERRAINGPU_API void MCUltra_RainMap(TArray<FColor>&& Cells); // R rain, G snow, B open sea, A swamp
// Everything near the camera that has a mesh of its own: chests, beds, signs, glass of the near chunks. Places in blocks from Base (Unreal's axes), four a quad; first NumSolid solid quads, then glass. Each time all of it, when something has changed
// The sheet of the skins: every texture of a mob, an item, a chest that is seen now lies in it once, so that rays that meet one see its picture and not one colour. 32 x 16 places of 64 x 64 (Render/MCLook.cpp MCLook_Sheet)
constexpr int32 GMCSheetW = 2048, GMCSheetH = 1024, GMCSheetCell = 64; MCTERRAINGPU_API class UTexture2D* MCUltra_Sheet();
struct FMCUltraCorner { FVector3f P; FVector2f UV; FColor Tint; uint8 Block = 0, Sky = 0, Hue = 0; }; // UV: atlas in texels, first row on top (glass); solid: place in the sheet of the skins, below 0: none, then Tint is what it looks like from afar
MCTERRAINGPU_API void MCUltra_Near(FIntVector Base, TArray<FMCUltraCorner>&& Quads, int32 NumSolid); // game thread

struct FMCUltraShine { FVector3f At, Half; float Level = 0; FLinearColor Hue = FLinearColor::White; uint8 Alive = 0; }; // a lamp that no picture of a block tells of: ender chest, conduit, enchanting table, portals. Blocks from Base, Unreal's axes; Level 0..1; Alive as in FMCUltraTables
MCTERRAINGPU_API void MCUltra_Shines(FIntVector Base, TArray<FMCUltraShine>&& Lamps); // game thread, all of them when something has changed

struct FMCUltraStats { int32 Columns = 0, Waiting = 0, Lights = 0, Instances = 0, Dropped = 0; int64 Quads = 0, BlasBytes = 0, TlasBytes = 0, OtherBytes = 0; float BuildMs = 0, FrameMs = 0, WorstMs = 0, TakeMs = 0, WorstTake = 0, WorstBuild = 0; }; // WorstMs: since the last question
MCTERRAINGPU_API FMCUltraStats MCUltra_Stats();
MCTERRAINGPU_API void MCUltra_TrackTile(const FColor* Map, int32 X, int32 Y); // game thread, prints in snow, sand and leaves: 2048 x 2048, 32 pixels a block, R how deep, G height & 255, B raised; X, Y: the piece of 64 x 64 (Render/MCTracks.cpp)
MCTERRAINGPU_API void MCUltra_LooseRow(const FVector4f* Map, int32 Row); // 128 loose leaves: the whole map is 128 x 288 (MCUltraPile.ush, Render/MCLeaves.cpp)
MCTERRAINGPU_API void MCUltra_LitterRows(const FColor* Map, int32 Row, int32 Rows); // leaves on the ground, 128 x 128 blocks
MCTERRAINGPU_API void MCUltra_PileRows(const FColor* Map, int32 Row, int32 Rows); // what gathers on the ground, 128 x 128 (MCUltraPile.ush)
MCTERRAINGPU_API float MCUltra_SnowLies(); // 0..1
MCTERRAINGPU_API void MCUltra_OpenRows(const FColor* Map, int32 Row, int32 Rows); // game thread: since when each block lies open to the sky, 128 x 128 (MCUltra.ush MCOpenSky)
MCTERRAINGPU_API float MCUltra_Range(); // blocks round the eye the rays know (one picture old)
MCTERRAINGPU_API float MCUltra_Lying(); // how much snow or water lies on the land, 0..1
MCTERRAINGPU_API void MCUltra_SeesGlass(bool bAny); // game thread, now and then: is there glass or ice. Only for that the engine draws shadow maps
bool MCUltra_GlassNear();

// ---- between the files of this module ----
struct FMCGpuSlot { int32 Pool = -1, Verts = 0, NumVerts = 0, Clusters = 0, NumClusters = 0; uint32 Stamp = 0, Half = 0; }; /* Verts, NumVerts: in faces of 8 bytes */ // where a column lies on the card; Stamp: another one whenever its faces are new
class FMCUltraTerrain // render thread: what the rays need to know of a terrain component
{
public:
	virtual ~FMCUltraTerrain() {}
	int32 Role = 0; // 0 not for rays, 1 solid blocks, 2 water, 4 glass and ice: also the mask of its instances
	TMap<int64, FMCGpuSlot> Slots;
	TMap<uint32, FMCGpuSlot> Olds; // by stamp: faces that were replaced a moment ago and still lie on the card, for shapes of the rays that were made from them
	const FMCGpuSlot* Shape(int64 Key, uint32 Stamp) const { const FMCGpuSlot* S = Slots.Find(Key); if (!S || S->Stamp == Stamp) return S; return Olds.Find(Stamp); } // the faces a shape was made from. null: they are gone, and the shape must not be used: its numbers point to faces of other columns now
	// What has changed since ULTRA last looked (FMCUltraScene::Follow), so that it need not go through some thousand columns in every picture
	TArray<int64> Touched; bool bAllTouched = true; void Touch(int64 Key) { if (bAllTouched) return; Touched.Add(Key); if (Touched.Num() > 8192) TouchAll(); } void TouchAll() { bAllTouched = true; Touched.Reset(); }
	virtual int32 NumPools() const = 0;
	virtual bool Pool(int32 i, FRHIBuffer*& Verts, FRHIBuffer*& Clusters, FRHIShaderResourceView*& VertsSRV) const = 0;
};
struct FMCGpuModelVertex; struct FMCGpuModelPart; struct FMCRayDraw { int32 First = 0, Num = 0; FVector4f Sheet = FVector4f(0, 0, 0, 0); }; // MCModelGpu.h; Sheet: place and size of the picture in the sheet of the skins
bool MCUltra_WantsModels(); // render thread
void MCUltra_Models(const void* From, const FVector& Origin, const TArray<FMCGpuModelVertex>& Fixed, const TArray<FMCGpuModelPart>& Parts, const TArray<FMCGpuModelVertex>& Fresh, const TArray<FUintVector2>& Quads, const TArray<struct FMCRayDraw>& Lit, const TArray<FMCGpuModelVertex>& Cut); // render thread, every frame: mobs and items cast shadows and are seen in mirrors, in one colour each. Lit: first quad and number of what is drawn with light (not rain, particles, names)
void MCUltra_Me(const FVector& Origin, const TArray<FMCGpuModelVertex>& Quads); // render thread, every frame: the own body, four corners a quad
void MCUltra_ModelsGone(const void* From);
void MCUltra_Register(const TSharedPtr<FMCUltraTerrain, ESPMode::ThreadSafe>& T); // render thread

// What happens in the game right now and that only ULTRA shows. Places in blocks, Unreal's axes. Filled by Render/MCUltraFx.cpp before AMCLitLook::Frame, all of it anew every frame
struct FMCUltraFx
{
	struct FPuff { FVector At = FVector::ZeroVector; float Size = 0.1f; FLinearColor Color = FLinearColor::White; FVector3f Axis = FVector3f::ZeroVector; int32 Kind = 1; float Seed = 0.0f; }; // Kind as in MCUltraRT.usf MoteCS. 2 smoke: Color is its own colour and cover, Axis.X turns it, Axis.Y how hot it is; others: light, Axis the way it is drawn out along
	struct FFlash { FVector At = FVector::ZeroVector; float Size = 0.0f, Reach = 0.0f; FLinearColor Color = FLinearColor::Black; }; // Size 0: none; Reach 0: everywhere
	struct FHand { FVector At = FVector::ZeroVector; float Level = 0.0f; FLinearColor Color = FLinearColor::White; int32 Alive = 0; }; TArray<FHand> Hands; // light in hands and of dropped things, four at most; blocks
	FLinearColor Bio[2] = { FLinearColor(0, 0, 0, 0), FLinearColor(0, 0, 0, 0) }; float Style[2] = {}, Birds = 0.0f, Butterflies = 0.0f; // the little things of the biome (Render/MCBiomeFx.h): colour and how many
	FVector4f Air[6] = { FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }; // the weather (Render/MCUltraFx.cpp Weather): 0 rain, snow, dust (how much, 1 is usual), how wild; 1 colour of the veil in the air, how thick; 2 colour of what the wind tears away, how much; 3 wind (blocks a second, x y), how fast rain falls, how large the drops are; 4 how far the wind has come, x y, how far rain and snow have fallen, all of it round and round in 4096 blocks; 5 colour of the dust, how many pieces (0..1)
	struct FBurn { FVector At = FVector::ZeroVector; float Radius = 0.0f, Strength = 0.0f; };
	TArray<FVector4> Push, Calm, Stir; // w: radius; Stir: x, y, radius, strength
	TArray<FPuff> Puffs; FFlash Flash[2]; TArray<FBurn> Burns; FVector ToBolt = FVector::ZeroVector; float Bolt = 0.0f, Frozen = 0.0f, Focus = 0.0f; FVector4f Enter[2] = { FVector4f(0, 0, 0, 0), FVector4f(0, 0, 0, 0) }; /* the arrival in a world, Render/MCEnter.cpp */ // Focus: metres to what is looked at through a spyglass, 0 = everything sharp
};
MCTERRAINGPU_API FMCUltraFx& MCUltra_Fx(); // game thread
MCTERRAINGPU_API bool MCUltra_EnterShown(); /* the arrival is on the screen */ MCTERRAINGPU_API bool MCUltra_DrawsBolts(); // Java's bolt can stay away
MCTERRAINGPU_API bool MCUltra_DrawsWeather(); // and its stripes of rain and snow: there are real drops and flakes

struct FMCUltraFrame // from AMCLitLook::Frame
{
	FMCUltraFx Fx; float SunSoft = 0.0f, Fog = 0.0f, CaveDark = 0.0f; // degrees the sun grows behind rain clouds; ground fog
	float Far = 0.0f; // blocks that are drawn
	float Ores = 0.0f, Hang = 0.0f, Sand = 0.0f, Hot = 0.0f, Cold = 0.0f; // how much hanging things swing; sandstorm; air that trembles; cold biomes
	double Now = 0.0; float Blur = 0.0f; // seconds of the game; motion blur 0..1
	float EyeOpen = 1.0f; // how much of the sky's light the eye has
	bool bJump = false; // the time of day has just leapt: no light of the pictures before counts
	bool bOn = false; FVector ToSun = FVector(0, 0, 1); FLinearColor SunColor = FLinearColor::Black, Zenith = FLinearColor::Black, Horizon = FLinearColor::Black, Around = FLinearColor::Black; float Glow = 1.0f, SkyGate = 1.0f, Storm = 0.0f, Rain = 0.0f, Day = 1.0f; int32 Dimension = 0, Medium = 0;
	FVector4f Sky[8]; float Mist = 1.0f; // the values S0..S4, A2, S5, S6 of the sky's material, for reflections
	FVector4f U0 = FVector4f(0, 0, 0, 0), U1 = FVector4f(0, 0, 0, 0), Close = FVector4f(0, 0, 0, 0); // Close: depth of the relief, strength of its slopes, fine structure
};
void MCUltra_Frame(const FMCUltraFrame& F); // game thread, every frame
void MCUltra_Release();                     // before the graphics system ends
